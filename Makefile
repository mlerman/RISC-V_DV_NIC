# ============================================================================
# RISC-V DV EDU Console by Mikhael Lerman https://checkthisresume.com
# ============================================================================
# Copyright (c) 2026 Mikhael Lerman (https://checkthisresume.com)
#
# This software is released under the terms of the MIT License.

CC = riscv64-unknown-elf-gcc
CFLAGS = -march=rv64imac_zicsr -mabi=lp64 -mcmodel=medany -ffreestanding -nostdlib -O0 -g

all: console.elf

console.elf: start.S uart.c aplic.c trap.c mode.c main.c smp.c edu.c nic.c link.ld
	$(CC) $(CFLAGS) -T link.ld -o console.elf \
		start.S uart.c aplic.c trap.c mode.c main.c smp.c edu.c nic.c

console_msi.elf: start.S uart.c aplic.c trap.c mode.c main.c smp.c edu.c nic.c link.ld
	$(CC) $(CFLAGS) -DIMSIC_MODE -T link.ld -o console_msi.elf \
		start.S uart.c aplic.c trap.c mode.c main.c smp.c edu.c nic.c

run: console.elf
	qemu-system-riscv64 \
		-machine virt,aia=aplic \
		-bios none \
		-kernel console.elf \
		-nographic \
		-smp 4 \
		-device edu,dma_mask=0xFFFFFFFF \
		-netdev user,id=n0 \
		-device e1000e,netdev=n0

run-msi: console_msi.elf
	qemu-system-riscv64 \
		-machine virt,aia=aplic-imsic \
		-bios none \
		-kernel console_msi.elf \
		-nographic \
		-smp 4 \
		-device edu,dma_mask=0xFFFFFFFF

clean:
	rm -f console.elf console_msi.elf
