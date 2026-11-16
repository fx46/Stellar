"""Bake the compact cargo body and its material palette. Only Robot_* assets are written.
Run with UnrealEditor-Cmd -run=pythonscript -script=<this file> -unattended -nullrhi.
Body coordinates are centimetres, X forward/Y right/Z up, origin at wheel contact.
"""
import math, os
import unreal

base=os.path.join(unreal.Paths.project_dir(),'Scripts','build_visual_assets.py')
scope={}
with open(base,encoding='utf-8') as f:
    exec(compile(f.read().split('# STELLAR_VISUAL_ONLY=smoke')[0],base,'exec'),scope)
MEL=unreal.MaterialEditingLibrary
ASSETS=unreal.EditorAssetLibrary
TOOLS=unreal.AssetToolsHelpers.get_asset_tools()
expr,link,scalar,vector,texture,custom=(scope[k] for k in ['expr','link','scalar','vector','texture','custom'])

path='/Game/Visual/Materials/M_Robot_Surface'
m=unreal.load_asset(path)
if m: MEL.delete_all_material_expressions(m)
else: m=TOOLS.create_asset('M_Robot_Surface','/Game/Visual/Materials',unreal.Material,unreal.MaterialFactoryNew())
m.set_editor_property('used_with_nanite',True)
m.set_editor_property('used_with_instanced_static_meshes',True)
uv=expr(m,unreal.MaterialExpressionTextureCoordinate)
pos=expr(m,unreal.MaterialExpressionLocalPosition)
node=custom(m,{'UV':uv,'P':pos,'Color':vector(m,'Color',(.4,.25,.06,1)),
               'Roughness':scalar(m,'Roughness',.6),'Metallic':scalar(m,'Metallic',.4),
               'Glow':scalar(m,'Glow',0),'Grime':texture(m,'Grime',unreal.load_asset('/Game/Visual/Textures/T_Grime'))},r'''
float2 dx=ddx(UV),dy=ddy(UV);
float detail=1-smoothstep(.006,.035,max(length(dx),length(dy)));
float3 grain=Texture2DSampleGrad(Grime,GrimeSampler,UV*1.8,dx*1.8,dy*1.8).rgb;
float blotch=Texture2DSampleGrad(Grime,GrimeSampler,UV*.35+.17,dx*.35,dy*.35).g;
float scratch=pow(saturate(grain.b),8)*detail;
float dust=(1-smoothstep(25,68,P.z))*(.45+.55*blotch)*(1-saturate(Glow));
float3 col=Color.rgb*(.9+.15*blotch);
col=lerp(col,float3(.22,.23,.22),scratch*.22*(1-Metallic*.5));
col=lerp(col,float3(.22,.16,.10),dust*.22);
Rough=clamp(Roughness+detail*(grain.r-.5)*.10+dust*.08,.18,.96);
return col;
''',[('Rough',unreal.CustomMaterialOutputType.CMOT_FLOAT1)])
MEL.connect_material_property(node,'',unreal.MaterialProperty.MP_BASE_COLOR)
MEL.connect_material_property(node,'Rough',unreal.MaterialProperty.MP_ROUGHNESS)
MEL.connect_material_property(scalar(m,'Metallic',.4),'',unreal.MaterialProperty.MP_METALLIC)
glow=expr(m,unreal.MaterialExpressionMultiply)
link(vector(m,'Color',(.4,.25,.06,1)),glow,'A');link(scalar(m,'Glow',0),glow,'B')
MEL.connect_material_property(glow,'',unreal.MaterialProperty.MP_EMISSIVE_COLOR)
MEL.recompile_material(m);ASSETS.save_loaded_asset(m)
palette={
 'Steel':((.13,.15,.16),.43,.82,0),
 'Paint':((.54,.32,.065),.58,.25,0),
 'Dark':((.035,.045,.05),.77,.30,0),
 'Lamp':((.64,.82,.85),.38,0,3),
}
materials={}
for name,(color,rough,metal,glow) in palette.items():
    asset='/Game/Visual/Materials/MI_Robot_'+name
    mi=unreal.load_asset(asset)
    if not mi: mi=TOOLS.create_asset('MI_Robot_'+name,'/Game/Visual/Materials',unreal.MaterialInstanceConstant,unreal.MaterialInstanceConstantFactoryNew())
    MEL.set_material_instance_parent(mi,m)
    MEL.set_material_instance_vector_parameter_value(mi,'Color',unreal.LinearColor(*color,1))
    for key,value in [('Roughness',rough),('Metallic',metal),('Glow',glow)]:
        MEL.set_material_instance_scalar_parameter_value(mi,key,value)
    ASSETS.save_loaded_asset(mi);materials[name]=mi

verts=[];normals=[];faces=[];uvs=[]
def box(mat,center,size,bevel=.012):
    # Rounded edge strips: metre-authored geometry, centimetre vertex positions on export.
    half=[s*.5 for s in size];bevel=min(bevel,min(half)*.4)
    for axis in range(3):
        for sign in [-1,1]:
            start=len(verts)
            for j in [-half[(axis+2)%3],-half[(axis+2)%3]+bevel,half[(axis+2)%3]-bevel,half[(axis+2)%3]]:
                for i in [-half[(axis+1)%3],-half[(axis+1)%3]+bevel,half[(axis+1)%3]-bevel,half[(axis+1)%3]]:
                    q=[0.,0.,0.];q[axis]=sign*half[axis];q[(axis+1)%3]=i;q[(axis+2)%3]=j
                    inner=[max(-half[k]+bevel,min(half[k]-bevel,q[k])) for k in range(3)]
                    d=[q[k]-inner[k] for k in range(3)];length=math.sqrt(sum(v*v for v in d));n=tuple(v/length for v in d)
                    p=tuple(center[k]+inner[k]+n[k]*bevel for k in range(3))
                    verts.append(tuple(v*100 for v in p));normals.append(n)
                    uvs.append((p[(axis+1)%3],p[(axis+2)%3]))
            for j in range(3):
                for i in range(3):
                    a=start+j*4+i;b=a+1;c=a+4;d=c+1
                    for face in ([(a,b,c),(b,d,c)] if sign>0 else [(a,c,b),(b,c,d)]):faces.append((mat,face))

box('Steel',(0,0,.39),(2.4,1.12,.22),.025)
for y in [-.47,.47]:
    box('Dark',(0,y,.28),(2.5,.13,.18))
    box('Paint',(-.82,y,.64),(.55,.13,.32))
    # Recessed removable side cover and latch tabs.
    box('Steel',(-.81,y*1.15,.63),(.40,.026,.19),.006)
    for x in [-1.02,-.61]:box('Dark',(x,y*1.19,.64),(.035,.035,.11),.004)
box('Dark',(-.83,0,.61),(.6,.9,.3),.025)
for i in range(6):box('Steel',(-.85,-.34+i*.136,.775),(.38,.065,.025),.004)
box('Paint',(-1.145,0,.63),(.035,.28,.13),.006)
box('Steel',(.15,0,.57),(1.25,1.02,.15))
for y in [-.53,.53]:
    box('Paint',(.15,y,.83),(1.3,.075,.42))
    box('Steel',(.15,y*1.08,1.04),(1.29,.025,.018),.003)
    for x in [-.48,.78]:
        box('Dark',(x,y,.8),(.09,.1,.54))
        box('Steel',(x,y,.56),(.16,.16,.08))
        # Visible module receiver, square socket insert and captive latch.
        box('Steel',(x,y*1.12,.65),(.14,.035,.15),.008)
        box('Dark',(x,y*1.16,.65),(.075,.025,.075),.004)
        box('Paint',(x+.08,y*1.13,.66),(.035,.04,.12),.004)
for x in [-.5,.8]:box('Dark',(x,0,.83),(.08,1.04,.42))
for y in [-.42,.42]:box('Dark',(.98,y,.81),(.1,.1,.75))
box('Paint',(.98,0,1.16),(.25,1.02,.14))
box('Dark',(1.115,0,1.16),(.025,.6,.075),.004)
for y in [-.19,0,.19]:box('Lamp',(1.132,y,1.16),(.015,.045,.045),.004)
box('Steel',(1.23,0,.4),(.14,1.15,.16))
for y in [-.42,.42]:box('Lamp',(1.307,y,.47),(.025,.12,.055),.006)

name='SM_Robot_CargoBody'
filename=os.path.join(scope['ROOT'],name+'.obj')
with open(filename,'w',encoding='ascii') as f:
    for v in verts:f.write('v %.7f %.7f %.7f\n'%v)
    for n in normals:f.write('vn %.7f %.7f %.7f\n'%n)
    for uv in uvs:f.write('vt %.7f %.7f\n'%uv)
    for mat in palette:
        f.write('g '+mat+'\nusemtl '+mat+'\n')
        for group,tri in faces:
            if group==mat:f.write('f '+' '.join(f'{i+1}/{i+1}/{i+1}' for i in tri)+'\n')
task=unreal.AssetImportTask()
for key,value in [('filename',filename),('destination_path','/Game/Visual/Meshes'),('destination_name',name),('automated',True),('replace_existing',True),('save',True)]:
    task.set_editor_property(key,value)
opts=unreal.FbxImportUI()
opts.set_editor_property('import_materials',False);opts.set_editor_property('import_textures',False)
opts.set_editor_property('automated_import_should_detect_type',False)
opts.set_editor_property('mesh_type_to_import',unreal.FBXImportType.FBXIT_STATIC_MESH)
mesh_data=opts.get_editor_property('static_mesh_import_data')
mesh_data.set_editor_property('combine_meshes',True)
mesh_data.set_editor_property('normal_import_method',unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS)
mesh_data.set_editor_property('generate_lightmap_u_vs',False);mesh_data.set_editor_property('auto_generate_collision',False)
mesh_data.set_editor_property('build_nanite',True);task.set_editor_property('options',opts)
TOOLS.import_asset_tasks([task])
asset=unreal.load_asset('/Game/Visual/Meshes/'+name)
if not asset:raise RuntimeError('Combined robot body import failed')
slots=asset.get_editor_property('static_materials')
for index,slot in enumerate(slots):
    name=str(slot.get_editor_property('imported_material_slot_name'))
    key=next((k for k in palette if k.lower() in name.lower()),None)
    if not key:raise RuntimeError('Unexpected body material slot: '+name)
    asset.set_material(index,materials[key])
    assert asset.get_material(index)==materials[key]
assert len(slots)==4
ASSETS.save_loaded_asset(asset,False)
unreal.log(f'Robot body baked: {len(verts)} vertices, {len(faces)} triangles, {len(slots)} material slots; Nanite enabled')
