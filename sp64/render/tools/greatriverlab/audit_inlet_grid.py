"""Offline CPU audit of matching river mesh and post-carve samples."""
import json,sys
from pathlib import Path
import numpy as np
root=Path(sys.argv[1])
def file(s):return root/('river-snapshot-latest.'+s)
d=json.loads(file('json').read_bytes())
with file('mesh').open('rb') as f:
 tag,n,m=map(int,np.fromfile(f,'<u4',3))
 assert tag==d['meshTag'] and not n%32 and not m%12
 v=np.fromfile(f,'<f4',n//4).reshape(-1,8)
 ids=np.fromfile(f,'<u4',m//4).reshape(-1,3)
 assert ids.size*4==m and ids.max()<len(v) and np.isfinite(v).all()
t=v[ids,:3].astype(float)
h=np.fromfile(file('post.bin'),'<u2').reshape(-1,d['samplesX']//d['stride'])
assert len(h)*d['stride']==d['samplesY']
lo=t.min(1);hi=t.max(1)
def check(x,y,verbose=True):
 near=(lo[:,0]<x+18)&(hi[:,0]>x-18)&(lo[:,1]<y+18)&(hi[:,1]>y-18)
 j,i=np.mgrid[-11:12,-11:12]
 i+=round((x+d['ox'])/(d['sx']*d['stride']))
 j+=round((y+d['oy'])/(d['sy']*d['stride']))
 X=i*d['sx']*d['stride']-d['ox']; Y=j*d['sy']*d['stride']-d['oy']
 z=np.zeros_like(X);hits=np.zeros_like(X)
 for a,b,c in t[near]:
  b=b-a;c=c-a;det=b[0]*c[1]-b[1]*c[0]
  if abs(det)<1e-7:continue
  u=((X-a[0])*c[1]-(Y-a[1])*c[0])/det
  w=((Y-a[1])*b[0]-(X-a[0])*b[1])/det
  inside=(u>=-1e-6)&(w>=-1e-6)&(u+w<=1.000001)
  hits+=(u>1e-6)&(w>1e-6)&(u+w<.999999)
  z=np.maximum(z,np.where(inside,a[2]+u*b[2]+w*c[2],0))
 use=(z>0)&((X-x)**2+(Y-y)**2<16**2)
 gap=(z-(h[j,i%h.shape[1]]>>8)*d['sz'])[use]
 if verbose and gap.size:print(round(x),round(y),len(gap),sum(gap<=0),sum(hits[use]>1),round(gap.min(),3))

 return use,hits[use],gap
# Candidate geometry only. Subtract the receiving surface in XY from each
# feeder face. Keep the original Z interpolation and never edit the snapshot.
def area(p):
 a=p[1:-1]-p[0];b=p[2:]-p[0]
 return .5*np.sum(a[:,0]*b[:,1]-a[:,1]*b[:,0])
def subtract(face,clip):
 parts=[]
 sign=np.sign(area(clip))
 if not sign:return [face]
 for a,b in zip(clip,clip[[1,2,0]]):
  e=b-a
  q=face-a
  dist=sign*(e[0]*q[:,1]-e[1]*q[:,0])
  if max(dist)<=1e-9:return parts+[face]
  if min(dist)>=-1e-9:continue
  outside=[];inside=[]
  for k,u in enumerate(dist):
   w=dist[k-1]
   if (u<0)!=(w<0):
    point=face[k-1]+w/(w-u)*(face[k]-face[k-1])
    outside.append(point);inside.append(point)
   (outside if u<0 else inside).append(face[k])
  parts.append(np.array(outside));face=np.array(inside)
 return parts
def trim(faces,receiver):
 lower=receiver.min(1);upper=receiver.max(1)
 for f in faces:
  around=((lower[:,:2]<f.max(0)[:2])&(upper[:,:2]>f.min(0)[:2])).all(1)
  pieces=[f]
  for clip in receiver[around]:
   pieces=[s for p in pieces for s in subtract(p,clip) if abs(area(s))>1e-8]
   if not pieces:break
  for p in pieces:
   for k in range(1,len(p)-1):
    tri=p[[0,k,k+1]]
    if abs(area(tri))>1e-8:
     assert area(tri)*area(f)>0
     yield tri
def false_banks(faces,center):
 # Reproduce the atlas exact-edge test, then probe both sides for water.
 from collections import Counter
 edges=Counter(tuple(sorted((tuple(a),tuple(b)))) for tri in faces[:,:,:2]
               for a,b in zip(tri,tri[[1,2,0]]))
 a=faces[:,0,:2];b=faces[:,1,:2]-a;c=faces[:,2,:2]-a
 def cross(u,v):return u[:,0]*v[:,1]-u[:,1]*v[:,0]
 det=cross(b,c)
 def wet(p):
  u=cross(p-a,c)*np.sign(det);w=cross(b,p-a)*np.sign(det)
  return ((np.abs(det)>1e-8)&(u>=0)&(w>=0)&(u+w<=abs(det))).any()
 count=0
 for (j,k),n in edges.items():
  if n!=1:continue
  mid=np.mean([j,k],0);edge=np.subtract(k,j)
  length=np.linalg.norm(edge)
  if length<.1 or np.linalg.norm(mid-center)>18:continue
  offset=np.array([-edge[1],edge[0]])*.01/length
  if wet(mid+offset) and wet(mid-offset):count+=1
 return count

def audit():
 global t,lo,hi
 print('x y covered exposed overlaps minDepth')
 branches=[];start=0
 for p in d['paths']:
  end=start+6*(len(p['pts'])-1)
  if p['prio']==2:
   branches.append((start,end))
   for a in (p['pts'][0],p['pts'][-1]):check(*a[:2])
  start=end
 # Restrict replay to fully identified ribbon triangles. Long main-stem
 # faces split by the renderer are identified by the extent of the
 # surveyed main channel around each branch.
 saved=t
 for first,last in branches:
  selected=((ids>=first)&(ids<last)).all(1)
  if not selected.any():continue
  f=saved[selected]
  region=((saved.min(1)[:,:2]<=f.max((0,1))[:2])&(saved.max(1)[:,:2]>=f.min((0,1))[:2])).all(1)
  # Exclude the stock connection at the upstream end. Only sample the
  # receiving channel inside its surveyed cross sections.
  def in_stem(point):
   for p in d['paths']:
    if p['prio']!=0:continue
    row=np.asarray(p['pts'])
    delta=point[:2]-row[:,:2]
    j=np.argmin((delta**2).sum(1))
    dx,dy=delta[j]
    if np.hypot(dx,dy)<max(row[j,8:10])+8:return True
   return False
  receiver=np.array([a for a in saved[region&~selected] if in_stem(a.mean(0))])
  if not len(receiver):continue
  result=list(trim(f,receiver))
  measure=lambda faces:sum(abs(area(a)) for a in faces)
  removed=measure(f)-measure(result)
  residual=measure(result)-measure(trim(result,receiver))
  print('branch',first,'overlap area',round(removed,4),'residual',round(residual,6))
  assert abs(residual)<1e-5
  stations=f[::6].mean(1)
  before=[check(*pt[:2],False) for pt in stations]
  if removed<=.001:
   pt=f[-1].mean(0)[:2]
   near=(lo[:,0]<pt[0]+30)&(hi[:,0]>pt[0]-30)&(lo[:,1]<pt[1]+30)&(hi[:,1]>pt[1]-30)
   # Restore parent faces only when all generated child indices match.
   groups=[];skip=set()
   for row in ids[near]:
    base=int(row[0])
    children=ids[(ids>=base).all(1)&(ids<base+7).all(1)]-base
    if children.tolist() in (
     [[0,1,2],[1,3,4],[1,4,2],[3,5,6],[3,6,4]],
     [[0,1,6],[1,3,6],[3,5,6]],[[0,5,2],[2,5,4],[4,5,6]]):
     groups.append(v[[base,base+5,base+6],:3])
     skip.update(range(base,base+7))
   clean=np.concatenate([t[near&~np.isin(ids,list(skip)).any(1)],np.asarray(groups).reshape(-1,3,3)])
   assert abs(measure(clean)-measure(t[near]))<.05
   print('false interior bank edges',false_banks(t[near],pt),'after restoring',len(groups),'faces',false_banks(clean,pt))
   for mask,hits,gap in before:
    assert not (hits>1).any() and (gap>0).all()
  if removed>.001:
   t=np.concatenate((saved[~selected],np.asarray(result).reshape(-1,3,3)))
   lo=t.min(1);hi=t.max(1)
   for pt,(mask,old,depth) in zip(stations,before):
    use,hits,gap=check(*pt[:2],False)
    assert np.array_equal(mask,use), 'coverage changed'
    assert not (hits>1).any(), 'remaining overlap'
    assert (gap>0).all(), 'exposed terrain'
   print(len(stations),'windows passed, max overlapping samples before',
         max(int(sum(old>1)) for mask,old,depth in before),'after 0')
   t=saved;lo=t.min(1);hi=t.max(1)
if __name__=='__main__':audit()
