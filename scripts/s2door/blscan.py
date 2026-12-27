import struct, sys
D=open('live/lk_61100000.bin','rb').read(); BASE=0x61100000
def bl_target(addr):
    o=addr-BASE
    if o+4>len(D): return None
    h1,h2=struct.unpack_from('<HH',D,o)
    if (h1 & 0xF800)!=0xF000 or (h2 & 0xD000)!=0xD000: return None
    S=(h1>>10)&1; imm10=h1&0x3FF; J1=(h2>>13)&1; J2=(h2>>11)&1; imm11=h2&0x7FF
    I1=~(J1^S)&1; I2=~(J2^S)&1
    imm=(S<<24)|(I1<<23)|(I2<<22)|(imm10<<12)|(imm11<<1)
    if S: imm -= 1<<25
    return (addr+4+imm) & 0xFFFFFFFF
targets=[int(x,16) for x in sys.argv[1:]]
res={t:[] for t in targets}
for a in range(0xc8, len(D)-4, 2):
    t=bl_target(BASE+a)
    if t in res: res[t].append(BASE+a)
for t in targets: print(hex(t), [hex(x) for x in res[t]])
