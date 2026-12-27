#!/bin/bash
# run.sh X.c : build and run in QEMU (the firmware image b_patched.bin is only read by the emulator)
set -e; cd "$(dirname "$0")"; n=${1%.c}
arm-none-eabi-gcc -mcpu=cortex-m4 -mthumb -O1 -ffunction-sections -ffreestanding -fno-builtin -nostdlib -w -DTBL12=0 -T l.ld -o $n.elf $n.c b.S
timeout 60 qemu-system-arm -M mps2-an386 -nographic -monitor none -serial null -semihosting-config enable=on,target=native -kernel $n.elf 2>&1 | tee $n.out.txt
