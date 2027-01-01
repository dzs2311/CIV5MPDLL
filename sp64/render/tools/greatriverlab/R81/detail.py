from pathlib import Path
import numpy as np
from PIL import Image,ImageDraw
root=Path("BuildTemp/R81")
def load(name):
    return np.fromfile(root/name,"u1").reshape(384,512,4).astype(float)
out=Image.new("RGB",(1040,1212),"#19252a")
draw=ImageDraw.Draw(out)
for j,tag in enumerate(["f",""]):
    draw.text((10+518*j,10),["R81f","R81g"][j],fill="white",font_size=18)
    for row,(i,mode) in enumerate([(0,4),(1,4),(1,5)]):
        z=load(f"{tag}{i}{mode}.raw")
        a=z[:,:,3:]/255
        base=load(f"bank{i}")[:,:,:3] if mode==4 else np.array([23,36,32])
        col=((z[:,:,:3]*a+base*(1-a))/255)**(1/2.2)
        out.paste(Image.fromarray((col*255).astype("u1")),(6+518*j,42+390*row))
for mode in (1,4,5):
    for i in (0,1):
        for k in range(7):
            key=f"{i}{mode}"+(f"-{k}" if k else "")+".raw"
            z,old=load(key),load("f"+key)
            np.testing.assert_array_equal(old[:,:,3],z[:,:,3])
            if k in (2,3,5,6):
                for q in (0,1):
                    delta=np.abs((z if q else old)-last[q])[:,:,:3]
                    totals[q]+=delta.mean()
            else:
                if not k: totals=[0.,0.]
            last=[old,z]
        print(i,mode,"temporal MAE",np.round(np.array(totals)/4,4))
out.save(root/"detail.png")
