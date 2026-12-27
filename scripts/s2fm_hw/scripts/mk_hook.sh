#!/bin/bash
# mk_hook.sh [ключи gen_fm.py]: таблицы -> hook_fm_card.c -> .bin -> s2hook/live/img/hook.img. Напр.: mk_hook.sh --offset -0.5 ; --polarity -1 ; --dev-pp 6.5
set -e; W=$(cd "$(dirname "$0")/.." && pwd); L=$W/../s2hook/live; cd $W; mkdir -p out
/usr/bin/python3 -I scripts/gen_fm.py --hook --ampl 850 --emit-h fm_tab_850.h --name model850 "$@" > out/model850.txt; head -1 fm_tab_850.h
/usr/bin/python3 -I scripts/mk_c.py
arm-none-eabi-gcc -mcpu=cortex-m7 -mthumb -O2 -ffreestanding -fno-builtin -nostdlib -Wall -T refs/hook.ld -Wl,--gc-sections -o hook_fm_card.elf hook_fm_card.c
arm-none-eabi-objcopy -O binary hook_fm_card.elf hook_fm_card.bin; arm-none-eabi-size hook_fm_card.elf; arm-none-eabi-nm hook_fm_card.elf | grep o4hook_entry
/usr/bin/python3 -I - $W $L <<'P'
import sys; W,L=sys.argv[1:]; sys.path.insert(0,L+'/../refs'); import door
h=open(W+'/hook_fm_card.bin','rb').read(); assert len(h)<=0x8000
open(L+'/img/hook.img','wb').write(door.build("dsp",[dict(tag=b"BLLK",rel=0,len=len(h),addr=0x58000)],h,aux=b"TBLD",entry=0x58000)); print('hook.img <- hook_fm_card.bin',len(h))
P
md5sum hook_fm_card.bin $L/img/hook.img
