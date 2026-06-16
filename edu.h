/*
 * ============================================================================
 * RISC-V DV EDU Console by Mikhael Lerman https://checkthisresume.com
 * ============================================================================
 * Copyright (c) 2026 Mikhael Lerman (https://checkthisresume.com)
 *
 * This software is released under the terms of the MIT License.
 */

#ifndef EDU_H
#define EDU_H

#include <stdint.h>

/* ── EDU MMIO register offsets ─────────────────────────────────────────── */
#define EDU_OFF_IDENT           0x00  /* Device identification (read-only) */
#define EDU_OFF_LIVENESS        0x04  /* Liveness check                    */
#define EDU_OFF_FACTORIAL       0x08  /* Factorial computation              */
#define EDU_OFF_STATUS          0x20  /* Device status                     */
#define EDU_OFF_INT_STATUS_RO   0x24  /* Interrupt status (read-only)      */
#define EDU_OFF_INT_RAISE_WO    0x60  /* Raise interrupt (write-only)      */
#define EDU_OFF_INT_ACK_WO      0x64  /* Acknowledge interrupt (write-only)*/

/* DMA registers */
#define EDU_OFF_DMA_SRC_ADDR    0x80  /* DMA source address (64-bit)       */
#define EDU_OFF_DMA_DST_ADDR    0x88  /* DMA destination address (64-bit)  */
#define EDU_OFF_DMA_COUNT       0x90  /* Byte count                        */
#define EDU_OFF_DMA_CMD         0x98  /* DMA command                       */

/* EDU internal buffer */
#define EDU_INTERNAL_BUF_OFFSET 0x40000UL
#define EDU_INTERNAL_BUF_SIZE   4096U

/* ── PCI ECAM ───────────────────────────────────────────────────────────── */
#define PCI_ECAM_BASE           0x30000000UL
#define PCI_BUS_SHIFT           20
#define PCI_DEV_SHIFT           15
#define PCI_FUNC_SHIFT          12
#define PCI_MMIO_BASE           0x40000000UL

/* PCI config space offsets */
#define PCI_VENDOR_DEVICE_OFFSET        0x00
#define PCI_COMMAND_STATUS_OFFSET       0x04
#define PCI_REVID_CLASS_OFFSET          0x08
#define PCI_HDRTYPE_CACHELINE_OFFSET    0x0C
#define PCI_BAR0_REGISTER_OFFSET        0x10
#define PCI_BAR1_REGISTER_OFFSET        0x14
#define PCI_SUBSYSTEM_DID_VID_OFFSET    0x2C
#define PCI_EXP_ROM_ADDR_OFFSET         0x30
#define PCI_CAP_POINTER_OFFSET          0x34
#define PCI_INTERRUPT_PIN_LINE_OFFSET   0x3C

/* PCI masks */
#define PCI_VENDOR_ID_MASK      0xFFFFUL
#define PCI_DEVICE_ID_MASK      0xFFFF0000UL
#define PCI_DEVICE_ID_SHIFT     0x10
#define PCI_STATUS_MASK         0xFFFF0000UL
#define PCI_CAP_POINTER_MASK    0xFFUL
#define PCI_BUS_VAL_MASK        0xFF
#define PCI_DEV_VAL_MASK        0x1F
#define PCI_FUNC_VAL_MASK       0x7

/* PCI capability */
#define CAPABILITY_ID_MASK      0xFFUL
#define CAPABILITY_POINTER_MASK 0xFF00UL
#define CAPABILITY_POINTER_SHIFT 0x8
#define PCI_MSI_CAPABILITY_ID   0x05
#define NO_NEXT_CAPABILITY      0x00

/* PCI MSI offsets */
#define PCI_MSI_ENABLE          0x1UL
#define PCI_MSI_64BIT           0x80UL
#define PCI_MSI_CAP_HEADER_OFFSET       0x00
#define PCI_MSI_CAP_MSG_ADDR_OFFSET     0x04
#define PCI_MSI_CAP_MSG_UPR_ADDR_OFFSET 0x08
#define PCI_MSI_CAP_MSG_DATA            0x0C
#define PCI_MSI_MSG_CONTROL_SHIFT       0x10

/* EDU device IDs */
#define EDU_DMA_VENDOR_ID       0x1234
#define EDU_DMA_DEVICE_ID       0x11E8

/* EDU interrupt config */
#define EDU_DMA_INTERRUPT_LINE  0xA
#define EDU_DMA_INTERRUPT_PINA  0x1
#define PCI_INTERRUPT_PIN_SHIFT 0x8

/* DMA command flags */
#define EDU_START_TRANSFER      0x1
#define RAM_TO_EDU_TRANSFER     0x0
#define EDU_TO_RAM_TRANSFER     0x2
#define EDU_RAISE_INTERRUPT     0x4
#define EDU_MSI_DATA            0x01

/* ── MMIO helpers ───────────────────────────────────────────────────────── */
static inline uint32_t mmr_read32(uint64_t base, uint32_t off) {
    return *(volatile uint32_t *)(uintptr_t)(base + off);
}
static inline void mmr_write32(uint64_t base, uint32_t off, uint32_t val) {
    *(volatile uint32_t *)(uintptr_t)(base + off) = val;
}
static inline uint64_t mmr_read64(uint64_t base, uint32_t off) {
    return *(volatile uint64_t *)(uintptr_t)(base + off);
}
static inline void mmr_write64(uint64_t base, uint32_t off, uint64_t val) {
    *(volatile uint64_t *)(uintptr_t)(base + off) = val;
}

/* ── CLINT mtime (for elapsed-time reporting) ───────────────────────────── */
#define CLINT_MTIME_ADDR    0x0200bff8UL   /* shared 64-bit counter          */
#define CLINT_MTIME_HZ      10000000UL     /* QEMU virt: 10 MHz              */

/* ── LFSR parameters ────────────────────────────────────────────────────── */
/*
 * 32-bit Galois LFSR, maximal-length polynomial x^32+x^7+x^5+x^3+x^2+x+1.
 * Taps mask 0x80000057.  Period = 2^32 - 1 (~4 billion states).
 * Seed is arbitrary non-zero constant; same seed → same sequence always.
 */
#define LFSR_SEED           0xACE1ACE1UL
#define LFSR_POLY           0x80000057UL

/* Free RAM: from end of last linker stack to top of 128 MB region */
#define RAM_BASE            0x80000000UL
#define RAM_SIZE_BYTES      (128UL * 1024UL * 1024UL)
#define RAM_TOP             (RAM_BASE + RAM_SIZE_BYTES)   /* 0x88000000 */

/* DMA chunk size — must equal EDU internal buffer (4 KB) */
#define LFSR_CHUNK_SIZE     EDU_INTERNAL_BUF_SIZE         /* 4096 */

/* ── LFSR block geometry ────────────────────────────────────────────────── */
/*
 * Free RAM is divided into NUM_BLOCKS equal blocks, one per hart slot.
 * Each block gets an independent seed derived from LFSR_SEED so any
 * block can be verified independently without knowing the others.
 * Block count is fixed at NUM_HARTS_MAX (16) regardless of -smp N so
 * edu-lfsr! and cores-lfsr? always agree on geometry.
 */
#define NUM_HARTS_MAX       16
#define LFSR_SEED_MIX       0x9E3779B9UL   /* golden-ratio constant */

/* Per-block seed: seed[i] = LFSR_SEED ^ (i * LFSR_SEED_MIX), never 0 */
static inline uint32_t lfsr_block_seed(int block) {
    uint32_t s = (uint32_t)(LFSR_SEED ^ ((uint32_t)block * LFSR_SEED_MIX));
    return (s == 0) ? 1u : s;   /* LFSR must never be seeded with 0 */
}

/* ── Shared worker state (defined in edu.c, used by cores-lfsr?) ─────────── */
/*
 * Hart 0 fills these before dispatching secondary harts.
 * Each hart reads its own slot, verifies, writes result, sets done flag.
 */
extern volatile uint64_t lfsr_block_addr[NUM_HARTS_MAX];  /* start addr */
extern volatile uint64_t lfsr_block_len[NUM_HARTS_MAX];   /* byte count */
extern volatile uint64_t lfsr_result[NUM_HARTS_MAX];      /* mismatches  */
extern volatile uint32_t lfsr_done[NUM_HARTS_MAX];        /* 1 = finished */

/* The worker function secondary harts jump to via hart_entry */
void lfsr_worker(void);

/* ── IMSIC (used in IMSIC_MODE build only) ──────────────────────────────── */
#define IMSIC_M_HART0_BASE  0x24000000UL  /* M-mode interrupt file, hart 0  */
#define IMSIC_M_HART_STRIDE 0x1000UL      /* per-hart stride                */
#define IMSIC_EIDELIVERY    0x70          /* miselect: interrupt delivery enable */
#define IMSIC_EITHRESHOLD   0x72          /* miselect: interrupt threshold       */
#define IMSIC_EIPx(n)       (0x80 + (n)) /* miselect: pending register n        */
#define IMSIC_EIEx(n)       (0xC0 + (n)) /* miselect: enable register n         */
#define EDU_MSI_IDENTITY    33            /* interrupt identity written by EDU */

/* ── Function prototypes ────────────────────────────────────────────────── */
uint32_t pci_config_read32(uint8_t bus, uint8_t dev, uint8_t func, uint16_t off);
void     pci_config_write32(uint8_t bus, uint8_t dev, uint8_t func, uint16_t off, uint32_t val);
uint16_t find_edu_device(void);
void     wait_dma_done(uint64_t edu_mmio_base);
uint16_t find_msi_capability(uint8_t bus, uint8_t dev, uint8_t func);

/* EDU console commands */
void do_edu_info(void);
void do_edu_dma(void);
void do_edu_irq(void);
void do_edu_lfsr_write(void);
void do_edu_lfsr_verify(void);
void do_cores_lfsr(void);
#ifdef IMSIC_MODE
void do_imsic(void);
#endif

#endif /* EDU_H */
