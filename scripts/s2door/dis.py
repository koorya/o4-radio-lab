import sys, struct
from capstone import *
D = open('live/lk_61100000.bin','rb').read(); BASE = 0x61100000
def dis(start, nbytes, annotate=True):
    md = Cs(CS_ARCH_ARM, CS_MODE_THUMB | CS_MODE_MCLASS); md.skipdata = True
    o = start - BASE
    out = []
    for i in md.disasm(D[o:o+nbytes], start):
        x = ''
        if annotate and i.mnemonic.startswith('ldr') and '[pc' in i.op_str:
            try:
                imm = int(i.op_str.split('#')[1].split(']')[0], 0)
                a = ((i.address + 4) & ~3) + imm
                v = struct.unpack_from('<I', D, a - BASE)[0]
                x = '; =0x%x' % v
            except Exception:
                pass
        out.append('%08x  %-8s %-30s %s %s' % (i.address, i.mnemonic, i.op_str, x, ''))
    return '\n'.join(out)
if __name__ == '__main__':
    s = int(sys.argv[1], 16); n = int(sys.argv[2], 16)
    print(dis(s, n))
