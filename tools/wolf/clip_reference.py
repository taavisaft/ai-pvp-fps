"""Measure the wolf locomotion clips as calibration reference (no clip playback).

Rebuilds joint paths by forward kinematics from Animations/Loco_*.fbx and prints,
per clip: speed, stride, duty and footfall phase per leg, paw lift, stance sweep,
body and head bob, and forelimb/hindlimb joint angles over the stride, measured
the same way as the game's wolf lab. Usage:
  python3 tools/wolf/clip_reference.py _RESOURCES/Animals/Wolf/Animations
"""
import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'deer'))
from export_deer import read  # noqa: E402

TICKS = 46186158000.0
CLIPS = ('Loco_WalkSlow', 'Loco_Walk', 'Loco_Trot', 'Loco_Run', 'Loco_Sprint', 'Loco_Sneak')
LEGS = (('LF', 'front-left'), ('RF', 'front-right'), ('LB', 'hind-left'), ('RB', 'hind-right'))


def matmul(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def local(t, r, s):
    x, y, z = (math.radians(v) for v in r)
    cx, sx, cy, sy, cz, sz = math.cos(x), math.sin(x), math.cos(y), math.sin(y), math.cos(z), math.sin(z)
    rx = [[1, 0, 0], [0, cx, -sx], [0, sx, cx]]
    ry = [[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]]
    rz = [[cz, -sz, 0], [sz, cz, 0], [0, 0, 1]]
    m3 = lambda a, b: [[sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)] for i in range(3)]
    rot = m3(rz, m3(ry, rx))    # FBX eEulerXYZ: X applied first
    return [[rot[i][0] * s[0], rot[i][1] * s[1], rot[i][2] * s[2], t[i]] for i in range(3)] + [[0, 0, 0, 1]]


def game(p):    # FBX Z-up cm, head toward -Y -> metres, +Y up, +Z forward, +X left
    return (p[0] * .01, p[2] * .01, -p[1] * .01)


def sub(a, b): return tuple(x - y for x, y in zip(a, b))
def dot(a, b): return sum(x * y for x, y in zip(a, b))
def length(a): return math.sqrt(dot(a, a))
def angle(a, b, c):
    u, v = sub(a, b), sub(c, b)
    return math.degrees(math.acos(max(-1, min(1, dot(u, v) / (length(u) * length(v))))))


def load(path, matrices=()):
    """Joint positions (game coords) per frame; bones in `matrices` also get their
    FBX world matrix under the key ('M', bone)."""
    root = read(path, extra=('KeyTime',))
    nodes = {p[0]: (kind, p[1], p[2], ch) for kind, p, ch in root['Objects']}
    parent, rest, channels = {}, {}, {}
    curve_of = {}
    for _, e, _ in root['Connections']:
        if e[1] not in nodes or e[2] not in nodes:
            continue
        a, b = nodes[e[1]], nodes[e[2]]
        if a[0] == 'Model' and b[0] == 'Model':
            parent[a[1]] = b[1]
        elif a[0] == 'AnimationCurveNode' and b[0] == 'Model' and len(e) > 3:
            channels[e[1]] = (b[1], e[3])
        elif a[0] == 'AnimationCurve' and b[0] == 'AnimationCurveNode':
            curve_of.setdefault(e[2], {})[e[3][-1]] = e[1]
    for id, (kind, name, _, ch) in nodes.items():
        if kind == 'Model':
            props = {q[0]: q[4:] for k, _, c in ch if k == 'Properties70' for _, q, _ in c}
            rest[name] = {key: list(props.get(key, default)) for key, default in
                          (('Lcl Translation', (0, 0, 0)), ('Lcl Rotation', (0, 0, 0)), ('Lcl Scaling', (1, 1, 1)))}
    curves, frames = {}, 0
    for node, (bone, prop) in channels.items():
        for axis, cid in curve_of.get(node, {}).items():
            f = {k: v[0] for k, v, _ in nodes[cid][3] if v}
            times = [t / TICKS for t in f['KeyTime']]
            curves[(bone, prop, 'XYZ'.index(axis))] = (times, list(f['KeyValueFloat']))
            frames = max(frames, round(times[-1] * 30) + 1)

    def sample(times, values, t):
        if t <= times[0]: return values[0]
        for i in range(1, len(times)):
            if t <= times[i]:
                w = (t - times[i - 1]) / (times[i] - times[i - 1])
                return values[i - 1] * (1 - w) + values[i] * w
        return values[-1]

    def pose(frame):
        t = frame / 30.0
        world = {}
        def solve(bone):
            if bone in world: return world[bone]
            ch = []
            for prop in ('Lcl Translation', 'Lcl Rotation', 'Lcl Scaling'):
                v = list(rest[bone][prop])
                for k in range(3):
                    if (bone, prop, k) in curves: v[k] = sample(*curves[(bone, prop, k)], t)
                ch.append(v)
            m = local(*ch)
            if bone in parent and parent[bone] in rest: m = matmul(solve(parent[bone]), m)
            world[bone] = m
            return m
        out = {b: game([solve(b)[i][3] for i in range(3)]) for b in rest}
        for b in matrices:
            out[('M', b)] = solve(b)
        return out

    # The loop's last frame repeats the first pose, moved on by one stride.
    return [pose(f) for f in range(frames)]


def signed(a, b, c):
    """Joint angle with 180 = straight and >180 = bent the other way (dorsiflexed),
    sign from the left (+X) axis as in the wolf lab."""
    u, v = sub(b, a), sub(c, b)
    cross_x = u[1] * v[2] - u[2] * v[1]
    bend = 180 - angle(a, b, c)
    return 180 + (bend if cross_x < 0 else -bend)


def measure(name, frames):
    poses = frames[:-1]
    n = len(poses)
    paw = lambda p, leg: p['Rig%sLegDigit11' % leg]
    floor = min(paw(p, leg)[1] for p in poses for leg, _ in LEGS)
    # Planted: paw within 1 cm of its lowest point and barely moving up or down.
    planted = {leg: [paw(p, leg)[1] < floor + .012 for p in poses] for leg, _ in LEGS}
    vel = []
    for leg, _ in LEGS:
        for i in range(n):
            if planted[leg][i] and planted[leg][(i + 1) % n]:
                vel.append(paw(poses[(i + 1) % n], leg)[2] - paw(poses[i], leg)[2])
    period = n / 30.0
    speed = (frames[-1]['RigPelvis'][2] - frames[0]['RigPelvis'][2]) / period
    if abs(speed) < .05 and vel:    # in-place clip: planted paws slide back at body speed
        speed = -sorted(vel)[len(vel) // 2] * 30
    withers = sum(p['RigLFLegCollarbone'][1] for p in poses) / n - floor
    print('\n== %s: %d frames, period %.2f s, speed %.2f m/s, stride %.2f m = %.2f withers' %
          (name, n, period, speed, speed * period, speed * period / withers if withers else 0))
    touch = {}
    for leg, label in LEGS:
        flags = planted[leg]
        downs = [i for i in range(n) if flags[i] and not flags[i - 1]]
        touch[leg] = downs[0] if downs else 0
        lift = max(paw(p, leg)[1] for p in poses) - floor
        hip = 'Rig%sLeg1' % leg
        rel = [paw(p, leg)[2] - p[hip][2] for p, f in zip(poses, flags) if f]
        print('  %-11s duty %.2f  touchdown phase %.2f  paw lift %.3f m  stance sweep %+.2f..%+.2f m' %
              (label, sum(flags) / n, touch[leg] / n, lift, min(rel) if rel else 0, max(rel) if rel else 0))
    base = touch['LF']
    print('  phases rel. front-left: ' + ' '.join('%s %.2f' % (leg, ((touch[leg] - base) % n) / n) for leg, _ in LEGS))
    for key, label in (('RigLFLegCollarbone', 'withers'), ('RigHead', 'head'), ('RigPelvis', 'pelvis')):
        ys = [p[key][1] for p in poses]
        print('  %-7s height %.3f m, bob %.3f m' % (label, sum(ys) / n, max(ys) - min(ys)))

    def curve(f):
        values = [f(p) for p in poses]
        return min(values), max(values), [values[(base + int(i * n / 8)) % n] for i in range(8)]
    j = lambda leg, part: (lambda p: p['Rig%s%s' % (leg, part)])
    rows = [
        ('scapula', lambda p: math.degrees(math.atan2(p['RigLFLegCollarbone'][1] - p['RigLFLeg1'][1],
                                                       p['RigLFLegCollarbone'][2] - p['RigLFLeg1'][2]))),
        ('shoulder', lambda p: angle(p['RigLFLegCollarbone'], p['RigLFLeg1'], p['RigLFLeg2'])),
        ('elbow', lambda p: angle(p['RigLFLeg1'], p['RigLFLeg2'], p['RigLFLegAnkle'])),
        ('carpus', lambda p: signed(p['RigLFLeg2'], p['RigLFLegAnkle'], p['RigLFLegDigit11'])),
        ('stifle', lambda p: angle(p['RigLBLeg1'], p['RigLBLeg2'], p['RigLBLegAnkle'])),
        ('hock', lambda p: angle(p['RigLBLeg2'], p['RigLBLegAnkle'], p['RigLBLegDigit11'])),
        ('hip', lambda p: math.degrees(math.atan2(p['RigLBLeg2'][1] - p['RigLBLeg1'][1],
                                                   p['RigLBLeg2'][2] - p['RigLBLeg1'][2]))),
    ]
    print('  angle      min    max    from front-left touchdown, 8 samples per stride')
    for label, f in rows:
        lo, hi, samples = curve(f)
        print('  %-8s %6.0f %6.0f   ' % (label, lo, hi) + ' '.join('%4.0f' % v for v in samples))


def profiles(frames, samples=16, swing_samples=8):
    """Per leg (LF, RF, LB, RB), from its own touchdown: metapodial tilt from
    vertical (degrees, + = ankle ahead of paw) over the whole cycle, and the swing
    path shape (rise 0..1 of peak lift, advance 0..1 of the step) over the swing; then
    over the cycle the pastern's side tilt and the knee bend's twist off the
    fore-aft plane (degrees, + = toward the right)."""
    poses = frames[:-1]
    n = len(poses)
    floor = min(p['Rig%sLegDigit11' % leg][1] for p in poses for leg, _ in LEGS)
    out = []
    for leg in ('LF', 'RF', 'LB', 'RB'):    # game leg order: a gallop's lead and trail legs differ
        paw = [p['Rig%sLegDigit11' % leg] for p in poses]
        ankle = [p['Rig%sLegAnkle' % leg] for p in poses]
        planted = [q[1] < floor + .012 for q in paw]
        td = next(i for i in range(n) if planted[i] and not planted[i - 1])
        duty = sum(planted) / n
        at = lambda seq, f: tuple(a + (b - a) * (f - math.floor(f)) for a, b in
                                  zip(seq[int(math.floor(f)) % n], seq[(int(math.floor(f)) + 1) % n]))
        hip = [p['Rig%sLeg1' % leg] for p in poses]
        knee = [p['Rig%sLeg2' % leg] for p in poses]
        meta, side, twist = [], [], []
        back = leg.endswith('B')
        for k in range(samples):
            f = td + k * n / samples
            v = sub(at(ankle, f), at(paw, f))
            meta.append(math.degrees(math.atan2(v[2], v[1])))
            side.append(math.degrees(math.atan2(-v[0], v[1])))    # game +X is left
            a = sub(at(ankle, f), at(hip, f))
            a = tuple(x / (length(a) or 1) for x in a)
            off = sub(at(knee, f), at(hip, f))
            off = sub(off, tuple(x * dot(off, a) for x in a))
            sag = (0., 0., 1. if back else -1.)    # knees bend forward, elbows back
            sag = sub(sag, tuple(x * dot(sag, a) for x in a))
            right = sub((-1., 0., 0.), tuple(x * dot((-1., 0., 0.), a) for x in a))
            if length(off) < .02:    # leg nearly straight: the bend's direction is noise
                twist.append(None)
            else:
                twist.append(math.degrees(math.atan2(dot(off, right), dot(off, sag))))
        known = [t for t in twist if t is not None] or [0.]
        for k in range(samples):    # fill the straight-leg samples from the nearest bent one before
            if twist[k] is None:
                twist[k] = next((twist[(k - j) % samples] for j in range(1, samples) if twist[(k - j) % samples] is not None), known[0])
        # Swing: world paw path from lift-off to the next touchdown (root motion kept).
        travel = frames[-1]['RigPelvis'][2] - frames[0]['RigPelvis'][2]    # one stride of root motion
        full = [p['Rig%sLegDigit11' % leg] for p in frames]    # n + 1 frames: the last is a stride on
        def world(f):    # paw position, continuing past the loop end by whole strides
            k = int(math.floor(f))
            i, w = k % n, f - k
            a, c = full[i], full[i + 1]
            return tuple(x + (y - x) * w for x, y in zip(a, c))[:2] + \
                   ((a[2] + (c[2] - a[2]) * w) + travel * (k // n),)
        off = td + duty * n
        span = [world(off + (n - duty * n) * i / (swing_samples - 1)) for i in range(swing_samples)]
        z0, z1 = span[0][2], span[-1][2]
        peak = max(q[1] for q in span) - floor or 1
        rise = [max(0., (q[1] - floor) / peak) for q in span]
        advance = [(q[2] - z0) / (z1 - z0) if z1 != z0 else i / (swing_samples - 1) for i, q in enumerate(span)]
        out.append((duty, meta, rise, advance, side, twist))
    return out



TRUNK = ('bob', 'pitch', 'hipRoll', 'shoulderRoll', 'sway', 'surge', 'yaw', 'headBob')


def trunk_profile(frames, samples=16):
    """Whole-body motion over the stride from the front-left touchdown, as offsets
    from the mean: trunk bob/sway/surge and head bob in metres, pitch/rolls/yaw in
    degrees. Lab axes: +X forward, +Y up, +Z right; + roll raises the right side,
    + pitch raises the chest, + yaw turns the chest right."""
    lab = lambda p: (p[2], p[1], -p[0])
    poses = frames[:-1]
    n = len(poses)
    period = n / 30.0
    speed = (frames[-1]['RigPelvis'][2] - frames[0]['RigPelvis'][2]) / period
    floor = min(p['RigLFLegDigit11'][1] for p in poses)
    planted = [p['RigLFLegDigit11'][1] < floor + .012 for p in poses]
    td = next(i for i in range(n) if planted[i] and not planted[i - 1])
    rows = []
    for i, p in enumerate(poses):
        q = {k: lab(v) for k, v in p.items() if isinstance(k, str)}
        hips = [(a + b) * .5 for a, b in zip(q['RigLBLeg1'], q['RigRBLeg1'])]
        shoulders = [(a + b) * .5 for a, b in zip(q['RigLFLeg1'], q['RigRFLeg1'])]
        centre = [(a + b) * .5 for a, b in zip(hips, shoulders)]
        spine = sub(shoulders, hips)
        hipsLR, shouldersLR = sub(q['RigRBLeg1'], q['RigLBLeg1']), sub(q['RigRFLeg1'], q['RigLFLeg1'])
        rows.append([centre[1], math.degrees(math.atan2(spine[1], spine[0])),
                     math.degrees(math.atan2(hipsLR[1], hipsLR[2])), math.degrees(math.atan2(shouldersLR[1], shouldersLR[2])),
                     centre[2], centre[0] - speed * i / 30.0, math.degrees(math.atan2(spine[2], spine[0])), q['RigHead'][1]])
    means = [sum(r[k] for r in rows) / n for k in range(len(TRUNK))]
    out = []
    for k in range(len(TRUNK)):
        raw = [r[k] - means[k] for r in rows]
        series = [.25 * raw[i - 1] + .5 * raw[i] + .25 * raw[(i + 1) % n] for i in range(n)]    # light smoothing
        sampled = []
        for j in range(samples):
            f = td + j * n / samples
            i0, w = int(math.floor(f)) % n, f - math.floor(f)
            sampled.append(series[i0] + (series[(i0 + 1) % n] - series[i0]) * w)
        out.append(sampled)
    return out


def cpp_profiles(folder):
    """Print GaitProfile initialisers for walk, trot and gallop (run clip)."""
    for clip, name in (('Loco_Walk', 'walk'), ('Loco_Trot', 'trot'), ('Loco_Run', 'gallop')):
        legs = profiles(load(folder / (clip + '.fbx')))
        num = lambda x: (lambda t: (t if ('.' in t or 'e' in t) else t + '.') + 'f')('%.3g' % (x + 0.0))
        fmt = lambda xs: ', '.join(num(x) for x in xs)
        block = lambda k: ' {' + ',\n  '.join('{%s}' % fmt(leg[k]) for leg in legs) + '},'
        print('// %s: %s' % (name, clip))
        print('{{%s},' % ', '.join(num(leg[0]) for leg in legs))
        for k in (1, 2, 3):
            print(block(k))
        trunk = trunk_profile(load(folder / (clip + '.fbx')))
        print(' {' + ',\n  '.join('{%s}' % fmt(row) for row in trunk) + '},')
        print(block(4))
        print(block(5)[:-1] + '},')


if __name__ == '__main__':
    folder = Path(sys.argv[1])
    if len(sys.argv) > 2 and sys.argv[2] == '--profiles':
        cpp_profiles(folder)
        sys.exit(0)
    for clip in CLIPS:
        path = folder / (clip + '.fbx')
        if path.exists():
            measure(clip, load(path))

