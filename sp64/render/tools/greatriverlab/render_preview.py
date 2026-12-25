import json, struct, os, sys, math
from PIL import Image, ImageDraw, ImageFilter
dst = os.path.join(os.environ["TEMP"], "gr_test4")
pre = os.path.join(dst, "lab")
d = json.load(open(os.path.join(dst, "dump_lab.json")))
meta = open(pre + "_meta.txt").read().split()
W, H = int(meta[0]), int(meta[1]); waterZ=float(meta[2]); ox,oy,sx,sy,sz=map(float,meta[3:8]); SX,SY=int(meta[8]),int(meta[9])
tmeta = open(pre + "_terrain_meta.txt").read().split(); cw,ch,st = int(tmeta[0]),int(tmeta[1]),int(tmeta[2]); tsx,tsy,tsz,tox,toy=map(float,tmeta[3:8])
raw = open(pre + "_terrain.bin","rb").read(); th = struct.unpack("<%dH"%(cw*ch), raw)
# bounds around main path + connector
allx=[]; ally=[]
for p in d["paths"]:
    for s in p["pts"]:
        allx.append(s[0]); ally.append(s[1])
print("paths bbox", min(allx), max(allx), min(ally), max(ally))
# focus on downstream end (last 160 units of main) plus connector
main = [p for p in d["paths"] if p["prio"]==0][0]["pts"]
conn = [p for p in d["paths"] if p["prio"]==2][0]["pts"]
junc = conn[-1]
print("junction at", junc[:2])
cx, cy = junc[0], junc[1]
half_world = 150.0
scale = 4.0  # px per world unit
imgW, imgH = int(2*half_world*scale), int(2*half_world*scale)
def w2p(x,y): return ((x-(cx-half_world))*scale, (y-(cy-half_world))*scale)
# terrain raster: sample nearest sample
px = Image.new("RGB",(imgW,imgH))
pd = px.load()
# precompute world of each sample
for py in range(imgH):
    wy = (cy-half_world) + py/scale
    r = int(round((wy + toy)/(tsy*st)))
    for pxx in range(imgW):
        wx = (cx-half_world) + pxx/scale
        c = int(round((wx + tox)/(tsx*st)))
        if 0<=c<cw and 0<=r<ch:
            z = th[r*cw+c]/255.0*tsz
        else:
            z = 12.0
        # hillshade using neighbor
        zx = th[r*cw+min(cw-1,c+1)]/255.0*tsz if 0<=r<ch else z
        zy = th[min(ch-1,r+1)*cw+c]/255.0*tsz if 0<=r<ch else z
        sh = 0.75 + (z-zx+z-zy)*3.0
        if z < waterZ+0.25:
            col = (54, 86, 84)       # deep bed
        elif z < waterZ+0.75:
            t = (z-(waterZ+0.25))/0.5
            col = (int(120+50*t), int(110+40*t), int(80+10*t))  # wet bank sand
        elif z < 11.7:
            t=(z-10.867)/0.833
            col = (int(150+30*t), int(135+35*t), int(95+10*t))  # dry bank
        else:
            t=max(0.0,min(1.0,(z-11.7)/0.6))
            col = (int(120+20*t), int(140+10*t), int(85-5*t))
        sh=max(0.45,min(1.35,sh))
        col = tuple(max(0,min(255,int(v*sh))) for v in col)
        pd[pxx,py]=col
# decals: draw tan
ov = Image.new("RGBA",(imgW,imgH),(0,0,0,0)); dd=ImageDraw.Draw(ov)
def half2f(h):
    s=(h>>15)&1; e=(h>>10)&31; f=h&1023
    if e==0: v=f*2**-24
    elif e==31: v=float('inf')
    else: v=(f+1024)*2.0**(e-25)
    return -v if s else v
for dec in d["decals"]:
    r=dec["rect"]; vs=dec["verts"]
    # need half decode? JSON already floats
    for k in range(0,len(vs),3):
        tri=[vs[k],vs[k+1],vs[k+2]]
        pts=[]
        for v in tri:
            X=r[0]+v[0]*(r[2]-r[0]); Y=r[1]+v[1]*(r[3]-r[1])
            pts.append(w2p(X,Y))
        dd.polygon(pts, fill=(214,190,140,90))
px = Image.alpha_composite(px.convert("RGBA"), ov)
# water mesh
vb = open(pre+"_mesh.bin","rb").read(); ib = open(pre+"_mesh_idx.bin","rb").read()
nv=len(vb)//32; nfi=len(ib)//4
verts=[struct.unpack_from("<8f",vb,i*32) for i in range(nv)]
idx=struct.unpack("<%dI"%nfi, ib)
wov=Image.new("RGBA",(imgW,imgH),(0,0,0,0)); wd=ImageDraw.Draw(wov)
for t in range(0,nfi,3):
    a,b,c=idx[t],idx[t+1],idx[t+2]
    pts=[w2p(verts[q][0],verts[q][1]) for q in (a,b,c)]
    wd.polygon(pts, fill=(105,165,205,205), outline=(180,220,240,160))
px = Image.alpha_composite(px, wov)
out = os.path.join(os.environ["TEMP"], "gr_imgs8"); os.makedirs(out, exist_ok=True)
px.convert("RGB").save(os.path.join(out,"lab_junction.png"))
print("saved", imgW, imgH)
