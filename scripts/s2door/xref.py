import struct, sys
from capstone import *
from capstone.arm import ARM_INS_BL, ARM_INS_B
D=open('live/lk_61100000.bin','rb').read(); BASE=0x61100000
md=Cs(CS_ARCH_ARM, CS_MODE_THUMB|CS_MODE_MCLASS)
def calls(target):
    hits=[]
    for a in range(0xc8, len(D)-4, 2):
        code=D[a:a+4]
        for i in md.disasm(code, BASE+a, 1):
            if i.id in (ARM_INS_BL, ARM_INS_B) and i.op_str.startswith('#0x'):
                t=int(i.op_str[1:],16)
                if t==target: hits.append((BASE+a, i.mnemonic))
            break
    return hits
for t in [int(x,16) for x in sys.argv[1:]]:
    print(hex(t), [ (hex(a),m) for a,m in calls(t)])
