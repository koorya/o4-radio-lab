#!/bin/bash
set -e; cd "$(dirname "$0")"
arm-none-eabi-gcc -mcpu=cortex-m7 -mthumb -O2 -ffreestanding -fno-builtin -nostdlib -Wall -T t.ld -o t.elf test_qemu.c
arm-none-eabi-size t.elf
timeout 100 qemu-system-arm -M mps2-an500 -nographic -monitor none -serial null -icount shift=0 -semihosting-config enable=on,target=native -kernel t.elf > qemu.out.txt 2>&1
tail -3 qemu.out.txt; /usr/bin/python3 -I check.py
