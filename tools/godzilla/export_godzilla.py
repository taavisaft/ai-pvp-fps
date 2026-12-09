"""Export rigged Shin Godzilla GLB to models/textures/godzilla/godzilla.bin + .png.

Pure Python (no third-party deps, no Blender needed):
  python3 tools/godzilla/export_godzilla.py
"""
import json
import math
import shutil
import struct
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
GLB_PATH = ROOT / '_RESOURCES/Shin Godzilla/shin_godzilla.glb'
TEX_SRC = ROOT / '_RESOURCES/Shin Godzilla/shin-godzilla/textures/new_shin_gojira_tex.png'
OUT_DIR = ROOT / 'models/textures/godzilla'
TARGET_HEIGHT = 80.0
BODY_CELL = 23.0   # torso, legs, tail
CLAW_CELL = 7.0    # feet/toenails & hands/claws
HEAD_CELL = 4.5    # head, jaw, teeth, eyes


def spatial_cell(px, py, pz):
    if py > 1135.0 and pz > 80.0:
        r, inv = 1, 1.0 / HEAD_CELL
    elif py < 110.0 or (710.0 < py < 860.0 and abs(px) > 165.0):
        r, inv = 2, 1.0 / CLAW_CELL
    else:
        r, inv = 0, 1.0 / BODY_CELL
    return (r, int(math.floor(px * inv)), int(math.floor(py * inv)), int(math.floor(pz * inv)))

# 22 procedural bones: (start_joint_name, end_joint_name)
BONES = [
    ('bip_pelvis_03', 'bip_spine_1_05'),      # 0 Pelvis
    ('bip_spine_1_05', 'bip_neck_06'),        # 1 Torso
    ('bip_neck_06', 'bip_head_07'),           # 2 Neck
    ('bip_head_07', 'snout_014'),             # 3 Head
    ('jaw_08', 'jaw_L_end_012'),              # 4 Jaw
    ('bip_upperArm_L_057', 'bip_hand_L_059'), # 5 ArmL
    ('bip_upperArm_R_038', 'bip_hand_R_040'), # 6 ArmR
    ('bip_hip_L_0139', 'bip_knee_L_0140'),    # 7 ThighL
    ('bip_knee_L_0140', 'bip_foot_L_0141'),   # 8 ShinL
    ('bip_foot_L_0141', 'bip_toe_L_0142'),    # 9 FootL
    ('bip_hip_R_0134', 'bip_knee_R_0135'),    # 10 ThighR
    ('bip_knee_R_0135', 'bip_foot_R_0136'),   # 11 ShinR
    ('bip_foot_R_0136', 'bip_toe_R_0137'),    # 12 FootR
    ('tail_1_0109', 'tail_3_0111'),           # 13 Tail0
    ('tail_3_0111', 'tail_5_0113'),           # 14 Tail1
    ('tail_5_0113', 'tail_7_0115'),           # 15 Tail2
    ('tail_7_0115', 'tail_9_0117'),           # 16 Tail3
    ('tail_9_0117', 'tail_11_0119'),          # 17 Tail4
    ('tail_11_0119', 'tail_13_0121'),         # 18 Tail5
    ('tail_13_0121', 'tail_15_0123'),         # 19 Tail6
    ('tail_15_0123', 'tail_17_0125'),         # 20 Tail7
    ('tail_17_0125', 'tail_jaw_end_0127'),    # 21 Tail8
]

START_TO_IDX = {start: i for i, (start, _) in enumerate(BONES)}
EXTRA_MAP = {
    'tail_2_0110': 13, 'tail_4_0112': 14, 'tail_6_0114': 15,
    'tail_8_0116': 16, 'tail_10_0118': 17, 'tail_12_0120': 18,
    'tail_14_0122': 19, 'tail_16_0124': 20, 'tail_jaw_0126': 21,
    'tail_jaw_end_0127': 21,
    'bip_spine_0_04': 0,
    'bip_collar_L_056': 1, 'bip_collar_R_037': 1,
    'bip_lowerArm_L_058': 5, 'bip_hand_L_059': 5,
    'bip_lowerArm_R_039': 6, 'bip_hand_R_040': 6,
    'bip_toe_L_0142': 9, 'bip_toe_R_0137': 12,
}


def read_accessor(g, blob, idx):
    acc = g['accessors'][idx]
    bv = g['bufferViews'][acc['bufferView']]
    off = bv.get('byteOffset', 0) + acc.get('byteOffset', 0)
    fmt = {5121: 'B', 5123: 'H', 5125: 'I', 5126: 'f'}[acc['componentType']]
    cnt = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}[acc['type']]
    stride = bv.get('byteStride', struct.calcsize(fmt) * cnt)
    st = struct.Struct('<' + fmt * cnt)
    if cnt == 1:
        return [st.unpack_from(blob, off + k * stride)[0] for k in range(acc['count'])]
    return [st.unpack_from(blob, off + k * stride) for k in range(acc['count'])]


def inv_bind_pos(m):
    r00, r10, r20, _, r01, r11, r21, _, r02, r12, r22, _, tx, ty, tz, _ = m
    det = r00 * (r11 * r22 - r12 * r21) - r01 * (r10 * r22 - r12 * r20) + r02 * (r10 * r21 - r11 * r20)
    if abs(det) < 1e-9:
        return (0.0, 0.0, 0.0)
    inv = (
        (r11 * r22 - r12 * r21) / det, (r02 * r21 - r01 * r22) / det, (r01 * r12 - r02 * r11) / det,
        (r12 * r20 - r10 * r22) / det, (r00 * r22 - r02 * r20) / det, (r02 * r10 - r00 * r12) / det,
        (r10 * r21 - r11 * r20) / det, (r01 * r20 - r00 * r21) / det, (r00 * r11 - r01 * r10) / det,
    )
    return (
        -(inv[0] * tx + inv[1] * ty + inv[2] * tz),
        -(inv[3] * tx + inv[4] * ty + inv[5] * tz),
        -(inv[6] * tx + inv[7] * ty + inv[8] * tz),
    )


def main():
    with open(GLB_PATH, 'rb') as f:
        magic, ver, _ = struct.unpack('<4sII', f.read(12))
        assert magic == b'glTF' and ver == 2
        clen, _ = struct.unpack('<I4s', f.read(8))
        g = json.loads(f.read(clen))
        blen, _ = struct.unpack('<I4s', f.read(8))
        blob = f.read(blen)

    # Parent map for all nodes
    parent = {}
    for ni, n in enumerate(g['nodes']):
        for c in n.get('children', []):
            parent[c] = ni

    skin = g['skins'][0]
    joints = skin['joints']
    ibms = read_accessor(g, blob, skin['inverseBindMatrices'])
    joint_pos = {}
    joint_to_bone = []
    for ji, ni in enumerate(joints):
        name = g['nodes'][ni].get('name', '')
        joint_pos[name] = inv_bind_pos(ibms[ji])
        # Walk up node hierarchy to map to one of the 22 bones
        cur = ni
        mapped = 0
        while cur is not None:
            cname = g['nodes'][cur].get('name', '')
            if cname in START_TO_IDX:
                mapped = START_TO_IDX[cname]
                break
            if cname in EXTRA_MAP:
                mapped = EXTRA_MAP[cname]
                break
            cur = parent.get(cur)
        joint_to_bone.append(mapped)

    # Gather all body meshes + eyeballs (skip only duplicate body3_model0_001)
    raw_verts = []  # (px, py, pz, nx, ny, nz, u, v, [(bone, weight)...])
    raw_tris = []
    y_min = float('inf')
    y_max = float('-inf')

    for mi, m in enumerate(g['meshes']):
        mname = m.get('name', '')
        if 'body3_model0_001' in mname:
            continue
        p = m['primitives'][0]
        attrs = p['attributes']
        pos = read_accessor(g, blob, attrs['POSITION'])
        nrm = read_accessor(g, blob, attrs['NORMAL'])
        uvs = read_accessor(g, blob, attrs['TEXCOORD_0'])
        jts = read_accessor(g, blob, attrs['JOINTS_0'])
        wts = read_accessor(g, blob, attrs['WEIGHTS_0'])
        idx = read_accessor(g, blob, p['indices'])

        base = len(raw_verts)
        for k in range(len(pos)):
            px, py, pz = pos[k]
            if py < y_min:
                y_min = py
            if py > y_max:
                y_max = py
            nx, ny, nz = nrm[k]
            # Source texture uses bottom-left V=0 matching stbi_set_flip_vertically_on_load(1)
            u, v = uvs[k][0], uvs[k][1]
            bw = {}
            for jj, ww in zip(jts[k], wts[k]):
                if ww > 1e-5:
                    bi = joint_to_bone[jj]
                    bw[bi] = bw.get(bi, 0.0) + ww
            raw_verts.append((px, py, pz, nx, ny, nz, u, v, bw))

        for k in range(0, len(idx), 3):
            raw_tris.append((base + idx[k], base + idx[k + 1], base + idx[k + 2]))

    scale = TARGET_HEIGHT / (y_max - y_min)
    print(f'Raw: {len(raw_verts)} verts, {len(raw_tris)} tris, Y=[{y_min:.1f}, {y_max:.1f}], scale={scale:.6f}')

    # Adaptive watertight spatial clustering: fine cells on head/teeth & claws,
    # coarser cells on large body/tail surfaces; UV-seam splits share cell position & weights.
    cell_buckets = defaultdict(list)  # cell -> [cid, ...]
    cell_geom = {}                    # cell -> [sum_px, sum_py, sum_pz, count, bw_dict]
    clusters = []                     # [cell, sum_nx, sum_ny, sum_nz, sum_u, sum_v, count, ref_u, ref_v]
    v_to_c = [0] * len(raw_verts)

    for vi, (px, py, pz, nx, ny, nz, u, v, bw) in enumerate(raw_verts):
        cell = spatial_cell(px, py, pz)
        cg = cell_geom.get(cell)
        if cg is None:
            cell_geom[cell] = [px, py, pz, 1, dict(bw)]
        else:
            cg[0] += px; cg[1] += py; cg[2] += pz; cg[3] += 1
            cbw = cg[4]
            for bi, ww in bw.items():
                cbw[bi] = cbw.get(bi, 0.0) + ww

        cid = None
        for cand in cell_buckets[cell]:
            c = clusters[cand]
            if abs(u - c[7]) < 0.2 and abs(v - c[8]) < 0.2:
                cid = cand
                break
        if cid is None:
            cid = len(clusters)
            cell_buckets[cell].append(cid)
            clusters.append([cell, nx, ny, nz, u, v, 1, u, v])
        else:
            c = clusters[cid]
            c[1] += nx; c[2] += ny; c[3] += nz
            c[4] += u;  c[5] += v
            c[6] += 1
        v_to_c[vi] = cid

    # Remap triangles, dropping degenerate & duplicate faces
    out_tris = []
    seen_tris = set()
    used_clusters = set()
    for a, b, c in raw_tris:
        ca, cb, cc = v_to_c[a], v_to_c[b], v_to_c[c]
        if ca == cb or cb == cc or ca == cc:
            continue
        # Also skip triangles whose 3 vertices collapsed to fewer than 3 spatial cells
        if clusters[ca][0] == clusters[cb][0] or clusters[cb][0] == clusters[cc][0] or clusters[ca][0] == clusters[cc][0]:
            continue
        tkey = (ca, cb, cc)
        if tkey in seen_tris:
            continue
        seen_tris.add(tkey)
        out_tris.append(tkey)
        used_clusters.add(ca); used_clusters.add(cb); used_clusters.add(cc)

    # Compact only referenced clusters
    old_to_new = {}
    out_verts = []
    for cid in sorted(used_clusters):
        c = clusters[cid]
        cg = cell_geom[c[0]]
        gcnt = float(cg[3])
        px = cg[0] / gcnt * scale
        py = (cg[1] / gcnt - y_min) * scale
        pz = cg[2] / gcnt * scale
        nx, ny, nz = c[1], c[2], c[3]
        nl = math.sqrt(nx * nx + ny * ny + nz * nz)
        if nl > 1e-6:
            nx /= nl; ny /= nl; nz /= nl
        else:
            nx, ny, nz = 0.0, 1.0, 0.0
        cnt = float(c[6])
        u, v = c[4] / cnt, c[5] / cnt

        top = sorted(cg[4].items(), key=lambda kv: -kv[1])[:4]
        total = sum(w for _, w in top)
        if total <= 1e-6:
            top = [(0, 1.0)]
            total = 1.0
        b4 = [0, 0, 0, 0]
        w4 = [0.0, 0.0, 0.0, 0.0]
        for k, (bi, w) in enumerate(top):
            b4[k] = bi
            w4[k] = w / total

        old_to_new[cid] = len(out_verts)
        out_verts.append((px, py, pz, nx, ny, nz, u, v, w4[0], w4[1], w4[2], w4[3], b4[0], b4[1], b4[2], b4[3]))

    out_indices = []
    for ca, cb, cc in out_tris:
        out_indices.extend((old_to_new[ca], old_to_new[cb], old_to_new[cc]))

    # Compute rest spans in game space
    def place_joint(name):
        x, y, z = joint_pos[name]
        return (x * scale, (y - y_min) * scale, z * scale)

    spans = []
    for i, (s_name, e_name) in enumerate(BONES):
        p0 = place_joint(s_name)
        if e_name == 'jaw_L_end_012':
            p1 = (p0[0], p0[1] - 1.2, p0[2] + 4.2)
        elif e_name == 'tail_jaw_end_0127':
            p1 = (p0[0], p0[1] + 2.5, p0[2] - 14.0)
        else:
            p1 = place_joint(e_name)
        spans.append((p0, p1))
        print(f'  bone {i:2d} ({s_name:18s} -> {e_name:18s}): ({p0[0]:5.1f},{p0[1]:5.1f},{p0[2]:5.1f}) -> ({p1[0]:5.1f},{p1[1]:5.1f},{p1[2]:5.1f})')

    print(f'Decimated: {len(spans)} bones, {len(out_verts)} verts, {len(out_indices) // 3} tris')
    assert len(out_verts) <= 40000, f'Too many verts: {len(out_verts)}'
    assert len(out_indices) <= 120000, f'Too many indices: {len(out_indices)}'

    OUT_DIR.mkdir(parents=True, exist_ok=True)
    bin_path = OUT_DIR / 'godzilla.bin'
    with open(bin_path, 'wb') as f:
        f.write(struct.pack('<4sIII', b'WLF1', len(spans), len(out_verts), len(out_indices)))
        for p0, p1 in spans:
            f.write(struct.pack('<6f', *p0, *p1))
        for v in out_verts:
            f.write(struct.pack('<12f4B', *v))
        f.write(struct.pack(f'<{len(out_indices)}I', *out_indices))

    shutil.copy2(TEX_SRC, OUT_DIR / 'godzilla.png')
    print(f'Wrote {bin_path} ({bin_path.stat().st_size // 1024} KB) and godzilla.png')


if __name__ == '__main__':
    main()
