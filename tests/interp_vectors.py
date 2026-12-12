#!/usr/bin/env python3
# Differential test vectors: real instructions of a (decrypted) ULUS10537 EBOOT, random register state, run by the Python reference
# (recompiler/interpreter.py). tests/interp_diff.cpp replays them on runtime/cpu/mips_interpreter.cpp and compares everything.
#   python3 tests/interp_vectors.py EBOOT.ELF out.bin [count]
# Straight-line ALU/FPU/load/store only; branches, jumps, syscalls and VFPU are covered by other tests (VFPU shares psp_vfpu).
import os, random, struct, sys
RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(RAIZ, 'recompiler'))
import mips, interpreter
from analyzer import Imagen

WIN = 0x00080000          # memory window both sides use (the C++ test masks addresses to 1 MB)
WIN_N = 512
PC = 0x1000


def main():
    eboot, out = sys.argv[1], sys.argv[2]
    count = int(sys.argv[3]) if len(sys.argv) > 3 else 40000
    img = Imagen(eboot, 'principal')
    # collect candidate instruction words from the image
    cand = []
    lo, hi = img.lo, img.hi
    for a in range(lo, hi, 4):
        w = img.u32(a)
        if mips.is_vfpu(w):
            continue
        ins = mips.decode(w, a)
        if ins is None:
            continue
        n = ins.name
        if n in mips.BRANCHES or n in ('j', 'jal', 'jr', 'jalr', 'syscall', 'break', 'mfc0', 'mtc0', 'mfic', 'mtic', 'cache', 'sync'):
            continue
        cand.append(w)
    rnd = random.Random(1234)
    rnd.shuffle(cand)
    seen, picked = {}, []
    for w in cand:                      # spread over instruction kinds: at most count/150 of each mnemonic
        n = mips.decode(w, PC).name
        if seen.get(n, 0) >= max(20, count // 150):
            continue
        seen[n] = seen.get(n, 0) + 1
        picked.append(w)
        if len(picked) >= count:
            break
    with open(out, 'wb') as f:
        f.write(struct.pack('<I', 0))
        written = 0
        for w in picked:
            ins = mips.decode(w, PC)
            n = ins.name
            # make memory accesses land in the window: base register = window middle, offset small
            if n[0] in 'lsc' and (n[:1] in 'ls') and n in ('lb', 'lbu', 'lh', 'lhu', 'lw', 'lwl', 'lwr', 'sb', 'sh', 'sw', 'swl', 'swr', 'lwc1', 'swc1', 'll', 'sc'):
                off = rnd.randrange(-100, 100)
                w = (w & 0xFFFF0000) | (off & 0xFFFF)
                if n in ('lh', 'lhu', 'sh'): w &= ~1
                base = (w >> 21) & 31
            else:
                base = None
            mem = interpreter.Memoria()
            win = bytes(rnd.randrange(256) for _ in range(WIN_N))
            mem.escribir(WIN, win)
            mem.escribir(PC, struct.pack('<I', w))
            cpu = interpreter.Cpu(mem)
            for i in range(1, 32):
                v = rnd.choice([0, 1, 0xFFFFFFFF, 0x7FFFFFFF, 0x80000000, rnd.getrandbits(32), rnd.getrandbits(8), rnd.getrandbits(16)])
                cpu.r[i] = v
            if base:
                cpu.r[base] = WIN + 256
            for i in range(32):
                cpu.f[i] = rnd.choice([0x3F800000, 0xBF800000, 0, 0x80000000, 0x7F800000, 0x7FC00000, rnd.getrandbits(32), 0x40490FDB, 0x4B000000, 0xCB000000])
            cpu.hi, cpu.lo = rnd.getrandbits(32), rnd.getrandbits(32)
            cpu.fcc = bool(rnd.getrandbits(1))
            cpu.fcr31 = 0x00000000 | (0x00800000 if cpu.fcc else 0) | rnd.choice([0, 1, 2, 3])
            before = (list(cpu.r), list(cpu.f), cpu.hi, cpu.lo, cpu.fcc, cpu.fcr31)
            cpu.pc = PC
            try:
                cpu.paso()
            except interpreter.Alto:
                continue
            except Exception:
                continue
            f.write(struct.pack('<I', w))
            f.write(struct.pack('<32I', *before[0]))
            f.write(struct.pack('<32I', *before[1]))
            f.write(struct.pack('<IIII', before[2], before[3], int(before[4]), before[5]))
            f.write(win)
            f.write(struct.pack('<32I', *[x & 0xFFFFFFFF for x in cpu.r]))
            f.write(struct.pack('<32I', *[x & 0xFFFFFFFF for x in cpu.f]))
            f.write(struct.pack('<IIII', cpu.hi & 0xFFFFFFFF, cpu.lo & 0xFFFFFFFF, int(cpu.fcc), cpu.fcr31 & 0xFFFFFFFF))
            b = bytearray(WIN_N)
            for i in range(WIN_N):
                b[i] = mem.l8(WIN + i)
            f.write(bytes(b))
            written += 1
        f.seek(0)
        f.write(struct.pack('<I', written))
    print('vectors written:', written, 'mnemonics:', len(seen))


if __name__ == '__main__':
    main()
