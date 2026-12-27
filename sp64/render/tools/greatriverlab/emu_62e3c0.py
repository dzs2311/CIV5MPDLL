# emu_62e3c0.py -- run the original exe function 0x0062E3C0 under Unicorn with
# synthetic river rows, stubbing its callees, then dump the two triangle lists
# (the per-vertex [3]/[4] weights) to see what the unresolved [3] values are.
import struct, sys, math
from unicorn import *
from unicorn.x86_const import *

EXE = r"F:\SteamLibrary\steamapps\common\Sid Meier's Civilization V\CivilizationV_DX11.exe"
FN = 0x0062E3C0
SENTINEL = 0x00DEAD00

IMG_BASE = 0x00400000
IMG_SIZE = 0x06400000
STACK_BASE = 0x00100000
STACK_SIZE = 0x00200000
STACK_TOP = 0x002F0000
HEAP_BASE = 0x10000000
HEAP_SIZE = 0x08000000
DATA_BASE = 0x20000000
DATA_SIZE = 0x00100000

uc = Uc(UC_ARCH_X86, UC_MODE_32)
uc.mem_map(IMG_BASE, IMG_SIZE, UC_PROT_ALL)
uc.mem_map(STACK_BASE, STACK_SIZE, UC_PROT_ALL)
uc.mem_map(HEAP_BASE, HEAP_SIZE, UC_PROT_ALL)
uc.mem_map(DATA_BASE, DATA_SIZE, UC_PROT_ALL)

# ---- load PE sections ----
raw = open(EXE, "rb").read()
pe = struct.unpack_from("<I", raw, 0x3C)[0]
nsec = struct.unpack_from("<H", raw, pe + 6)[0]
opt_size = struct.unpack_from("<H", raw, pe + 20)[0]
opt = pe + 24
img_base = struct.unpack_from("<I", raw, opt + 28)[0]
assert img_base == IMG_BASE
s = opt + opt_size
for i in range(nsec):
    o = s + 40 * i
    name = raw[o:o + 8].rstrip(b"\0").decode("ascii", "replace")
    vsize, rva, rawsize, rawptr = struct.unpack_from("<IIII", raw, o + 8)
    if rawsize:
        uc.mem_write(IMG_BASE + rva, raw[rawptr:rawptr + rawsize])
    #print(name, hex(rva), hex(vsize), hex(rawsize))

heap_ptr = [HEAP_BASE + 0x1000]
def alloc(n):
    n = (n + 15) & ~15
    p = heap_ptr[0]; heap_ptr[0] += max(n, 16)
    if heap_ptr[0] > HEAP_BASE + HEAP_SIZE: raise MemoryError
    uc.mem_write(p, b"\0" * max(n, 16))
    return p
def rd(addr, fmt):
    return struct.unpack(fmt, uc.mem_read(addr, struct.calcsize(fmt)))
def wr(addr, fmt, *v):
    uc.mem_write(addr, struct.pack(fmt, *v))
def f32(addr): return rd(addr, "<f")[0]
def vec3(addr): return rd(addr, "<3f")
def wrvec3(addr, v): wr(addr, "<3f", *v)

# ---- data objects ----
def make_rows(n_rows, n_st, coords_fn, z_fn):
    # rows array of 16-byte elements {data, count, cap, flag}
    arr = alloc(16 * n_rows)
    for r in range(n_rows):
        d = alloc(12 * n_st)
        for i in range(n_st):
            x, y, z = coords_fn(r, i)
            wrvec3(d + 12 * i, (x, y, z))
        wr(arr + 16 * r, "<III", d, n_st, n_st)
        wr(arr + 16 * r + 12, "<I", 0)
    return arr
N = int(sys.argv[1]) if len(sys.argv) > 1 else 8
R = 1
# center, left, right curves (list0 = left, list1 = right, center)
def c_center(r, i): return (10.0 * i, 0.0, 12.0)
def c_left(r, i):   return (10.0 * i, 6.0, 12.0)
def c_right(r, i):  return (10.0 * i, -6.0, 12.0)
center_rows = make_rows(R, N, c_center, None)
left_rows = make_rows(R, N, c_left, None)
right_rows = make_rows(R, N, c_right, None)
# heights: rows of 12-byte {data, count, cap}; data = N floats
heights_rows = alloc(12 * R)
for r in range(R):
    d = alloc(4 * N)
    for i in range(N):
        wr(d + 4 * i, "<f", 12.0)
    wr(heights_rows + 12 * r, "<III", d, N, N)
# headers: 12-byte {data, count, cap}
hdr_left = alloc(12); wr(hdr_left, "<III", left_rows, R, R)
hdr_right = alloc(12); wr(hdr_right, "<III", right_rows, R, R)
hdr_center = alloc(12); wr(hdr_center, "<III", center_rows, R, R)
hdr_heights = alloc(12); wr(hdr_heights, "<III", heights_rows, R, R)
# river object (this): +0 list0 ptr, +4 list1 ptr, +8 center ptr, +0xc heights ptr
this_obj = alloc(0x28)
wr(this_obj + 4, "<I", center_rows); wr(this_obj + 8, "<I", R)
wr(this_obj + 0x10, "<I", left_rows); wr(this_obj + 0x1c, "<I", right_rows)
# TriangleLists param_1: 24 bytes zero
lists = alloc(32)
wr(lists, "<IIIIII", 0, 0, 0, 0, 0, 0)

# ---- stubs ----
stubs = {}
def stub(addr):
    def deco(fn):
        stubs[addr] = fn
        return fn
    return deco

def pop_ret(uc):
    esp = uc.reg_read(UC_X86_REG_ESP)
    ret = rd(esp, "<I")[0]
    return esp, ret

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

@stub(0x0062BDE0)
def deriv(uc):
    esp, ret = pop_ret(uc)
    out, p2, pts, t, base = rd(esp + 4, "<I I I f I")
    k = int(t); f = t - math.floor(t)
    pp = pts + 12 * (k + base)
    if k + base >= p2 - 2:
        pp -= 12; f = 1.0
    if k + base != 0:
        w0 = f - 1.0; w1 = 1.0 - 2.0 * f; w2 = f
    else:
        w0 = 2.0 * f - 2.0; w1 = 2.0 - 3.0 * f; w2 = f
    P0 = vec3(pp); P1 = vec3(pp + 12); P2 = vec3(pp + 24)
    wrvec3(out, tuple(P0[j] * w0 + P1[j] * w1 + P2[j] * w2 for j in range(3)))
    uc.reg_write(UC_X86_REG_EIP, ret); uc.reg_write(UC_X86_REG_ESP, esp + 4)

@stub(0x0080E748)
def normalize(uc):
    esp, ret = pop_ret(uc)
    pout, pin = rd(esp + 4, "<II")
    v = vec3(pin); L = math.sqrt(v[0]*v[0] + v[1]*v[1] + v[2]*v[2])
    if L > 1e-12:
        v = (v[0]/L, v[1]/L, v[2]/L)
    else:
        v = (0.0, 0.0, 0.0)
    wrvec3(pout, v)
    uc.reg_write(UC_X86_REG_EAX, pout)
    uc.reg_write(UC_X86_REG_EIP, ret); uc.reg_write(UC_X86_REG_ESP, esp + 12)

@stub(0x00889CE8)
def memcpy(uc):
    esp, ret = pop_ret(uc)
    dst, src, n = rd(esp + 4, "<III")
    if n:
        uc.mem_write(dst, bytes(uc.mem_read(src, n)))
    uc.reg_write(UC_X86_REG_EAX, dst)
    uc.reg_write(UC_X86_REG_EIP, ret); uc.reg_write(UC_X86_REG_ESP, esp + 4)

@stub(0x0062C200)
def grow(uc):
    esp, ret = pop_ret(uc)
    fit = rd(esp + 4, "<I")[0]
    this = uc.reg_read(UC_X86_REG_ECX)
    data, size, cap = rd(this, "<III")
    if cap == 0: cap = 1
    while fit >= cap: cap *= 2
    nb = alloc(cap * 20)
    if size: uc.mem_write(nb, bytes(uc.mem_read(data, size * 20)))
    wr(this, "<III", nb, size, cap)
    uc.reg_write(UC_X86_REG_EIP, ret); uc.reg_write(UC_X86_REG_ESP, esp + 8)

@stub(0x0062BCC0)
def setsize(uc):
    esp, ret = pop_ret(uc)
    fit = rd(esp + 4, "<I")[0]
    this = uc.reg_read(UC_X86_REG_ECX)
    data, size, cap = rd(this, "<III")
    ns = min(size, fit)
    nb = alloc(fit * 20) if fit else 0
    if ns: uc.mem_write(nb, bytes(uc.mem_read(data, ns * 20)))
    wr(this, "<III", nb, ns, fit)
    uc.reg_write(UC_X86_REG_EIP, ret); uc.reg_write(UC_X86_REG_ESP, esp + 8)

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

@stub(0x0062D8A0)
def pushback(uc):
    esp, ret = pop_ret(uc)
    src = rd(esp + 4, "<I")[0]
    this = uc.reg_read(UC_X86_REG_ECX)
    data, size, cap = rd(this, "<III")
    if size == cap:
        ncap = cap * 2 if cap else 1
        nb = alloc(ncap * 20)
        if size: uc.mem_write(nb, bytes(uc.mem_read(data, size * 20)))
        data = nb; cap = ncap
    uc.mem_write(data + size * 20, bytes(uc.mem_read(src, 20)))
    wr(this, "<III", data, size + 1, cap)
    uc.reg_write(UC_X86_REG_EAX, size + 1)
    uc.reg_write(UC_X86_REG_EIP, ret); uc.reg_write(UC_X86_REG_ESP, esp + 8)

@stub(0x00476AB0)
def temphalloc(uc):
    esp, ret = pop_ret(uc)
    n = rd(esp + 4, "<I")[0]
    uc.reg_write(UC_X86_REG_EAX, alloc(n))
    uc.reg_write(UC_X86_REG_EIP, ret); uc.reg_write(UC_X86_REG_ESP, esp + 8)

@stub(0x0045DDF0)
def firemalloc(uc):
    esp, ret = pop_ret(uc)
    n = rd(esp + 4, "<I")[0]
    uc.reg_write(UC_X86_REG_EAX, alloc(n))
    uc.reg_write(UC_X86_REG_EIP, ret); uc.reg_write(UC_X86_REG_ESP, esp + 4)

@stub(0x0045E080)
def firefree(uc):
    esp, ret = pop_ret(uc)
    uc.reg_write(UC_X86_REG_EIP, ret); uc.reg_write(UC_X86_REG_ESP, esp + 4)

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

def hook_code(uc, address, size, user_data):
    if address == 0x62e3ee and FRAME[0] is None:
        FRAME[0] = uc.reg_read(UC_X86_REG_ESP)
    if address == 0x62f66e:
        esp0 = uc.reg_read(UC_X86_REG_ESP)
        print('READ at 62f66e esp=%x base=%x slot=%x val=%r' % (esp0, FRAME[0], FRAME[0]+0x1a4, rd(FRAME[0]+0x1a4,'<f')[0]))
    if address == SENTINEL:
        uc.emu_stop(); return
    fn = stubs.get(address)
    if fn:
        fn(uc)

uc.hook_add(UC_HOOK_CODE, hook_code)
# ---- instrument: log stack writes that hit the 8 weight slots + read values ----
FRAME = [None]
WATCH = {0x1a4:'w3_1a4',0x230:'w3_230',0x3bc:'w3_3bc',0x290:'w3_290',0x270:'w3_270',0x1e4:'w3_1e4',0x1b8:'w3_1b8',0x210:'w3_210'}
logw = []
def hook_write(uc, access, address, size, value, user_data):
    if FRAME[0] is not None:
        off = address - FRAME[0]
        if off in WATCH:
            logw.append((uc.reg_read(UC_X86_REG_EIP), off, WATCH[off], value, size))
def hook_read(uc, address, size, value, user_data):
    pass
uc.hook_add(UC_HOOK_MEM_WRITE, hook_write, begin=STACK_BASE, end=STACK_BASE+STACK_SIZE)


# ---- set up stack and call ----
esp = STACK_TOP - 0x100
wr(esp, "<III", SENTINEL, lists, hdr_heights)
uc.reg_write(UC_X86_REG_ESP, esp)
uc.reg_write(UC_X86_REG_ECX, this_obj)
uc.reg_write(UC_X86_REG_EIP, FN)
try:
    uc.emu_start(FN, SENTINEL + 4, count=50_000_000)
except UcError as e:
    print("UC ERROR", e, "EIP", hex(uc.reg_read(UC_X86_REG_EIP)), "ESP", hex(uc.reg_read(UC_X86_REG_ESP)))

dataA, countA, capA, dataB, countB, capB = rd(lists, "<IIIIII")
print("final EIP", hex(uc.reg_read(UC_X86_REG_EIP)), "ESP", hex(uc.reg_read(UC_X86_REG_ESP)))
print("lists A: count=%d cap=%d  B: count=%d cap=%d" % (countA, capA, countB, capB))
def dump(name, data, count, maxn=40):
    print("== %s (%d vertices = %d triangles) ==" % (name, count, count // 3))
    for i in range(min(count, maxn)):
        v = rd(data + 20 * i, "<5f")
        print("  v%-3d x=%8.3f y=%8.3f z=%9.3f w3=%.6f w4=%.3f" % (i, v[0], v[1], v[2], v[3], v[4]))
dump("A", dataA, countA)
dump("B", dataB, countB)
# collect distinct w3 values in B
w3 = {}
for i in range(countB):
    v = rd(dataB + 20 * i, "<5f"); w3[round(v[3], 5)] = w3.get(round(v[3], 5), 0) + 1
print("B distinct w3:", sorted(w3.items())[:30])
print("logged writes to weight slots:", logw[:20], "count", len(logw))
