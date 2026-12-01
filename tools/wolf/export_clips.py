"""Bake the wolf animation clips into models/textures/wolf/clips.bin for the wolf
lab's clip viewer (reference only: the game never drives the wolf from clips).

Each frame stores the game's 30 wolf joints (QuadrupedGait order) in lab space
(+X forward, +Y up, -Z left), root motion removed, paws resting at y = 0.025.
Usage:
  python3 tools/wolf/export_clips.py _RESOURCES/Animals/Wolf models/textures/wolf
"""
import math
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'deer'))
from clip_reference import load  # noqa: E402
from export_deer import read  # noqa: E402

FIRST = ('Loco_WalkSlow', 'Loco_Walk', 'Loco_Trot', 'Loco_Run', 'Loco_Sprint', 'Loco_Sneak')
LEGS = ('LF', 'RF', 'LB', 'RB')    # game order: front-left, front-right, hind-left, hind-right
JOINTS = 30


def mean(a, b):
    return tuple((x + y) * .5 for x, y in zip(a, b))


def nose_in_head(mesh_fbx, wolf_bin):
    """Nose tip in the head bone's local frame, from the bind pose."""
    root = read(mesh_fbx)
    nodes = {p[0]: (k, p[1], p[2], c) for k, p, c in root['Objects']}
    link = None
    for _, e, _ in root['Connections']:
        if e[1] in nodes and e[2] in nodes and nodes[e[1]][1] == 'RigHead' and nodes[e[2]][0] == 'Deformer':
            link = {k: v[0] for k, v, _ in nodes[e[2]][3] if v}['TransformLink']
    data = Path(wolf_bin).read_bytes()
    nose = struct.unpack_from('<6f', data, 16 + 5 * 24)[3:6]          # rest span 5 ends at the nose
    fbx = (nose[0] / .01, -nose[2] / .01, nose[1] / .01)
    m = [[link[c * 4 + r] for c in range(4)] for r in range(4)]          # column-major -> rows
    d = [fbx[i] - m[i][3] for i in range(3)]
    cols = [[m[r][c] for r in range(3)] for c in range(3)]
    return [sum(cols[c][r] * d[r] for r in range(3)) / sum(x * x for x in cols[c]) for c in range(3)]


def lab(p):    # clip game coords (+X left, +Z forward) -> lab (+X forward, -Z left)
    return (p[2], p[1], -p[0])


def joints(pose, nose_local):
    j = lambda name: pose['Rig' + name]
    m = pose[('M', 'RigHead')]
    nose_fbx = [sum(m[i][k] * nose_local[k] for k in range(3)) + m[i][3] for i in range(3)]
    nose = (nose_fbx[0] * .01, nose_fbx[2] * .01, -nose_fbx[1] * .01)
    out = [mean(j('LBLeg1'), j('RBLeg1')), mean(j('LFLeg1'), j('RFLeg1')), j('Neck1'), j('Head'), nose]
    for leg in LEGS:
        out += [j('%sLeg1' % leg), j('%sLeg2' % leg), j('%sLegAnkle' % leg), j('%sLegDigit11' % leg)]
    out += [j('Tail%d' % i) for i in range(1, 5)]
    out += [j('Spine1'), j('Spine2'), j('LFLegCollarbone'), j('RFLegCollarbone'), j('Neck2')]
    assert len(out) == JOINTS
    return [lab(p) for p in out]


def export(folder, output):
    nose_local = nose_in_head(folder / 'Meshes' / 'Wolf.fbx', output / 'wolf.bin')
    files = sorted((folder / 'Animations').glob('*.fbx'), key=lambda f: (f.stem not in FIRST,
                   FIRST.index(f.stem) if f.stem in FIRST else 0, f.stem))
    clips = []
    for f in files:
        frames = [joints(p, nose_local) for p in load(f, matrices=('RigHead',))]
        if len(frames) < 2:
            continue
        period = (len(frames) - 1) / 30.0
        speed = (frames[-1][0][0] - frames[0][0][0]) / period
        x0, z0 = frames[0][0][0], sum(fr[0][2] for fr in frames) / len(frames)
        floor = min(fr[k][1] for fr in frames for k in (8, 12, 16, 20))
        baked = []
        for i, fr in enumerate(frames[:-1]):
            dx = x0 + speed * i / 30.0
            baked.append([(p[0] - dx, p[1] - floor + .025, p[2] - z0) for p in fr])
        clips.append((f.stem, speed, baked))
        print('%-32s %3d frames  %5.2f m/s' % (f.stem, len(baked), speed))
    with (output / 'clips.bin').open('wb') as out:
        out.write(struct.pack('<4sII', b'WCL1', len(clips), JOINTS))
        for name, speed, baked in clips:
            out.write(struct.pack('<32sIff', name.encode()[:31], len(baked), 30.0, speed))
            for fr in baked:
                for p in fr:
                    out.write(struct.pack('<3f', *p))
    print('%d clips -> %s' % (len(clips), output / 'clips.bin'))


if __name__ == '__main__':
    export(Path(sys.argv[1]), Path(sys.argv[2]))
