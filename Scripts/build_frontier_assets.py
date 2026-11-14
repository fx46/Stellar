"""Author reusable industrial meshes in centimetres, then import with Unreal's Nanite tools.
Only /Game/Visual/Meshes/SM_Frontier_* assets are written. No external art dependencies.
Run with UnrealEditor-Cmd -run=pythonscript -script=<this file> -unattended -nullrhi.
"""
import math, os
import unreal

# Reuse the importer and normal/OBJ writer without executing the older asset bake.
base = os.path.join(unreal.Paths.project_dir(), 'Scripts', 'build_visual_assets.py')
scope = {}
with open(base, encoding='utf-8') as source:
    exec(compile(source.read().split('\ndef expr(')[0], base, 'exec'), scope)

class Mesh:
    def __init__(self): self.v, self.f = [], []
    def quad(self,a,b,c,d):
        n=len(self.v); self.v.extend((a,b,c,d)); self.f.extend(((n,n+1,n+2),(n,n+2,n+3)))
    def box(self,center,size):
        x,y,z=center; a,b,c=(s*.5 for s in size)
        p=[(x-a,y-b,z-c),(x+a,y-b,z-c),(x+a,y+b,z-c),(x-a,y+b,z-c),
           (x-a,y-b,z+c),(x+a,y-b,z+c),(x+a,y+b,z+c),(x-a,y+b,z+c)]
        for i in ((0,3,2,1),(4,5,6,7),(0,1,5,4),(1,2,6,5),(2,3,7,6),(3,0,4,7)):
            self.quad(*(p[j] for j in i))
    def annulus(self,r0,r1,width,axis='y',segments=48):
        # Four connected strips: outside, inside and two inset sidewalls.
        def p(r,a,h):
            x,z=r*math.cos(a),r*math.sin(a)
            return (x,h,z) if axis=='y' else (x,z,h)
        for i in range(segments):
            a,b=i*math.tau/segments,(i+1)*math.tau/segments
            q=[p(r0,a,-width/2),p(r1,a,-width/2),p(r1,b,-width/2),p(r0,b,-width/2),
               p(r0,a,width/2),p(r1,a,width/2),p(r1,b,width/2),p(r0,b,width/2)]
            for face in ((0,3,2,1),(4,5,6,7),(1,2,6,5),(0,4,7,3)):
                self.quad(*(q[j] for j in face))
    def save(self,name):
        # Face-projected UVs and nonzero tangents: constant OBJ UVs corrupt imported tangent bases.
        normals=[[0.,0.,0.] for _ in self.v]
        for a,b,c in self.f:
            ab=[self.v[b][k]-self.v[a][k] for k in range(3)]
            ac=[self.v[c][k]-self.v[a][k] for k in range(3)]
            n=[ab[1]*ac[2]-ab[2]*ac[1],ab[2]*ac[0]-ab[0]*ac[2],ab[0]*ac[1]-ab[1]*ac[0]]
            for i in (a,b,c):
                for k in range(3):normals[i][k]+=n[k]
        normals=[tuple(x/(math.sqrt(sum(q*q for q in n)) or 1) for x in n) for n in normals]
        filename=os.path.join(scope['ROOT'],'SM_Frontier_'+name+'.obj')
        with open(filename,'w') as f:
            for p in self.v:f.write('v %.7f %.7f %.7f\n'%p)
            for n in normals:f.write('vn %.7f %.7f %.7f\n'%n)
            for p,n in zip(self.v,normals):
                axis=max(range(3),key=lambda k:abs(n[k]));axes=[k for k in range(3) if k!=axis]
                f.write('vt %.7f %.7f\n'%(p[axes[0]]/100,p[axes[1]]/100))
            for tri in self.f:f.write('f '+' '.join(f'{i+1}/{i+1}/{i+1}' for i in tri)+'\n')
        asset=scope['import_asset'](filename,'/Game/Visual/Meshes','SM_Frontier_'+name,mesh=True)
        unreal.log(f'Frontier {name}: {len(self.v)} vertices, {len(self.f)} triangles')
        return asset

# Axis Y, outer diameter 1 m, width 1 m. Tread has genuine shoulder and sidewall geometry.
m=Mesh(); m.annulus(30,48,76);m.annulus(34,46,100);m.annulus(29,39,103)
for i in range(40):
    a=i*math.tau/40
    # Each pad straddles the tread; gaps and shoulders remain visible.
    n=len(m.v); part=Mesh();part.box((0,0,0),(5.5,75,4.8))
    for x,y,z in part.v:
        m.v.append(((49+z)*math.cos(a)-x*math.sin(a),y,(49+z)*math.sin(a)+x*math.cos(a)))
    m.f.extend(tuple(n+j for j in t) for t in part.f)
m.save('Tire')

m=Mesh();m.annulus(29,36,65);m.annulus(6,13,90);m.annulus(.5,7,100)
for i in range(10):
    a=i*math.tau/10;part=Mesh();part.box((22,0,0),(25,15,5));n=len(m.v)
    for x,y,z in part.v: m.v.append((x*math.cos(a)-z*math.sin(a),y,x*math.sin(a)+z*math.cos(a)))
    m.f.extend(tuple(n+j for j in t) for t in part.f)
m.save('Wheel')

# An actual I-section in Z, one metre long, matching BeamBetween's local frame.
m=Mesh();m.box((0,0,0),(16,74,100));m.box((0,-43,0),(100,14,100));m.box((0,43,0),(100,14,100));m.save('Beam')

# A single metre-square deck tile with visible open grating; instanced, no per-bar components.
m=Mesh()
for y in (-47,47): m.box((0,y,0),(100,6,100))
for x in range(-45,46,9): m.box((x,0,0),(3,88,100))
for y in (-28,0,28): m.box((0,y,15),(88,2,70))
m.save('Grating')

m=Mesh();m.box((0,0,0),(92,100,45));m.box((0,0,30),(22,98,40));m.box((0,-35,-30),(30,15,30));m.box((0,35,-30),(30,15,30));m.save('Tread')

# The cutter: a tapered drum with twin continuous helical flights, not a cone with scattered boxes.
m=Mesh();segments=96
for i in range(segments):
    a,b=i*math.tau/segments,(i+1)*math.tau/segments
    def p(r,t,z): return(r*math.cos(t),r*math.sin(t),z)
    m.quad(p(34,a,-50),p(34,b,-50),p(9,b,50),p(9,a,50))
m.annulus(29,39,8,'z');m.annulus(4,10,100,'z')
for flight in (0,math.pi):
    for i in range(120):
        t0,t1=i/120,(i+1)/120
        a,b=flight+t0*math.tau*2.3,flight+t1*math.tau*2.3
        r0,r1=49-30*t0,49-30*t1
        # Squared lip with thickness: highlights describe the spiral even in a silhouette.
        q=[p(r0,a,-48+96*t0),p(r1,b,-48+96*t1),p(r1-10,b,-48+96*t1),p(r0-10,a,-48+96*t0)]
        m.quad(*q);m.quad(*[(x,y,z-2) for x,y,z in reversed(q)])
        m.quad(q[0],q[1],(q[1][0],q[1][1],q[1][2]-2),(q[0][0],q[0][1],q[0][2]-2))
m.save('Cutter')
unreal.log('Frontier industrial kit baked successfully')
