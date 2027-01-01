"""Original raised crop beds. Generate BR2 + DDS inputs for the normal GR2 conversion."""
import numpy as np
from pathlib import Path
import sys, struct, subprocess
out=Path(sys.argv[1])
art=out/'Art'
art.mkdir(exist_ok=True,parents=True)
rng=np.random.default_rng(4853)
n=512
v,u=(np.indices((n,n))+.5)/n
def texture(name,rgb,alpha):
    rgba=np.empty((n,n,4),dtype=np.uint8)
    rgba[:,:,:3]=np.clip(rgb[:,:,::-1],0,255)
    rgba[:,:,3]=np.clip(alpha,0,255)
    f=out/(name+'.tga')
    f.write_bytes(struct.pack('<BBBHHBHHHHBB',0,0,2,0,0,0,0,0,n,n,32,40)+rgba.tobytes())
    subprocess.run([sys.argv[2],'-nologo','-y','-f','BC3_UNORM','-m','0','-o',str(art),str(f)],check=True)
def grain(size):
    a=rng.standard_normal((size,size))
    i,j=u*size,v*size
    x,y=i.astype(int),j.astype(int)
    return sum(a[(x+k)%size,(y+l)%size]*(1-abs(i-x-k))*(1-abs(j-y-l)) for k in (0,1) for l in (0,1))
d=np.minimum.reduce([u,v,1-u,1-v])
noise=grain(100)*.12+grain(39)*.1+grain(9)*.105+grain(512)*.085
g=np.clip((d-.055+grain(33)*.006)*110,0,1)
soil=np.where((d<.05)[:,:,None],np.array([174,137,86]),np.array([89,61,36]))
soil=soil*(1+noise)[:,:,None]
texture('sp_aq_loam_d',soil,255*np.clip((d+grain(36)*.008)*45,0,1))
h=110+noise*65+56*(d<.045)
texture('sp_aq_loam_h',np.repeat(h[:,:,None],3,2),255)
verts=[];faces=[]
for row in range(7):
    x=(row-3)*1.44
    start=len(verts)
    for j in range(6):
        y=-6.42+j*2.568
        for a,z,nx in [(-.63,-.48,-.8),(-.32,.86,-.37),(.32,.88,.37),(.63,-.48,.8)]:
            verts.append((x+a,y,z+rng.uniform(-.14,.14),nx,0,(1-nx*nx)**.5,.5+(x+a)/12,.5-y/15))
    for j in range(5):
        for a in range(3):
            k=start+j*4+a
            faces.extend([(k,k+1,k+5),(k,k+5,k+4)])
    for t in (start,start+20):
        faces.extend([(t,t+1,t+2),(t,t+2,t+3)] if t==start else [(t,t+2,t+1),(t,t+3,t+2)])
for i,col in enumerate([(208,156,55),(127,157,48),(181,177,65)]):
    name='sp_aq_crop'+str(i)
    band=(u-.5)/.12+grain(28)*.04
    center=np.abs(band-np.round(band))
    tips=np.maximum(0,grain(105)+.6*grain(202))
    light=.65+.38*np.cos(center*3.35)+noise+.23*tips
    rgb=np.array(col)*light[:,:,None]+np.maximum(tips-.55,0)[:,:,None]*[24,25,12]
    texture(name+'_d',rgb,255)
    (out/(name+'.txt')).write_text('Box02|BuildingShader|'+name+'|'+name+'_d.dds|sp_aq_soil_s.dds\n')
    with (out/(name+'.br2')).open('w') as f:
        f.write('// Raised furrows\nskeleton\n0 "Box02" -1 0 0 0 0 0 0 1 1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1\nmeshes: 1\nmesh:"Box02"\nvertices\n')
        for p in verts:f.write(' '.join('%.7f'%x for x in p)+' 0 0 0 0 255 0 0 0 1 0 0 0 1 0\n')
        f.write('triangles\n')
        for t in faces:f.write('%d %d %d\n'%t)
        f.write('end\n')
texture('sp_aq_soil_s',np.full((n,n,3),6),0)

