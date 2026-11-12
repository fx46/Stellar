"""Bake deterministic surface textures and import reusable Nanite meshes with Unreal's asset tools.
Run with UnrealEditor-Cmd -run=pythonscript -script=<this file> -unattended -nullrhi.
Only assets owned by this script under /Game/Visual are updated. The map is never recreated.
"""
import math, os, struct, random
import unreal

ROOT = os.path.join(unreal.Paths.project_saved_dir(), "VisualPass", "Source")
os.makedirs(ROOT, exist_ok=True)
MEL = unreal.MaterialEditingLibrary
ASSETS = unreal.EditorAssetLibrary
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
N = 256


def smooth(t): return t*t*(3-2*t)
def hashed(x,y,seed):
    a=((x*374761393+y*668265263+seed*1442695041)&0xffffffff)
    a=((a^(a>>13))*1274126177)&0xffffffff
    return (a^(a>>16))/4294967295.0

def noise(x,y,period,seed):
    ix,iy=math.floor(x),math.floor(y)
    fx,fy=smooth(x-ix),smooth(y-iy)
    a,b=hashed(ix%period,iy%period,seed),hashed((ix+1)%period,iy%period,seed)
    c,d=hashed(ix%period,(iy+1)%period,seed),hashed((ix+1)%period,(iy+1)%period,seed)
    return (a+(b-a)*fx)*(1-fy)+(c+(d-c)*fx)*fy

def tga(name, pixels):
    path=os.path.join(ROOT,name+".tga")
    with open(path,"wb") as f:
        f.write(struct.pack("<BBBHHBHHHHBB",0,0,2,0,0,0,0,0,N,N,32,0x28))
        f.write(pixels)
    return path

def import_asset(path, folder, name, normal=False, masks=False, mesh=False):
    task=unreal.AssetImportTask()
    task.set_editor_property("filename",path)
    task.set_editor_property("destination_path",folder)
    task.set_editor_property("destination_name",name)
    task.set_editor_property("automated",True)
    task.set_editor_property("replace_existing",True)
    task.set_editor_property("save",True)
    if mesh:
        opts=unreal.FbxImportUI()
        opts.set_editor_property("import_materials",False)
        opts.set_editor_property("import_textures",False)
        opts.set_editor_property("import_as_skeletal",False)
        opts.set_editor_property("automated_import_should_detect_type",False)
        opts.set_editor_property("mesh_type_to_import",unreal.FBXImportType.FBXIT_STATIC_MESH)
        data=opts.get_editor_property("static_mesh_import_data")
        data.set_editor_property("normal_import_method",unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS)
        data.set_editor_property("generate_lightmap_u_vs",False)
        data.set_editor_property("auto_generate_collision",False)
        data.set_editor_property("build_nanite",True)
        task.set_editor_property("options",opts)
    TOOLS.import_asset_tasks([task])
    a=unreal.load_asset(folder+"/"+name)
    if not a: raise RuntimeError("Import failed: "+name)
    if mesh:
        settings=a.get_editor_property("nanite_settings")
        settings.set_editor_property("enabled",True)
        a.set_editor_property("nanite_settings",settings)
        if not a.get_editor_property("nanite_settings").get_editor_property("enabled"):
            raise RuntimeError("Nanite import was not enabled: "+name)
    else:
        a.set_editor_property("srgb",False)
        a.set_editor_property("compression_settings",unreal.TextureCompressionSettings.TC_NORMALMAP if normal else unreal.TextureCompressionSettings.TC_MASKS if masks else unreal.TextureCompressionSettings.TC_DEFAULT)
        a.set_editor_property("address_x",unreal.TextureAddress.TA_WRAP)
        a.set_editor_property("address_y",unreal.TextureAddress.TA_WRAP)
    ASSETS.save_loaded_asset(a)
    return a


def bake_surface(name,sand=False):
    heights=[]
    for y in range(N):
        for x in range(N):
            u,v=x/N,y/N
            broad=noise(u*8,v*8,8,31)
            grain=noise(u*64,v*64,64,57)
            chips=noise(u*128,v*128,128,93)
            if sand:
                h=.12*broad+.035*grain+.012*chips+.045*math.sin(2*math.pi*(v*12+.22*math.sin(u*2*math.pi)))
            else:
                band=math.sin(2*math.pi*(v*9+.38*math.sin(u*2*math.pi)+.12*math.sin(u*8*math.pi)))
                h=.4*broad+.09*grain+.025*chips+.08*band
            heights.append(h)
    packed=bytearray(); normal=bytearray()
    for y in range(N):
        for x in range(N):
            h=heights[y*N+x]
            dx=(heights[y*N+(x+1)%N]-heights[y*N+(x-1)%N])*9
            dy=(heights[((y+1)%N)*N+x]-heights[((y-1)%N)*N+x])*9
            length=math.sqrt(dx*dx+dy*dy+1)
            nx,ny,nz=-dx/length,-dy/length,1/length
            normal.extend((round((nz*.5+.5)*255),round((ny*.5+.5)*255),round((nx*.5+.5)*255),255))
            value=max(0,min(255,round((.28+h*.8)*255)))
            rough=round((.88+.08*noise(x/N*32,y/N*32,32,5) if sand else .65+.22*noise(x/N*16,y/N*16,16,8))*255)
            cavity=round(max(.6,min(1,.8+h*.3))*255)
            packed.extend((cavity,rough,value,255)) # BGR: R modulation, G roughness, B cavity
    return (import_asset(tga("T_"+name,packed),"/Game/Visual/Textures","T_"+name,masks=True),
            import_asset(tga("T_"+name+"_N",normal),"/Game/Visual/Textures","T_"+name+"_N",normal=True))


def write_obj(name,verts,faces,normals=None):
    if normals is None:
        normals=[[0.,0.,0.] for _ in verts]
        for a,b,c in faces:
            ab=[verts[b][i]-verts[a][i] for i in range(3)]; ac=[verts[c][i]-verts[a][i] for i in range(3)]
            n=[ab[1]*ac[2]-ab[2]*ac[1],ab[2]*ac[0]-ab[0]*ac[2],ab[0]*ac[1]-ab[1]*ac[0]]
            for index in (a,b,c):
                for i in range(3): normals[index][i]+=n[i]
        normals=[tuple(v/(math.sqrt(sum(q*q for q in n)) or 1) for v in n) for n in normals]
    path=os.path.join(ROOT,name+".obj")
    with open(path,"w") as f:
        for v in verts: f.write("v %.7f %.7f %.7f\n"%tuple(v))
        for n in normals: f.write("vn %.7f %.7f %.7f\n"%tuple(n))
        f.write("vt 0 0\n")
        for tri in faces: f.write("f "+" ".join(f"{i+1}/1/{i+1}" for i in tri)+"\n")
    return import_asset(path,"/Game/Visual/Meshes",name,mesh=True)


def rocks():
    t=(1+math.sqrt(5))/2
    initial=[(-1,t,0),(1,t,0),(-1,-t,0),(1,-t,0),(0,-1,t),(0,1,t),(0,-1,-t),(0,1,-t),(t,0,-1),(t,0,1),(-t,0,-1),(-t,0,1)]
    v=[tuple(x/math.sqrt(sum(q*q for q in p)) for x in p) for p in initial]
    faces=[(0,11,5),(0,5,1),(0,1,7),(0,7,10),(0,10,11),(1,5,9),(5,11,4),(11,10,2),(10,7,6),(7,1,8),(3,9,4),(3,4,2),(3,2,6),(3,6,8),(3,8,9),(4,9,5),(2,4,11),(6,2,10),(8,6,7),(9,8,1)]
    for level in range(3):
        edges={}; nxt=[]
        def mid(a,b):
            key=tuple(sorted((a,b)))
            if key not in edges:
                p=tuple((v[a][i]+v[b][i])*.5 for i in range(3)); l=math.sqrt(sum(q*q for q in p))
                edges[key]=len(v);v.append(tuple(q/l for q in p))
            return edges[key]
        for a,b,c in faces:
            ab,bc,ca=mid(a,b),mid(b,c),mid(c,a)
            nxt.extend(((a,ab,ca),(b,bc,ab),(c,ca,bc),(ab,bc,ca)))
        faces=nxt
    for shape in range(8):
        out=[]
        for x,y,z in v:
            radius=50*(1+.18*math.sin(x*5+shape*2.3)*math.cos(y*4+z*3)+.06*math.sin(x*14+y*9+shape))
            out.append((x*radius,y*radius,z*radius))
        write_obj("SM_Rock_%d"%shape,out,faces)
    # A small bevel around one-metre boxes: consistent dimensions for existing kit transforms.
    verts=[]; norms=[]; faces=[]; coords=(-.5,-.48,.48,.5)
    for axis in range(3):
        for sign in (-1,1):
            start=len(verts)
            for j in coords:
                for i in coords:
                    q=[0.,0.,0.]; q[axis]=sign*.5;q[(axis+1)%3]=i;q[(axis+2)%3]=j
                    inner=[max(-.48,min(.48,a)) for a in q]; d=[q[k]-inner[k] for k in range(3)]
                    l=math.sqrt(sum(a*a for a in d)); n=[a/l for a in d]
                    verts.append(tuple((inner[k]+n[k]*.02)*100 for k in range(3)));norms.append(tuple(n))
            for j in range(3):
                for i in range(3):
                    a=start+j*4+i;b=a+1;c=a+4;d=c+1
                    faces.extend(((a,b,c),(b,d,c)) if sign>0 else ((a,c,b),(b,c,d)))
    write_obj("SM_BevelBox",verts,faces,norms)


def expr(m, cls, name=None):
    e=MEL.create_material_expression(m,cls,0,0)
    if name: e.set_editor_property("parameter_name",name)
    return e

def link(a,b,pin="",out=""):
    names=list(MEL.get_material_expression_input_names(b))
    if pin and pin not in names:
        normalized=lambda x: str(x).replace(" ","").replace("_","").lower()
        matches=[n for n in names if normalized(n)==normalized(pin)]
        if len(matches)==1: pin=matches[0]
    if not MEL.connect_material_expressions(a,out,b,pin):
        raise RuntimeError(f"Material connection failed: {a.get_class().get_name()}:{out} -> {b.get_class().get_name()}:{pin}; inputs={names}")

def material(name):
    path="/Game/Visual/Materials/"+name
    m=unreal.load_asset(path)
    if m: MEL.delete_all_material_expressions(m)
    else: m=TOOLS.create_asset(name,"/Game/Visual/Materials",unreal.Material,unreal.MaterialFactoryNew())
    m.set_editor_property("used_with_nanite",name in ("M_Rock","M_IndustrialHQ"))
    return m

def scalar(m,name,value):
    e=expr(m,unreal.MaterialExpressionScalarParameter,name);e.set_editor_property("default_value",value);return e

def vector(m,name,value):
    e=expr(m,unreal.MaterialExpressionVectorParameter,name);e.set_editor_property("default_value",unreal.LinearColor(*value));return e

def texture(m,name,t):
    e=expr(m,unreal.MaterialExpressionTextureObjectParameter,name);e.set_editor_property("texture",t);return e

def custom(m,inputs,code,outputs):
    e=expr(m,unreal.MaterialExpressionCustom)
    e.set_editor_property("output_type",unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    ins=[]
    for name,node in inputs.items():
        i=unreal.CustomInput();i.set_editor_property("input_name",name);ins.append(i)
    e.set_editor_property("inputs",ins)
    extra=[]
    for name,kind in outputs:
        o=unreal.CustomOutput();o.set_editor_property("output_name",name);o.set_editor_property("output_type",kind);extra.append(o)
    e.set_editor_property("additional_outputs",extra)
    e.set_editor_property("code",code)
    for name,node in inputs.items(): link(node,e,name)
    return e

def rt_switch(m,full,cheap,out=""):
    """Full material on screen, the cheap input for ray-traced hits."""
    e=expr(m,unreal.MaterialExpressionRayTracingQualitySwitch)
    link(full,e,"Normal",out);link(cheap,e,"RayTraced")
    return e


def terrain(stone,stone_n,sand,sand_n,instanced=False):
    m=material("M_Rock" if instanced else "M_TerrainHQ")
    m.set_editor_property("tangent_space_normal",False)
    m.set_editor_property("used_with_instanced_static_meshes",True)
    position=expr(m,unreal.MaterialExpressionLocalPosition)
    divide=expr(m,unreal.MaterialExpressionDivide);divide.set_editor_property("const_b",100.);link(position,divide,"A")
    if instanced:
        color_inputs=[]
        for i in range(3):
            v=expr(m,unreal.MaterialExpressionPerInstanceCustomData);v.set_editor_property("data_index",i);interp=expr(m,unreal.MaterialExpressionVertexInterpolator);link(v,interp,"VS");color_inputs.append(interp)
        rg=expr(m,unreal.MaterialExpressionAppendVector);link(color_inputs[0],rg,"A");link(color_inputs[1],rg,"B")
        color=expr(m,unreal.MaterialExpressionAppendVector);link(rg,color,"A");link(color_inputs[2],color,"B")
        bare=scalar(m,"Bare",1.)
        height=scalar(m,"HeightBase",0.)
        up=vector(m,"NodeUp",(0,0,1,0))
        pos=divide
    else:
        color=expr(m,unreal.MaterialExpressionVertexColor)
        bare=expr(m,unreal.MaterialExpressionComponentMask);bare.set_editor_property("a",False);bare.set_editor_property("r",True);bare.set_editor_property("g",False);link(color,bare,out="A")
        origin=vector(m,"NodeOrigin",(0,0,0,0));origin.set_editor_property("use_custom_primitive_data",True);origin.set_editor_property("primitive_data_index",0)
        mask=expr(m,unreal.MaterialExpressionComponentMask)
        for c in ("r","g","b"): mask.set_editor_property(c,True)
        link(origin,mask)
        pos=expr(m,unreal.MaterialExpressionAdd);link(mask,pos,"A");link(divide,pos,"B")
        height=scalar(m,"HeightBase",0.);height.set_editor_property("use_custom_primitive_data",True);height.set_editor_property("primitive_data_index",3)
        up=vector(m,"NodeUp",(0,0,1,0));up.set_editor_property("use_custom_primitive_data",True);up.set_editor_property("primitive_data_index",4)
    normal=expr(m,unreal.MaterialExpressionVertexNormalWS)
    local_n=expr(m,unreal.MaterialExpressionTransform);local_n.set_editor_property("transform_source_type",unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD);local_n.set_editor_property("transform_type",unreal.MaterialVectorCoordTransform.TRANSFORM_LOCAL);link(normal,local_n)
    distance=expr(m,unreal.MaterialExpressionPixelDepth)
    inputs={"P":pos,"Local":divide,"N":local_n,"Up":up,"Height":height,"Tint":color,"Bare":bare,"Distance":distance,"Rock":texture(m,"Rock",stone),"RockN":texture(m,"RockN",stone_n),"Sand":texture(m,"Sand",sand),"SandN":texture(m,"SandN",sand_n)}
    node=custom(m,inputs,r"""
float3 n=normalize(N); float3 w=pow(abs(n),4); w/=max(dot(w,1),.0001);
float fade=1-smoothstep(4000,18000,Distance);
float rock=saturate(Bare+.6*(1-saturate(dot(n,normalize(Up.xyz)))));
float3 gx=ddx(P),gy=ddy(P);
[branch] if(fade<.0001) { DetailNormal=n; Roughness=lerp(.94,.77,rock); return Tint.rgb; }
float2 a=P.yz*.8, b=P.xz*.8, c=P.xy*.8;
float3 detail=Texture2DSampleGrad(Rock,RockSampler,a,gx.yz*.8,gy.yz*.8).rgb*w.x+Texture2DSampleGrad(Rock,RockSampler,b,gx.xz*.8,gy.xz*.8).rgb*w.y+Texture2DSampleGrad(Rock,RockSampler,c,gx.xy*.8,gy.xy*.8).rgb*w.z;
float3 dust=Texture2DSampleGrad(Sand,SandSampler,P.xy*1.5,gx.xy*1.5,gy.xy*1.5).rgb;
float3 packed=lerp(dust,detail,rock);
float2 nx=Texture2DSampleGrad(RockN,RockNSampler,a,gx.yz*.8,gy.yz*.8).rg*2-1;
float2 ny=Texture2DSampleGrad(RockN,RockNSampler,b,gx.xz*.8,gy.xz*.8).rg*2-1;
float2 nz=Texture2DSampleGrad(RockN,RockNSampler,c,gx.xy*.8,gy.xy*.8).rg*2-1;
float2 sn=Texture2DSampleGrad(SandN,SandNSampler,P.xy*1.5,gx.xy*1.5,gy.xy*1.5).rg*2-1;
float3 d=float3(0,nx.x,nx.y)*w.x+float3(ny.x,0,ny.y)*w.y+float3(nz.x,nz.y,0)*w.z;
d=lerp(float3(sn,0)*.35,d,rock); d-=n*dot(d,n);
DetailNormal=normalize(n+d*fade*.48);
Roughness=lerp(.94,clamp(packed.g,.64,.94),rock);
float h=Height+dot(Local,normalize(Up.xyz));
float band=.92+.08*sin(h*9+.8*sin(P.x*.6));
float modulation=lerp(1,.77+packed.r*.48,fade);
return Tint.rgb*modulation*lerp(1,band,rock*fade*.55);
""",[("DetailNormal",unreal.CustomMaterialOutputType.CMOT_FLOAT3),("Roughness",unreal.CustomMaterialOutputType.CMOT_FLOAT1)])
    world_n=expr(m,unreal.MaterialExpressionTransform);world_n.set_editor_property("transform_source_type",unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL);world_n.set_editor_property("transform_type",unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD);link(node,world_n,out="DetailNormal")
    # Ray hits (Lumen hit lighting) skip the triplanar detail: no derivatives exist there, and the
    # bounce only needs the tint, the smooth normal and a flat roughness.
    MEL.connect_material_property(rt_switch(m,node,color),"",unreal.MaterialProperty.MP_BASE_COLOR)
    MEL.connect_material_property(rt_switch(m,world_n,normal),"",unreal.MaterialProperty.MP_NORMAL)
    MEL.connect_material_property(rt_switch(m,node,scalar(m,"RayRoughness",.9),"Roughness"),"",unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(scalar(m,"Specular",.28),"",unreal.MaterialProperty.MP_SPECULAR)
    MEL.layout_material_expressions(m);MEL.recompile_material(m);ASSETS.save_loaded_asset(m)


def industrial(stone,normal):
    m=material("M_IndustrialHQ");m.set_editor_property("used_with_instanced_static_meshes",True);m.set_editor_property("tangent_space_normal",False)
    local=expr(m,unreal.MaterialExpressionLocalPosition)
    world_n=expr(m,unreal.MaterialExpressionVertexNormalWS)
    n=expr(m,unreal.MaterialExpressionTransform);n.set_editor_property("transform_source_type",unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD);n.set_editor_property("transform_type",unreal.MaterialVectorCoordTransform.TRANSFORM_LOCAL);link(world_n,n)
    node=custom(m,{"P":local,"N":n,"Color":vector(m,"Color",(.5,.5,.5,1)),"BaseRoughness":scalar(m,"Roughness",.7),"Metal":scalar(m,"Metallic",0),"Distance":expr(m,unreal.MaterialExpressionPixelDepth),"Wear":texture(m,"Wear",stone),"NormalTex":texture(m,"NormalTex",normal)},r"""
float3 n=normalize(N), w=pow(abs(n),4); w/=max(dot(w,1),.0001);
float3 gx=ddx(P),gy=ddy(P);
float fade=1-smoothstep(6000,25000,Distance);
float edge=saturate((1-max(max(abs(n.x),abs(n.y)),abs(n.z)))*5);
float paint=1-smoothstep(.82,.94,BaseRoughness);
[branch] if(fade<.0001) { Roughness=BaseRoughness-edge*.08; Metallic=saturate(Metal+edge*paint*.18); DetailNormal=n; return Color.rgb*lerp(1,1.08,edge); }
float2 a=P.yz*.025,b=P.xz*.025,c=P.xy*.025;
float3 wear=Texture2DSampleGrad(Wear,WearSampler,a,gx.yz*.025,gy.yz*.025).rgb*w.x+Texture2DSampleGrad(Wear,WearSampler,b,gx.xz*.025,gy.xz*.025).rgb*w.y+Texture2DSampleGrad(Wear,WearSampler,c,gx.xy*.025,gy.xy*.025).rgb*w.z;
Roughness=clamp(BaseRoughness+(wear.g-.75)*.16-edge*.08,.1,.98);
Metallic=saturate(Metal+edge*paint*.18);
float3 worn=lerp(Color.rgb*(.9+.18*wear.r),lerp(Color.rgb*1.14,float3(.16,.17,.18),paint),edge*.38);
float2 detail=Texture2DSampleGrad(NormalTex,NormalTexSampler,P.xy*.04,gx.xy*.04,gy.xy*.04).rg*2-1;
DetailNormal=normalize(n+float3(detail,0)*(.035*fade));
return worn;
""",[("DetailNormal",unreal.CustomMaterialOutputType.CMOT_FLOAT3),("Roughness",unreal.CustomMaterialOutputType.CMOT_FLOAT1),("Metallic",unreal.CustomMaterialOutputType.CMOT_FLOAT1)])
    MEL.connect_material_property(node,"",unreal.MaterialProperty.MP_BASE_COLOR)
    for prop in ("ROUGHNESS","METALLIC"): MEL.connect_material_property(node,prop.title(),getattr(unreal.MaterialProperty,"MP_"+prop))
    wn=expr(m,unreal.MaterialExpressionTransform);wn.set_editor_property("transform_source_type",unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL);wn.set_editor_property("transform_type",unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD);link(node,wn,out="DetailNormal");MEL.connect_material_property(wn,"",unreal.MaterialProperty.MP_NORMAL)
    emit=expr(m,unreal.MaterialExpressionMultiply);link(vector(m,"Color",(.5,.5,.5,1)),emit,"A");link(scalar(m,"Emissive",0),emit,"B");MEL.connect_material_property(emit,"",unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.layout_material_expressions(m);MEL.recompile_material(m);ASSETS.save_loaded_asset(m)


def dust_material(stone):
    m=material("M_DustHQ")
    m.set_editor_property("shading_model",unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property("blend_mode",unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property("two_sided",True)
    m.set_editor_property("used_with_instanced_static_meshes",True)
    uv=expr(m,unreal.MaterialExpressionTextureCoordinate)
    time=expr(m,unreal.MaterialExpressionTime)
    n=custom(m,{"UV":uv,"Time":time,"Noise":texture(m,"Noise",stone)},r"""
float2 p=(UV-.5)*2;
float radial=pow(saturate(1-dot(p,p)),2);
float noise=Texture2DSample(Noise,NoiseSampler,UV*1.7+Time*float2(.009,.003)).r;
Opacity=radial*smoothstep(.18,.7,noise)*.075;
return float3(.20,.15,.10);
""",[("Opacity",unreal.CustomMaterialOutputType.CMOT_FLOAT1)])
    fade=expr(m,unreal.MaterialExpressionDepthFade);fade.set_editor_property("fade_distance_default",250.)
    link(n,fade,"Opacity","Opacity")
    MEL.connect_material_property(fade,"",unreal.MaterialProperty.MP_OPACITY)
    MEL.connect_material_property(n,"",unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.layout_material_expressions(m);MEL.recompile_material(m);ASSETS.save_loaded_asset(m)


def smoke_material(stone):
    """Smoke and dust puffs (Game/Plumes): a puff's whole life runs here. The vertex shader takes
    its age from Time and PerInstanceRandom, lifts, drifts and grows it, and turns the 1 m plane to
    face the camera around the instance origin; the pixel shader erodes a soft disc with noise and
    lights it from the sky atmosphere's sun illuminance (golden hour colours it, night darkens it)."""
    m=material("M_SmokeHQ")
    m.set_editor_property("shading_model",unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property("blend_mode",unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property("two_sided",True)
    m.set_editor_property("used_with_instanced_static_meshes",True)
    m.set_editor_property("compute_fog_per_pixel",True)
    params={n:scalar(m,n,v) for n,v in (("Life",12.),("Height",1100.),("Size0",100.),("Size1",750.),("Spread",180.),("Density",.85),("Ambient",.12),("Forward",.04))}
    wind=vector(m,"Wind",(900,0,0,0));albedo=vector(m,"Albedo",(.11,.10,.095,1))
    time=expr(m,unreal.MaterialExpressionTime)
    rand=expr(m,unreal.MaterialExpressionPerInstanceRandom)
    local=expr(m,unreal.MaterialExpressionLocalPosition)
    # Instance origin and frame in world space; the camera relative to the origin (LWC-safe subtract).
    zero=expr(m,unreal.MaterialExpressionConstant3Vector)
    origin=expr(m,unreal.MaterialExpressionTransformPosition);origin.set_editor_property("transform_source_type",unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_LOCAL);origin.set_editor_property("transform_type",unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD);link(zero,origin)
    cam=expr(m,unreal.MaterialExpressionCameraPositionWS)
    tocam=expr(m,unreal.MaterialExpressionSubtract);link(cam,tocam,"A");link(origin,tocam,"B")
    upc=expr(m,unreal.MaterialExpressionConstant3Vector);upc.set_editor_property("constant",unreal.LinearColor(0,0,1,0))
    up=expr(m,unreal.MaterialExpressionTransform);up.set_editor_property("transform_source_type",unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL);up.set_editor_property("transform_type",unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD);link(upc,up)
    offset=expr(m,unreal.MaterialExpressionTransform);offset.set_editor_property("transform_source_type",unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL);offset.set_editor_property("transform_type",unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD);link(local,offset)
    wpo=custom(m,{"Local":local,"Offset":offset,"ToCam":tocam,"Up":up,"Rand":rand,"Time":time,"Life":params["Life"],"Height":params["Height"],"Size0":params["Size0"],"Size1":params["Size1"],"Spread":params["Spread"],"Wind":wind},r"""
float age=frac(Time/Life+Rand);
float r2=frac(Rand*7.13+.37), r3=frac(Rand*3.71+.11);
float3 up=normalize(Up);
float3 V=normalize(ToCam);
float3 right=cross(up,V); right=dot(right,right)>1e-6?normalize(right):normalize(cross(up,float3(1,0,0)));
float3 bu=cross(V,right);
float3 side=normalize(cross(up,right));
float2 q=Local.xy/50;
float size=lerp(Size0,Size1,sqrt(age));
float3 rise=up*Height*pow(age,.75)+Wind.xyz*pow(age,1.4)+(right*(r2-.5)+side*(r3-.5))*2*Spread*sqrt(age);
return right*q.x*size*.5+bu*q.y*size*.5+rise-Offset;
""",[])
    MEL.connect_material_property(wpo,"",unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    # The puff's own coordinates (-1..1 across, +1 up after facing the camera), to the pixel shader.
    q=expr(m,unreal.MaterialExpressionDivide);q.set_editor_property("const_b",50.);link(local,q,"A")
    qi=expr(m,unreal.MaterialExpressionVertexInterpolator);link(q,qi,"VS")
    illum=expr(m,unreal.MaterialExpressionSkyAtmosphereLightIlluminance)
    ldir=expr(m,unreal.MaterialExpressionSkyAtmosphereLightDirection)
    camv=expr(m,unreal.MaterialExpressionCameraVectorWS)
    shade=custom(m,{"Q":qi,"Rand":rand,"Time":time,"Life":params["Life"],"Density":params["Density"],"Ambient":params["Ambient"],"Forward":params["Forward"],"Albedo":albedo,"Illum":illum,"LightDir":ldir,"CamVec":camv,"Noise":texture(m,"Noise",stone)},r"""
float age=frac(Time/Life+Rand);
float2 q=Q.xy;
float soft=saturate(1-dot(q,q));
float ang=Rand*6.283+age*.9; float cs=cos(ang), sn=sin(ang);
float2 nq=float2(cs*q.x-sn*q.y,sn*q.x+cs*q.y);
float n=Texture2DSample(Noise,NoiseSampler,nq*.32+Rand*3.7+float2(0,-age*.2)).r*.6+Texture2DSample(Noise,NoiseSampler,nq*.75+Rand*1.3).r*.4;
float erode=lerp(.08,.55,age);
float a=smoothstep(erode,erode+.35,n*(.35+.9*soft))*soft;
a*=smoothstep(0,.025,age)*(1-smoothstep(.55,1,age));
Opacity=saturate(a*Density);
float3 L=normalize(LightDir);
float c=dot(-normalize(CamVec),L);
float g=.55; float hg=(1-g*g)/pow(max(1+g*g-2*g*c,1e-3),1.5);
float lit=lerp(.4,1,saturate(.5+.5*q.y))*lerp(1,.65,soft*(1-age));
// Sky fill is cool and neutral, not the sun's colour: smoke stays grey at golden hour.
float sky=dot(Illum,float3(.2126,.7152,.0722));
return Albedo.rgb*(Illum*(.22*lit+Forward*hg)+sky*Ambient*float3(.8,.86,.98));
""",[("Opacity",unreal.CustomMaterialOutputType.CMOT_FLOAT1)])
    fade=expr(m,unreal.MaterialExpressionDepthFade);fade.set_editor_property("fade_distance_default",300.)
    link(shade,fade,"Opacity","Opacity")
    MEL.connect_material_property(fade,"",unreal.MaterialProperty.MP_OPACITY)
    MEL.connect_material_property(shade,"",unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.layout_material_expressions(m);MEL.recompile_material(m);ASSETS.save_loaded_asset(m)


# STELLAR_VISUAL_ONLY=smoke rebuilds only the smoke material (from the saved stone texture), so the
# other generated assets are not re-saved.
if os.environ.get("STELLAR_VISUAL_ONLY")=="smoke":
    smoke_material(unreal.load_asset("/Game/Visual/Textures/T_Stone"))
    unreal.log("Visual assets baked: smoke material only")
else:
    stone,stone_n=bake_surface("Stone")
    sand,sand_n=bake_surface("Sand",True)
    rocks()
    terrain(stone,stone_n,sand,sand_n)
    terrain(stone,stone_n,sand,sand_n,True)
    industrial(stone,stone_n)
    dust_material(stone)
    smoke_material(stone)
    unreal.log("Visual assets baked: textures, Nanite rocks, beveled kit and HQ materials")
