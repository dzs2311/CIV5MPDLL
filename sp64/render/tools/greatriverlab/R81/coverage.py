from pathlib import Path
import numpy as np
from scipy import ndimage as nd
from PIL import Image, ImageDraw
root=Path("BuildTemp/R81")
out=Image.new("RGB",(1040,822),"#19252a")
draw=ImageDraw.Draw(out)
for j,title in enumerate(["Mesh coverage","R81g opacity"]):
    draw.text((10+518*j,10),title,font_size=18,fill="white")
for i in range(2):
    def alpha(j):
        return np.fromfile(root/f"{i}{j}.raw","u1").reshape(384,512,4)[:,:,3]
    mesh=alpha(3)>0
    a=alpha(1)
    assert not ((a>0)&~mesh).any()
    for mask in (mesh,a>0,a>8,a>64):
        holes=nd.binary_fill_holes(mask)&~mask
        print(i,'holes',holes.sum(),'parts',nd.label(mask)[1])
        assert not holes.any()
    dist=nd.distance_transform_edt(mesh)
    print('transparent interior',((dist>6)&(a==0)).sum())
    for j,x in enumerate((mesh*255,a)):
        out.paste(Image.fromarray(x.astype('uint8')).convert('RGB'),(6+518*j,42+390*i))
out.save(root/"coverage.png")

zoom=Image.new("RGB",(792,278),"#19252a")
draw=ImageDraw.Draw(zoom)
for j,label in enumerate(("R79 / R81c","R81g")):
    x=alpha(j)
    patch=x[155:195,184:248]
    draw.text((10+394*j,6),label,font_size=17,fill="white")
    zoom.paste(Image.fromarray(patch).resize((384,240),Image.Resampling.NEAREST),(6+394*j,32))
    v=x[177].astype(int)
    dip=min(v[217],v[219])-v[218]
    print("local dip",dip)
    if j: assert dip<=2
zoom.save(root/"seam.png")
