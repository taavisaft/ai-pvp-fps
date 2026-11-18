"""Run with Blender --background --factory-startup --python tools/kar98/prepare.py."""
import array
import json
import struct
from pathlib import Path
import bpy
import numpy as np
from mathutils import Vector

ROOT=Path(__file__).resolve().parents[2]
SOURCE=ROOT/'_RESOURCES/3DModels/kar98k_free_model.glb'
OUT=ROOT/'models/textures/weapons/kar98'
OUT.mkdir(parents=True,exist_ok=True)
data=SOURCE.read_bytes()
length=struct.unpack_from('<I',data,12)[0]
meta=json.loads(data[20:20+length])
existing=set(bpy.data.objects)
bpy.ops.import_scene.gltf(filepath=str(SOURCE))
objects=[o for o in bpy.context.scene.objects if o.type=='MESH' and o not in existing]
materials=[m for m in bpy.data.materials if m.name.startswith('Material')]
# glTF importer renames the first material to Material.001 around the default material.
source_materials={0:'Material.001',1:'Material_001',2:'Material_002',3:'Material_003',4:'Material_005'}
def image_for(texture):
    index=meta['textures'][texture['index']]['source']
    return bpy.data.images[f'Image_{index}']
def save_image(image,path,size):
    image.scale(size,size)
    image.filepath_raw=str(path); image.file_format='PNG'; image.save()
for index,name in source_materials.items():
    material=meta['materials'][index]
    pbr=material['pbrMetallicRoughness']
    save_image(image_for(pbr['baseColorTexture']),OUT/f'{index}_base.png',1024)
    save_image(image_for(material['normalTexture']),OUT/f'{index}_normal.png',512)
    source=image_for(pbr['metallicRoughnessTexture']); source.scale(512,512)
    pixels=np.array(source.pixels[:],dtype=np.float32).reshape(-1,4)
    # Existing weapon shader expects roughness R, metallic G.
    pixels[:,0]=pixels[:,1]; pixels[:,1]=pixels[:,2]; pixels[:,2]=1; pixels[:,3]=1
    surface=bpy.data.images.new(f'Kar98 surface {index}',width=512,height=512)
    surface.colorspace_settings.name='Non-Color'; surface.pixels.foreach_set(pixels.ravel())
    surface.filepath_raw=str(OUT/f'{index}_surface.png');surface.file_format='PNG';surface.save()

def transform(p):
    # Source muzzle -X; game muzzle +Z. Real rifle length 1.11 m.
    return Vector((-p.y*.555,p.z*.555,-p.x*.555+.05))
def direction(n):
    return Vector((-n.y,n.z,-n.x)).normalized()
for lod,ratio in [('near',1.0),('far',.30)]:
    with (OUT/f'{lod}.bin').open('wb') as output:
        output.write(struct.pack('<4sI',b'KAR1',len(source_materials)))
        for index,name in source_materials.items():
            vertices=[];indices=[];seen={}
            for original in objects:
                if not original.data.materials or original.data.materials[0].name!=name:continue
                ob=original.copy();ob.data=original.data.copy();bpy.context.scene.collection.objects.link(ob)
                bpy.context.view_layer.objects.active=ob
                if ratio<1:
                    mod=ob.modifiers.new('Far reduction','DECIMATE');mod.ratio=ratio
                    bpy.ops.object.modifier_apply(modifier=mod.name)
                mesh=ob.data;mesh.calc_loop_triangles();uv=mesh.uv_layers.active
                normal=ob.matrix_world.to_3x3().inverted().transposed()
                for tri in mesh.loop_triangles:
                    for li in tri.loops:
                        loop=mesh.loops[li]
                        p=transform(ob.matrix_world@mesh.vertices[loop.vertex_index].co)
                        n=direction(normal@mesh.corner_normals[li].vector)
                        t=uv.data[li].uv
                        vertex=tuple(round(v,7) for v in (*p,*n,*t))
                        if vertex not in seen:seen[vertex]=len(vertices)//8;vertices.extend(vertex)
                        indices.append(seen[vertex])
            assert indices and len(vertices)%8==0
            output.write(struct.pack('<III',index,len(vertices)//8,len(indices)))
            output.write(array.array('f',vertices).tobytes());output.write(array.array('I',indices).tobytes())
            print('KAR_EXPORT',lod,index,len(indices)//3,flush=True)
(OUT/'source.json').write_text(json.dumps(meta['asset'],indent=2)+'\n')
