"""Run with a river-snapshot-latest.json path. Red hexes lack nearby water vertices."""
import json
import math
import struct
import sys
from pathlib import Path

source = Path(sys.argv[1])
data = json.loads(source.read_text())
raw = source.with_suffix('.mesh').read_bytes()
tag, vb, ib = struct.unpack_from('<III', raw)
if tag != data.get('meshTag', data['tag']) or len(raw) != 12 + vb + ib:
    raise ValueError('Snapshot mismatch')
if vb%32 or ib%12:
    raise ValueError('Malformed triangle list')
print("Mesh stage:", data.get("meshStage", "legacy / unknown"))
vertices = list(struct.iter_unpack('<3f20x', raw[12:12+vb]))
indices = [i for i, in struct.iter_unpack('<I', raw[12+vb:])]
used = [vertices[i] for i in set(indices)]
plots = [p for p in data['plots'] if p[2]]
xs, ys = [p[5] for p in plots], [-p[6] for p in plots]
width = data.get('worldWidth', (data['samplesX']-1)*data['sx']) if data['wrapX'] else 0
out = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{min(xs)-75} {min(ys)-75} {max(xs)-min(xs)+150} {max(ys)-min(ys)+150}">',
       '<rect x="-100000" y="-100000" width="200000" height="200000" fill="#102332"/>']
missing = []
labels = []
for x,y,_,edges,kind,a,b in plots:
    distance = min((math.hypot(math.remainder(u-a,width) if width else u-a,v-b) for u,v,z in used), default=math.inf)
    color = '#30524d'
    if distance > 37:
        missing.append((x,y))
        color = '#b54235'
    out.append(f'<path transform="translate({a} {-b})" d="M0 -37L32 -18.5V18.5L0 37L-32 18.5V-18.5Z" fill="{color}" stroke="#87aba0"/>')
    labels.append(f'<text x="{a}" y="{15-b}" text-anchor="middle" font-size="10" fill="white">{x},{y}</text>')
for shift in ([-width,0,width] if width else [0]):
    out.append(f'<g transform="translate({shift} 0)" fill="#36b3ce">')
    for i in range(0,len(indices),3):
        points = ' '.join(f'{vertices[j][0]:.2f},{-vertices[j][1]:.2f}' for j in indices[i:i+3])
        out.append(f'<polygon points="{points}"/>')
    out.append('</g>')
out.extend(labels)
out.append('</svg>')
source.with_suffix('.svg').write_text('\n'.join(out))
print(len(plots), 'great river tiles, missing:', missing)
sys.exit(bool(missing))
