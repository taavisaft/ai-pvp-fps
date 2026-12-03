"""Blender: export the 4 unique stump/trunk variants from TreeTrunk_Pack.fbx."""
import array
import struct
from pathlib import Path
import bpy
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / '_RESOURCES/FAB/low-poly-tree-trunk-variety-pack/source/TreeTrunk_Pack.fbx'
TEX = ROOT / '_RESOURCES/FAB/low-poly-tree-trunk-variety-pack/textures/TreeTrunk_Tree_Trunk_BaseColor.png'
OUT = ROOT / 'models/textures/trunks'
OUT.mkdir(parents=True, exist_ok=True)

bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.fbx(filepath=str(SRC))
obj = next(o for o in bpy.data.objects if o.type == 'MESH')
bpy.context.view_layer.objects.active = obj
obj.select_set(True)
bpy.ops.mesh.separate(type='LOOSE')

# Pick the 4 unique shapes by rounded (polys, height) signature.
seen = set()
variants = []
for o in sorted((o for o in bpy.data.objects if o.type == 'MESH'), key=lambda o: o.name):
    sig = (len(o.data.polygons), round(o.dimensions.z, 1))
    if sig not in seen:
        seen.add(sig)
        variants.append(o)

for idx_v, o in enumerate(variants):
    mesh = o.data
    mesh.calc_loop_triangles()
    uv = mesh.uv_layers.active.data
    pts = [o.matrix_world @ v.co for v in mesh.vertices]
    cx = (min(p.x for p in pts) + max(p.x for p in pts)) * 0.5
    cy = (min(p.y for p in pts) + max(p.y for p in pts)) * 0.5
    bottom = min(p.z for p in pts)
    height = max(p.z for p in pts) - bottom
    # Scale to realistic forest stump size (~0.65x of raw ~2m FBX height).
    scale = 0.65
    normal_mat = o.matrix_world.to_3x3().inverted().transposed()
    vertices = array.array('f')
    indices = array.array('I')
    for tri in mesh.loop_triangles:
        for li in tri.loops:
            vert = mesh.vertices[mesh.loops[li].vertex_index]
            p = o.matrix_world @ vert.co
            n = (normal_mat @ vert.normal).normalized()
            t = uv[li].uv
            indices.append(len(vertices) // 12)
            # Sink base 0.08m into ground so stumps never float on slopes.
            vertices.extend((
                (p.x - cx) * scale,
                (p.z - bottom) * scale - 0.08,
                -(p.y - cy) * scale,
                n.x, n.z, -n.y,
                0.85, 0.85, 0.85, 0.0,
                t.x, t.y,
            ))
    out_bin = OUT / f'trunk_{idx_v}.bin'
    with out_bin.open('wb') as f:
        f.write(struct.pack('<II', len(vertices), len(indices)))
        vertices.tofile(f)
        indices.tofile(f)
    print(f'TRUNK {idx_v}: {o.name} tris={len(indices)//3} h={height*scale:.2f}m')

img = bpy.data.images.load(str(TEX))
img.scale(1024, 1024)
img.filepath_raw = str(OUT / 'albedo.png')
img.file_format = 'PNG'
img.save()
print('SAVED', OUT / 'albedo.png')
