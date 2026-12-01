"""Export the rigged wolf mesh to models/textures/wolf for procedural skinning.

Writes wolf.bin (mesh, 4 bone weights per vertex, rest spans for the 26 bones
the game drives from its physics joints) and wolf.png (diffuse, downscaled).
No animation data is exported: all motion is procedural.
"""
import argparse
from collections import defaultdict
import math
from pathlib import Path
import shutil
import struct
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'deer'))
from export_deer import read, position, direction  # noqa: E402

# FBX: Z-up centimetres, head toward -Y, left toward +X.
# Game model space: metres, +X left, +Y up, +Z forward.
SCALE = 0.01
LEGS = ('LF', 'RF', 'LB', 'RB')    # game order: front-left, front-right, hind-left, hind-right


def to_game(v):
    return (v[0] * SCALE, v[2] * SCALE, -v[1] * SCALE)


# Game bone order (26): spine x3, neck x2, head, jaw, ear L/R, blade L/R,
# 12 leg spans (front-left, front-right, hind-left, hind-right), tail x3.
def bone_groups():
    groups = {'RigPelvis': 0, 'RigSpine1': 1, 'RigSpine2': 2, 'RigChest': 2,
              'RigNeck1': 3, 'RigNeck2': 4, 'RigHead': 5, 'RigLEyelid': 5, 'RigREyelid': 5,
              'RigJaw': 6, 'RigTongue1': 6, 'RigTongue2': 6, 'RigTongue3': 6,
              'RigLEar1': 7, 'RigREar1': 8, 'RigLFLegCollarbone': 9, 'RigRFLegCollarbone': 10}
    for i, leg in enumerate(LEGS):
        base = 11 + 3 * i
        groups['Rig%sLeg1' % leg] = base
        groups['Rig%sLeg2' % leg] = base + 1
        for part in ('LegAnkle', 'LegDigit11', 'LegDigit12'):
            groups['Rig%s%s' % (leg, part)] = base + 2
    groups.update({'RigTail1': 23, 'RigTail2': 24, 'RigTail3': 25, 'RigTail4': 25})
    return groups


def export(source, textures, output):
    root = read(source)
    nodes = {p[0]: (kind, p[1], p[2], children) for kind, p, children in root['Objects']}
    incoming = defaultdict(list)
    for _, edge, _ in root['Connections']:
        if edge[1] in nodes and edge[2] in nodes:
            incoming[edge[2]].append(edge[1])

    groups = bone_groups()
    joints = {}
    skin = defaultdict(lambda: defaultdict(float))
    for id, (kind, _, role, children) in nodes.items():
        if kind != 'Deformer' or role != 'Cluster':
            continue
        bone = next(nodes[x][1] for x in incoming[id] if nodes[x][0] == 'Model')
        fields = {k: v[0] for k, v, _ in children if v}
        joints[bone] = to_game(fields['TransformLink'][12:15])
        for vertex, weight in zip(fields.get('Indexes', []), fields.get('Weights', [])):
            if bone in groups:
                skin[vertex][groups[bone]] += weight

    poses = {}
    for kind, _, children in root['Objects']:
        if kind == 'Pose':
            for label, _, fields in children:
                if label == 'PoseNode':
                    pose = {k: v[0] for k, v, _ in fields}
                    poses[pose['Node']] = pose['Matrix']

    geometry = next(id for id, n in nodes.items() if n[0] == 'Geometry' and n[2] == 'Mesh')
    model = next(t for t in incoming if geometry in incoming[t] and nodes[t][0] == 'Model')
    transform = poses.get(model, [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1])
    fields = {k: v[0] for k, v, _ in nodes[geometry][3] if v}
    layers = {}
    for label, _, sub in nodes[geometry][3]:
        if label.startswith('LayerElement'):
            layers.setdefault(label, {k: p[0] for k, p, _ in sub if p})
    normals = layers['LayerElementNormal']['Normals']
    per_vertex_normals = layers['LayerElementNormal']['MappingInformationType'] == 'ByVertice'
    uv = layers['LayerElementUV']['UV']
    uv_layer = layers['LayerElementUV']
    per_vertex_uv = uv_layer['MappingInformationType'] == 'ByVertice'
    uv_index = uv_layer.get('UVIndex')

    vertices, indices, dedup = [], [], {}
    corners = fields['PolygonVertexIndex']
    polygon = []
    tips = {}
    for offset, raw in enumerate(corners):
        polygon.append(offset)
        if raw >= 0:
            continue
        for k in range(1, len(polygon) - 1):    # fan-triangulate quads and n-gons
            for corner in (polygon[0], polygon[k], polygon[k + 1]):
                v = corners[corner]
                v = -v - 1 if v < 0 else v
                u = v if per_vertex_uv else (uv_index[corner] if uv_index else corner)
                st = uv[2 * u:2 * u + 2]
                c = v if per_vertex_normals else corner
                n = to_game(direction(transform, normals[3 * c:3 * c + 3]))
                length = math.sqrt(sum(x * x for x in n))
                n = tuple(x / length for x in n)
                key = (v, round(st[0], 5), round(st[1], 5), *(round(x, 4) for x in n))
                if key not in dedup:
                    pos = to_game(position(transform, fields['Vertices'][3 * v:3 * v + 3]))
                    influences = sorted(skin[v].items(), key=lambda p: -p[1])[:4]
                    total = sum(w for _, w in influences)
                    if total <= 0:
                        influences, total = [(0, 1.)], 1.
                    owner = dict(influences)
                    for bone, axis, pick in ((5, 2, 'nose'), (6, 2, 'jaw'), (7, 1, 'earL'), (8, 1, 'earR')):
                        if owner.get(bone, 0) > .5 and (pick not in tips or pos[axis] > tips[pick][axis]):
                            tips[pick] = pos
                    influences += [(0, 0.)] * (4 - len(influences))
                    ids, weights = zip(*influences)
                    dedup[key] = len(vertices)
                    vertices.append(struct.pack('<8f4f4B', *pos, *n, *st,
                                                *(w / total for w in weights), *ids))
                indices.append(dedup[key])
        polygon = []

    j = joints
    centre = lambda a, b: tuple((x + y) * .5 for x, y in zip(j[a], j[b]))
    hips, shoulders = centre('RigLBLeg1', 'RigRBLeg1'), centre('RigLFLeg1', 'RigRFLeg1')
    spans = [(hips, j['RigSpine1']), (j['RigSpine1'], j['RigSpine2']), (j['RigSpine2'], shoulders),
             (j['RigNeck1'], j['RigNeck2']), (j['RigNeck2'], j['RigHead']), (j['RigHead'], tips['nose']),
             (j['RigJaw'], tips['jaw']), (j['RigLEar1'], tips['earL']), (j['RigREar1'], tips['earR']),
             (j['RigLFLegCollarbone'], j['RigLFLeg1']), (j['RigRFLegCollarbone'], j['RigRFLeg1'])]
    for leg in LEGS:
        chain = [j['Rig%s%s' % (leg, part)] for part in ('Leg1', 'Leg2', 'LegAnkle', 'LegDigit11')]
        spans += list(zip(chain, chain[1:]))
    tail = [j['RigTail%d' % i] for i in range(1, 5)]
    spans += list(zip(tail, tail[1:]))

    output.mkdir(parents=True, exist_ok=True)
    with (output / 'wolf.bin').open('wb') as stream:
        stream.write(struct.pack('<4sIII', b'WLF1', len(spans), len(vertices), len(indices)))
        for a, b in spans:
            stream.write(struct.pack('<6f', *a, *b))
        stream.writelines(vertices)
        stream.write(struct.pack('<%dI' % len(indices), *indices))

    diffuse = textures / 'Wolf-D.png'
    target = output / 'wolf.png'
    if shutil.which('sips'):
        subprocess.run(['sips', '-Z', '1024', str(diffuse), '--out', str(target)],
                       check=True, capture_output=True)
    else:
        shutil.copyfile(diffuse, target)

    length = lambda a, b: math.dist(a, b)
    print('%d vertices, %d triangles, %d bones' % (len(vertices), len(indices) // 3, len(spans)))
    print('shoulder joint %.3f m, hip joint %.3f m, body half %.3f m' %
          (shoulders[1], hips[1], length(hips, shoulders) * .5))
    for name, start in (('front', 11), ('hind', 17)):
        print('%s leg %.3f %.3f %.3f' % ((name,) + tuple(length(*spans[start + k]) for k in range(3))))
    print('neck %.3f, head+muzzle %.3f, tail %.3f' %
          (length(j['RigNeck1'], j['RigHead']), length(*spans[5]), length(*spans[23])))
    print('spine at %.3f %.3f of hip-shoulder' % tuple(
        (hips[2] - j[b][2]) / (hips[2] - shoulders[2]) for b in ('RigSpine1', 'RigSpine2')))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path, help='Wolf.fbx (rigged mesh)')
    parser.add_argument('textures', type=Path, help='folder with Wolf-D.png')
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    export(args.source, args.textures, args.output)
