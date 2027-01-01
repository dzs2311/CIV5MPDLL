from pathlib import Path
import numpy as np,sys
from PIL import Image, ImageDraw
root=Path("BuildTemp/R81")
root.mkdir(exist_ok=True)
if "prep" in sys.argv:
    data=Path("BuildTemp/GridCheck/out.dat").read_bytes()
    n=int.from_bytes(data[:4],"little")
    v=np.frombuffer(data,"<f4",n//4,4).reshape(-1,8)
    t=np.frombuffer(data,"<u4",offset=n+4).reshape(-1,3)
    for i,c in enumerate([(-1148,500),(-1098,505)]):
        sel=(abs(v[:,:2]-c)<[88,72]).all(1)
        mesh=v[t[sel[t].all(1)]]
        print(mesh.shape)
        mesh.tofile(root/f"{i}.bin")
        # Synthetic scene and a reflected tree line along the far bank.
        from scipy.ndimage import distance_transform_edt, gaussian_filter
        mask=Image.new("L",(512,384))
        pen=ImageDraw.Draw(mask)
        for tri in mesh:
            xy=(tri[:,:2]-c)*[512/104,-384/78]+[256,192]
            pen.polygon([tuple(pt) for pt in xy],fill=1)
        wet=np.asarray(mask)>0
        dist=distance_transform_edt(wet)
        rng=np.random.default_rng(810+i)
        def texture(sigma):
            n=gaussian_filter(rng.normal(size=wet.shape),sigma)
            return n/n.std()
        n=texture(9)*.13+texture(1)*.085+texture(.25)*.05
        bank=np.where(wet[:,:,None],[.091,.143,.124],[.145,.18,.065])
        shore=distance_transform_edt(~wet)
        bank[(shore>0)&(shore<7)]=[.31,.27,.168]
        bank*=np.clip(1+n,.4,1.45)[:,:,None]
        scene=np.ones((384,512,4),dtype="u1")*255
        scene[:,:,:3]=np.clip(bank*255,0,255)
        scene.tofile(root/f"bank{i}")
        y,x=np.indices(wet.shape)
        trees=np.zeros_like(scene)
        offset=y-wet.argmax(axis=0)
        # Uneven canopy heights, with breaks between groups of trees.
        canopy=texture(5)*.12+texture(1)*.055
        crown=np.zeros_like(wet)
        for cx in (93,116,131,164,179,211,230,260,273,286,329,350,363,417,428):
            height=rng.integers(29,61)
            crown|=((x-cx)/rng.uniform(9,21))**2+((offset-height*.55)/(height*.55))**2<1+canopy
        foliage=(offset>0)&crown&wet
        mirror=2*wet.argmax(axis=0)-y
        land=crown[np.clip(mirror,0,383),x] & (mirror<384) & ~wet & (offset<0) & wet.any(axis=0)
        scene[land,:3]=np.clip((1+n[land,None]+canopy[land,None])*[17,28,6],0,255)
        scene.tofile(root/f"bank{i}")
        trees[foliage,:3]=np.clip((1+n[foliage,None])*[10,19,6],0,255)
        trees[foliage,3]=242
        trees.tofile(root/f"trees{i}")
    rng=np.random.default_rng(81)
    y,x=np.meshgrid(np.fft.fftfreq(256),np.fft.fftfreq(256))
    for i,k in enumerate([.035,.083]):
        z=np.fft.ifft2(np.fft.fft2(rng.normal(size=x.shape))*np.exp(-(x*x+y*y)/k**2)).real
        a,b=np.gradient(z)
        np.clip(np.stack([a/a.std(),b/b.std(),x*0,y*0],2)*26+128,0,255).astype('u1').tofile(root/f"wave{i}")
    np.fromfile("BuildTemp/GridR78/alpha.raw","u1").repeat(4).tofile(root/"alpha")
    # Synthetic bridge silhouette in reflection-target space.
    probe=Image.new("RGBA",(512,384))
    pen=ImageDraw.Draw(probe)
    for x0 in range(90,440,71):
        pen.rectangle((x0,133,x0+8,212),fill=(17,11,6,255))
        pen.line((x0,161,x0+34,192,x0+71,161),fill=(33,19,9,255),width=4)
    pen.rectangle((51,187,471,201),fill=(24,14,7,255))
    pen.line((51,201,471,201),fill=(117,74,32,255),width=3)
    np.asarray(probe).tofile(root/"probe")
    sys.exit()
def check(base, candidate):
    diff=candidate.astype(int)-base
    assert diff.min()>=0 and diff.max()<=16
    assert not ((base==0)&(candidate>0)).any()
out=Image.new("RGB",(1558,822),"#19252a")
draw=ImageDraw.Draw(out)
for j in range(3):
    draw.text((10+518*j,10),["R79   /   baseline","R81g   /   water","R81g   /   synthetic reflection test"][j],fill="white",font_size=18)
    for i in range(2):
        z=np.fromfile(root/f"{i}{j}.raw","u1").reshape(384,512,4)
        if j:
            base=np.fromfile(root/f"{i}0.raw","u1").reshape(z.shape)[:,:,3]
            check(base,z[:,:,3])
        if j==2:
            ref=np.fromfile(root/f"{i}1.raw","u1").reshape(z.shape)
            delta=(z!=ref).any(2)
            assert delta.sum()>100 and not delta[:100].any() and not delta[245:].any()
            print("reflection pixels",delta.sum())
        a=z[:,:,3:]/255
        print(i,j,a.mean(),a.max())
        assert a.max()>.2
        col=z[:,:,:3]/255*a+[.22,.204,.124]*(1-a)
        out.paste(Image.fromarray((col**.4545*255).astype("u1")),(6+518*j,42+i*390))
out.save(root/"compare.png")


# Check both flow phase wraps at equal intervals.
for i in range(2):
    for k in (1,4):
        frames=[]
        for n in range(k,k+3):
            variants=[np.fromfile(root/f"{i}{j}-{n}.raw","u1").reshape(384,512,4) for j in range(3)]
            for v in variants[1:]:
                check(variants[0][:,:,3],v[:,:,3])
            frames.append(variants[2][:,:,:3].astype(float))
        diffs=np.abs(np.diff(frames,axis=0)).mean(axis=(1,2,3))
        print("phase",i,k,diffs)
        assert diffs.min()>0 and diffs.max()/diffs.min()<1.4
if all((root/f"d{i}.raw").exists() for i in range(2)):
    draw.rectangle((0,0,521,821),fill="#19252a")
    draw.text((10,10),"R81d   /   previous",fill="white",font_size=18)
    for i in range(2):
        prev=np.fromfile(root/f"d{i}.raw","u1").reshape(384,512,4)/255
        a=prev[:,:,3:]
        col=prev[:,:,:3]*a+[.22,.204,.124]*(1-a)
        out.paste(Image.fromarray((col**.4545*255).astype("u1")),(6,42+i*390))
    out.save(root/"iteration.png")
def raw(name):
    return np.fromfile(root/name,"u1").reshape(384,512,4)
def composite(layer,ground):
    a=layer[:,:,3:]/255
    rgb=layer[:,:,:3]*a+ground[:,:,:3]*(1-a)
    return Image.fromarray(np.uint8((rgb/255)**(1/2.2)*255))
out=Image.new("RGB",(1558,822),"#19252a")
draw=ImageDraw.Draw(out)
for j,title in enumerate(["R81d   /   previous","R81g   /   bed and light","R81g   /   simulated banks and trees"]):
    draw.text((10+518*j,10),title,fill="white",font_size=18)
for i in range(2):
    ground=raw(f"bank{i}")
    water=raw(f"{i}1.raw")
    scene=raw(f"{i}4.raw")
    prev=root/f"d{i}.raw"
    if not prev.exists():
        draw.rectangle((0,0,521,41),fill="#19252a")
        draw.text((10,10),"R79   /   baseline",fill="white",font_size=18)
    for j,layer in enumerate([raw(prev.name if prev.exists() else f"{i}0.raw"),water,scene]):
        if j or prev.exists():
            np.testing.assert_array_equal(layer[:,:,3],water[:,:,3])
        out.paste(composite(layer,ground),(6+518*j,42+390*i))
    for suffix in [""]+[f"-{k}" for k in range(1,7)]:
        frame=raw(f"{i}4{suffix}.raw")
        ref=raw(f"{i}1{suffix}.raw")
        np.testing.assert_array_equal(frame[:,:,3],ref[:,:,3])
        assert np.any(frame[:,:,:3]!=ref[:,:,:3])
out.save(root/"banks.png")
