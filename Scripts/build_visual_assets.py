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


def terrain(stone,stone_n,sand,sand_n,instanced=False,name=None):
    m=material(name or ("M_Rock" if instanced else "M_TerrainHQ"))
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


def noise2(x,y,px,py,seed):
    """Value noise tiling with separate periods along x and y (for stretched streaks)."""
    ix,iy=math.floor(x),math.floor(y)
    fx,fy=smooth(x-ix),smooth(y-iy)
    a,b=hashed(ix%px,iy%py,seed),hashed((ix+1)%px,iy%py,seed)
    c,d=hashed(ix%px,(iy+1)%py,seed),hashed((ix+1)%px,(iy+1)%py,seed)
    return (a+(b-a)*fx)*(1-fy)+(c+(d-c)*fx)*fy


def bake_grime():
    """T_Grime (masks): R vertical streaks (long along V, which runs down a wall), G broad blotches,
    B fine speckle. Tileable and deterministic, generated here (no external textures)."""
    px=bytearray()
    for y in range(N):
        for x in range(N):
            u,v=x/N,y/N
            streak=.6*noise2(u*24,v*2,24,2,71)+.3*noise2(u*48,v*4,48,4,72)+.1*noise2(u*96,v*8,96,8,73)
            blotch=.55*noise(u*4,v*4,4,81)+.3*noise(u*8,v*8,8,82)+.15*noise(u*16,v*16,16,83)
            speck=.5*noise(u*64,v*64,64,91)+.5*noise(u*128,v*128,128,92)
            r,g,b=[max(0,min(255,round(c*255))) for c in (streak,blotch,speck)]
            px.extend((b,g,r,255)) # BGRA
    return import_asset(tga("T_Grime",px),"/Game/Visual/Textures","T_Grime",masks=True)


def industrial(stone,normal,grime):
    """The shared machine, structure and megastructure material: painted metal and concrete, worn after
    the moodboard (gritty, brutalist, weathered). Distances are metres on each box's faces: the kit is
    one 1 m bevelled box scaled per instance, so local position times the instance scale gives real
    lengths (formwork lifts every 1.5 m, a grime band of a metre or two at the base, rain streaks that
    lengthen with the wall), and textures no longer stretch with the box."""
    m=material("M_IndustrialHQ");m.set_editor_property("used_with_instanced_static_meshes",True);m.set_editor_property("tangent_space_normal",False)
    local=expr(m,unreal.MaterialExpressionLocalPosition)
    world_n=expr(m,unreal.MaterialExpressionVertexNormalWS)
    n=expr(m,unreal.MaterialExpressionTransform);n.set_editor_property("transform_source_type",unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD);n.set_editor_property("transform_type",unreal.MaterialVectorCoordTransform.TRANSFORM_LOCAL);link(world_n,n)
    # The instance's scale along each axis: the world length of each instance-space unit axis (Local
    # space is the component's here, which leaves out the per-instance scale).
    axes=[]
    for v in ((1,0,0),(0,1,0),(0,0,1)):
        c=expr(m,unreal.MaterialExpressionConstant3Vector);c.set_editor_property("constant",unreal.LinearColor(v[0],v[1],v[2],0))
        t=expr(m,unreal.MaterialExpressionTransform);t.set_editor_property("transform_source_type",unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE);t.set_editor_property("transform_type",unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD);link(c,t)
        axes.append(t)
    color=vector(m,"Color",(.5,.5,.5,1));emissive=scalar(m,"Emissive",0)
    node=custom(m,{"P":local,"N":n,"NW":world_n,"AX":axes[0],"AY":axes[1],"AZ":axes[2],"Color":color,"BaseRoughness":scalar(m,"Roughness",.7),"Metal":scalar(m,"Metallic",0),"Emissive":emissive,"Wear":texture(m,"Wear",stone),"NormalTex":texture(m,"NormalTex",normal),"Grime":texture(m,"Grime",grime)},r"""
float3 n=normalize(N);
float3 S=float3(length(AX),length(AY),length(AZ));
// Metres from the box's lowest corner along its local axes, and the box's size in metres.
float3 Pm=(P+50)*S*.01, Bm=S;
float3 an=abs(n);
// Dominant-axis projection: kit faces are axis aligned (only the 2 cm bevels blend).
float2 uv=an.x>an.y&&an.x>an.z?Pm.yz:(an.y>an.z?Pm.xz:Pm.xy);
float2 gx=ddx(uv),gy=ddy(uv);
float px=max(length(gx),length(gy));        // metres per pixel
float detail=1-smoothstep(.015,.08,px);    // fine detail fades out before it can shimmer
float k=1-saturate(Emissive*.25);          // lamps and status lights stay clean
float paint=1-smoothstep(.82,.94,BaseRoughness);
float concrete=smoothstep(.86,.93,BaseRoughness)*(1-Metal);
float edge=saturate((1-max(max(an.x,an.y),an.z))*5);
float3 nw=normalize(NW);
float up=saturate(nw.z);                   // near the site its up is world +Z
float vert=1-smoothstep(.35,.7,abs(nw.z));
float h=Pm.z, top=Bm.z-Pm.z;
float across=Pm.x*an.y+Pm.y*an.x;          // horizontal distance along a vertical face
float3 wear=Texture2DSampleGrad(Wear,WearSampler,uv*.5,gx*.5,gy*.5).rgb;
float blotch=Texture2DSampleGrad(Grime,GrimeSampler,uv*.11+.37,gx*.11,gy*.11).g;
float speck=Texture2DSampleGrad(Grime,GrimeSampler,uv*.9,gx*.9,gy*.9).b;
float2 su=float2(across*.25,-h*.035), su2=float2(across*.03,-h*.004);
float fine=Texture2DSampleGrad(Grime,GrimeSampler,su,ddx(su),ddy(su)).r;
float coarse=Texture2DSampleGrad(Grime,GrimeSampler,su2+.5,ddx(su2),ddy(su2)).r;
float streak=lerp(fine,coarse,saturate(smoothstep(.03,.4,px)*.7+.3*smoothstep(4,20,Bm.z)));
// Rain staining on tall walls at the scale of the whole facade (still visible kilometres away):
// broad dark drips from the parapet down, varying along the wall.
float2 su3=float2(across*.006,-h*.0007);
float macro=Texture2DSampleGrad(Grime,GrimeSampler,su3+.21,ddx(su3),ddy(su3)).r;

float3 col=Color.rgb*lerp(1,.9+.18*wear.r,detail);
// Concrete: mottled pours and speckle.
col*=lerp(1,(.8+.34*blotch)*lerp(1,.9+.2*speck,detail),concrete);
// Chipped paint at the edges shows dark steel.
col=lerp(col,lerp(Color.rgb*1.12,float3(.16,.17,.18),paint),edge*.38);
// Rain and rust streaks down vertical faces: strongest under the top edge, longer on tall walls.
float runL=clamp(Bm.z*.4,1.2,14);
float fromTop=exp(-top/runL)*.85+.15;
float stain=vert*fromTop*smoothstep(.48,.8,streak)*smoothstep(.4,2,Bm.z)*k;
float3 rust=float3(.19,.075,.03);
col=lerp(col,lerp(col*.58,rust,paint*.85),stain*.75);
float tall=smoothstep(8,30,Bm.z)*vert*k;
col*=1-tall*(.22*smoothstep(.35,.75,macro)*(.4+.6*exp(-top/max(Bm.z*.5,1)))+.1*exp(-top/3));
// Grime and dust caked low: a band of a metre or two at the base of every box taller than trim.
float band=min(1.7,Bm.z*.55);
float g=(1-smoothstep(0,band,h))*smoothstep(.2,.8,Bm.z)*lerp(.55,1,blotch)*k;
float3 dust=float3(.33,.23,.13), mud=float3(.11,.075,.045);
// Grime: dark, warm, strongest in a splash zone a third of a metre high.
float splash=(1-smoothstep(0,.35,h))*smoothstep(.2,.8,Bm.z)*(1-up)*k;
col=lerp(col,col*.45+mud*.6,g*.85);
col=lerp(col,mud*1.3+dust*.15,splash*.55*(.6+.4*blotch));
// Dust settles on what faces up, thicker in patches.
float settle=smoothstep(.65,.95,up)*smoothstep(.15,.7,blotch*.8+.2)*k;
col=lerp(col,dust*.9,settle*.7);
// Brutalist repetition: formwork lifts every 1.5 m and panel joints every 3 m on big faces.
float lift=abs(frac(h/1.5+.5)-.5)*1.5, joint=abs(frac(across/3+.5)-.5)*3;
float seamH=(1-smoothstep(.012,.035,lift))*smoothstep(2.5,3.5,Bm.z);
float seamV=(1-smoothstep(.012,.035,joint))*smoothstep(4,6,max(Bm.x,Bm.y));
float seam=max(seamH,seamV*vert)*detail*k;
col*=1-seam*.4;
Roughness=clamp(BaseRoughness+(wear.g-.75)*.16*detail-edge*.08+stain*.12*paint+g*.08+splash*.1+settle*.35,.1,.98);
Metallic=saturate((Metal+edge*paint*.18)*(1-stain*paint*.8)*(1-settle));
float2 dn=Texture2DSampleGrad(NormalTex,NormalTexSampler,uv*.4,gx*.4,gy*.4).rg*2-1;
float3 tilt=float3(0,0,sign(frac(h/1.5+.5)-.5))*seamH*.35;
float3 d3=an.x>an.y&&an.x>an.z?float3(0,dn):(an.y>an.z?float3(dn.x,0,dn.y):float3(dn,0));
DetailNormal=normalize(n+(d3*(.05+.06*concrete)+tilt)*detail*k);
return col;
""",[("DetailNormal",unreal.CustomMaterialOutputType.CMOT_FLOAT3),("Roughness",unreal.CustomMaterialOutputType.CMOT_FLOAT1),("Metallic",unreal.CustomMaterialOutputType.CMOT_FLOAT1)])
    wn=expr(m,unreal.MaterialExpressionTransform);wn.set_editor_property("transform_source_type",unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL);wn.set_editor_property("transform_type",unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD);link(node,wn,out="DetailNormal")
    # Ray hits (Lumen hit lighting) skip the wear: there are no derivatives there, and the bounce only
    # needs a slightly grimed tint, the smooth normal and a flat roughness.
    cheap=expr(m,unreal.MaterialExpressionMultiply);link(color,cheap,"A");cheap.set_editor_property("const_b",.82)
    MEL.connect_material_property(rt_switch(m,node,cheap),"",unreal.MaterialProperty.MP_BASE_COLOR)
    MEL.connect_material_property(rt_switch(m,wn,world_n),"",unreal.MaterialProperty.MP_NORMAL)
    MEL.connect_material_property(rt_switch(m,node,scalar(m,"RayRoughness",.8),"Roughness"),"",unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.connect_material_property(node,"Metallic",unreal.MaterialProperty.MP_METALLIC)
    emit=expr(m,unreal.MaterialExpressionMultiply);link(color,emit,"A");link(emissive,emit,"B");MEL.connect_material_property(emit,"",unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.layout_material_expressions(m);MEL.recompile_material(m);ASSETS.save_loaded_asset(m)
    try:
        st=MEL.get_statistics(m)
        unreal.log("M_IndustrialHQ statistics: pixel %s, vertex %s, samplers %s"%(st.num_pixel_shader_instructions,st.num_vertex_shader_instructions,st.num_samplers))
    except Exception as e:
        unreal.log_warning("M_IndustrialHQ statistics unavailable: %s"%e)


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
# STELLAR_VISUAL_ONLY=industrial rebuilds the grime texture and the machine material only.
elif os.environ.get("STELLAR_VISUAL_ONLY")=="industrial":
    industrial(unreal.load_asset("/Game/Visual/Textures/T_Stone"),unreal.load_asset("/Game/Visual/Textures/T_Stone_N"),bake_grime())
    unreal.log("Visual assets baked: grime texture and industrial material only")
else:
    stone,stone_n=bake_surface("Stone")
    sand,sand_n=bake_surface("Sand",True)
    rocks()
    terrain(stone,stone_n,sand,sand_n)
    terrain(stone,stone_n,sand,sand_n,True)
    industrial(stone,stone_n,bake_grime())
    dust_material(stone)
    smoke_material(stone)
    unreal.log("Visual assets baked: textures, Nanite rocks, beveled kit and HQ materials")
