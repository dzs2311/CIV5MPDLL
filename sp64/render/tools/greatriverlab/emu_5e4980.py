# emu_5e4980.py -- run the original exe function 0x005E4980 (TerrainPiece::MakeLists)
# under Unicorn with synthetic river rows, stubbing its callees, and dump the
# 32-byte vertices + indices it produces.
import struct, sys, math, json, os
from unicorn import *
from unicorn.x86_const import *

EXE = r"F:\SteamLibrary\steamapps\common\Sid Meier's Civilization V\CivilizationV_DX11.exe"
FN = 0x005E4980
SENTINEL = 0x00DEAD00
IMG_BASE = 0x00400000
IMG_SIZE = 0x06400000
STACK_BASE = 0x00100000
STACK_SIZE = 0x00200000
STACK_TOP = 0x002F0000
HEAP_BASE = 0x10000000
HEAP_SIZE = 0x10000000

uc = Uc(UC_ARCH_X86, UC_MODE_32)
uc.mem_map(IMG_BASE, IMG_SIZE, UC_PROT_ALL)
uc.mem_map(STACK_BASE, STACK_SIZE, UC_PROT_ALL)
uc.mem_map(HEAP_BASE, HEAP_SIZE, UC_PROT_ALL)

raw = open(EXE, "rb").read()
pe = struct.unpack_from("<I", raw, 0x3C)[0]
nsec = struct.unpack_from("<H", raw, pe + 6)[0]
opt_size = struct.unpack_from("<H", raw, pe + 20)[0]
opt = pe + 24
s = opt + opt_size
for i in range(nsec):
    o = s + 40 * i
    vsize, rva, rawsize, rawptr = struct.unpack_from("<IIII", raw, o + 8)
    if rawsize:
        uc.mem_write(IMG_BASE + rva, raw[rawptr:rawptr + rawsize])

heap_ptr = [HEAP_BASE + 0x1000]
def alloc(n):
    n = (n + 15) & ~15
    p = heap_ptr[0]; heap_ptr[0] += max(n, 16)
    if heap_ptr[0] > HEAP_BASE + HEAP_SIZE: raise MemoryError
    uc.mem_write(p, b"\0" * max(n, 16))
    return p
def rd(addr, fmt): return struct.unpack(fmt, uc.mem_read(addr, struct.calcsize(fmt)))
def wr(addr, fmt, *v): uc.mem_write(addr, struct.pack(fmt, *v))
def vec3(addr): return rd(addr, "<3f")
def wrvec3(addr, v): wr(addr, "<3f", *v)

N = int(sys.argv[1]) if len(sys.argv) > 1 else 8
CURVE = bool(int(sys.argv[2])) if len(sys.argv) > 2 else False
FLAG = int(sys.argv[3]) if len(sys.argv) > 3 else 0

def make_vecrows(coords):
    rows = alloc(16)
    d = alloc(12 * N)
    for i in range(N):
        wrvec3(d + 12 * i, coords(i))
    wr(rows, "<III", d, N, N); wr(rows + 12, "<I", FLAG)
    hdr = alloc(12); wr(hdr, "<III", rows, 1, 1)
    return hdr

if CURVE:
    center = lambda i: (10.0 * i, 15.0 * math.sin(0.5 * i), 12.0)
    left = lambda i: (10.0 * i, 15.0 * math.sin(0.5 * i) + 6.0, 12.0)
    right = lambda i: (10.0 * i, 15.0 * math.sin(0.5 * i) - 6.0, 12.0)
else:
    center = lambda i: (10.0 * i, 0.0, 12.0)
    left = lambda i: (10.0 * i, 6.0, 12.0)
    right = lambda i: (10.0 * i, -6.0, 12.0)

hdr_left = make_vecrows(left)
hdr_right = make_vecrows(right)
hdr_center = make_vecrows(center)
# heights: 1 row of N floats
hrows = alloc(12); hdata = alloc(4 * N)
for i in range(N): wr(hdata + 4 * i, "<f", 12.0)
wr(hrows, "<III", hdata, N, N)
hdr_heights = alloc(12); wr(hdr_heights, "<III", hrows, 1, 1)

# TerrainPiece: m_kParts = {list0, list1, center, heights}
this_obj = alloc(16)
wr(this_obj, "<IIII", hdr_left, hdr_right, hdr_center, hdr_heights)

# outputs: indices header (12 bytes), vertices header (12 bytes)
idx_hdr = alloc(16); wr(idx_hdr, "<III", 0, 0, 0)
vtx_hdr = alloc(16); wr(vtx_hdr, "<III", 0, 0, 0)

# fake MapGrid for [0xc16574]: overlay at +0xb4..0xbc
grid = alloc(0x200)
wr(grid + 0xb4, "<3f", 0.0, 0.0, 0.0)
wr(0x00c16574, "<I", grid)
wr(0x00c16520, "<i", 0)

def pop_ret(uc):
    esp = uc.reg_read(UC_X86_REG_ESP)
    return esp, rd(esp, "<I")[0]

@stub_marker if False else (lambda f: f)
def _noop(f): return f

def stub(addr):
    def deco(fn):
        stubs[addr] = fn; return fn
    return deco
stubs = {}

@stub(0x005E46D0)
def spline(uc):
    esp, ret = pop_ret(uc)
    out, p2, pts, t, base = rd(esp + 4, "<I I I f I")
    k = int(t); f = t - math.floor(t)
    pp = pts + 12 * (k + base)
    if k + base >= p2 - 2:
        pp -= 12; f = 1.0
    if k + base != 0:
        w0 = 0.5 * f * f - f + 0.5; w1 = -f * f + f + 0.5; w2 = 0.5 * f * f
    else:
        w0 = f * f - 2 * f + 1; w1 = -1.5 * f * f + 2 * f; w2 = 0.5 * f * f
    P0 = vec3(pp); P1 = vec3(pp + 12); P2 = vec3(pp + 24)
    wrvec3(out, tuple(P0[j] * w0 + P1[j] * w1 + P2[j] * w2 for j in range(3)))
    uc.reg_write(UC_X86_REG_EIP, ret); uc.reg_write(UC_X86_REG_ESP, esp + 4)

def grow(uc, esize):
    esp, ret = pop_ret(uc)
    fit = rd(esp + 4, "<I")[0]
    this = uc.reg_read(UC_X86_REG_ECX)
    data, size, cap = rd(this, "<III")
    if cap == 0: cap = 1
    while fit >= cap: cap *= 2
    nb = alloc(cap * esize)
    if size: uc.mem_write(nb, bytes(uc.mem_read(data, size * esize)))
    wr(this, "<III", nb, size, cap)
    uc.reg_write(UC_X86_REG_EIP, ret); uc.reg_write(UC_X86_REG_ESP, esp + 8)

@stub(0x0062BAD0)
def grow4(uc): grow(uc, 4)
@stub(0x005E45F0)
def grow32(uc): grow(uc, 32)

@stub(0x005E4510)
def setsize12(uc):
    esp, ret = pop_ret(uc)
    fit = rd(esp + 4, "<I")[0]
    this = uc.reg_read(UC_X86_REG_ECX)
    data, size, cap = rd(this, "<III")
    ns = min(size, fit)
    nb = alloc(fit * 12) if fit else 0
    if ns: uc.mem_write(nb, bytes(uc.mem_read(data, ns * 12)))
    wr(this, "<III", nb, ns, fit)
    uc.reg_write(UC_X86_REG_EIP, ret); uc.reg_write(UC_X86_REG_ESP, esp + 8)

@stub(0x004769C0)
def gettempheap(uc):
    esp, ret = pop_ret(uc)
    uc.reg_write(UC_X86_REG_EAX, 0x30000000)
    uc.reg_write(UC_X86_REG_EIP, ret); uc.reg_write(UC_X86_REG_ESP, esp + 4)
@stub(0x00476B80)
def contains(uc):
    esp, ret = pop_ret(uc)
    uc.reg_write(UC_X86_REG_EAX, 0)
    uc.reg_write(UC_X86_REG_EIP, ret); uc.reg_write(UC_X86_REG_ESP, esp + 8)
@stub(0x00476B30)
def release(uc):
    esp, ret = pop_ret(uc)
    uc.reg_write(UC_X86_REG_EIP, ret); uc.reg_write(UC_X86_REG_ESP, esp + 8)
@stub(0x0045E080)
def free(uc):
    esp, ret = pop_ret(uc)
    uc.reg_write(UC_X86_REG_EIP, ret); uc.reg_write(UC_X86_REG_ESP, esp + 4)

def hook_code(uc, address, size, user_data):
    if address == SENTINEL:
        uc.emu_stop(); return
    fn = stubs.get(address)
    if fn: fn(uc)
uc.hook_add(UC_HOOK_CODE, hook_code)

esp = STACK_TOP - 0x100
wr(esp, "<III", SENTINEL, idx_hdr, vtx_hdr)
uc.reg_write(UC_X86_REG_ESP, esp)
uc.reg_write(UC_X86_REG_ECX, this_obj)
uc.reg_write(UC_X86_REG_EIP, FN)
try:
    uc.emu_start(FN, SENTINEL + 4, count=200_000_000)
except UcError as e:
    print("UC ERROR", e, "EIP", hex(uc.reg_read(UC_X86_REG_EIP)), "ESP", hex(uc.reg_read(UC_X86_REG_ESP)))
print("final EIP", hex(uc.reg_read(UC_X86_REG_EIP)))
idata, icount, icap = rd(idx_hdr, "<III")
vdata, vcount, vcap = rd(vtx_hdr, "<III")
print("indices count=%d cap=%d  vertices count=%d cap=%d" % (icount, icap, vcount, vcap))
idx = list(rd(idata, "<%dI" % icount)) if icount else []
verts = [list(rd(vdata + 32 * i, "<8f")) for i in range(vcount)]
out = {"N": N, "curve": CURVE, "flag": FLAG, "indices": idx, "vertices": verts}
name = "emu_makelists_out.json" if not (CURVE or FLAG) else ("emu_makelists_%s%s.json" % ("curve" if CURVE else "straight", "_flag" if FLAG else ""))
path = os.path.join(os.environ["TEMP"], name)
with open(path, "w") as f: json.dump(out, f)
print("wrote", path)
for i in range(min(vcount, 26)):
    v = verts[i]
    print(" v%-2d x=%8.3f y=%8.3f z=%8.3f u=%.5f v=%.5f w=%.5f s=%.1f b=%.5f" % (i, *v))
print("first indices:", idx[:18])
