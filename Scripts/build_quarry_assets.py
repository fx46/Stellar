"""Deterministic fractured rock surfaces and three bedded Nanite fragments, owned by Stellar.
Only T_Quarry*, M_TerrainQuarry, M_QuarryRock and SM_Quarry_* are written.
Run with UnrealEditor-Cmd -run=pythonscript -script=<this file> -unattended -nullrhi.
"""
import math, os, random
import unreal

base = os.path.join(unreal.Paths.project_dir(), 'Scripts', 'build_visual_assets.py')
scope = {}
with open(base, encoding='utf-8') as source:
    exec(compile(source.read().split('# STELLAR_VISUAL_ONLY=smoke')[0], base, 'exec'), scope)
scope['N'] = 512
N = scope['N']
noise, hashed = scope['noise'], scope['hashed']
height = []
for y in range(N):
    for x in range(N):
        u, v = x/N, y/N
        px, py = u*4, v*4
        ix, iy = math.floor(px), math.floor(py)
        nearest = []
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                cx, cy = ix+dx, iy+dy
                sx = cx + .15 + .7*hashed(cx%4, cy%4, 311)
                sy = cy + .15 + .7*hashed(cx%4, cy%4, 317)
                nearest.append(math.hypot(px-sx, py-sy))
        nearest.sort()
        joint = math.exp(-((nearest[1]-nearest[0])/.025)**2)
        joint *= max(0.,(noise(u*8,v*8,8,127)-.52)*3)
        bed = math.sin(math.tau*(v*17 + .16*math.sin(u*math.tau*2)))
        h = .48 + .13*noise(u*8,v*8,8,73) + .045*noise(u*64,v*64,64,89)
        h += .012*noise(u*256,v*256,256,103) + .02*bed - .03*joint
        height.append(h)
packed, normal = bytearray(), bytearray()
for y in range(N):
    for x in range(N):
        h = height[y*N+x]
        dx = (height[y*N+(x+1)%N]-height[y*N+(x-1)%N])*8
        dy = (height[((y+1)%N)*N+x]-height[((y-1)%N)*N+x])*8
        length = math.sqrt(1+dx*dx+dy*dy)
        normal.extend((round((1/length*.5+.5)*255), round((-.5*dy/length+.5)*255), round((-.5*dx/length+.5)*255),255))
        value = max(0,min(255,round((.19+h*.8)*255)))
        rough = round((.76+.14*noise(x/N*16,y/N*16,16,113))*255)
        cavity = round(max(.60,min(1.,.54+h*.8))*255)
        packed.extend((cavity,rough,value,255))
stone = scope['import_asset'](scope['tga']('T_QuarryRock',packed),'/Game/Visual/Textures','T_QuarryRock',masks=True)
stone_n = scope['import_asset'](scope['tga']('T_QuarryRock_N',normal),'/Game/Visual/Textures','T_QuarryRock_N',normal=True)
sand = unreal.load_asset('/Game/Visual/Textures/T_Sand')
sand_n = unreal.load_asset('/Game/Visual/Textures/T_Sand_N')
scope['terrain'](stone,stone_n,sand,sand_n,name='M_TerrainQuarry')
scope['terrain'](stone,stone_n,sand,sand_n,True,name='M_QuarryRock')

t=(1+math.sqrt(5))/2
seed=[(-1,t,0),(1,t,0),(-1,-t,0),(1,-t,0),(0,-1,t),(0,1,t),(0,-1,-t),(0,1,-t),(t,0,-1),(t,0,1),(-t,0,-1),(-t,0,1)]
points=[tuple(x/math.sqrt(sum(q*q for q in p)) for x in p) for p in seed]
faces=[(0,11,5),(0,5,1),(0,1,7),(0,7,10),(0,10,11),(1,5,9),(5,11,4),(11,10,2),(10,7,6),(7,1,8),(3,9,4),(3,4,2),(3,2,6),(3,6,8),(3,8,9),(4,9,5),(2,4,11),(6,2,10),(8,6,7),(9,8,1)]
for level in range(4):
    edges={}; next_faces=[]
    def midpoint(a,b):
        key=tuple(sorted((a,b)))
        if key not in edges:
            p=tuple((points[a][i]+points[b][i])*.5 for i in range(3))
            length=math.sqrt(sum(q*q for q in p))
            edges[key]=len(points);points.append(tuple(q/length for q in p))
        return edges[key]
    for a,b,c in faces:
        ab,bc,ca=midpoint(a,b),midpoint(b,c),midpoint(c,a)
        next_faces.extend(((a,ab,ca),(b,bc,ab),(c,ca,bc),(ab,bc,ca)))
    faces=next_faces
for variant in range(3):
    vertices=[]
    for x,y,z in points:
        radius=48*(1+.105*math.sin(x*7+variant*1.7)*math.cos(y*6+z*4)+.035*math.sin(x*23+y*17+variant))
        # Weathered bedding: broad broken faces, rounded chips and fine real relief.
        zz=max(-13.,min(12.,z*radius*.43))
        zz+=1.35*math.sin(x*17+y*13+variant)*math.cos(y*19-z*7)
        vertices.append((x*radius,y*radius,zz))
    scope['write_obj']('SM_Quarry_Fragment%d'%variant,vertices,faces)
unreal.log('Quarry assets baked: 512px joint/grain maps, two materials, three bedded fragments')
