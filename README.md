# RISC-V DV NIC Console

**Bare-metal RISC-V firmware for design verification of PCI networking on QEMU.**

Built by [Mikhael Lerman](https://checkthisresume.com) · MIT License

---

## What it is

A bare-metal firmware console targeting QEMU's `virt` RISC-V machine. No OS, no libc, no BIOS. The firmware boots, configures hardware directly via MMIO and CSR registers, and exposes an interactive UART console where each command exercises a specific hardware path.

This workspace adds a full Intel e1000e NIC driver on top of the existing SMP, APLIC, and PCI EDU foundation — from PCI enumeration through interrupt-driven RX to a self-contained `ping!` command that works from cold boot.

---

## Hardware platform

| Parameter | Value |
|---|---|
| Machine | QEMU `virt` |
| ISA | RV64IMAC + Zicsr |
| Harts | 4 (SMP) |
| Interrupt controller | M-APLIC |
| PCI devices | QEMU EDU, Intel e1000e |
| Network backend | SLIRP (user-mode NAT, `10.0.2.x`) |
| UART | NS16550A at `0x10000000` |

---

## Prerequisites

```
riscv64-unknown-elf-gcc   (tested with GCC 14.2)
qemu-system-riscv64       (tested with QEMU 8.x)
make
```

---

## Build and run

```bash
# APLIC build (default — NIC work happens here)
make run

# IMSIC build (preserved for EDU MSI work, NIC not wired)
make run-msi

# Build only
make

# Clean
make clean
```

To exit QEMU: type `exit` at the console prompt, or press `Ctrl-A X`.

---

## Console commands

Convention: `cmd!` writes hardware · `cmd?` reads hardware · `cmd` is informational

### System

| Command | Description |
|---|---|
| `help` | List all commands |
| `dbg` | Show internal firmware state |
| `layout` | Show memory map |
| `reset!` | Full system reset |
| `exit` | Halt |

### Memory

| Command | Description |
|---|---|
| `dump? <addr>` | Hex + ASCII dump of 256 bytes at physical address |
| `mem! <addr> <data>` | Write 32-bit word to physical address |

### CPU / SMP

| Command | Description |
|---|---|
| `harts?` | Show info about all active harts |
| `whoami` | Show current privilege mode (software variable) |
| `whoami?` | Probe privilege mode from hardware CSRs |
| `smode!` | Switch to S-mode |
| `mmode!` | Switch to M-mode |
| `nexth!` | Hand console to the next hart |
| `ipitest!` | Send IPI to hart 1 and wait for ack |
| `pmp?` | Dump PMP config for current hart |
| `clint?` | Dump CLINT msip / mtimecmp / mtime |
| `aplic?` | Dump APLIC config for current hart and mode |

### UART

| Command | Description |
|---|---|
| `uart-irq!` | Switch UART to interrupt-driven mode |
| `uart-poll!` | Switch UART to polling mode |

### PCI / EDU device

| Command | Description |
|---|---|
| `pci?` | Scan PCI bus 0 and list all devices |
| `edu?` | Identify EDU PCI device and show config |
| `edu-dma!` | Run EDU DMA round-trip test |
| `edu-irq!` | Trigger EDU interrupt and verify delivery |
| `edu-lfsr!` | Write LFSR pattern to all free RAM via DMA |
| `edu-lfsr?` | Verify free RAM via DMA round-trip (single hart) |
| `cores-lfsr?` | Verify free RAM in parallel (one block per hart) |

### NIC (Intel e1000e)

| Command | Description |
|---|---|
| `nic?` | Identify e1000e and dump key registers |
| `nic-init!` | Set up TX/RX rings, wire APLIC, enable NIC |
| `nic-tx!` | Send one ARP request (polled TX) |
| `nic-rx?` | Drain and decode all frames in the RX ring |
| `nic-irq!` | Send ARP and verify APLIC interrupt delivery |
| `ping!` | Send ICMP echo request to 10.0.2.2 and print reply |

`ping!` is fully self-contained — it runs `nic-init!` and ARP resolution automatically if needed.

---

## Memory map

```
0x80000000  Firmware load address (128 MB RAM)
0x10000000  UART NS16550A
0x0c000000  M-APLIC
0x30000000  PCI ECAM config space
0x40000000  PCI MMIO (EDU BAR0)
0x40400000  PCI MMIO (e1000e BAR0)
0x84100000  NIC TX descriptor ring  (128 bytes, 8 × 16)
0x84100080  NIC RX descriptor ring  (128 bytes, 8 × 16)
0x84100100  NIC TX packet buffer    (2 KB)
0x84100900  NIC RX packet buffers   (8 × 2 KB)
```

---

## Example session

```
[0|M] > ping!
ping 10.0.2.2
==============
Running nic-init! first...
NIC Init (e1000e)
=================
BAR0:            0x40400000
MAC:             52:54:00:12:34:56
TX ring:         0x84100000  len=8  TDLEN=128 bytes
RX ring:         0x84100080  len=8  RDLEN=128 bytes
APLIC IRQ:       22  (slot 2 -> 32+slot)
IMS:             RXT0|TXDW|LSC unmasked
Status:          Link UP
=================
NIC ready.
ARP resolving 10.0.2.2...
GW MAC:          52:55:0a:00:02:02
Sending:         ICMP echo request -> 10.0.2.2
==============
Reply received!
From:            10.0.2.2
To:              10.0.2.15
ICMP type:       0x00  code: 0x00
ID:              0x1234  seq: 0x0001
Payload:         RISCVDVConsole!!
TTL:             255
Result: PASS
==============
```

---

## Source layout

| File | What it does |
|---|---|
| `start.S` | Reset vector, PMP setup, SMP boot sequencing |
| `main.c` | UART console loop, command dispatch |
| `trap.c` | M-mode trap handler, IRQ dispatch (UART / EDU / NIC) |
| `aplic.c` | M-APLIC and S-APLIC init, claim/complete, IDC retarget |
| `mode.c` | M-mode / S-mode switching |
| `smp.c` | Hart management, IPI echo test |
| `uart.c` | NS16550A driver |
| `edu.c` | QEMU EDU PCI device driver (DMA, IRQ, LFSR) |
| `edu.h` | EDU register map, PCI ECAM helpers |
| `nic.c` | Intel e1000e driver (init, TX, RX, APLIC IRQ, ping) |
| `nic.h` | e1000e register map, descriptor structs, `g_nic` state |
| `link.ld` | Linker script |

---

## Things learned building this

- **e1000e ring alignment** — `TDLEN` and `RDLEN` must be multiples of 128 bytes. 4 descriptors × 16 bytes = 64 bytes silently breaks TX (TDH never moves, TXQE fires immediately).
- **RDH is read-only** once `RCTL.EN=1`. Writing it on a running NIC is ignored. Use `RDT = (RDH + N − 1) % N` to re-arm all slots without touching RDH.
- **PCI interrupt line register is 0x00 on bare metal.** No BIOS fills it. Derive the IRQ from the slot number instead: `IRQ = 32 + PCI_slot` (QEMU virt routing formula).
- **APLIC level-triggered edge.** Clear ICR immediately before the TX kick — not before ring re-arm. This ensures INTA# is deasserted so APLIC sees a clean rising edge when the reply arrives.
- **IRQ counter baseline race.** Capture the baseline counter *before* the TX kick, not after. The interrupt can fire in the gap between the kick and the sample.

---

## Related projects

This workspace is part of a series of bare-metal RISC-V DV platforms:

- `RISC-V_DV_console` — SMP boot, UART IRQ, APLIC, CLINT, IPI, S-mode
- `RISC-V_DV_EDU` — QEMU EDU PCI device, DMA, LFSR memory verification
- `RISC-V_DV_NIC` — Intel e1000e NIC, ARP, ICMP, APLIC interrupt-driven RX ← *this repo*

---

*Built with [Claude](https://claude.ai) as a pair-programming partner for the low-level work.*
