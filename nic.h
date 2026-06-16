/*
 * ============================================================================
 * RISC-V DV NIC Console by Mikhael Lerman https://checkthisresume.com
 * ============================================================================
 * Copyright (c) 2026 Mikhael Lerman (https://checkthisresume.com)
 *
 * This software is released under the terms of the MIT License.
 */

#ifndef NIC_H
#define NIC_H

#include <stdint.h>

/* ── e1000e PCI identity ─────────────────────────────────────────────────── */
#define E1000E_VENDOR_ID        0x8086
#define E1000E_DEVICE_ID        0x10D3   /* 82574L — what QEMU -device e1000e emulates */

/* ── e1000e MMIO register offsets (BAR0) ─────────────────────────────────── */

/* General control / status */
#define E1000_CTRL              0x0000   /* Device Control */
#define E1000_STATUS            0x0008   /* Device Status  */
#define E1000_EECD              0x0010   /* EEPROM Control */
#define E1000_EERD              0x0014   /* EEPROM Read    */
#define E1000_CTRL_EXT          0x0018   /* Extended Device Control */
#define E1000_MDIC              0x0020   /* MDI Control (PHY access) */

/* Interrupt registers */
#define E1000_ICR               0x00C0   /* Interrupt Cause Read  */
#define E1000_ICS               0x00C8   /* Interrupt Cause Set   */
#define E1000_IMS               0x00D0   /* Interrupt Mask Set    */
#define E1000_IMC               0x00D8   /* Interrupt Mask Clear  */

/* Receive registers */
#define E1000_RCTL              0x0100   /* Receive Control */
#define E1000_RDBAL             0x2800   /* RX Desc Base Lo */
#define E1000_RDBAH             0x2804   /* RX Desc Base Hi */
#define E1000_RDLEN             0x2808   /* RX Desc Ring Length (bytes) */
#define E1000_RDH               0x2810   /* RX Desc Head */
#define E1000_RDT               0x2818   /* RX Desc Tail */
#define E1000_RXDCTL            0x2828   /* RX Descriptor Control */

/* Transmit registers */
#define E1000_TCTL              0x0400   /* Transmit Control */
#define E1000_TIPG              0x0410   /* TX Inter-Packet Gap */
#define E1000_TDBAL             0x3800   /* TX Desc Base Lo */
#define E1000_TDBAH             0x3804   /* TX Desc Base Hi */
#define E1000_TDLEN             0x3808   /* TX Desc Ring Length (bytes) */
#define E1000_TDH               0x3810   /* TX Desc Head */
#define E1000_TDT               0x3818   /* TX Desc Tail */
#define E1000_TXDCTL            0x3828   /* TX Descriptor Control */

/* Station MAC address */
#define E1000_RAL0              0x5400   /* Receive Address Low  [31:0]  */
#define E1000_RAH0              0x5404   /* Receive Address High [47:32] + AV bit */

/* ── CTRL register bits ──────────────────────────────────────────────────── */
#define E1000_CTRL_RST          (1u << 26)   /* Software reset (self-clearing) */
#define E1000_CTRL_SLU          (1u << 6)    /* Set Link Up */
#define E1000_CTRL_ASDE         (1u << 5)    /* Auto-Speed Detection Enable */

/* ── STATUS register bits ───────────────────────────────────────────────── */
#define E1000_STATUS_LU         (1u << 1)    /* Link Up */
#define E1000_STATUS_SPEED_MASK (3u << 6)
#define E1000_STATUS_SPEED_10   (0u << 6)
#define E1000_STATUS_SPEED_100  (1u << 6)
#define E1000_STATUS_SPEED_1000 (2u << 6)

/* ── RCTL bits ──────────────────────────────────────────────────────────── */
#define E1000_RCTL_EN           (1u << 1)    /* Receiver Enable */
#define E1000_RCTL_BAM          (1u << 15)   /* Broadcast Accept Mode */
#define E1000_RCTL_BSIZE_2048   (0u << 16)   /* Buffer size 2048 bytes */
#define E1000_RCTL_SECRC        (1u << 26)   /* Strip Ethernet CRC */

/* ── TCTL bits ──────────────────────────────────────────────────────────── */
#define E1000_TCTL_EN           (1u << 1)    /* Transmit Enable */
#define E1000_TCTL_PSP          (1u << 3)    /* Pad Short Packets */
#define E1000_TCTL_CT_SHIFT     4            /* Collision Threshold */
#define E1000_TCTL_COLD_SHIFT   12           /* Collision Distance */

/* ── RAH0 bits ──────────────────────────────────────────────────────────── */
#define E1000_RAH_AV            (1u << 31)   /* Address Valid */

/* ── ICR / IMS bits of interest ─────────────────────────────────────────── */
#define E1000_ICR_TXDW          (1u << 0)    /* TX Descriptor Written Back */
#define E1000_ICR_TXQE          (1u << 1)    /* TX Queue Empty */
#define E1000_ICR_LSC           (1u << 2)    /* Link Status Change */
#define E1000_ICR_RXO           (1u << 6)    /* Receiver Overrun */
#define E1000_ICR_RXT0          (1u << 7)    /* RX Timer Interrupt */

/* ── BAR0 MMIO size ─────────────────────────────────────────────────────── */
#define E1000E_MMIO_SIZE        0x20000UL    /* 128 KB */

/* NIC MMIO base — sits after EDU's 4MB window at 0x40000000 */
#define NIC_MMIO_BASE           0x40400000UL

/* ── Descriptor structures ──────────────────────────────────────────────── */

/* Legacy TX descriptor (16 bytes) */
typedef struct {
    uint64_t addr;        /* Buffer address */
    uint16_t length;      /* Byte count */
    uint8_t  cso;         /* Checksum offset */
    uint8_t  cmd;         /* Command byte */
    uint8_t  status;      /* Status / reserved */
    uint8_t  css;         /* Checksum start */
    uint16_t special;     /* VLAN tag etc. */
} __attribute__((packed)) e1000_tx_desc_t;

/* TX cmd bits */
#define E1000_TXD_CMD_EOP       (1u << 0)   /* End of Packet */
#define E1000_TXD_CMD_IFCS      (1u << 1)   /* Insert FCS */
#define E1000_TXD_CMD_RS        (1u << 3)   /* Report Status */
#define E1000_TXD_STAT_DD       (1u << 0)   /* Descriptor Done */

/* Legacy RX descriptor (16 bytes) */
typedef struct {
    uint64_t addr;        /* Buffer address (written by driver) */
    uint16_t length;      /* Bytes received (written by HW) */
    uint16_t csum;        /* Checksum */
    uint8_t  status;      /* Status bits */
    uint8_t  errors;      /* Error bits */
    uint16_t special;
} __attribute__((packed)) e1000_rx_desc_t;

/* RX status bits */
#define E1000_RXD_STAT_DD       (1u << 0)   /* Descriptor Done */
#define E1000_RXD_STAT_EOP      (1u << 1)   /* End of Packet */

/* ── Descriptor ring sizing ─────────────────────────────────────────────── */
#define NIC_TX_RING_LEN         8            /* number of TX descriptors     */
#define NIC_RX_RING_LEN         8            /* number of RX descriptors     */
#define NIC_RX_BUF_SIZE         2048         /* bytes per RX buffer          */

/* Placement in RAM — well above the firmware, safely below free RAM.
 * e1000e requires TDLEN/RDLEN to be multiples of 128 bytes.
 * Layout (all 128-byte aligned):
 *   NIC_TX_RING_BASE  : 8 × 16 = 128 bytes  TX descriptors
 *   NIC_RX_RING_BASE  : 8 × 16 = 128 bytes  RX descriptors
 *   NIC_TX_BUF_BASE   : 1 × 2048    bytes   single TX packet buffer
 *   NIC_RX_BUF_BASE   : 8 × 2048    bytes   RX packet buffers
 */
#define NIC_TX_RING_BASE        0x84100000UL
#define NIC_RX_RING_BASE        0x84100080UL
#define NIC_TX_BUF_BASE         0x84100100UL
#define NIC_RX_BUF_BASE         0x84100900UL

/* ── Shared NIC state (init once, reused by tx/rx commands) ─────────────── */
typedef struct {
    uint64_t mmio;          /* BAR0 base address                */
    uint8_t  mac[6];        /* our MAC from RAL0/RAH0           */
    int      ready;         /* 1 after nic-init! succeeds       */
    int      irq;           /* APLIC IRQ number (32 + PCI slot) */
    volatile unsigned int irq_count;  /* incremented by nic_irq_handler   */
    volatile unsigned int irq_frames; /* RX frames caught via interrupt    */
    int      tx_head;       /* next TX descriptor slot to use   */
    int      rx_tail;       /* next RDT value to write on re-arm */
    uint8_t  gw_mac[6];    /* gateway MAC learned from ARP reply */
    int      gw_mac_valid; /* 1 once gw_mac is populated         */
} nic_state_t;

extern nic_state_t g_nic;

/* ── Prototypes ─────────────────────────────────────────────────────────── */
void do_nic_info(void);
void do_pci_list(void);
void do_nic_init(void);
void do_nic_tx(void);
void do_nic_rx(void);
void do_nic_irq(void);
void do_nic_ping(void);
void nic_irq_handler(void);

#endif /* NIC_H */
