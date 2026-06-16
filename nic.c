/*
 * ============================================================================
 * RISC-V DV NIC Console by Mikhael Lerman https://checkthisresume.com
 * ============================================================================
 * Copyright (c) 2026 Mikhael Lerman (https://checkthisresume.com)
 *
 * This software is released under the terms of the MIT License.
 */

#include "edu.h"   /* PCI ECAM constants, pci_config_read/write32 */
#include "nic.h"

void uart_puts(const char *s);
void uart_putc(char c);

/* ── Local print helpers ────────────────────────────────────────────────── */

static void print_hex8(uint8_t v) {
    const char h[] = "0123456789abcdef";
    uart_putc(h[(v >> 4) & 0xf]);
    uart_putc(h[v & 0xf]);
}

static void print_hex16(uint16_t v) {
    print_hex8(v >> 8);
    print_hex8(v & 0xff);
}

static void print_hex32(uint32_t v) {
    print_hex16(v >> 16);
    print_hex16(v & 0xffff);
}

/* Print a uint8 as decimal (0–255), no leading zeros */
static void print_dec8(uint8_t v) {
    if (v >= 100) uart_putc('0' + v / 100);
    if (v >= 10)  uart_putc('0' + (v / 10) % 10);
    uart_putc('0' + v % 10);
}

/* Print a dotted-quad IPv4 address from four bytes */
static void print_ip(uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
    print_dec8(a); uart_putc('.');
    print_dec8(b); uart_putc('.');
    print_dec8(c); uart_putc('.');
    print_dec8(d);
}

/* ── MMIO helpers ───────────────────────────────────────────────────────── */

static inline uint32_t nic_read32(uint64_t base, uint32_t off) {
    return *(volatile uint32_t *)(uintptr_t)(base + off);
}

static inline void nic_write32(uint64_t base, uint32_t off, uint32_t val) {
    *(volatile uint32_t *)(uintptr_t)(base + off) = val;
}

/* ── Known PCI vendor/device names (small table for console output) ─────── */

static const char *vendor_name(uint16_t vid) {
    switch (vid) {
        case 0x1B36: return "QEMU";
        case 0x8086: return "Intel";
        case 0x1234: return "Bochs/QEMU VGA";
        case 0x1AF4: return "VirtIO";
        default:     return "Unknown";
    }
}

static const char *device_name(uint16_t vid, uint16_t did) {
    if (vid == 0x1B36) {
        switch (did) {
            case 0x0001: return "EDU";
            case 0x0002: return "USB UHCI";
            case 0x0003: return "USB OHCI";
            case 0x0004: return "USB EHCI";
            case 0x0005: return "USB XHCI";
            case 0x0006: return "SDHCI";
            case 0x0007: return "IOMMU";
            case 0x000B: return "PCIe Bridge";
            case 0x000C: return "NVME";
            case 0x000D: return "PCIe Expander";
            case 0x000E: return "PCIe Root Port";
            case 0x000F: return "MCH";
            case 0x0010: return "PCNET";
            default:     return "QEMU Device";
        }
    }
    if (vid == 0x8086) {
        switch (did) {
            case 0x100E: return "e1000 (82540EM)";
            case 0x10D3: return "e1000e (82574L)";
            case 0x1521: return "i350";
            case 0x1533: return "i210";
            default:     return "Intel Device";
        }
    }
    if (vid == 0x1AF4) {
        switch (did) {
            case 0x1000: return "VirtIO Net";
            case 0x1001: return "VirtIO Block";
            case 0x1002: return "VirtIO Balloon";
            case 0x1003: return "VirtIO Console";
            case 0x1004: return "VirtIO SCSI";
            case 0x1005: return "VirtIO RNG";
            case 0x1009: return "VirtIO FS";
            case 0x1041: return "VirtIO Net (modern)";
            case 0x1042: return "VirtIO Block (modern)";
            default:     return "VirtIO Device";
        }
    }
    return "Unknown";
}

/* ── pci? — scan bus 0 and print all present devices ───────────────────── */

void do_pci_list(void) {
    uart_puts("\r\nPCI Bus Scan (bus 0)\r\n");
    uart_puts("====================\r\n");
    uart_puts("BDF       VID:DID    Class    Name\r\n");
    uart_puts("--------  ---------  -------  --------------------\r\n");

    int found = 0;
    for (uint8_t dev = 0; dev < 32; dev++) {
        for (uint8_t func = 0; func < 8; func++) {
            uint32_t id = pci_config_read32(0, dev, func, PCI_VENDOR_DEVICE_OFFSET);
            uint16_t vid = id & 0xFFFF;
            uint16_t did = (id >> 16) & 0xFFFF;

            /* 0xFFFF vendor = no device */
            if (vid == 0xFFFF)
                break;   /* no point scanning other funcs of empty slot */

            /* Read class code (bits [31:8] of offset 0x08) */
            uint32_t cc = pci_config_read32(0, dev, func, PCI_REVID_CLASS_OFFSET);
            uint8_t  base_class = (cc >> 24) & 0xFF;
            uint8_t  sub_class  = (cc >> 16) & 0xFF;

            /* BDF: 00:dd.f */
            uart_puts("00:");
            print_hex8(dev);
            uart_putc('.');
            uart_putc('0' + func);
            uart_puts("  ");

            /* VID:DID */
            print_hex16(vid);
            uart_putc(':');
            print_hex16(did);
            uart_puts("  ");

            /* Class code (base:sub) */
            print_hex8(base_class);
            uart_putc(':');
            print_hex8(sub_class);
            uart_puts("  ");

            /* Name */
            uart_puts(vendor_name(vid));
            uart_putc(' ');
            uart_puts(device_name(vid, did));
            uart_puts("\r\n");

            found++;

            /* Single-function device: don't scan funcs 1-7 */
            uint32_t hdr = pci_config_read32(0, dev, func, PCI_HDRTYPE_CACHELINE_OFFSET);
            uint8_t  hdrtype = (hdr >> 16) & 0xFF;
            if (func == 0 && !(hdrtype & 0x80))
                break;
        }
    }

    if (!found)
        uart_puts("(no devices found)\r\n");

    uart_puts("====================\r\n");
}

/* ── find_nic_device — scan for e1000e on bus 0 ────────────────────────── */

static uint16_t find_nic_device(void) {
    for (uint8_t dev = 0; dev < 32; dev++) {
        uint32_t id = pci_config_read32(0, dev, 0, PCI_VENDOR_DEVICE_OFFSET);
        uint16_t vid = id & 0xFFFF;
        uint16_t did = (id >> 16) & 0xFFFF;
        if (vid == E1000E_VENDOR_ID && did == E1000E_DEVICE_ID)
            return (uint16_t)((dev << 3) | 0);
    }
    return 0xFFFF;
}

/* ── nic? — identify e1000e, read key registers ─────────────────────────── */

void do_nic_info(void) {
    uart_puts("\r\nNIC Device Info (e1000e)\r\n");
    uart_puts("========================\r\n");

    uint16_t bdf = find_nic_device();
    if (bdf == 0xFFFF) {
        uart_puts("e1000e not found on PCI bus.\r\n");
        uart_puts("Is QEMU launched with -device e1000e ?\r\n");
        return;
    }

    uint8_t dev  = (bdf >> 3) & 0x1F;
    uint8_t func = bdf & 0x07;

    uart_puts("Found e1000e at BDF: 00:");
    print_hex8(dev);
    uart_putc('.');
    uart_putc('0' + func);
    uart_puts("\r\n");

    /* Enable memory space + bus master (bits 1 and 2) */
    uint32_t cmd = pci_config_read32(0, dev, func, PCI_COMMAND_STATUS_OFFSET);
    cmd = (cmd & 0xFFFF0000u) | ((cmd & 0xFFFF) | 0x0006u);
    pci_config_write32(0, dev, func, PCI_COMMAND_STATUS_OFFSET, cmd);

    /* Assign BAR0 to NIC_MMIO_BASE */
    pci_config_write32(0, dev, func, PCI_BAR0_REGISTER_OFFSET, (uint32_t)NIC_MMIO_BASE);
    pci_config_write32(0, dev, func, PCI_BAR0_REGISTER_OFFSET + 4, 0);

    uint32_t bar0 = pci_config_read32(0, dev, func, PCI_BAR0_REGISTER_OFFSET);
    uint64_t mmio = bar0 & ~0xFu;  /* strip type/prefetch bits */
    uart_puts("BAR0 MMIO base:  0x");
    print_hex32((uint32_t)mmio);
    uart_puts("\r\n");

    /* ── CTRL register ── */
    uint32_t ctrl = nic_read32(mmio, E1000_CTRL);
    uart_puts("CTRL:            0x");
    print_hex32(ctrl);
    uart_puts(ctrl & E1000_CTRL_SLU ? "  [SLU]" : "  [SLU=0]");
    uart_puts("\r\n");

    /* ── STATUS register ── */
    uint32_t status = nic_read32(mmio, E1000_STATUS);
    uart_puts("STATUS:          0x");
    print_hex32(status);
    if (status & E1000_STATUS_LU) {
        uart_puts("  Link UP");
        uint32_t spd = status & E1000_STATUS_SPEED_MASK;
        if (spd == E1000_STATUS_SPEED_10)   uart_puts(" 10Mbps");
        if (spd == E1000_STATUS_SPEED_100)  uart_puts(" 100Mbps");
        if (spd == E1000_STATUS_SPEED_1000) uart_puts(" 1Gbps");
    } else {
        uart_puts("  Link DOWN");
    }
    uart_puts("\r\n");

    /* ── ICR (interrupt cause) ── */
    uint32_t icr = nic_read32(mmio, E1000_ICR);
    uart_puts("ICR:             0x");
    print_hex32(icr);
    uart_puts("\r\n");

    /* ── IMS (interrupt mask) ── */
    uint32_t ims = nic_read32(mmio, E1000_IMS);
    uart_puts("IMS:             0x");
    print_hex32(ims);
    uart_puts("\r\n");

    /* ── MAC address from RAL0/RAH0 ── */
    uint32_t ral = nic_read32(mmio, E1000_RAL0);
    uint32_t rah = nic_read32(mmio, E1000_RAH0);
    uart_puts("MAC address:     ");
    if (rah & E1000_RAH_AV) {
        print_hex8((ral >>  0) & 0xFF); uart_putc(':');
        print_hex8((ral >>  8) & 0xFF); uart_putc(':');
        print_hex8((ral >> 16) & 0xFF); uart_putc(':');
        print_hex8((ral >> 24) & 0xFF); uart_putc(':');
        print_hex8((rah >>  0) & 0xFF); uart_putc(':');
        print_hex8((rah >>  8) & 0xFF);
        uart_puts("  (AV)\r\n");
    } else {
        uart_puts("(Address Valid bit not set)\r\n");
    }

    /* ── RCTL / TCTL ── */
    uint32_t rctl = nic_read32(mmio, E1000_RCTL);
    uart_puts("RCTL:            0x");
    print_hex32(rctl);
    uart_puts(rctl & E1000_RCTL_EN ? "  [RX EN]" : "  [RX dis]");
    uart_puts("\r\n");

    uint32_t tctl = nic_read32(mmio, E1000_TCTL);
    uart_puts("TCTL:            0x");
    print_hex32(tctl);
    uart_puts(tctl & E1000_TCTL_EN ? "  [TX EN]" : "  [TX dis]");
    uart_puts("\r\n");

    uart_puts("========================\r\n");
}

/* ── Shared NIC state ───────────────────────────────────────────────────── */

nic_state_t g_nic = { .mmio = 0, .ready = 0 };

/* ── APLIC wiring (local to nic.c, mirrors edu.c pattern) ──────────────── */

#define NIC_APLIC_BASE       0x0c000000UL
#define NIC_APLIC_SRCCFG     0x0004          /* + (irq-1)*4 */
#define NIC_APLIC_SETIENUM   0x1edc
#define NIC_APLIC_DOMAINCFG  0x0000
#define NIC_APLIC_IDC_BASE   0x4000
#define NIC_APLIC_IDC_STRIDE 0x20
#define NIC_SOURCECFG_LEVEL_HIGH 4
#define NIC_DOMAINCFG_IE     (1u << 8)

static void nic_aplic_wire(int irq) {
    /* sourcecfg: level-triggered high (PCI INTA# is asserted high) */
    volatile uint32_t *srccfg = (volatile uint32_t *)
        (NIC_APLIC_BASE + NIC_APLIC_SRCCFG + (uint32_t)((irq - 1) * 4));
    *srccfg = NIC_SOURCECFG_LEVEL_HIGH;

    /* enable this IRQ */
    volatile uint32_t *setienum = (volatile uint32_t *)
        (NIC_APLIC_BASE + NIC_APLIC_SETIENUM);
    *setienum = (uint32_t)irq;

    /* enable delivery on the current hart's IDC */
    unsigned long hart_id;
    __asm__ volatile ("csrr %0, mhartid" : "=r"(hart_id));
    uint32_t idc_off = NIC_APLIC_IDC_BASE
                     + (uint32_t)(hart_id * NIC_APLIC_IDC_STRIDE);
    volatile uint32_t *ithreshold = (volatile uint32_t *)
        (NIC_APLIC_BASE + idc_off + 0x08);
    volatile uint32_t *idelivery = (volatile uint32_t *)
        (NIC_APLIC_BASE + idc_off + 0x00);
    *ithreshold = 0;
    *idelivery  = 1;

    /* global enable */
    volatile uint32_t *domaincfg = (volatile uint32_t *)
        (NIC_APLIC_BASE + NIC_APLIC_DOMAINCFG);
    *domaincfg = NIC_DOMAINCFG_IE;
}

/* ── nic-init! ── set up TX/RX rings, wire APLIC, enable the NIC ────────── */

void do_nic_init(void) {
    uart_puts("\r\nNIC Init (e1000e)\r\n");
    uart_puts("=================\r\n");

    /* 1. Find device */
    uint16_t bdf = find_nic_device();
    if (bdf == 0xFFFF) {
        uart_puts("e1000e not found — is QEMU launched with -device e1000e,netdev=n0 ?\r\n");
        return;
    }
    uint8_t dev  = (bdf >> 3) & 0x1F;
    uint8_t func = bdf & 0x07;

    /* 2. Enable memory space + bus master */
    uint32_t cmd = pci_config_read32(0, dev, func, PCI_COMMAND_STATUS_OFFSET);
    cmd = (cmd & 0xFFFF0000u) | ((cmd & 0xFFFF) | 0x0006u);
    pci_config_write32(0, dev, func, PCI_COMMAND_STATUS_OFFSET, cmd);

    /* 3. Assign and record BAR0 */
    pci_config_write32(0, dev, func, PCI_BAR0_REGISTER_OFFSET, (uint32_t)NIC_MMIO_BASE);
    pci_config_write32(0, dev, func, PCI_BAR0_REGISTER_OFFSET + 4, 0);
    uint64_t mmio = NIC_MMIO_BASE;
    g_nic.mmio = mmio;
    uart_puts("BAR0:            0x"); print_hex32((uint32_t)mmio); uart_puts("\r\n");

    /* 4. Software reset — wait for it to self-clear */
    nic_write32(mmio, E1000_CTRL, nic_read32(mmio, E1000_CTRL) | E1000_CTRL_RST);
    for (volatile int i = 0; i < 50000; i++) {}
    uint32_t ctrl = nic_read32(mmio, E1000_CTRL);
    uart_puts("CTRL after reset:0x"); print_hex32(ctrl); uart_puts("\r\n");

    /* 5. Set link up + auto-speed */
    nic_write32(mmio, E1000_CTRL, ctrl | E1000_CTRL_SLU | E1000_CTRL_ASDE);

    /* 6. Mask all interrupts during init, then clear pending */
    nic_write32(mmio, E1000_IMC, 0xFFFFFFFFu);
    nic_read32(mmio, E1000_ICR);

    /* 7. Read MAC from RAL0/RAH0 */
    uint32_t ral = nic_read32(mmio, E1000_RAL0);
    uint32_t rah = nic_read32(mmio, E1000_RAH0);
    g_nic.mac[0] = (ral >>  0) & 0xFF;
    g_nic.mac[1] = (ral >>  8) & 0xFF;
    g_nic.mac[2] = (ral >> 16) & 0xFF;
    g_nic.mac[3] = (ral >> 24) & 0xFF;
    g_nic.mac[4] = (rah >>  0) & 0xFF;
    g_nic.mac[5] = (rah >>  8) & 0xFF;
    uart_puts("MAC:             ");
    for (int i = 0; i < 6; i++) { print_hex8(g_nic.mac[i]); if (i < 5) uart_putc(':'); }
    uart_puts("\r\n");

    /* 8. TX ring setup — all slots pre-marked DD (idle) */
    volatile e1000_tx_desc_t *txring = (volatile e1000_tx_desc_t *)(uintptr_t)NIC_TX_RING_BASE;
    for (int i = 0; i < NIC_TX_RING_LEN; i++) {
        txring[i].addr    = 0;
        txring[i].length  = 0;
        txring[i].cso     = 0;
        txring[i].cmd     = 0;
        txring[i].status  = E1000_TXD_STAT_DD;
        txring[i].css     = 0;
        txring[i].special = 0;
    }
    nic_write32(mmio, E1000_TDBAL, (uint32_t)(NIC_TX_RING_BASE & 0xFFFFFFFFu));
    nic_write32(mmio, E1000_TDBAH, (uint32_t)(NIC_TX_RING_BASE >> 32));
    nic_write32(mmio, E1000_TDLEN, NIC_TX_RING_LEN * sizeof(e1000_tx_desc_t));
    nic_write32(mmio, E1000_TDH, 0);
    nic_write32(mmio, E1000_TDT, 0);
    g_nic.tx_head = 0;   /* SW tracks next slot to use */

    uint32_t tctl = E1000_TCTL_EN | E1000_TCTL_PSP
                  | (0x10u << E1000_TCTL_CT_SHIFT)
                  | (0x40u << E1000_TCTL_COLD_SHIFT);
    nic_write32(mmio, E1000_TCTL, tctl);
    nic_write32(mmio, E1000_TIPG, 0x00702008u);

    uart_puts("TX ring:         0x"); print_hex32((uint32_t)NIC_TX_RING_BASE);
    uart_puts("  len="); uart_putc('0' + NIC_TX_RING_LEN); uart_puts("  TDLEN=128 bytes\r\n");

    /* 9. RX ring setup — all slots armed, RDT = N-1 */
    volatile e1000_rx_desc_t *rxring = (volatile e1000_rx_desc_t *)(uintptr_t)NIC_RX_RING_BASE;
    for (int i = 0; i < NIC_RX_RING_LEN; i++) {
        rxring[i].addr    = NIC_RX_BUF_BASE + (uint64_t)i * NIC_RX_BUF_SIZE;
        rxring[i].length  = 0;
        rxring[i].csum    = 0;
        rxring[i].status  = 0;
        rxring[i].errors  = 0;
        rxring[i].special = 0;
    }
    nic_write32(mmio, E1000_RDBAL, (uint32_t)(NIC_RX_RING_BASE & 0xFFFFFFFFu));
    nic_write32(mmio, E1000_RDBAH, (uint32_t)(NIC_RX_RING_BASE >> 32));
    nic_write32(mmio, E1000_RDLEN, NIC_RX_RING_LEN * sizeof(e1000_rx_desc_t));
    nic_write32(mmio, E1000_RDH, 0);
    nic_write32(mmio, E1000_RDT, NIC_RX_RING_LEN - 1);
    g_nic.rx_tail = NIC_RX_RING_LEN - 1;  /* SW tracks last slot given to HW */

    uint32_t rctl = E1000_RCTL_EN | E1000_RCTL_BAM
                  | E1000_RCTL_BSIZE_2048 | E1000_RCTL_SECRC;
    nic_write32(mmio, E1000_RCTL, rctl);

    uart_puts("RX ring:         0x"); print_hex32((uint32_t)NIC_RX_RING_BASE);
    uart_puts("  len="); uart_putc('0' + NIC_RX_RING_LEN); uart_puts("  RDLEN=128 bytes\r\n");

    /* 10. Wire APLIC: IRQ = 32 + PCI slot (QEMU virt formula) */
    int irq = 32 + (int)dev;
    g_nic.irq = irq;
    g_nic.irq_count  = 0;
    g_nic.irq_frames = 0;
    nic_aplic_wire(irq);
    uart_puts("APLIC IRQ:       "); print_hex8((uint8_t)irq);
    uart_puts("  (slot "); uart_putc('0' + dev); uart_puts(" -> 32+slot)\r\n");

    /* 11. Unmask RXT0 | TXDW | LSC in IMS */
    nic_write32(mmio, E1000_IMS,
                E1000_ICR_RXT0 | E1000_ICR_TXDW | E1000_ICR_LSC);
    uart_puts("IMS:             RXT0|TXDW|LSC unmasked\r\n");

    /* 12. Done */
    g_nic.ready = 1;
    uart_puts("Status:          ");
    uint32_t st = nic_read32(mmio, E1000_STATUS);
    uart_puts(st & E1000_STATUS_LU ? "Link UP" : "Link DOWN");
    uart_puts("\r\n");
    uart_puts("=================\r\n");
    uart_puts("NIC ready.\r\n");
}


/* ── shared: build ARP frame into TX buffer ────────────────────────────── */

#define ARP_FRAME_LEN 42

static void build_arp_frame(volatile uint8_t *frame) {
    frame[0]=0xFF; frame[1]=0xFF; frame[2]=0xFF;
    frame[3]=0xFF; frame[4]=0xFF; frame[5]=0xFF;
    for (int i = 0; i < 6; i++) frame[6+i] = g_nic.mac[i];
    frame[12]=0x08; frame[13]=0x06;
    frame[14]=0x00; frame[15]=0x01;
    frame[16]=0x08; frame[17]=0x00;
    frame[18]=6; frame[19]=4;
    frame[20]=0x00; frame[21]=0x01;
    for (int i = 0; i < 6; i++) frame[22+i] = g_nic.mac[i];
    frame[28]=10; frame[29]=0; frame[30]=2; frame[31]=15;
    frame[32]=0;  frame[33]=0; frame[34]=0;
    frame[35]=0;  frame[36]=0; frame[37]=0;
    frame[38]=10; frame[39]=0; frame[40]=2; frame[41]=2;
}

/* ── kick one TX descriptor, advance tx_head, return slot used ──────────── */

static int nic_tx_kick(uint64_t buf_addr, uint16_t len) {
    volatile e1000_tx_desc_t *txring =
        (volatile e1000_tx_desc_t *)(uintptr_t)NIC_TX_RING_BASE;
    int slot = g_nic.tx_head;
    txring[slot].addr    = buf_addr;
    txring[slot].length  = len;
    txring[slot].cso     = 0;
    txring[slot].cmd     = E1000_TXD_CMD_EOP | E1000_TXD_CMD_IFCS | E1000_TXD_CMD_RS;
    txring[slot].status  = 0;
    txring[slot].css     = 0;
    txring[slot].special = 0;
    int next = (slot + 1) % NIC_TX_RING_LEN;
    nic_write32(g_nic.mmio, E1000_TDT, (uint32_t)next);
    g_nic.tx_head = next;
    return slot;
}

/* ── nic-tx! ── send one ARP request, poll for TX done ─────────────────── */

void do_nic_tx(void) {
    uart_puts("\r\nNIC TX — ARP request\r\n");
    uart_puts("====================\r\n");

    if (!g_nic.ready) {
        uart_puts("NIC not initialised — run nic-init! first.\r\n");
        return;
    }

    volatile uint8_t *frame = (volatile uint8_t *)(uintptr_t)NIC_TX_BUF_BASE;
    build_arp_frame(frame);

    uart_puts("Frame (hex):     ");
    for (int i = 0; i < ARP_FRAME_LEN; i++) {
        print_hex8(frame[i]);
        uart_putc(i % 8 == 7 ? '\n' : ' ');
        if (i % 8 == 7 && i < ARP_FRAME_LEN - 1) uart_puts("\r                 ");
    }
    uart_puts("\r\n");

    volatile e1000_tx_desc_t *txring =
        (volatile e1000_tx_desc_t *)(uintptr_t)NIC_TX_RING_BASE;

    uart_puts("tx_head before:  "); print_hex32((uint32_t)g_nic.tx_head); uart_puts("\r\n");
    int slot = nic_tx_kick(NIC_TX_BUF_BASE, ARP_FRAME_LEN);
    uart_puts("TDT written:     "); print_hex32((uint32_t)g_nic.tx_head); uart_puts("\r\n");

    int timeout = 100000;
    while (!(txring[slot].status & E1000_TXD_STAT_DD) && --timeout > 0)
        for (volatile int d = 0; d < 10; d++) {}

    if (txring[slot].status & E1000_TXD_STAT_DD)
        uart_puts("DD set           — frame transmitted OK\r\n");
    else
        uart_puts("DD NOT set       — TX timed out\r\n");

    uart_puts("TDH after TX:    "); print_hex32(nic_read32(g_nic.mmio, E1000_TDH)); uart_puts("\r\n");
    uart_puts("ICR after TX:    0x"); print_hex32(nic_read32(g_nic.mmio, E1000_ICR)); uart_puts("\r\n");
    uart_puts("====================\r\n");
}


/* ── nic-rx? ── drain received frames, re-arm ring correctly ───────────── */

/*
 * e1000e ring convention:
 *   HW fills descriptors from RDH toward RDT (not including RDT itself).
 *   Driver gives slots back by writing RDT = last slot returned.
 *   We scan descriptors with DD set, process them, re-arm each one,
 *   and write RDT once at the end to the last slot we re-armed.
 *   g_nic.rx_tail tracks the last RDT value we wrote.
 */
void do_nic_rx(void) {
    uart_puts("\r\nNIC RX — drain receive ring\r\n");
    uart_puts("===========================\r\n");

    if (!g_nic.ready) {
        uart_puts("NIC not initialised — run nic-init! first.\r\n");
        return;
    }
    uint64_t mmio = g_nic.mmio;

    volatile e1000_rx_desc_t *rxring =
        (volatile e1000_rx_desc_t *)(uintptr_t)NIC_RX_RING_BASE;

    uart_puts("RDH: "); print_hex32(nic_read32(mmio, E1000_RDH));
    uart_puts("  RDT: "); print_hex32(nic_read32(mmio, E1000_RDT));
    uart_puts("  rx_tail(sw): "); print_hex32((uint32_t)g_nic.rx_tail);
    uart_puts("\r\n");

    int received = 0;
    int last_rearmed = -1;

    for (int i = 0; i < NIC_RX_RING_LEN; i++) {
        if (!(rxring[i].status & E1000_RXD_STAT_DD))
            continue;

        uint16_t len    = rxring[i].length;
        uint8_t  status = rxring[i].status;
        uint8_t  errors = rxring[i].errors;

        uart_puts("\r\n--- Frame ");
        uart_putc('0' + received);
        uart_puts("  descriptor ");
        uart_putc('0' + i);
        uart_puts(" ---\r\n");

        uart_puts("Length:    "); print_hex32(len); uart_puts(" bytes\r\n");
        uart_puts("Status:    0x"); print_hex8(status);
        uart_puts(status & E1000_RXD_STAT_EOP ? "  [EOP]" : "  [no EOP]");
        uart_puts("\r\n");
        if (errors) { uart_puts("Errors:    0x"); print_hex8(errors); uart_puts("\r\n"); }

        volatile uint8_t *buf =
            (volatile uint8_t *)(uintptr_t)(NIC_RX_BUF_BASE +
                                             (uint64_t)i * NIC_RX_BUF_SIZE);

        uart_puts("DST MAC:   ");
        for (int b = 0; b < 6; b++) { print_hex8(buf[b]); if (b<5) uart_putc(':'); }
        uart_puts("\r\nSRC MAC:   ");
        for (int b = 6; b < 12; b++) { print_hex8(buf[b]); if (b<11) uart_putc(':'); }
        uart_puts("\r\nEthertype: 0x");
        print_hex8(buf[12]); print_hex8(buf[13]);
        uart_puts("\r\n");

        if (buf[12] == 0x08 && buf[13] == 0x06 && len >= 42) {
            uint16_t oper = (uint16_t)((buf[20] << 8) | buf[21]);
            uart_puts("ARP OPER:  ");
            if      (oper == 1) uart_puts("0x0001 (request)\r\n");
            else if (oper == 2) uart_puts("0x0002 (reply)\r\n");
            else { print_hex16(oper); uart_puts("\r\n"); }
            uart_puts("  SHA: ");
            for (int b = 22; b < 28; b++) { print_hex8(buf[b]); if (b<27) uart_putc(':'); }
            uart_puts("\r\n  SPA: ");
            print_ip(buf[28], buf[29], buf[30], buf[31]);
            uart_puts("\r\n  THA: ");
            for (int b = 32; b < 38; b++) { print_hex8(buf[b]); if (b<37) uart_putc(':'); }
            uart_puts("\r\n  TPA: ");
            print_ip(buf[38], buf[39], buf[40], buf[41]);
            uart_puts("\r\n");

            /* Learn gateway MAC from ARP reply originating from 10.0.2.2 */
            if (oper == 2 && buf[28]==10 && buf[29]==0 && buf[30]==2 && buf[31]==2) {
                for (int b = 0; b < 6; b++) g_nic.gw_mac[b] = buf[22 + b];
                g_nic.gw_mac_valid = 1;
                uart_puts("  GW MAC learned: ");
                for (int b = 0; b < 6; b++) { print_hex8(g_nic.gw_mac[b]); if (b<5) uart_putc(':'); }
                uart_puts("\r\n");
            }
        }

        uint16_t dump_len = len < 64 ? len : 64;
        uart_puts("Raw hex:\r\n");
        for (int b = 0; b < dump_len; b++) {
            print_hex8(buf[b]);
            if (b % 16 == 15) uart_puts("\r\n");
            else uart_putc(' ');
        }
        if (dump_len % 16 != 0) uart_puts("\r\n");

        /* Re-arm this descriptor */
        rxring[i].status  = 0;
        rxring[i].errors  = 0;
        rxring[i].length  = 0;
        rxring[i].addr    = NIC_RX_BUF_BASE + (uint64_t)i * NIC_RX_BUF_SIZE;
        last_rearmed = i;
        received++;
    }

    /* Give re-armed slots back to HW in one RDT write */
    if (last_rearmed >= 0) {
        g_nic.rx_tail = last_rearmed;
        nic_write32(mmio, E1000_RDT, (uint32_t)last_rearmed);
    }

    if (received == 0)
        uart_puts("No frames received (no DD bits set).\r\n");
    else {
        uart_puts("\r\nTotal received: ");
        uart_putc('0' + received);
        uart_puts("\r\n");
    }

    uart_puts("RDH: "); print_hex32(nic_read32(mmio, E1000_RDH));
    uart_puts("  RDT: "); print_hex32(nic_read32(mmio, E1000_RDT));
    uart_puts("\r\n");
    uart_puts("===========================\r\n");
}


/* ── NIC interrupt handler — called from m_trap_handler ────────────────── */

/*
 * Called when APLIC delivers the NIC's IRQ.
 * Read-and-clear ICR (reading ICR clears all indicated causes on e1000e).
 * Record what fired, bump counters. Keep it short — we're in trap context.
 */
void nic_irq_handler(void) {
    uint32_t icr = nic_read32(g_nic.mmio, E1000_ICR);  /* read-to-clear */
    g_nic.irq_count++;
    if (icr & E1000_ICR_RXT0) {
        g_nic.irq_frames++;
        /* Opportunistically learn gateway MAC from any ARP reply in ring */
        if (!g_nic.gw_mac_valid) {
            volatile e1000_rx_desc_t *rxring =
                (volatile e1000_rx_desc_t *)(uintptr_t)NIC_RX_RING_BASE;
            for (int i = 0; i < NIC_RX_RING_LEN; i++) {
                if (!(rxring[i].status & E1000_RXD_STAT_DD)) continue;
                volatile uint8_t *buf = (volatile uint8_t *)(uintptr_t)
                    (NIC_RX_BUF_BASE + (uint64_t)i * NIC_RX_BUF_SIZE);
                /* ARP reply from 10.0.2.2 */
                if (buf[12]==0x08 && buf[13]==0x06 &&
                    buf[20]==0x00 && buf[21]==0x02 &&
                    buf[28]==10   && buf[29]==0 &&
                    buf[30]==2    && buf[31]==2) {
                    for (int b = 0; b < 6; b++) g_nic.gw_mac[b] = buf[22+b];
                    g_nic.gw_mac_valid = 1;
                }
            }
        }
    }
    /* TXDW/TXQE: TX done — nothing to do beyond clearing */
}

/* ── nic-irq! — send ARP and verify interrupt delivery ─────────────────── */

void do_nic_irq(void) {
    uart_puts("\r\nNIC IRQ Test (APLIC)\r\n");
    uart_puts("====================\r\n");

    if (!g_nic.ready) {
        uart_puts("NIC not initialised — run nic-init! first.\r\n");
        return;
    }

    uart_puts("APLIC IRQ:       "); print_hex8((uint8_t)g_nic.irq);
    uart_puts("  (slot "); uart_putc('0' + (uint8_t)(g_nic.irq - 32));
    uart_puts(" -> 32+slot)\r\n");
    uart_puts("IMS:             0x"); print_hex32(nic_read32(g_nic.mmio, E1000_IMS)); uart_puts("\r\n");

    g_nic.irq_count  = 0;
    g_nic.irq_frames = 0;

    /* Re-arm RX ring: only reset descriptor status and buffer pointers.
     * Do NOT write RDH — it is read-only while RCTL.EN=1.
     * Advance RDT to give all slots back to HW from current RDH position. */
    volatile e1000_rx_desc_t *rxring =
        (volatile e1000_rx_desc_t *)(uintptr_t)NIC_RX_RING_BASE;
    for (int i = 0; i < NIC_RX_RING_LEN; i++) {
        rxring[i].status = 0;
        rxring[i].errors = 0;
        rxring[i].length = 0;
        rxring[i].addr   = NIC_RX_BUF_BASE + (uint64_t)i * NIC_RX_BUF_SIZE;
    }
    /* Set RDT = RDH - 1 (mod N) to give all N-1 slots to HW */
    uint32_t rdh_now = nic_read32(g_nic.mmio, E1000_RDH);
    uint32_t new_rdt = (rdh_now + NIC_RX_RING_LEN - 1) % NIC_RX_RING_LEN;
    nic_write32(g_nic.mmio, E1000_RDT, new_rdt);
    g_nic.rx_tail = (int)new_rdt;

    uart_puts("RDH before TX:   "); print_hex32(rdh_now); uart_puts("\r\n");
    uart_puts("RDT written:     "); print_hex32(new_rdt); uart_puts("\r\n");
    uart_puts("TDH before TX:   "); print_hex32(nic_read32(g_nic.mmio, E1000_TDH)); uart_puts("\r\n");

    /* Capture baseline BEFORE clearing ICR and kicking TX.
     * The IRQ can fire as soon as ICR is cleared (if INTA# was already
     * asserted) or as soon as the reply arrives after the kick.
     * Either way, any increment to irq_count after this point is a win. */
    unsigned int before = g_nic.irq_count;

    /* Clear ICR immediately before kick — ensures INTA# is deasserted
     * so APLIC will see a clean rising edge when the reply arrives */
    nic_read32(g_nic.mmio, E1000_ICR);

    /* Send ARP — SLIRP replies with ARP reply, triggering RXT0 -> INTA# */
    uart_puts("Sending ARP request...\r\n");
    volatile uint8_t *frame = (volatile uint8_t *)(uintptr_t)NIC_TX_BUF_BASE;
    build_arp_frame(frame);
    nic_tx_kick(NIC_TX_BUF_BASE, ARP_FRAME_LEN);

    /* Poll irq_count — IRQ handler increments it on each trap */
    int timeout = 2000000;
    while (g_nic.irq_count == before && --timeout > 0)
        __asm__ volatile ("nop");

    uart_puts("====================\r\n");
    if (g_nic.irq_count != before) {
        uart_puts("IRQ fired!       count="); print_hex32(g_nic.irq_count); uart_puts("\r\n");
        uart_puts("RX frames:       "); print_hex32(g_nic.irq_frames); uart_puts("\r\n");
        uart_puts("RDH after IRQ:   "); print_hex32(nic_read32(g_nic.mmio, E1000_RDH)); uart_puts("\r\n");
        uart_puts("TDH after TX:    "); print_hex32(nic_read32(g_nic.mmio, E1000_TDH)); uart_puts("\r\n");
        uart_puts("Result: PASS — interrupt delivered via APLIC\r\n");
    } else {
        uart_puts("TIMEOUT — no IRQ received.\r\n");
        uart_puts("irq_count:  "); print_hex32(g_nic.irq_count); uart_puts("\r\n");
        uart_puts("IMS:        0x"); print_hex32(nic_read32(g_nic.mmio, E1000_IMS)); uart_puts("\r\n");
        uart_puts("ICR:        0x"); print_hex32(nic_read32(g_nic.mmio, E1000_ICR)); uart_puts("\r\n");
        uart_puts("RDH:        "); print_hex32(nic_read32(g_nic.mmio, E1000_RDH)); uart_puts("\r\n");
        uart_puts("TDH:        "); print_hex32(nic_read32(g_nic.mmio, E1000_TDH)); uart_puts("\r\n");
    }
    uart_puts("====================\r\n");
}

/* ── do_nic_ping — send ICMP echo request to 10.0.2.2, print reply ──────── */

/*
 * Frame layout (58 bytes, no FCS):
 *   [  0.. 5]  Ethernet dst  = gw_mac
 *   [  6..11]  Ethernet src  = our MAC
 *   [ 12..13]  Ethertype     = 0x0800 (IPv4)
 *   [ 14..33]  IP header     (20 bytes, no options)
 *   [ 34..41]  ICMP header   (8 bytes)
 *   [ 42..57]  ICMP payload  "RISCVDVConsole!!" (16 bytes)
 */

#define PING_PAYLOAD_LEN  16
#define PING_ICMP_LEN     (8 + PING_PAYLOAD_LEN)   /* 24 */
#define PING_IP_LEN       (20 + PING_ICMP_LEN)     /* 44 */
#define PING_FRAME_LEN    (14 + PING_IP_LEN)        /* 58 */

/* Our guest IP and gateway IP */
#define GUEST_IP0  10
#define GUEST_IP1   0
#define GUEST_IP2   2
#define GUEST_IP3  15

#define GW_IP0  10
#define GW_IP1   0
#define GW_IP2   2
#define GW_IP3   2

static uint16_t ip_checksum(volatile uint8_t *buf, int len) {
    uint32_t sum = 0;
    for (int i = 0; i < len - 1; i += 2)
        sum += (uint32_t)((buf[i] << 8) | buf[i+1]);
    if (len & 1) sum += (uint32_t)(buf[len-1] << 8);
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (uint16_t)(~sum);
}

/* ARP resolve: send ARP request and poll RX ring until gw_mac is learned */
static int nic_arp_resolve(void) {
    if (g_nic.gw_mac_valid) return 1;

    uart_puts("ARP resolving 10.0.2.2...\r\n");

    /* Re-arm RX ring */
    volatile e1000_rx_desc_t *rxring =
        (volatile e1000_rx_desc_t *)(uintptr_t)NIC_RX_RING_BASE;
    for (int i = 0; i < NIC_RX_RING_LEN; i++) {
        rxring[i].status = 0;
        rxring[i].errors = 0;
        rxring[i].length = 0;
        rxring[i].addr   = NIC_RX_BUF_BASE + (uint64_t)i * NIC_RX_BUF_SIZE;
    }
    uint32_t rdh_now = nic_read32(g_nic.mmio, E1000_RDH);
    uint32_t new_rdt = (rdh_now + NIC_RX_RING_LEN - 1) % NIC_RX_RING_LEN;
    nic_write32(g_nic.mmio, E1000_RDT, new_rdt);
    g_nic.rx_tail = (int)new_rdt;

    /* Send ARP request */
    volatile uint8_t *frame = (volatile uint8_t *)(uintptr_t)NIC_TX_BUF_BASE;
    build_arp_frame(frame);
    nic_read32(g_nic.mmio, E1000_ICR);
    nic_tx_kick(NIC_TX_BUF_BASE, ARP_FRAME_LEN);

    /* Poll RX ring for ARP reply — timeout ~1M iterations */
    for (int t = 0; t < 1000000 && !g_nic.gw_mac_valid; t++) {
        for (int i = 0; i < NIC_RX_RING_LEN; i++) {
            if (!(rxring[i].status & E1000_RXD_STAT_DD)) continue;
            volatile uint8_t *buf = (volatile uint8_t *)(uintptr_t)
                (NIC_RX_BUF_BASE + (uint64_t)i * NIC_RX_BUF_SIZE);
            if (buf[12]==0x08 && buf[13]==0x06 &&
                buf[20]==0x00 && buf[21]==0x02 &&
                buf[28]==GW_IP0 && buf[29]==GW_IP1 &&
                buf[30]==GW_IP2 && buf[31]==GW_IP3) {
                for (int b = 0; b < 6; b++) g_nic.gw_mac[b] = buf[22+b];
                g_nic.gw_mac_valid = 1;
            }
            /* re-arm this slot */
            rxring[i].status = 0;
            rxring[i].addr   = NIC_RX_BUF_BASE + (uint64_t)i * NIC_RX_BUF_SIZE;
            nic_write32(g_nic.mmio, E1000_RDT, (uint32_t)i);
        }
    }

    if (g_nic.gw_mac_valid) {
        uart_puts("GW MAC:          ");
        for (int b = 0; b < 6; b++) {
            print_hex8(g_nic.gw_mac[b]); if (b<5) uart_putc(':');
        }
        uart_puts("\r\n");
        return 1;
    }
    uart_puts("ARP timeout — could not resolve 10.0.2.2\r\n");
    return 0;
}

void do_nic_ping(void) {
    uart_puts("\r\nping 10.0.2.2\r\n");
    uart_puts("==============\r\n");

    if (!g_nic.ready) {
        uart_puts("Running nic-init! first...\r\n");
        do_nic_init();
        if (!g_nic.ready) return;
    }

    /* Resolve gateway MAC if needed */
    if (!nic_arp_resolve()) return;

    /* ── Build ICMP echo request frame ── */
    volatile uint8_t *f = (volatile uint8_t *)(uintptr_t)NIC_TX_BUF_BASE;

    /* Ethernet header */
    for (int i = 0; i < 6; i++) f[i]   = g_nic.gw_mac[i];  /* dst */
    for (int i = 0; i < 6; i++) f[6+i] = g_nic.mac[i];      /* src */
    f[12] = 0x08; f[13] = 0x00;                               /* IPv4 */

    /* IP header (20 bytes at offset 14) */
    f[14] = 0x45;                        /* version=4, IHL=5 */
    f[15] = 0x00;                        /* DSCP/ECN */
    f[16] = (uint8_t)(PING_IP_LEN >> 8);
    f[17] = (uint8_t)(PING_IP_LEN & 0xFF);
    f[18] = 0x00; f[19] = 0x01;         /* identification */
    f[20] = 0x00; f[21] = 0x00;         /* flags / fragment offset */
    f[22] = 64;                          /* TTL */
    f[23] = 0x01;                        /* protocol: ICMP */
    f[24] = 0x00; f[25] = 0x00;         /* checksum placeholder */
    f[26] = GUEST_IP0; f[27] = GUEST_IP1;
    f[28] = GUEST_IP2; f[29] = GUEST_IP3; /* src IP */
    f[30] = GW_IP0; f[31] = GW_IP1;
    f[32] = GW_IP2; f[33] = GW_IP3;      /* dst IP */

    uint16_t ip_cksum = ip_checksum(&f[14], 20);
    f[24] = (uint8_t)(ip_cksum >> 8);
    f[25] = (uint8_t)(ip_cksum & 0xFF);

    /* ICMP header (8 bytes at offset 34) */
    f[34] = 0x08;                        /* type: echo request */
    f[35] = 0x00;                        /* code: 0 */
    f[36] = 0x00; f[37] = 0x00;         /* checksum placeholder */
    f[38] = 0x12; f[39] = 0x34;         /* identifier */
    f[40] = 0x00; f[41] = 0x01;         /* sequence number */

    /* ICMP payload (16 bytes at offset 42) */
    const char *payload = "RISCVDVConsole!!";
    for (int i = 0; i < PING_PAYLOAD_LEN; i++) f[42+i] = (uint8_t)payload[i];

    /* ICMP checksum covers header + payload */
    uint16_t icmp_cksum = ip_checksum(&f[34], PING_ICMP_LEN);
    f[36] = (uint8_t)(icmp_cksum >> 8);
    f[37] = (uint8_t)(icmp_cksum & 0xFF);

    /* Print the frame we're sending */
    uart_puts("Sending:         ICMP echo request -> 10.0.2.2\r\n");
    uart_puts("IP cksum:        0x"); print_hex16(ip_cksum); uart_puts("\r\n");
    uart_puts("ICMP cksum:      0x"); print_hex16(icmp_cksum); uart_puts("\r\n");

    /* Re-arm RX ring */
    volatile e1000_rx_desc_t *rxring =
        (volatile e1000_rx_desc_t *)(uintptr_t)NIC_RX_RING_BASE;
    for (int i = 0; i < NIC_RX_RING_LEN; i++) {
        rxring[i].status = 0;
        rxring[i].errors = 0;
        rxring[i].length = 0;
        rxring[i].addr   = NIC_RX_BUF_BASE + (uint64_t)i * NIC_RX_BUF_SIZE;
    }
    uint32_t rdh_now = nic_read32(g_nic.mmio, E1000_RDH);
    nic_write32(g_nic.mmio, E1000_RDT,
                (rdh_now + NIC_RX_RING_LEN - 1) % NIC_RX_RING_LEN);

    /* Kick TX */
    nic_read32(g_nic.mmio, E1000_ICR);
    nic_tx_kick(NIC_TX_BUF_BASE, PING_FRAME_LEN);

    /* Poll RX ring for ICMP echo reply (type=0) */
    int found = 0;
    for (int t = 0; t < 2000000 && !found; t++) {
        for (int i = 0; i < NIC_RX_RING_LEN && !found; i++) {
            if (!(rxring[i].status & E1000_RXD_STAT_DD)) continue;
            volatile uint8_t *r = (volatile uint8_t *)(uintptr_t)
                (NIC_RX_BUF_BASE + (uint64_t)i * NIC_RX_BUF_SIZE);
            /* IPv4 ICMP echo reply: ethertype=0x0800, proto=1, type=0 */
            if (r[12]==0x08 && r[13]==0x00 && r[23]==0x01 && r[34]==0x00) {
                uint16_t rlen = rxring[i].length;
                uart_puts("==============\r\n");
                uart_puts("Reply received!\r\n");
                uart_puts("From:            ");
                print_ip(r[26], r[27], r[28], r[29]);
                uart_puts("\r\n");
                uart_puts("To:              ");
                print_ip(r[30], r[31], r[32], r[33]);
                uart_puts("\r\n");
                uart_puts("ICMP type:       0x"); print_hex8(r[34]);
                uart_puts("  code: 0x"); print_hex8(r[35]);
                uart_puts("\r\n");
                uart_puts("ID:              0x"); print_hex16((uint16_t)((r[38]<<8)|r[39]));
                uart_puts("  seq: 0x"); print_hex16((uint16_t)((r[40]<<8)|r[41]));
                uart_puts("\r\n");
                uart_puts("Payload:         ");
                for (int b = 42; b < 42 + PING_PAYLOAD_LEN && b < rlen; b++)
                    uart_putc((char)r[b]);
                uart_puts("\r\n");
                uart_puts("TTL:             "); print_dec8(r[22]); uart_puts("\r\n");
                uart_puts("Result: PASS\r\n");
                found = 1;
                /* re-arm */
                rxring[i].status = 0;
                rxring[i].addr   = NIC_RX_BUF_BASE + (uint64_t)i * NIC_RX_BUF_SIZE;
                nic_write32(g_nic.mmio, E1000_RDT, (uint32_t)i);
            } else {
                /* not our reply — re-arm and keep looking */
                rxring[i].status = 0;
                rxring[i].addr   = NIC_RX_BUF_BASE + (uint64_t)i * NIC_RX_BUF_SIZE;
                nic_write32(g_nic.mmio, E1000_RDT, (uint32_t)i);
            }
        }
    }

    if (!found) {
        uart_puts("==============\r\n");
        uart_puts("TIMEOUT — no ICMP reply received.\r\n");
        uart_puts("RDH: "); print_hex32(nic_read32(g_nic.mmio, E1000_RDH));
        uart_puts("  TDH: "); print_hex32(nic_read32(g_nic.mmio, E1000_TDH));
        uart_puts("\r\n");
    }
    uart_puts("==============\r\n");
}
