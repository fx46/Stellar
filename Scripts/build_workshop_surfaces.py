"""Bake owned, deterministic workshop micro-surfaces and update the cargo-body shader.
Run after build_robot_assets.py; no meshes, maps or saved worlds are written.
"""
import math, os
import unreal

source_path = os.path.join(unreal.Paths.project_dir(), 'Scripts', 'build_visual_assets.py')
source = open(source_path, encoding='utf-8').read().split('# STELLAR_VISUAL_ONLY=smoke')[0]
scope = {}
exec(compile(source, source_path, 'exec'), scope)
scope['N'] = N = 512
noise = scope['noise']
MEL, ASSETS, TOOLS = scope['MEL'], scope['ASSETS'], scope['TOOLS']
expr, link, scalar, vector, texture, custom, rt_switch = (scope[k] for k in ['expr', 'link', 'scalar', 'vector', 'texture', 'custom', 'rt_switch'])

def bake(name, sand=False):
    heights = []
    for y in range(N):
        for x in range(N):
            u, v = x/N, y/N
            grain = noise(u*128, v*128, 128, 431)
            broad = noise(u*16, v*16, 16, 439)
            if sand:
                height = .0018*grain + .003*broad + .0015*math.sin(math.tau*(v*12+.12*math.sin(u*math.tau)))
            else:
                brushed = math.sin(math.tau*(v*128+.08*math.sin(u*math.tau*8)))
                pit = max(0., .28-grain)
                height = .001*grain + .0015*broad + .00010*brushed - .006*pit
            heights.append(height)
    normal, packed = bytearray(), bytearray()
    for y in range(N):
        for x in range(N):
            dx = (heights[y*N+(x+1)%N]-heights[y*N+(x-1)%N])*N*.5
            dy = (heights[((y+1)%N)*N+x]-heights[((y-1)%N)*N+x])*N*.5
            length = math.sqrt(1+dx*dx+dy*dy)
            normal.extend((round((.5/length+.5)*255),round((-.5*dy/length+.5)*255),round((-.5*dx/length+.5)*255),255))
            grain = noise(x/N*128, y/N*128, 128, 431)
            packed.extend((round((.85+.15*grain)*255),round((.74+.18*grain)*255),round((.38+.24*grain)*255),255))
    return (scope['import_asset'](scope['tga']('T_'+name,packed),'/Game/Visual/Textures','T_'+name,masks=True),
            scope['import_asset'](scope['tga']('T_'+name+'_N',normal),'/Game/Visual/Textures','T_'+name+'_N',normal=True))

micro, micro_n = bake('WorkshopMicro')
sand, sand_n = bake('WorkshopSand', True)

# Reuse the established metre-scale box projection and cheap ray-hit branch.
industrial = source[source.index('def industrial('):source.index('def dust_material(')]
industrial = industrial.replace('M_IndustrialHQ', 'M_Workshop_Surface')
industrial = industrial.replace('"Emissive":emissive,', '"Emissive":emissive,"Finish":scalar(m,"Finish",0),')
industrial = industrial.replace('float paint=1-smoothstep(.82,.94,BaseRoughness);', 'float rubber=step(.5,Finish)*(1-step(1.5,Finish));\nfloat paint=(1-smoothstep(.82,.94,BaseRoughness))*(1-step(.5,Finish));')
industrial = industrial.replace('float concrete=smoothstep(.86,.93,BaseRoughness)*(1-Metal);', 'float concrete=max(step(1.5,Finish),smoothstep(.86,.93,BaseRoughness)*(1-Metal))*(1-rubber);')
industrial = industrial.replace('settle*.7', 'settle*.24').replace('settle*.35', 'settle*.10')
industrial = industrial.replace('(.05+.06*concrete)', '(.08+.75*concrete)*(1-rubber*.8)')
exec(compile(industrial, source_path, 'exec'), scope)
scope['industrial'](micro, micro_n, unreal.load_asset('/Game/Visual/Textures/T_Grime'))
surface = unreal.load_asset('/Game/Visual/Materials/M_Workshop_Surface')
for name, color, rough, finish in [('Floor',(.16,.18,.175),.88,2), ('Rubber',(.018,.024,.028),.91,1)]:
    path = '/Game/Visual/Materials/MI_Workshop_'+name
    mi = unreal.load_asset(path) or TOOLS.create_asset('MI_Workshop_'+name,'/Game/Visual/Materials',unreal.MaterialInstanceConstant,unreal.MaterialInstanceConstantFactoryNew())
    MEL.set_material_instance_parent(mi,surface)
    MEL.set_material_instance_vector_parameter_value(mi,'Color',unreal.LinearColor(*color,1))
    for key, value in [('Roughness',rough),('Metallic',0),('Finish',finish)]: MEL.set_material_instance_scalar_parameter_value(mi,key,value)
    ASSETS.save_loaded_asset(mi,False)

scope['terrain'](unreal.load_asset('/Game/Visual/Textures/T_QuarryRock'),unreal.load_asset('/Game/Visual/Textures/T_QuarryRock_N'),sand,sand_n,name='M_WorkshopTerrain')
scope['terrain'](unreal.load_asset('/Game/Visual/Textures/T_QuarryRock'),unreal.load_asset('/Game/Visual/Textures/T_QuarryRock_N'),sand,sand_n,True,name='M_WorkshopRock')

robot = unreal.load_asset('/Game/Visual/Materials/M_Robot_Surface')
assert robot, 'Build the cargo body assets first'
MEL.delete_all_material_expressions(robot)
uv = expr(robot,unreal.MaterialExpressionTextureCoordinate)
pos = expr(robot,unreal.MaterialExpressionLocalPosition)
vn = expr(robot,unreal.MaterialExpressionVertexNormalWS)
local_n = expr(robot,unreal.MaterialExpressionTransform)
local_n.set_editor_property('transform_source_type',unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
local_n.set_editor_property('transform_type',unreal.MaterialVectorCoordTransform.TRANSFORM_LOCAL)
link(vn,local_n)
color, rough = vector(robot,'Color',(.4,.25,.06,1)), scalar(robot,'Roughness',.6)
metal, glow = scalar(robot,'Metallic',.4), scalar(robot,'Glow',0)
node = custom(robot,{'UV':uv,'P':pos,'VN':local_n,'Color':color,'Roughness':rough,'Metal':metal,'Glow':glow,
                     'Micro':texture(robot,'Micro',micro),'MicroN':texture(robot,'MicroN',micro_n),
                     'Grime':texture(robot,'Grime',unreal.load_asset('/Game/Visual/Textures/T_Grime'))},r'''
float2 dx=ddx(UV),dy=ddy(UV);
float detail=1-smoothstep(.003,.025,max(length(dx),length(dy)));
float3 grain=Texture2DSampleGrad(Micro,MicroSampler,UV,dx,dy).rgb;
float blotch=Texture2DSampleGrad(Grime,GrimeSampler,UV*.5,dx*.5,dy*.5).g;
float3 n=abs(normalize(VN));
float edge=saturate((1-max(n.x,max(n.y,n.z)))*6);
float chips=edge*smoothstep(.34,.70,blotch)*detail*(1-saturate(Glow));
float dust=(1-smoothstep(25,65,P.z))*(.3+.7*blotch)*(1-saturate(Glow));
float3 col=Color.rgb*(.90+.17*grain.r);
col=lerp(col,float3(.11,.13,.14),chips*.75*(1-Metal));
col=lerp(col,float3(.20,.155,.10),dust*.18);
float2 bump=(Texture2DSampleGrad(MicroN,MicroNSampler,UV,dx,dy).rg*2-1)*detail*.12*(1-saturate(Glow));
DetailNormal=float3(bump,sqrt(saturate(1-dot(bump,bump))));
Rough=clamp(Roughness+(grain.g-.8)*detail*.22+dust*.10-chips*.13,.16,.98);
return col;
''',[('Rough',unreal.CustomMaterialOutputType.CMOT_FLOAT1),('DetailNormal',unreal.CustomMaterialOutputType.CMOT_FLOAT3)])
flat = expr(robot,unreal.MaterialExpressionConstant3Vector)
flat.set_editor_property('constant',unreal.LinearColor(0,0,1,0))
MEL.connect_material_property(rt_switch(robot,node,color),'',unreal.MaterialProperty.MP_BASE_COLOR)
MEL.connect_material_property(rt_switch(robot,node,rough,'Rough'),'',unreal.MaterialProperty.MP_ROUGHNESS)
MEL.connect_material_property(rt_switch(robot,node,flat,'DetailNormal'),'',unreal.MaterialProperty.MP_NORMAL)
MEL.connect_material_property(metal,'',unreal.MaterialProperty.MP_METALLIC)
emit = expr(robot,unreal.MaterialExpressionMultiply);link(color,emit,'A');link(glow,emit,'B')
MEL.connect_material_property(emit,'',unreal.MaterialProperty.MP_EMISSIVE_COLOR)
MEL.recompile_material(robot);ASSETS.save_loaded_asset(robot,False)
unreal.log('Workshop surfaces baked: four 512px masks/normals, metre-scale service surfaces and cargo-body wear')
