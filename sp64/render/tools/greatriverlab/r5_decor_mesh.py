"""Offline only. Run from MPDLL with Python 3.12, numpy, shapely 2, triangle and Pillow."""
import json, math, struct, sys
from pathlib import Path
from collections import Counter
import numpy as np
import shapely as sh
from shapely.geometry import Polygon, LineString, Point, box
import triangle
from PIL import Image, ImageDraw, ImageFont

root=Path("BuildTemp/RiverScene")
run=Path(sys.argv[1]) if len(sys.argv)>1 else root/"stage3-tints/replay/mode1"
out=root/"stage4-willow"
out.mkdir(exist_ok=True)
s=json.loads((run/"river-snapshot-latest.json").read_text())
raw=(run/"river-snapshot-latest.mesh").read_bytes()
tag,vb,ib=struct.unpack_from("<III",raw)
assert tag==s["tag"] and len(raw)==12+vb+ib
v=np.frombuffer(raw,"<f4",vb//4,12).reshape(-1,8)[:,:3].astype(float)
f=np.frombuffer(raw,"<u4",ib//4,12+vb).reshape(-1,3)
base=int((run/"river-meta.txt").read_text().split()[0])
tri=v[f]
faces=sh.polygons(tri[:,:,:2])
idx=sh.STRtree(faces)
terrain=np.memmap(run/"river-terrain-final.bin","<u2","r",shape=(s["samplesY"],s["samplesX"]))
def height(xy):
    c=np.rint((xy+[s["ox"],s["oy"]])/[s["sx"],s["sy"]]).astype(int)
    return terrain[c[:,1],c[:,0]]*(s["sz"]/256)
land=np.array(s["bankTerrain"])
def tile(xy):
    y=round((xy[1]+s["oy"])/(64*s["sy"])-2)
    x=round((xy[0]+s["ox"])/64-.5-.5*(y%2))%s["mapW"]
    return x,y
def record(q):
    x,y=tile(q)
    return land[y*s["mapW"]+x]

# Bank coordinates: positive x downstream, positive y inland, last column radius.
def outline(k):
    if k==1:return None  # Construct from the captured bank at the selected site.
    controls=[
        [(5,-5,4),(0,0,3.2),(-7,5,2.3),(-16,6,2),(-20,11,1.8),
         (-17,18,1.55),(-20,22,1.4),(-31,23,1.15),(-36,28,.95),
         (-35,34,.7),(-39,39,.42),(-44,41,.12)],
        None,
        [(7,-6,3),(0,0,2.5),(-3,7,2.3),(-9,12,3.3),(-18,14,3.75),
         (-27,13,2.65),(-34,10,1.55),(-40,10,.85),(-44,12,.22)]
    ]
    c=np.array(controls[k])
    for _ in range(3):
        a,b=c[:-1],c[1:]
        c=np.vstack([c[0],np.stack([.75*a+.25*b,.25*a+.75*b],1).reshape(-1,3),c[-1]])
    p,r=c[:,:2],c[:,2]
    t=np.gradient(p,axis=0)
    n=np.c_[-t[:,1],t[:,0]]/np.linalg.norm(t,axis=1)[:,None]
    return Polygon(np.vstack((p+n*r[:,None],(p-n*r[:,None])[::-1]))).simplify(.08)

R=49
def willow(water,mouth,t,n):
    # Sample the bank at transverse sections in downstream order.
    x=np.linspace(-41,37,79)
    bank=[]
    for a in mouth+x[:,None]*t:
        hit=LineString([a-15*n,a+25*n]).intersection(water.boundary)
        if hit.geom_type!='Point' or hit.is_empty:return None
        bank.append((np.array(hit.coords[0])-a)@n)
    u=(x+32)/58
    width=9.6*np.maximum(0,6.75*u*(1-u)**2)**.68
    inner=bank+width
    inner+=np.minimum(0,np.minimum(u,1-u))*45
    outer=inner+3.7+.55*np.sin(9*u)+1.7*np.exp(-((u-.05)/.21)**2)
    def smooth(y,sigma):
        weights=np.exp(-.5*((x[:,None]-x)/sigma)**2)
        return (weights@y)/weights.sum(1)
    inner=.4*inner+.6*smooth(inner,4)
    outer=smooth(outer,6)+.5
    outer=smooth(np.minimum(outer,np.array(bank)+np.minimum(x+41,37-x)*.92-2.5),3)
    def points(y):return mouth+x[:,None]*t+y[:,None]*n
    return Polygon(np.vstack([points(inner),points(outer)[::-1]])).simplify(.09)

def candidates():
    for pi,path in enumerate(s["paths"]):
        if path["prio"]: continue
        a=np.array(path["pts"])
        if abs(a[-1,3]-s["waterZ"])>.25 or a[0,3]<=a[-1,3]:continue
        line=LineString(a[:,:2])
        for d in range(55,int(line.length)-54,12):
            p=np.array(line.interpolate(d).coords[0])
            t=np.array(line.interpolate(d+4).coords[0])-line.interpolate(d-4).coords[0]
            t/=np.linalg.norm(t)
            for side in [-1,1]:
                n=side*np.array([-t[1],t[0]])
                ids=idx.query(Point(p).buffer(47),predicate="intersects")
                if not len(ids) or f[ids].max()>=base or np.ptp(tri[ids,:,2])>.002: continue
                z=tri[ids[0],0,2]
                water=sh.union_all(faces[ids],grid_size=.001).intersection(box(*(p-34),*(p+34)))
                if water.geom_type!='Polygon' or water.interiors or not water.contains(Point(p)):continue
                edge=LineString([p,p+23*n]).intersection(water.boundary)
                if edge.geom_type!='Point' or edge.is_empty or edge.distance(Point(p))<9:continue
                o=np.array(edge.coords[0])
                yield pi,d,side,o,t,n,z,water,line

def choose(k,shape,sites,placed):
    best=None
    for pi,d,side,o,t,n,z,water,line in sites:
        if any(np.linalg.norm(o-q)<190 for q in placed):continue
        # Clip in a common local window, avoiding stock connections and map seams.
        mouth=o
        o=mouth+((-17*t+8*n) if k==0 else (-17*t if k==2 else 0))
        win=box(*(o-R),*(o+R))
        if not win.within(box(*(np.array(line.interpolate(d).coords[0])-34),*(np.array(line.interpolate(d).coords[0])+34))):
            # Requery the whole display window when the bank is off centre.
            ids=idx.query(win,predicate='intersects')
            if f[ids].max()>=base or np.max(abs(tri[ids,:,2]-z))>.002:continue
            water=sh.union_all(faces[ids],grid_size=.001).intersection(win)
        if water.geom_type!='Polygon' or water.interiors:continue
        # Skip windows with hairline slits in the captured main river.
        if water.length - water.buffer(.04).length > 2:continue
        if k==1:
            part=willow(water,mouth,t,n)
            if part is None or not part.is_valid:continue
        else:
            part=Polygon(np.array(shape.exterior.coords)@np.stack([t,n])+mouth)
        add=part.difference(water)
        if add.geom_type!='Polygon' or add.is_empty or not win.contains(add):continue
        total=water.union(part)
        if total.geom_type!='Polygon' or len(total.interiors)!=int(k==1):continue
        ports=sh.line_merge(water.boundary.intersection(part))
        mouths=list(sh.get_parts(ports))
        if len(mouths)!=1+(k==1) or min(m.length for m in mouths)<2:continue
        clearance=add.distance(line)
        if clearance<8:continue
        pts=np.array(add.exterior.coords)
        records=np.array([record(q) for q in pts])
        if np.any(records[:,1]!=2) or np.any(records[:,2]==0):continue
        h=height(pts)
        if h.max()>z+4 or h.min()<s['waterZ']:continue
        island=0
        if k==1:
            island=Polygon(total.interiors[0])
            if island.area<58 or height(np.array([island.representative_point().coords[0]]))[0]<z+.08:continue
            island=island.area
        score=clearance*.05-np.std(h)-.3*(records[:,0]>=2).mean()+island*.001
        if best is None or score>best[0]:
            best=score,o,z,water,add,total,dict(path=pi,station=d,side=side,tile=tile(mouth),ports=len(mouths),
                centerline_clearance=round(clearance,2),island_area=round(island,2),score=round(score,3))
    if best is None: raise RuntimeError('no valid site for '+str(k))
    return best

sites=list(candidates())
print('sites',len(sites))
placed=[]
chosen={}
for k in [1,0,2]:
    sample=[q for q in sites if q[:3]==(3,223,-1)] if k==1 else sites
    chosen[k]=choose(k,outline(k),sample,placed)
    placed.append(chosen[k][1])
    print(chosen[k][-1])
names=['tributary','side_channel','backwater']
titles=['小支流','分汊与河心洲','回水湾']
def mesh(k):
    _,o,z,water,add,total,meta=chosen[k]
    # Node all constraints together so the old water boundary is shared at each mouth.
    frame=box(*(o-R),*(o+R))
    lines=sh.union_all([frame.boundary,water.boundary,total.boundary],grid_size=.001)
    nodes={}
    edges=set()
    for piece in sh.get_parts(lines):
        ids=[nodes.setdefault(q,len(nodes)) for q in piece.coords]
        edges.update(tuple(sorted(ab)) for ab in zip(ids,ids[1:]) if ab[0]!=ab[1])
    result=triangle.triangulate(dict(vertices=list(nodes),segments=sorted(edges)),'pqa3Q')
    xy,faces=result['vertices'],result['triangles']
    centers=xy[faces].mean(1)
    wet=sh.contains_xy(total,*centers.T)
    main=sh.contains_xy(water,*centers.T)
    assert not (main & ~wet).any()
    new=wet & ~main
    def check(mask,area):
        a,b,c=xy[faces[mask]].transpose(1,0,2)
        signed=((b-a)[:,0]*(c-a)[:,1]-(b-a)[:,1]*(c-a)[:,0])/2
        assert signed.min()>0 and abs(signed.sum()-area)<.1
        return Counter(tuple(sorted((i,j))) for t in faces[mask] for i,j in zip(t,np.roll(t,-1)))
    old_edges=check(main,water.area)
    extra_edges=check(new,add.area)
    shared=old_edges.keys() & extra_edges.keys()
    assert shared and max(check(wet,total.area).values())==2
    seams=sh.line_merge(sh.MultiLineString([xy[list(e)] for e in shared]))
    assert len(sh.get_parts(seams))==meta['ports']
    # Local trial carve only; leave original land outside a 2.4-unit shoulder.
    h=height(xy)
    depth=sh.distance(sh.points(xy),total.boundary)
    inside=sh.contains_xy(total,*xy.T)
    bed=np.where(inside,np.minimum(h,z-.13-.65*np.minimum(1,depth/2)),h)
    near=sh.distance(sh.points(xy),add)
    shoulder=np.clip(near/2.4,0,1)
    bed=np.where(inside,bed,np.minimum(h,z-.13)*(1-shoulder)+h*shoulder)
    bed[faces[wet]]=np.minimum(bed[faces[wet]],z-.13)
    assert bed[faces[wet]].max()<z
    if k==1:
        dry=sh.contains_xy(Polygon(total.interiors[0]),*xy.T) & (bed>z)
        assert dry.sum()>5
    meta.update(shared_edges=len(shared),new_faces=int(new.sum()),water_faces=int(wet.sum()),
                extra_area=round(add.area,2),origin=[*o,z],terrain_faces=len(faces))
    stem=names[k]
    with (out/(stem+'.obj')).open('w') as file:
        file.write('mtllib river.mtl\n')
        for heights in [bed,np.full(len(xy),z)]:
            for (x,y),h0 in zip(xy-o,heights-z):
                file.write(f'v {x:.7f} {h0:.7f} {-y:.7f}\n')
        for label,ids in [('terrain',faces),('main',faces[main]+len(xy)),('extra',faces[new]+len(xy))]:
            file.write('g '+label+'\nusemtl '+label+'\n')
            for a,b,c in ids+1:file.write(f'f {a} {b} {c}\n')
    im=Image.new('RGB',(1160,1340),'#10232e')
    draw=ImageDraw.Draw(im)
    pix=np.rint((xy-o)*[11.24,-11.24]+[580,740]).astype(int)
    for i,t in enumerate(faces):
        points=[tuple(q) for q in pix[t]]
        if wet[i]:
            draw.polygon(points,fill='#47ceb8' if new[i] else '#286289',outline='#16445a')
        else:
            shade=int(np.clip((bed[t].mean()-z)*14,0,55))
            draw.polygon(points,fill=(124+shade,124+shade,91+shade))
    for e in shared: draw.line([tuple(q) for q in pix[list(e)]],fill='#ffe891',width=5)
    path=LineString(np.array(s['paths'][meta['path']]['pts'])[:,:2])
    d=meta['station']
    a,b=[(np.array(path.interpolate(i).coords[0])-o)*[11.24,-11.24]+[580,740] for i in (d-6,d+6)]
    u=(b-a)/np.linalg.norm(b-a)
    w=np.array([-u[1],u[0]])
    draw.line([tuple(a),tuple(b)],fill='white',width=4)
    draw.polygon([tuple(b),tuple(b-21*u+9*w),tuple(b-21*u-9*w)],fill='white')
    for geom in [total.exterior,*total.interiors]:
        draw.line([tuple(q) for q in (np.array(geom.coords)-o)*[11.24,-11.24]+[580,740]],fill='#f0f8ee',width=3)
    draw.text((30,16),f'0{k+1}   '+titles[k],font=ImageFont.truetype('C:/Windows/Fonts/msyhbd.ttc',58),fill='white')
    draw.text((32,102),'地块 %d, %d     ·     %d 个开口     ·     %d 个新增三角形'%(*meta['tile'],meta['ports'],meta['new_faces']),font=ImageFont.truetype('C:/Windows/Fonts/msyh.ttc',31),fill='#b5d7df')
    draw.line((54,1254,166,1254),fill='white',width=6)
    draw.text((55,1196),'10',font=ImageFont.truetype('C:/Windows/Fonts/msyhbd.ttc',38),fill='white')
    im.save(out/('scene_%d_%d_decor.png'%tuple(meta['tile'])))
    return im
(out/'river.mtl').write_text('newmtl terrain\nKd .56 .53 .36\nnewmtl main\nKd .09 .34 .54\nnewmtl extra\nKd .14 .75 .64\n')
sheet=Image.new('RGB',(3480,1450),'#10232e')
for i in range(3): sheet.paste(mesh(i),(i*1160,0))
ImageDraw.Draw(sheet).text((34,1355),'离线网格   /   蓝色 主河      青色 新增水面      金色 共用接边      白色 水面外缘       ·       同比例，单位为世界单位',font=ImageFont.truetype('C:/Windows/Fonts/msyh.ttc',42),fill='#e1f2f4')
sheet.resize((1740,725),Image.LANCZOS).save(out/'overview.png')
(out/'summary.json').write_text(json.dumps({names[i]:chosen[i][-1] for i in range(3)},indent=2,default=float))
