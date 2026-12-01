import argparse
import array
from collections import defaultdict
import math
from pathlib import Path
import struct
import sys
import zlib
def read(path, extra=()):
    """Read the mesh, bind pose and key arrays (plus `extra` array labels) from a binary FBX."""
    buf = path.read_bytes()
    if not buf.startswith(b'Kaydara FBX Binary  \x00\x1a\x00'):
        raise ValueError('Expected a binary FBX file')
    version, = struct.unpack_from('<I', buf, 23)
    fields = struct.Struct('<QQQB' if version >= 7500 else '<IIIB')
    scalars = {name: struct.Struct(fmt) for name, fmt in
               zip('YILFDCB', ('<h', '<i', '<q', '<f', '<d', '<?', '<?'))}
    used_arrays = {
        'PolygonVertexIndex', 'Indexes', 'Weights', 'Vertices', 'Normals',
        'UV', 'UVIndex', 'Materials', 'TransformLink', 'Matrix', 'KeyValueFloat',
    } | set(extra)

    def prop(pos, label):
        kind = chr(buf[pos])
        pos += 1
        if kind in scalars:
            value = scalars[kind]
            return value.unpack_from(buf, pos)[0], pos + value.size
        if kind in 'RS':
            size, = struct.unpack_from('<I', buf, pos)
            pos += 4
            value = None
            if kind == 'S':
                value = buf[pos:pos + size].decode(errors='replace').split('\0')[0]
            elif label == 'Content':
                value = buf[pos:pos + size]
            return value, pos + size
        if kind in 'fildbc':
            _, encoding, size = struct.unpack_from('<III', buf, pos)
            pos += 12
            value = None
            if label in used_arrays:
                raw = buf[pos:pos + size]
                value = array.array({'l': 'q', 'b': 'B', 'c': 'B'}.get(kind, kind))
                value.frombytes(zlib.decompress(raw) if encoding else raw)
                if sys.byteorder != 'little':
                    value.byteswap()
            return value, pos + size
        raise ValueError(f'Unknown FBX property {kind!r} at {pos}')

    def node(pos):
        end, count, _, size = fields.unpack_from(buf, pos)
        pos += fields.size
        if end == 0:
            return None, pos
        label = buf[pos:pos + size].decode()
        pos += size
        props = []
        for _ in range(count):
            value, pos = prop(pos, label)
            props.append(value)
        children = []
        while pos < end:
            child, pos = node(pos)
            if child is None:
                break
            children.append(child)
        return (label, props, children), end

    pos = 27
    root = {}
    while True:
        item, pos = node(pos)
        if item is None:
            return root
        root[item[0]] = item[2]


# The licensed animated FBX is Y-up in centimetres after applying its bind
# matrices. Scale its shoulder and pelvis height to the practice deer.
SCALE = 0.0068
MATERIALS = {
    'Deer_Body': 'body', 'Deer_Head': 'head', 'Deer_Eye': 'mouth', 'Chifre': 'antlers',
}
LIMBS = ('RFLeg', 'LFLeg', 'RBLeg', 'LBLeg')


def add(a, b):
    return tuple(x + y for x, y in zip(a, b))


def scale(v, value):
    return tuple(x * value for x in v)


def normal(v):
    return scale(v, 1 / math.sqrt(sum(x * x for x in v)))


def position(matrix, v):
    return tuple(sum(matrix[c * 4 + r] * v[c] for c in range(3)) + matrix[12 + r]
                 for r in range(3))


def direction(matrix, v):
    # Inverse transpose of the linear part for the orthogonal FBX bind axes.
    columns = [matrix[c * 4:c * 4 + 3] for c in range(3)]
    weighted = [scale(col, v[c] / sum(x * x for x in col)) for c, col in enumerate(columns)]
    return normal(add(add(weighted[0], weighted[1]), weighted[2]))


FACE = ('RigJaw1', 'RigREar1', 'RigLEar1')


def quaternion_product(a, b):
    w, x, y, z = a
    v, p, q, r = b
    return (w*v-x*p-y*q-z*r, w*p+x*v+y*r-z*q,
            w*q-x*r+y*v+z*p, w*r+x*q-y*p+z*v)


def conjugate(q):
    return (q[0], -q[1], -q[2], -q[3])


def euler_quaternion(angles):
    x, y, z = (math.radians(a) * .5 for a in angles)
    return quaternion_product(
        quaternion_product((math.cos(z), 0, 0, math.sin(z)), (math.cos(y), 0, math.sin(y), 0)),
        (math.cos(x), math.sin(x), 0, 0))


def face_animation(name, nodes, incoming, outgoing, bind):
    stack = next(i for i, (kind, label, _, _) in nodes.items()
                 if kind == 'AnimationStack' and label == name)
    layer = next(i for i in incoming[stack] if nodes[i][0] == 'AnimationLayer')
    channels = {}
    for track in incoming[layer]:
        if nodes[track][0] != 'AnimationCurveNode':
            continue
        for edge in outgoing[track]:
            model = nodes[edge[2]]
            if len(edge) < 4 or edge[3] != 'Lcl Rotation' or model[1] not in FACE:
                continue
            curves = {}
            for entry in incoming[track]:
                if nodes[entry][0] != 'AnimationCurve':
                    continue
                axis = next(link[3][-1] for link in outgoing[entry] if link[2] == track)
                curves[axis] = next(v[0] for k, v, _ in nodes[entry][3] if k == 'KeyValueFloat')
            fields = next(c for k, _, c in model[3] if k == 'Properties70')
            rest = next(p[4:] for _, p, _ in fields if p[0] == 'Lcl Rotation')
            # Local animation delta conjugated into the FBX world-space bind axes.
            matrix = bind[model[1]]
            axis = [normal(matrix[i:i+3]) for i in (0, 4, 8)]
            channels[model[1]] = (axis, conjugate(euler_quaternion(rest)), list(zip(*(curves[a] for a in 'XYZ'))))
    frames = min(len(channels[bone][2]) for bone in FACE)
    result = []
    for i in range(frames - 1):
        for bone in FACE:
            axes, undo_rest, samples = channels[bone]
            w, x, y, z = quaternion_product(undo_rest, euler_quaternion(samples[i]))
            v = add(add(scale(axes[0], x), scale(axes[1], y)), scale(axes[2], z))
            result.extend((w, *v))
    return frames - 1, result


def export(source, output):
    root = read(source)
    nodes = {p[0]: (kind, p[1], p[2], children) for kind, p, children in root['Objects']}
    incoming, outgoing = defaultdict(list), defaultdict(list)
    for _, edge, _ in root['Connections']:
        if edge[1] in nodes and edge[2] in nodes:
            incoming[edge[2]].append(edge[1])
            outgoing[edge[1]].append(edge)

    bind = {}
    skin = defaultdict(lambda: defaultdict(float))
    groups = {'RigNeck1': 1, 'RigNeck2': 2, 'RigNeck3': 2}
    groups.update({name: 3 for name in ('RigHead', 'RigJaw1', 'RigLEar1', 'RigREar1',
        'RigLEyelid', 'RigREyelid', 'RigTongue1', 'RigTongue2', 'RigTongue3')})
    groups.update({bone: 16 + i for i, bone in enumerate(FACE)})
    groups.update({bone: 16 for bone in ('RigTongue1', 'RigTongue2', 'RigTongue3')})
    for i, limb in enumerate(LIMBS):
        prefix = 'Rig' + limb
        groups.update({prefix + str(j + 1): 4 + i * 3 + j for j in range(3)})
        groups[prefix + 'Ankle'] = 6 + i * 3
    for id, (kind, _, role, children) in nodes.items():
        if kind != 'Deformer' or role != 'Cluster':
            continue
        attached = next(nodes[x][1] for x in incoming[id] if nodes[x][0] == 'Model')
        fields = {k: v[0] for k, v, _ in children if v}
        bind[attached] = fields['TransformLink']
        for vertex, weight in zip(fields.get('Indexes', []), fields.get('Weights', [])):
            skin[vertex][groups.get(attached, 0)] += weight

    def joint(name):
        return scale(bind['Rig' + name][12:15], SCALE)

    shoulder = scale(add(joint('LFLeg1'), joint('RFLeg1')), .5)
    anchors = [(joint('Pelvis'), shoulder), (joint('Neck1'), joint('Neck2')),
               (joint('Neck2'), joint('Head')), (joint('Head'), joint('Tongue3'))]
    for limb in LIMBS:
        points = [joint(limb + suffix) for suffix in ('1', '2', '3', 'Ankle')]
        # The mesh and armature were authored at different offsets. Align the
        # main lower-leg joints to the centreline of the skinned leg mesh.
        fore = limb[1] == 'F'
        side = 1 if limb[0] == 'L' else -1
        points[1] = (.10 * side, points[1][1], .220 if fore else -.441)
        if fore:
            points[2] = (.077 * side, points[2][1], .270)
        points[3] = (points[3][0], .009, .298 if fore else -.576)
        anchors.extend(zip(points, points[1:]))

    poses = {}
    for kind, _, children in root['Objects']:
        if kind == 'Pose':
            for label, _, fields in children:
                if label == 'PoseNode':
                    pose = {k: v[0] for k, v, _ in fields}
                    poses[pose['Node']] = pose['Matrix']

    vertices = []
    triangles = defaultdict(list)
    for id, (kind, _, role, children) in nodes.items():
        if kind != 'Geometry' or role != 'Mesh':
            continue
        model = next(target for target in incoming if id in incoming[target] and nodes[target][0] == 'Model')
        antlers = nodes[model][1] == 'Chifre'
        transform = poses.get(model)
        if antlers:
            # The separate rack uses Blender's Z-up mesh axes. Mount it above
            # the brow in the common deer bind space before attaching to the head.
            x, y, z = bind['RigHead'][12:15]
            transform = [80, 0, 0, 0, 0, 0, -80, 0, 0, 80, 0, 0, x, y + 11, z + 5, 1]
        assert transform is not None
        fields = {k: v[0] for k, v, _ in children if v}
        layers = [{label: {k: p[0] for k, p, _ in fields if p}} for label, _, fields in children
                  if label.startswith('LayerElement')]
        layer = {label: next(e[label] for e in layers if label in e)
                 for label in ('LayerElementNormal', 'LayerElementUV', 'LayerElementMaterial')}
        normals = layer['LayerElementNormal']['Normals']
        uv = layer['LayerElementUV']['UV']
        uv_indices = layer['LayerElementUV']['UVIndex']
        materials = layer['LayerElementMaterial']['Materials']
        slots = [nodes[x][1] for x in incoming[model] if nodes[x][0] == 'Material']
        for mat in slots:
            mat_id = next(x for x in incoming[model] if nodes[x][1] == mat)
            texture = next(x for x in incoming[mat_id]
                           if nodes[x][0] == 'Texture' and nodes[x][1].startswith('DiffuseColor'))
            video = next(x for x in incoming[texture] if nodes[x][0] == 'Video')
            raw = next(p[0] for k, p, _ in nodes[video][3] if k == 'Content')
            (output / (MATERIALS[mat] + '.png')).write_bytes(raw)

        dedup = {}
        corners = fields['PolygonVertexIndex']
        assert len(corners) % 3 == 0
        for offset, vertex in enumerate(corners):
            assert (vertex < 0) == (offset % 3 == 2)
            v = -vertex - 1 if vertex < 0 else vertex
            st = uv[2 * uv_indices[offset]:2 * uv_indices[offset] + 2]
            n = direction(transform, normals[3 * offset:3 * offset + 3])
            key = (v, *st, *[round(x, 5) for x in n])
            if key not in dedup:
                pos = scale(position(transform, fields['Vertices'][v * 3:v * 3 + 3]), SCALE)
                influences = [(3, 1.)] if antlers else sorted(skin[v].items(), key=lambda p: -p[1])[:4]
                total = sum(w for _, w in influences)
                assert total > 0.99
                influences += [(0, 0.)] * (4 - len(influences))
                ids, weights = zip(*influences)
                dedup[key] = len(vertices)
                vertices.append(struct.pack('<12f4B', *pos, *n, *st, *(w / total for w in weights), *ids))
            mat = slots[materials[0 if len(materials) == 1 else offset // 3]]
            triangles[MATERIALS[mat]].append(dedup[key])

    groups = [triangles[name] for name in MATERIALS.values()]
    count = sum(len(group) for group in groups)
    clips = [face_animation(name, nodes, incoming, outgoing, bind)
             for name in ('Stand_Breathing_01', 'Stand_Eating_01')]
    with (output / 'deer.bin').open('wb') as stream:
        stream.write(struct.pack('<4sII4I', b'DER2', len(vertices), count, *(len(g) for g in groups)))
        for a, b in anchors:
            stream.write(struct.pack('<6f', *a, *b))
        for name in FACE:
            stream.write(struct.pack('<3f', *scale(bind[name][12:15], SCALE)))
        for length, clip in clips:
            stream.write(struct.pack('<I', length))
            stream.write(struct.pack(f'<{len(clip)}f', *clip))
        stream.writelines(vertices)
        for group in groups:
            stream.write(struct.pack(f'<{len(group)}I', *group))
    print(f'{len(vertices)} vertices, {count // 3} triangles')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    export(args.source, args.output)
