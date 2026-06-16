/*
 * ============================================================================
 * RISC-V DV EDU Console by Mikhael Lerman https://checkthisresume.com
 * ============================================================================
 * Copyright (c) 2026 Mikhael Lerman (https://checkthisresume.com)
 *
 * This software is released under the terms of the MIT License.
 */

#include "edu.h"

void uart_puts(const char *s);
void uart_putc(char c);

/* ── PCI config space access ────────────────────────────────────────────── */

uint32_t pci_config_read32(uint8_t bus, uint8_t dev, uint8_t func, uint16_t off) {
    uintptr_t addr = PCI_ECAM_BASE
                   + ((uintptr_t)bus  << PCI_BUS_SHIFT)
                   + ((uintptr_t)dev  << PCI_DEV_SHIFT)
                   + ((uintptr_t)func << PCI_FUNC_SHIFT)
                   + off;
    return *(volatile uint32_t *)addr;
}

void pci_config_write32(uint8_t bus, uint8_t dev, uint8_t func, uint16_t off, uint32_t val) {
    uintptr_t addr = PCI_ECAM_BASE
                   + ((uintptr_t)bus  << PCI_BUS_SHIFT)
                   + ((uintptr_t)dev  << PCI_DEV_SHIFT)
                   + ((uintptr_t)func << PCI_FUNC_SHIFT)
                   + off;
    *(volatile uint32_t *)addr = val;
}

/* ── Find EDU device by scanning PCI bus 0 ──────────────────────────────── */

uint16_t find_edu_device(void) {
    for (uint8_t dev = 0; dev < 32; dev++) {
        uint32_t id = pci_config_read32(0, dev, 0, PCI_VENDOR_DEVICE_OFFSET);
        uint16_t vendor = id & PCI_VENDOR_ID_MASK;
        uint16_t device = (id >> PCI_DEVICE_ID_SHIFT) & 0xFFFF;
        if (vendor == EDU_DMA_VENDOR_ID && device == EDU_DMA_DEVICE_ID)
            return (0 << 8) | (dev << 3) | 0;
    }
    return 0xFFFF;  /* not found */
}

/* ── Wait for DMA to complete (poll cmd bit 0) ──────────────────────────── */

void wait_dma_done(uint64_t base) {
    while (mmr_read32(base, EDU_OFF_DMA_CMD) & 0x1U)
        for (volatile int i = 0; i < 100; i++);
}

/* ── Find MSI capability in PCI config space ────────────────────────────── */

uint16_t find_msi_capability(uint8_t bus, uint8_t dev, uint8_t func) {
    uint32_t cap_ptr = pci_config_read32(bus, dev, func, PCI_CAP_POINTER_OFFSET)
                       & PCI_CAP_POINTER_MASK;
    while (cap_ptr != NO_NEXT_CAPABILITY) {
        uint32_t hdr = pci_config_read32(bus, dev, func, (uint16_t)cap_ptr);
        if ((hdr & CAPABILITY_ID_MASK) == PCI_MSI_CAPABILITY_ID)
            return (uint16_t)cap_ptr;
        cap_ptr = (hdr >> CAPABILITY_POINTER_SHIFT) & 0xFF;
    }
    return 0xFFFF;  /* not found */
}

/* ── Print helpers ──────────────────────────────────────────────────────── */

static void print_hex32(uint32_t v) {
    const char hx[] = "0123456789abcdef";
    uart_puts("0x");
    for (int i = 28; i >= 0; i -= 4) uart_putc(hx[(v >> i) & 0xf]);
}

static void print_hex64(uint64_t v) {
    const char hx[] = "0123456789abcdef";
    uart_puts("0x");
    for (int i = 60; i >= 0; i -= 4) uart_putc(hx[(v >> i) & 0xf]);
}

/* ── edu? ── identify and show EDU PCI config ───────────────────────────── */

void do_edu_info(void) {
    uart_puts("\r\nEDU Device Info\r\n");
    uart_puts("===============\r\n");

    uint16_t bdf = find_edu_device();
    if (bdf == 0xFFFF) {
        uart_puts("EDU device not found on PCI bus.\r\n");
        uart_puts("Is QEMU launched with -device edu,dma_mask=0xFFFFFFFF ?\r\n");
        return;
    }

    uint8_t bus  = (bdf >> 8) & PCI_BUS_VAL_MASK;
    uint8_t dev  = (bdf >> 3) & PCI_DEV_VAL_MASK;
    uint8_t func = bdf & PCI_FUNC_VAL_MASK;

    uart_puts("Found EDU at BDF: bus=");
    uart_putc('0' + bus);
    uart_puts(" dev=");
    uart_putc('0' + dev);
    uart_puts(" func=");
    uart_putc('0' + func);
    uart_puts("\r\n");

    /* Enable memory space + bus master */
    uint32_t cmd = pci_config_read32(bus, dev, func, PCI_COMMAND_STATUS_OFFSET);
    cmd = (cmd & PCI_STATUS_MASK) | 0x0006;
    pci_config_write32(bus, dev, func, PCI_COMMAND_STATUS_OFFSET, cmd);

    /* Assign BAR0 */
    pci_config_write32(bus, dev, func, PCI_BAR0_REGISTER_OFFSET, (uint32_t)PCI_MMIO_BASE);

    uint64_t base = pci_config_read32(bus, dev, func, PCI_BAR0_REGISTER_OFFSET);
    uart_puts("BAR0 (MMIO base): ");
    print_hex32((uint32_t)base);
    uart_puts("\r\n");

    /* Read IDENT register */
    uint32_t ident = mmr_read32(base, EDU_OFF_IDENT);
    uart_puts("IDENT register:   ");
    print_hex32(ident);
    uart_puts("\r\n");

    /* Liveness check */
    uint32_t live_in = 0xDEADBEEF;
    mmr_write32(base, EDU_OFF_LIVENESS, live_in);
    uint32_t live_out = mmr_read32(base, EDU_OFF_LIVENESS);
    uart_puts("Liveness write:   ");
    print_hex32(live_in);
    uart_puts(" readback: ");
    print_hex32(live_out);
    uart_puts(live_out == ~live_in ? " (inverted OK)\r\n" : " (UNEXPECTED)\r\n");

    /* MSI capability */
    uint16_t msi_off = find_msi_capability(bus, dev, func);
    if (msi_off != 0xFFFF) {
        uart_puts("MSI capability at config offset: ");
        print_hex32(msi_off);
        uart_puts("\r\n");
    } else {
        uart_puts("MSI capability: not found\r\n");
    }

    uart_puts("===============\r\n");
}

/* ── edu-dma! ── DMA round-trip test ────────────────────────────────────── */

#define DMA_BUF_SIZE 256
static volatile uint8_t edu_src[DMA_BUF_SIZE];
static volatile uint8_t edu_dst[DMA_BUF_SIZE];

void do_edu_dma(void) {
    uart_puts("\r\nEDU DMA Test\r\n");
    uart_puts("============\r\n");

    uint16_t bdf = find_edu_device();
    if (bdf == 0xFFFF) {
        uart_puts("EDU device not found.\r\n");
        return;
    }

    uint8_t bus  = (bdf >> 8) & PCI_BUS_VAL_MASK;
    uint8_t dev  = (bdf >> 3) & PCI_DEV_VAL_MASK;
    uint8_t func = bdf & PCI_FUNC_VAL_MASK;

    /* Enable device and assign BAR0 */
    uint32_t cmd = pci_config_read32(bus, dev, func, PCI_COMMAND_STATUS_OFFSET);
    cmd = (cmd & PCI_STATUS_MASK) | 0x0006;
    pci_config_write32(bus, dev, func, PCI_COMMAND_STATUS_OFFSET, cmd);
    pci_config_write32(bus, dev, func, PCI_BAR0_REGISTER_OFFSET, (uint32_t)PCI_MMIO_BASE);
    uint64_t base = pci_config_read32(bus, dev, func, PCI_BAR0_REGISTER_OFFSET);

    /* Fill source buffer with incrementing pattern */
    for (int i = 0; i < DMA_BUF_SIZE; i++) {
        edu_src[i] = (uint8_t)(i & 0xFF);
        edu_dst[i] = 0xEE;
    }

    uart_puts("src buf: 0-255 pattern, dst buf: 0xEE fill\r\n");

    /* DMA 1: RAM → EDU internal buffer */
    uart_puts("DMA #1: RAM -> EDU internal buffer... ");
    mmr_write64(base, EDU_OFF_DMA_SRC_ADDR, (uint64_t)(uintptr_t)edu_src);
    mmr_write64(base, EDU_OFF_DMA_DST_ADDR, (uint64_t)EDU_INTERNAL_BUF_OFFSET);
    mmr_write32(base, EDU_OFF_DMA_COUNT, DMA_BUF_SIZE);
    mmr_write32(base, EDU_OFF_DMA_CMD, RAM_TO_EDU_TRANSFER | EDU_START_TRANSFER);
    wait_dma_done(base);
    uart_puts("done\r\n");

    /* DMA 2: EDU internal buffer → RAM */
    uart_puts("DMA #2: EDU internal buffer -> RAM... ");
    mmr_write64(base, EDU_OFF_DMA_SRC_ADDR, (uint64_t)EDU_INTERNAL_BUF_OFFSET);
    mmr_write64(base, EDU_OFF_DMA_DST_ADDR, (uint64_t)(uintptr_t)edu_dst);
    mmr_write32(base, EDU_OFF_DMA_COUNT, DMA_BUF_SIZE);
    mmr_write32(base, EDU_OFF_DMA_CMD, EDU_TO_RAM_TRANSFER | EDU_START_TRANSFER);
    wait_dma_done(base);
    uart_puts("done\r\n");

    /* Compare buffers */
    int mismatches = 0;
    for (int i = 0; i < DMA_BUF_SIZE; i++)
        if (edu_src[i] != edu_dst[i]) mismatches++;

    if (mismatches == 0)
        uart_puts("PASS: src and dst buffers match\r\n");
    else {
        uart_puts("FAIL: mismatches = ");
        uart_putc('0' + (char)(mismatches / 100));
        uart_putc('0' + (char)((mismatches / 10) % 10));
        uart_putc('0' + (char)(mismatches % 10));
        uart_puts("\r\n");
    }

    uart_puts("============\r\n");
}

/* ── edu-irq! ── trigger EDU interrupt via APLIC and verify ────────────── */

/*
 * EDU uses APLIC IRQ 33 (0x21), sourcecfg SM=6 (rising edge).
 * Interrupt sequence:
 *   1. Configure APLIC sourcecfg[33] = SM_RISING_EDGE
 *   2. Enable IRQ 33 via setienum
 *   3. Write EDU INT_RAISE_WO to trigger interrupt
 *   4. Trap handler increments edu_irq_count, acks EDU, claims APLIC
 *   5. Poll edu_irq_count for confirmation
 */

#define EDU_IRQ             33      /* APLIC IRQ number for EDU */
#define APLIC_MBASE_EDU     0x0c000000UL
#define APLIC_DOMAINCFG_OFF 0x0000
#define APLIC_SOURCECFG_OFF 0x0004  /* + (irq-1)*4 */
#define APLIC_SETIENUM_OFF  0x1edc
#define APLIC_IDC_IDELIVERY 0x4000
#define APLIC_IDC_ITHRESH   0x4008
#define APLIC_IDC_CLAIMI    0x401c
#define SOURCECFG_SM_RISE   6       /* rising edge */
#define DOMAINCFG_IE        (1 << 8)

volatile unsigned int edu_irq_count = 0;

/*
 * Called from m_trap_handler when mcause=11 and claimi returns IRQ 33.
 * Acks the EDU device and claims the APLIC interrupt.
 */
void edu_irq_handler(void) {
    edu_irq_count++;

    /* Clear interrupt at EDU source FIRST, before APLIC claim completes.
     * Per example: write 0x100 to INT_ACK_WO to de-assert the IRQ line. */
    mmr_write32((uint64_t)PCI_MMIO_BASE, EDU_OFF_INT_ACK_WO, 0x100UL);
}

static void edu_print_dec(unsigned long v);

void do_edu_irq(void) {
#ifdef IMSIC_MODE
    /*
     * MSI mode: EDU raises interrupt by writing EDU_MSI_IDENTITY (33)
     * to the IMSIC M-mode interrupt file for hart 0 (0x24000000).
     *
     * Setup sequence:
     *   1. Find and program EDU PCI MSI capability:
     *        addr = 0x24000000, upper = 0, data = 33, enable MSI+64bit
     *   2. Configure IMSIC via miselect/mireg CSRs:
     *        EIEx(0) register: enable identity 33 (bit 33 of word 0..63)
     *        EIDELIVERY: enable interrupt delivery
     *   3. Run DMA with EDU_RAISE_INTERRUPT — EDU writes 33 to IMSIC
     *   4. Trap fires (cause=11), mtopei returns identity 33
     *   5. edu_irq_handler() increments count, acks EDU
     *   6. Write mtopei=0 to complete claim
     */
    uart_puts("\r\nEDU IRQ Test (MSI → IMSIC)\r\n");
    uart_puts("==========================\r\n");

    /* find EDU */
    uint16_t bdf = find_edu_device();
    if (bdf == 0xFFFF) { uart_puts("EDU not found\r\n"); return; }
    uint8_t bus  = (bdf >> 8) & PCI_BUS_VAL_MASK;
    uint8_t dev  = (bdf >> 3) & PCI_DEV_VAL_MASK;
    uint8_t func = bdf & PCI_FUNC_VAL_MASK;

    /* enable memory space + bus master, assign BAR0 */
    uint32_t cmd = pci_config_read32(bus, dev, func, PCI_COMMAND_STATUS_OFFSET);
    cmd = (cmd & PCI_STATUS_MASK) | 0x0006;
    pci_config_write32(bus, dev, func, PCI_COMMAND_STATUS_OFFSET, cmd);
    pci_config_write32(bus, dev, func, PCI_BAR0_REGISTER_OFFSET,
                       (uint32_t)PCI_MMIO_BASE);

    /* find MSI capability */
    uint16_t msi_off = find_msi_capability(bus, dev, func);
    if (msi_off == 0xFFFF) {
        uart_puts("MSI capability not found\r\n");
        return;
    }
    uart_puts("MSI cap offset: 0x");
    const char hx0[] = "0123456789abcdef";
    uart_putc(hx0[(msi_off >> 4) & 0xf]);
    uart_putc(hx0[msi_off & 0xf]);
    uart_puts("\r\n");

    /* program MSI capability: enable MSI + 64-bit, addr=IMSIC hart0, data=33 */
    uint32_t msi_ctrl = (uint32_t)((PCI_MSI_64BIT | PCI_MSI_ENABLE)
                                    << PCI_MSI_MSG_CONTROL_SHIFT);
    pci_config_write32(bus, dev, func,
                       msi_off + PCI_MSI_CAP_HEADER_OFFSET, msi_ctrl);
    pci_config_write32(bus, dev, func,
                       msi_off + PCI_MSI_CAP_MSG_ADDR_OFFSET,
                       (uint32_t)(IMSIC_M_HART0_BASE & 0xFFFFFFFFUL));
    pci_config_write32(bus, dev, func,
                       msi_off + PCI_MSI_CAP_MSG_UPR_ADDR_OFFSET,
                       (uint32_t)((IMSIC_M_HART0_BASE >> 32) & 0xFFFFFFFFUL));
    pci_config_write32(bus, dev, func,
                       msi_off + PCI_MSI_CAP_MSG_DATA,
                       (uint32_t)EDU_MSI_IDENTITY);
    uart_puts("MSI programmed: addr=0x24000000 data=33\r\n");

    /*
     * Configure IMSIC via miselect/mireg:
     *   EIEx(0) covers identities 1-63 (bit N = identity N).
     *   Set bit 33 to enable identity 33.
     *   Then enable delivery.
     */
    __asm__ volatile ("csrw miselect, %0" ::
                      "r"((unsigned long)IMSIC_EIEx(0)));
    __asm__ volatile ("csrw mireg, %0"    ::
                      "r"(1UL << EDU_MSI_IDENTITY));
    __asm__ volatile ("csrw miselect, %0" ::
                      "r"((unsigned long)IMSIC_EIDELIVERY));
    __asm__ volatile ("csrw mireg, %0"    :: "r"(1UL));
    uart_puts("IMSIC configured: identity 33 enabled\r\n");

    /* sample count before DMA */
    unsigned long prev_count = edu_irq_count;

    /* DMA1: RAM → EDU with interrupt raise */
    uart_puts("DMA1: RAM->EDU with IRQ raise...\r\n");
    mmr_write64((uint64_t)PCI_MMIO_BASE, EDU_OFF_DMA_SRC_ADDR,
                (uint64_t)(uintptr_t)edu_src);
    mmr_write64((uint64_t)PCI_MMIO_BASE, EDU_OFF_DMA_DST_ADDR,
                (uint64_t)EDU_INTERNAL_BUF_OFFSET);
    mmr_write32((uint64_t)PCI_MMIO_BASE, EDU_OFF_DMA_COUNT, DMA_BUF_SIZE);
    mmr_write32((uint64_t)PCI_MMIO_BASE, EDU_OFF_DMA_CMD,
                EDU_RAISE_INTERRUPT | RAM_TO_EDU_TRANSFER | EDU_START_TRANSFER);
    wait_dma_done((uint64_t)PCI_MMIO_BASE);
    uart_puts("DMA1 done\r\n");

    /* DMA2: EDU → RAM with interrupt raise */
    uart_puts("DMA2: EDU->RAM with IRQ raise...\r\n");
    mmr_write64((uint64_t)PCI_MMIO_BASE, EDU_OFF_DMA_SRC_ADDR,
                (uint64_t)EDU_INTERNAL_BUF_OFFSET);
    mmr_write64((uint64_t)PCI_MMIO_BASE, EDU_OFF_DMA_DST_ADDR,
                (uint64_t)(uintptr_t)edu_dst);
    mmr_write32((uint64_t)PCI_MMIO_BASE, EDU_OFF_DMA_COUNT, DMA_BUF_SIZE);
    mmr_write32((uint64_t)PCI_MMIO_BASE, EDU_OFF_DMA_CMD,
                EDU_RAISE_INTERRUPT | EDU_TO_RAM_TRANSFER | EDU_START_TRANSFER);
    wait_dma_done((uint64_t)PCI_MMIO_BASE);
    uart_puts("DMA2 done\r\n");

    unsigned long final_count = edu_irq_count;
    if (final_count > prev_count) {
        uart_puts("PASS: EDU MSI received (count delta=+");
        edu_print_dec((unsigned long)(final_count - prev_count));
        uart_puts(", total=");
        edu_print_dec((unsigned long)final_count);
        uart_puts(")\r\n");
    } else {
        uart_puts("FAIL: no EDU MSI detected\r\n");
    }
    uart_puts("==========================\r\n");

#else   /* APLIC mode */

    /* Make sure EDU is present and configured */
    uint16_t bdf = find_edu_device();
    if (bdf == 0xFFFF) {
        uart_puts("EDU device not found.\r\n");
        return;
    }
    uint8_t bus  = (bdf >> 8) & PCI_BUS_VAL_MASK;
    uint8_t dev  = (bdf >> 3) & PCI_DEV_VAL_MASK;
    uint8_t func = bdf & PCI_FUNC_VAL_MASK;

    /* Enable memory space + bus master, assign BAR0 */
    uint32_t cmd = pci_config_read32(bus, dev, func, PCI_COMMAND_STATUS_OFFSET);
    cmd = (cmd & PCI_STATUS_MASK) | 0x0006;
    pci_config_write32(bus, dev, func, PCI_COMMAND_STATUS_OFFSET, cmd);
    pci_config_write32(bus, dev, func, PCI_BAR0_REGISTER_OFFSET, (uint32_t)PCI_MMIO_BASE);

    /* Configure APLIC for EDU IRQ 33 */
    uart_puts("Configuring APLIC IRQ 33 for EDU...\r\n");

    volatile unsigned int *sourcecfg = (volatile unsigned int *)
        (APLIC_MBASE_EDU + APLIC_SOURCECFG_OFF + (EDU_IRQ - 1) * 4);
    *sourcecfg = SOURCECFG_SM_RISE;

    volatile unsigned int *setienum = (volatile unsigned int *)
        (APLIC_MBASE_EDU + APLIC_SETIENUM_OFF);
    *setienum = EDU_IRQ;

    volatile unsigned int *idelivery = (volatile unsigned int *)
        (APLIC_MBASE_EDU + APLIC_IDC_IDELIVERY);
    *idelivery = 1;

    volatile unsigned int *ithreshold = (volatile unsigned int *)
        (APLIC_MBASE_EDU + APLIC_IDC_ITHRESH);
    *ithreshold = 0;

    volatile unsigned int *domaincfg = (volatile unsigned int *)
        (APLIC_MBASE_EDU + APLIC_DOMAINCFG_OFF);
    *domaincfg = DOMAINCFG_IE;

    /* Verify MMIO accessible before raising interrupt */
    uart_puts("EDU status reg: ");
    uint32_t status_pre = mmr_read32((uint64_t)PCI_MMIO_BASE, EDU_OFF_STATUS);
    const char hx2[] = "0123456789abcdef";
    for (int i = 28; i >= 0; i -= 4) uart_putc(hx2[(status_pre >> i) & 0xf]);
    uart_puts("\r\n");

    uart_puts("EDU int_status: ");
    uint32_t istatus = mmr_read32((uint64_t)PCI_MMIO_BASE, EDU_OFF_INT_STATUS_RO);
    for (int i = 28; i >= 0; i -= 4) uart_putc(hx2[(istatus >> i) & 0xf]);
    uart_puts("\r\n");

    /*
     * Raise EDU interrupt via DMA with EDU_RAISE_INTERRUPT flag.
     * Sequence from working example:
     *   DMA1: RAM->EDU internal buf (with RAISE_INTERRUPT) + wait_dma_done
     *   DMA2: EDU internal buf->RAM (with RAISE_INTERRUPT) + wait_dma_done
     * The interrupt fires on DMA completion. The trap handler runs during
     * wait_dma_done() polling, increments edu_irq_count, acks EDU.
     */

    /* sample BEFORE any DMA so we catch interrupts fired during DMA */
    unsigned long prev_count = edu_irq_count;

    uart_puts("DMA1: RAM->EDU with IRQ raise...\r\n");
    mmr_write64((uint64_t)PCI_MMIO_BASE, EDU_OFF_DMA_SRC_ADDR,
                (uint64_t)(uintptr_t)edu_src);
    mmr_write64((uint64_t)PCI_MMIO_BASE, EDU_OFF_DMA_DST_ADDR,
                (uint64_t)EDU_INTERNAL_BUF_OFFSET);
    mmr_write32((uint64_t)PCI_MMIO_BASE, EDU_OFF_DMA_COUNT, DMA_BUF_SIZE);
    mmr_write32((uint64_t)PCI_MMIO_BASE, EDU_OFF_DMA_CMD,
                EDU_RAISE_INTERRUPT | RAM_TO_EDU_TRANSFER | EDU_START_TRANSFER);
    wait_dma_done((uint64_t)PCI_MMIO_BASE);
    uart_puts("DMA1 done\r\n");
    uart_puts("DMA2: EDU->RAM with IRQ raise...\r\n");
    mmr_write64((uint64_t)PCI_MMIO_BASE, EDU_OFF_DMA_SRC_ADDR,
                (uint64_t)EDU_INTERNAL_BUF_OFFSET);
    mmr_write64((uint64_t)PCI_MMIO_BASE, EDU_OFF_DMA_DST_ADDR,
                (uint64_t)(uintptr_t)edu_dst);
    mmr_write32((uint64_t)PCI_MMIO_BASE, EDU_OFF_DMA_COUNT, DMA_BUF_SIZE);
    mmr_write32((uint64_t)PCI_MMIO_BASE, EDU_OFF_DMA_CMD,
                EDU_RAISE_INTERRUPT | EDU_TO_RAM_TRANSFER | EDU_START_TRANSFER);
    wait_dma_done((uint64_t)PCI_MMIO_BASE);
    uart_puts("DMA2 done\r\n");

    /* Wait for hart 0 to process the interrupt.
     * Interrupts fire during wait_dma_done() polling — by the time we
     * reach here edu_irq_count has already been incremented.
     * We simply check it increased from our pre-DMA baseline. */
    unsigned long final_count = edu_irq_count;

    if (final_count > prev_count) {
        uart_puts("PASS: EDU IRQ received (count delta=+");
        edu_print_dec((unsigned long)(final_count - prev_count));
        uart_puts(", total=");
        edu_print_dec((unsigned long)final_count);
        uart_puts(")\r\n");
    } else {
        uart_puts("FAIL: no EDU IRQ detected\r\n");
    }

    /* Restore APLIC to UART-only config */
    *sourcecfg = 0;
    *setienum  = 0;

    uart_puts("====================\r\n");
#endif  /* IMSIC_MODE / APLIC mode */
}

/* ── LFSR / memory-soak shared helpers ─────────────────────────────────── */

/*
 * lfsr_next — advance one 32-bit Galois LFSR step.
 * Feedback bit is LSB; when set, XOR the taps mask in.
 * The sequence has period 2^32-1 (never visits state 0).
 */
static inline uint32_t lfsr_next(uint32_t state) {
    uint32_t feedback = state & 1u;
    state >>= 1;
    if (feedback) state ^= LFSR_POLY;
    return state;
}

/*
 * lfsr_fill_buf — fill a byte buffer with LFSR words starting from *state.
 * Writes words in little-endian byte order (natural for RISC-V).
 * Updates *state so the caller can continue the sequence across chunks.
 */
static void lfsr_fill_buf(uint8_t *buf, uint32_t *state) {
    uint32_t s = *state;
    for (uint32_t i = 0; i < LFSR_CHUNK_SIZE; i += 4) {
        s = lfsr_next(s);
        buf[i+0] = (uint8_t)(s         & 0xff);
        buf[i+1] = (uint8_t)((s >>  8) & 0xff);
        buf[i+2] = (uint8_t)((s >> 16) & 0xff);
        buf[i+3] = (uint8_t)((s >> 24) & 0xff);
    }
    *state = s;
}

/*
 * edu_setup — find EDU, enable bus master + memory space, assign BAR0.
 * Returns PCI_MMIO_BASE on success, 0 on failure.
 */
static uint64_t edu_setup(void) {
    uint16_t bdf = find_edu_device();
    if (bdf == 0xFFFF) {
        uart_puts("EDU device not found.\r\n");
        return 0;
    }
    uint8_t bus  = (bdf >> 8) & PCI_BUS_VAL_MASK;
    uint8_t dev  = (bdf >> 3) & PCI_DEV_VAL_MASK;
    uint8_t func = bdf & PCI_FUNC_VAL_MASK;

    uint32_t cmd = pci_config_read32(bus, dev, func, PCI_COMMAND_STATUS_OFFSET);
    cmd = (cmd & PCI_STATUS_MASK) | 0x0006;
    pci_config_write32(bus, dev, func, PCI_COMMAND_STATUS_OFFSET, cmd);
    pci_config_write32(bus, dev, func, PCI_BAR0_REGISTER_OFFSET, (uint32_t)PCI_MMIO_BASE);
    return (uint64_t)PCI_MMIO_BASE;
}

/* ── print helpers ──────────────────────────────────────────────────────── */

static void edu_print_hex32(uint32_t v) {
    const char hx[] = "0123456789abcdef";
    uart_puts("0x");
    for (int i = 28; i >= 0; i -= 4) uart_putc(hx[(v >> i) & 0xf]);
}

static void edu_print_hex64(uint64_t v) {
    const char hx[] = "0123456789abcdef";
    uart_puts("0x");
    for (int i = 60; i >= 0; i -= 4) uart_putc(hx[(v >> i) & 0xf]);
}

static void edu_print_dec(unsigned long v) {
    char tmp[20];
    int t = 0;
    if (v == 0) { uart_putc('0'); return; }
    while (v) { tmp[t++] = '0' + (int)(v % 10); v /= 10; }
    for (int i = t - 1; i >= 0; i--) uart_putc(tmp[i]);
}

static void edu_print_size(unsigned long bytes) {
    if (bytes >= 1024UL*1024UL) {
        edu_print_dec(bytes / (1024UL*1024UL));
        uart_puts(" MB");
    } else if (bytes >= 1024UL) {
        edu_print_dec(bytes / 1024UL);
        uart_puts(" KB");
    } else {
        edu_print_dec(bytes);
        uart_puts(" B");
    }
}

static void edu_print_elapsed(uint64_t ticks) {
    unsigned long secs = (unsigned long)(ticks / CLINT_MTIME_HZ);
    unsigned long frac = (unsigned long)(ticks % CLINT_MTIME_HZ);
    unsigned long ms3  = (frac * 1000UL) / CLINT_MTIME_HZ;
    edu_print_dec(secs);
    uart_putc('.');
    if (ms3 < 100) uart_putc('0');
    if (ms3 <  10) uart_putc('0');
    edu_print_dec(ms3);
    uart_puts(" s  (");
    edu_print_dec((unsigned long)ticks);
    uart_puts(" ticks @ 10 MHz)\r\n");
}

/* ── Block geometry ─────────────────────────────────────────────────────── */

/* linker symbol — end of hart 15 stack = first free byte */
extern char stack15_top;

/*
 * compute_block_geometry — calculate start address and byte count for
 * each of the NUM_HARTS_MAX blocks within free RAM.
 *
 * Total free region: [free_start, RAM_TOP), chunk-aligned.
 * Each block gets an equal share, also rounded down to LFSR_CHUNK_SIZE
 * so every block starts and ends on a DMA-friendly boundary.
 * Any leftover bytes at the end (< one block) are not tested.
 */
static void compute_block_geometry(uint64_t *out_starts,
                                   uint64_t *out_block_len,
                                   uint64_t *out_total) {
    uint64_t free_start = (uint64_t)(uintptr_t)&stack15_top;
    free_start = (free_start + 3UL) & ~3UL;

    /* align up to chunk boundary */
    uint64_t region_start = (free_start + (LFSR_CHUNK_SIZE-1)) &
                             ~((uint64_t)(LFSR_CHUNK_SIZE - 1));
    uint64_t ram_top = (uint64_t)RAM_TOP;
    uint64_t region_len = ram_top - region_start;

    /* block length = floor(region / NUM_HARTS_MAX), rounded to chunk */
    uint64_t raw_block  = region_len / (uint64_t)NUM_HARTS_MAX;
    uint64_t block_len  = raw_block & ~((uint64_t)(LFSR_CHUNK_SIZE - 1));
    if (block_len == 0) block_len = LFSR_CHUNK_SIZE;

    for (int i = 0; i < NUM_HARTS_MAX; i++)
        out_starts[i] = region_start + (uint64_t)i * block_len;

    *out_block_len = block_len;
    *out_total     = block_len * (uint64_t)NUM_HARTS_MAX;
}

/* ── Shared worker state (definitions) ──────────────────────────────────── */

volatile uint64_t lfsr_block_addr[NUM_HARTS_MAX];
volatile uint64_t lfsr_block_len[NUM_HARTS_MAX];
volatile uint64_t lfsr_result[NUM_HARTS_MAX];
volatile uint32_t lfsr_done[NUM_HARTS_MAX];

/* static buffers — in .bss, below stack15_top, outside test region */
static uint8_t lfsr_chunk[LFSR_CHUNK_SIZE];
static uint8_t lfsr_expected[LFSR_CHUNK_SIZE];

/* ── edu-lfsr! ── write pass: fill free RAM blocks with LFSR via DMA ─────── */
/*
 * Divides free RAM into NUM_HARTS_MAX equal blocks.
 * Each block has an independent seed: lfsr_block_seed(i).
 * Writes each block chunk-by-chunk via DMA:
 *   CPU fills lfsr_chunk → DMA RAM→EDU → DMA EDU→target_addr
 * This exercises the DMA bus write path across the full address range.
 *
 * edu-lfsr? and cores-lfsr? both use the same geometry and seeds,
 * so either verifier can check any block independently.
 */

#ifdef IMSIC_MODE
/*
 * do_imsic — dump M-mode IMSIC state for hart 0.
 *
 * Reads key registers via miselect/mireg indirect CSR access:
 *   eidelivery  — interrupt delivery enabled?
 *   eithreshold — priority threshold (0 = all)
 *   eip[0]      — pending bits for identities 1-63
 *   eie[0]      — enabled bits for identities 1-63
 *
 * Also shows IMSIC M-mode base address and identity 33 (EDU) status.
 * Only compiled in IMSIC_MODE build (make run-msi).
 */
void do_imsic(void) {
    const char hx[] = "0123456789abcdef";

    #define IMSIC_READ(sel) ({ \
        unsigned long _v; \
        __asm__ volatile ( \
            "csrw miselect, %1\n" \
            "csrr %0, mireg\n" \
            : "=r"(_v) : "r"((unsigned long)(sel))); \
        _v; })

    #define PRINT_HEX(label, val) do { \
        uart_puts(label); \
        unsigned long _v = (val); \
        uart_puts("0x"); \
        for (int _i = 28; _i >= 0; _i -= 4) \
            uart_putc(hx[(_v >> _i) & 0xf]); \
        uart_puts("\r\n"); \
    } while(0)

    uart_puts("\r\nIMSIC Register Dump (hart 0, M-mode)\r\n");
    uart_puts("=====================================\r\n");

    uart_puts("  M-mode base  : 0x");
    unsigned long base = IMSIC_M_HART0_BASE;
    for (int i = 28; i >= 0; i -= 4) uart_putc(hx[(base >> i) & 0xf]);
    uart_puts("\r\n");

    unsigned long eidelivery  = IMSIC_READ(IMSIC_EIDELIVERY);
    unsigned long eithreshold = IMSIC_READ(IMSIC_EITHRESHOLD);
    unsigned long eip0        = IMSIC_READ(IMSIC_EIPx(0));
    unsigned long eie0        = IMSIC_READ(IMSIC_EIEx(0));

    PRINT_HEX("  eidelivery  : ", eidelivery);
    PRINT_HEX("  eithreshold : ", eithreshold);
    PRINT_HEX("  eip[0]      : ", eip0);   /* pending bits 1-63  */
    PRINT_HEX("  eie[0]      : ", eie0);   /* enabled bits 1-63  */

    /* identity 33 status — bit 33 of eip[0] and eie[0] */
    uart_puts("  identity 33 (EDU):\r\n");
    uart_puts("    enabled   : ");
    uart_puts((eie0 >> EDU_MSI_IDENTITY) & 1 ? "yes\r\n" : "no\r\n");
    uart_puts("    pending   : ");
    uart_puts((eip0 >> EDU_MSI_IDENTITY) & 1 ? "yes\r\n" : "no\r\n");

    /* read mtopei — top pending+enabled identity */
    unsigned long topei;
    __asm__ volatile ("csrr %0, 0x35c" : "=r"(topei));
    uart_puts("  mtopei      : ");
    uart_puts("0x");
    for (int i = 28; i >= 0; i -= 4) uart_putc(hx[(topei >> i) & 0xf]);
    uart_puts(" (identity=");
    edu_print_dec((unsigned long)((topei >> 16) & 0x7ff));
    uart_puts(")\r\n");

    uart_puts("=====================================\r\n");

    #undef IMSIC_READ
    #undef PRINT_HEX
}
#endif /* IMSIC_MODE */

void do_edu_lfsr_write(void) {
    uart_puts("\r\nEDU LFSR Write Pass\r\n");
    uart_puts("===================\r\n");

    uint64_t base = edu_setup();
    if (!base) return;

    uint64_t block_starts[NUM_HARTS_MAX];
    uint64_t block_len, total_bytes;
    compute_block_geometry(block_starts, &block_len, &total_bytes);

    uart_puts("region     : ");
    edu_print_hex64(block_starts[0]);
    uart_puts(" .. ");
    edu_print_hex64(block_starts[NUM_HARTS_MAX-1] + block_len);
    uart_puts("\r\n");
    uart_puts("blocks     : 16 x ");
    edu_print_size((unsigned long)block_len);
    uart_puts(" = ");
    edu_print_size((unsigned long)total_bytes);
    uart_puts("\r\n");
    uart_puts("Writing...\r\n");

    volatile uint64_t *mtime = (volatile uint64_t *)CLINT_MTIME_ADDR;
    uint64_t t_start = *mtime;

    uint64_t bytes_done = 0;
    uint64_t next_dot_mb = 1;
    uint64_t next_ctr_mb = 16;

    for (int blk = 0; blk < NUM_HARTS_MAX; blk++) {
        uint64_t blk_addr = block_starts[blk];
        uint32_t seed     = lfsr_block_seed(blk);
        uint64_t blk_end  = blk_addr + block_len;

        /* store geometry for verify passes */
        lfsr_block_addr[blk] = blk_addr;
        lfsr_block_len[blk]  = block_len;

        for (uint64_t addr = blk_addr; addr < blk_end; addr += LFSR_CHUNK_SIZE) {
            /* 1. CPU fills local buffer */
            lfsr_fill_buf(lfsr_chunk, &seed);

            /* 2. DMA: lfsr_chunk → EDU internal buffer */
            mmr_write64(base, EDU_OFF_DMA_SRC_ADDR,
                        (uint64_t)(uintptr_t)lfsr_chunk);
            mmr_write64(base, EDU_OFF_DMA_DST_ADDR,
                        (uint64_t)EDU_INTERNAL_BUF_OFFSET);
            mmr_write32(base, EDU_OFF_DMA_COUNT,  LFSR_CHUNK_SIZE);
            mmr_write32(base, EDU_OFF_DMA_CMD,
                        RAM_TO_EDU_TRANSFER | EDU_START_TRANSFER);
            wait_dma_done(base);

            /* 3. DMA: EDU internal buffer → target address */
            mmr_write64(base, EDU_OFF_DMA_SRC_ADDR,
                        (uint64_t)EDU_INTERNAL_BUF_OFFSET);
            mmr_write64(base, EDU_OFF_DMA_DST_ADDR, addr);
            mmr_write32(base, EDU_OFF_DMA_COUNT,  LFSR_CHUNK_SIZE);
            mmr_write32(base, EDU_OFF_DMA_CMD,
                        EDU_TO_RAM_TRANSFER | EDU_START_TRANSFER);
            wait_dma_done(base);

            bytes_done += LFSR_CHUNK_SIZE;

            uint64_t mb_done = bytes_done / (1024UL * 1024UL);
            if (mb_done >= next_dot_mb) {
                uart_putc('.');
                next_dot_mb = mb_done + 1;
            }
            if (mb_done >= next_ctr_mb) {
                uart_putc(' ');
                edu_print_dec((unsigned long)mb_done);
                uart_puts(" MB\r\n");
                next_ctr_mb = mb_done + 16;
            }
        }
    }

    uint64_t elapsed = *mtime - t_start;

    uart_puts("\r\nWritten    : "); edu_print_size((unsigned long)bytes_done); uart_puts("\r\n");
    uart_puts("Elapsed    : "); edu_print_elapsed(elapsed);
    uart_puts("===================\r\n");
    uart_puts("Run edu-lfsr? (single-hart) or cores-lfsr? (parallel) to verify.\r\n");
}

/* ── edu-lfsr? ── single-hart CPU verify (no DMA) ───────────────────────── */
/*
 * Re-seeds each block identically to the write pass.
 * CPU reads RAM directly and compares byte-by-byte — no DMA overhead.
 * Much faster than the write pass as a result.
 * Reports first mismatch address, expected, and got bytes.
 */
void do_edu_lfsr_verify(void) {
    uart_puts("\r\nEDU LFSR Verify (DMA round-trip)\r\n");
    uart_puts("================================\r\n");

    uint64_t base = edu_setup();
    if (!base) return;

    uint64_t block_starts[NUM_HARTS_MAX];
    uint64_t block_len, total_bytes;
    compute_block_geometry(block_starts, &block_len, &total_bytes);

    uart_puts("region     : ");
    edu_print_hex64(block_starts[0]);
    uart_puts(" .. ");
    edu_print_hex64(block_starts[NUM_HARTS_MAX-1] + block_len);
    uart_puts("\r\n");
    uart_puts("test size  : "); edu_print_size((unsigned long)total_bytes); uart_puts("\r\n");
    uart_puts("Verifying... [\r\n");

    volatile uint64_t *mtime = (volatile uint64_t *)CLINT_MTIME_ADDR;
    uint64_t t_start = *mtime;

    uint64_t total_mismatches = 0;
    uint64_t bytes_done = 0;
    uint64_t first_bad  = 0;
    uint8_t  first_exp  = 0, first_got = 0;

    uint64_t next_dot_mb = 1;
    uint64_t next_ctr_mb = 16;

    for (int blk = 0; blk < NUM_HARTS_MAX; blk++) {
        uint64_t blk_addr = block_starts[blk];
        uint32_t seed     = lfsr_block_seed(blk);
        uint64_t blk_end  = blk_addr + block_len;

        for (uint64_t addr = blk_addr; addr < blk_end; addr += LFSR_CHUNK_SIZE) {

            /* 1. DMA round-trip: RAM → EDU internal buf → RAM (same addr) */
            mmr_write64(base, EDU_OFF_DMA_SRC_ADDR, addr);
            mmr_write64(base, EDU_OFF_DMA_DST_ADDR,
                        (uint64_t)EDU_INTERNAL_BUF_OFFSET);
            mmr_write32(base, EDU_OFF_DMA_COUNT,  LFSR_CHUNK_SIZE);
            mmr_write32(base, EDU_OFF_DMA_CMD,
                        RAM_TO_EDU_TRANSFER | EDU_START_TRANSFER);
            wait_dma_done(base);

            mmr_write64(base, EDU_OFF_DMA_SRC_ADDR,
                        (uint64_t)EDU_INTERNAL_BUF_OFFSET);
            mmr_write64(base, EDU_OFF_DMA_DST_ADDR, addr);
            mmr_write32(base, EDU_OFF_DMA_COUNT,  LFSR_CHUNK_SIZE);
            mmr_write32(base, EDU_OFF_DMA_CMD,
                        EDU_TO_RAM_TRANSFER | EDU_START_TRANSFER);
            wait_dma_done(base);

            /* 2. Regenerate expected pattern for this chunk */
            lfsr_fill_buf(lfsr_expected, &seed);

            /* 3. CPU compares DMA-returned RAM against expected */
            volatile uint8_t *ram_ptr = (volatile uint8_t *)(uintptr_t)addr;
            for (uint32_t i = 0; i < LFSR_CHUNK_SIZE; i++) {
                uint8_t got = ram_ptr[i];
                uint8_t exp = lfsr_expected[i];
                if (got != exp) {
                    total_mismatches++;
                    if (total_mismatches == 1) {
                        first_bad = addr + i;
                        first_exp = exp;
                        first_got = got;
                    }
                }
            }

            bytes_done += LFSR_CHUNK_SIZE;

            uint64_t mb_done = bytes_done / (1024UL * 1024UL);
            if (mb_done >= next_dot_mb) {
                uart_putc('.');
                next_dot_mb = mb_done + 1;
            }
            if (mb_done >= next_ctr_mb) {
                uart_putc(' ');
                edu_print_dec((unsigned long)mb_done);
                uart_puts(" MB\r\n");
                next_ctr_mb = mb_done + 16;
            }
        }
    }

    uint64_t elapsed = *mtime - t_start;

    uart_puts("]\r\n");
    uart_puts("Verified   : "); edu_print_size((unsigned long)bytes_done); uart_puts("\r\n");
    uart_puts("Elapsed    : "); edu_print_elapsed(elapsed);

    if (total_mismatches == 0) {
        uart_puts("Result     : PASS — all bytes match\r\n");
    } else {
        uart_puts("Result     : FAIL\r\n");
        uart_puts("Mismatches : "); edu_print_dec((unsigned long)total_mismatches); uart_puts("\r\n");
        uart_puts("First bad  : "); edu_print_hex64(first_bad); uart_puts("\r\n");
        uart_puts("  expected : "); edu_print_hex32(first_exp); uart_puts("\r\n");
        uart_puts("  got      : "); edu_print_hex32(first_got); uart_puts("\r\n");
        uart_puts("Tip: dump? "); edu_print_hex64(first_bad & ~0xfULL); uart_puts("\r\n");
    }
    uart_puts("================================\r\n");
}


/* ── cores-lfsr? ── parallel CPU verify, one block per hart ──────────────── */

#include "smp.h"

#define CLINT_BASE_ADDR  0x02000000UL
#define CLINT_MSIP_REG(h) (*((volatile unsigned int *)(CLINT_BASE_ADDR + 4*(h))))

/*
 * lfsr_verify_block — CPU-only verify of one block.
 * Used by both lfsr_worker (secondary harts) and hart 0 directly.
 * Returns mismatch count; writes first_bad/first_exp/first_got if non-null.
 */
static uint64_t lfsr_verify_block(int blk,
                                  uint64_t *first_bad_out,
                                  uint8_t  *first_exp_out,
                                  uint8_t  *first_got_out) {
    uint64_t blk_addr = lfsr_block_addr[blk];
    uint64_t blk_len  = lfsr_block_len[blk];
    uint32_t seed     = lfsr_block_seed(blk);
    uint64_t blk_end  = blk_addr + blk_len;
    uint64_t mismatches = 0;

    /*
     * Per-hart static buffer — avoids putting 4 KB on the secondary
     * hart stacks which are only 4 KB total.  Each hart uses its own
     * slot so there is no contention between concurrent callers.
     */
    unsigned long my_hart;
    __asm__ volatile ("csrr %0, mhartid" : "=r"(my_hart));
    if (my_hart >= NUM_HARTS_MAX) my_hart = 0;
    static uint8_t exp_bufs[NUM_HARTS_MAX][LFSR_CHUNK_SIZE];
    uint8_t *exp_buf = exp_bufs[my_hart];

    for (uint64_t addr = blk_addr; addr < blk_end; addr += LFSR_CHUNK_SIZE) {
        uint32_t s = seed;
        /* fill expected inline to avoid needing shared lfsr_expected buffer */
        for (uint32_t i = 0; i < LFSR_CHUNK_SIZE; i += 4) {
            s = lfsr_next(s);
            exp_buf[i+0] = (uint8_t)(s         & 0xff);
            exp_buf[i+1] = (uint8_t)((s >>  8) & 0xff);
            exp_buf[i+2] = (uint8_t)((s >> 16) & 0xff);
            exp_buf[i+3] = (uint8_t)((s >> 24) & 0xff);
        }
        seed = s;

        volatile uint8_t *ram = (volatile uint8_t *)(uintptr_t)addr;
        for (uint32_t i = 0; i < LFSR_CHUNK_SIZE; i++) {
            uint8_t got = ram[i];
            uint8_t exp = exp_buf[i];
            if (got != exp) {
                mismatches++;
                if (mismatches == 1 && first_bad_out) {
                    *first_bad_out = addr + i;
                    *first_exp_out = exp;
                    *first_got_out = got;
                }
            }
        }
    }
    return mismatches;
}

/*
 * lfsr_worker — entry point for secondary harts during cores-lfsr?
 *
 * Each secondary hart reads its block index from its own lfsr_block_addr
 * slot (hart_id maps directly to block index), runs CPU verify, stores
 * mismatch count in lfsr_result[], sets lfsr_done[] = 1, then parks.
 *
 * Does NOT transfer the console — this is a compute-and-return pattern.
 * After setting done=1, the hart falls back into its WFI park loop via
 * the secondary_trap_handler's park path.
 */
void lfsr_worker(void) {
    unsigned long my_hart;
    __asm__ volatile ("csrr %0, mhartid" : "=r"(my_hart));

    int blk = (int)my_hart;   /* block index == hart index */

    uint64_t first_bad = 0;
    uint8_t  first_exp = 0, first_got = 0;

    uint64_t mismatches = lfsr_verify_block(blk, &first_bad,
                                            &first_exp, &first_got);
    lfsr_result[blk] = mismatches;

    /*
     * Fence then set done flag — hart 0 polls this.
     * After return, secondary_trap_handler does mret back to the
     * park WFI loop automatically. No manual re-park needed.
     */
    __asm__ volatile ("fence rw,rw");
    lfsr_done[blk] = 1;
}

/*
 * do_cores_lfsr — parallel verify using all available harts.
 *
 * Flow:
 *   1. Compute geometry (same formula as write pass).
 *   2. Store block assignments in lfsr_block_addr/len[].
 *   3. Clear lfsr_done[], lfsr_result[].
 *   4. For each secondary hart: set hart_entry=lfsr_worker, fire IPI.
 *   5. Hart 0 verifies block 0 itself (CPU, no DMA).
 *   6. Poll lfsr_done[] until all active harts complete.
 *   7. Print per-block result table + total elapsed time.
 *
 * Inactive hart slots (beyond num_harts): verified by hart 0 sequentially
 * after the parallel phase, so the full 127 MB is always covered.
 */
void do_cores_lfsr(void) {
    uart_puts("\r\nCores LFSR Verify (parallel)\r\n");
    uart_puts("============================\r\n");

    uint64_t block_starts[NUM_HARTS_MAX];
    uint64_t block_len, total_bytes;
    compute_block_geometry(block_starts, &block_len, &total_bytes);

    uart_puts("blocks     : 16 x ");
    edu_print_size((unsigned long)block_len);
    uart_puts(" = ");
    edu_print_size((unsigned long)total_bytes);
    uart_puts("\r\n");
    uart_puts("active cpus: ");
    edu_print_dec((unsigned long)num_harts);
    uart_puts("\r\n");

    /* populate shared geometry for all blocks */
    for (int i = 0; i < NUM_HARTS_MAX; i++) {
        lfsr_block_addr[i] = block_starts[i];
        lfsr_block_len[i]  = block_len;
        lfsr_result[i]     = 0;
        lfsr_done[i]       = 0;
    }

    volatile uint64_t *mtime = (volatile uint64_t *)CLINT_MTIME_ADDR;
    uint64_t t_start = *mtime;

    /* dispatch secondary harts: blocks 1..(num_harts-1) */
    for (unsigned long h = 1; h < num_harts; h++) {
        hart_worker[h] = lfsr_worker;
        __asm__ volatile ("fence rw,rw");
        CLINT_MSIP_REG(h) = 1;
    }

    /* ── hart 0: verify block 0 with dot progress ── */
    {
        uint64_t blk_addr = lfsr_block_addr[0];
        uint64_t blk_len  = lfsr_block_len[0];
        uint32_t seed     = lfsr_block_seed(0);
        uint64_t blk_end  = blk_addr + blk_len;
        uint64_t mismatches = 0;
        uint64_t first_bad = 0;
        uint8_t  first_exp = 0, first_got = 0;
        uint8_t  exp_buf[LFSR_CHUNK_SIZE];

        uint64_t bytes_done  = 0;
        uint64_t next_dot_mb = 1;

        uart_puts("[hart 0] block 00 [");
        for (uint64_t addr = blk_addr; addr < blk_end; addr += LFSR_CHUNK_SIZE) {
            uint32_t s = seed;
            for (uint32_t i = 0; i < LFSR_CHUNK_SIZE; i += 4) {
                s = lfsr_next(s);
                exp_buf[i+0] = (uint8_t)(s         & 0xff);
                exp_buf[i+1] = (uint8_t)((s >>  8) & 0xff);
                exp_buf[i+2] = (uint8_t)((s >> 16) & 0xff);
                exp_buf[i+3] = (uint8_t)((s >> 24) & 0xff);
            }
            seed = s;

            volatile uint8_t *ram = (volatile uint8_t *)(uintptr_t)addr;
            for (uint32_t i = 0; i < LFSR_CHUNK_SIZE; i++) {
                uint8_t got = ram[i];
                uint8_t exp = exp_buf[i];
                if (got != exp) {
                    mismatches++;
                    if (mismatches == 1) {
                        first_bad = addr + i;
                        first_exp = exp;
                        first_got = got;
                    }
                }
            }
            bytes_done += LFSR_CHUNK_SIZE;
            uint64_t mb_done = bytes_done / (1024UL * 1024UL);
            if (mb_done >= next_dot_mb) {
                uart_putc('.');
                next_dot_mb = mb_done + 1;
            }
        }
        uart_puts("] ");
        uart_puts(mismatches == 0 ? "PASS\r\n" : "FAIL\r\n");
        lfsr_result[0] = mismatches;
        __asm__ volatile ("fence rw,rw");
        lfsr_done[0] = 1;
        (void)first_bad; (void)first_exp; (void)first_got;
    }

    /* ── hart 0: cover overflow blocks (when num_harts < 16) with progress ── */
    for (int blk = (int)num_harts; blk < NUM_HARTS_MAX; blk++) {
        uint64_t blk_addr = lfsr_block_addr[blk];
        uint64_t blk_len  = lfsr_block_len[blk];
        uint32_t seed     = lfsr_block_seed(blk);
        uint64_t blk_end  = blk_addr + blk_len;
        uint64_t mismatches = 0;
        uint8_t  exp_buf[LFSR_CHUNK_SIZE];

        uint64_t bytes_done  = 0;
        uint64_t next_dot_mb = 1;

        uart_puts("[hart 0] block ");
        uart_putc('0' + (char)(blk / 10));
        uart_putc('0' + (char)(blk % 10));
        uart_puts(" [");

        for (uint64_t addr = blk_addr; addr < blk_end; addr += LFSR_CHUNK_SIZE) {
            uint32_t s = seed;
            for (uint32_t i = 0; i < LFSR_CHUNK_SIZE; i += 4) {
                s = lfsr_next(s);
                exp_buf[i+0] = (uint8_t)(s         & 0xff);
                exp_buf[i+1] = (uint8_t)((s >>  8) & 0xff);
                exp_buf[i+2] = (uint8_t)((s >> 16) & 0xff);
                exp_buf[i+3] = (uint8_t)((s >> 24) & 0xff);
            }
            seed = s;

            volatile uint8_t *ram = (volatile uint8_t *)(uintptr_t)addr;
            for (uint32_t i = 0; i < LFSR_CHUNK_SIZE; i++) {
                uint8_t got = ram[i];
                uint8_t exp = exp_buf[i];
                if (got != exp) {
                    mismatches++;
                }
            }
            bytes_done += LFSR_CHUNK_SIZE;
            uint64_t mb_done = bytes_done / (1024UL * 1024UL);
            if (mb_done >= next_dot_mb) {
                uart_putc('.');
                next_dot_mb = mb_done + 1;
            }
        }
        uart_puts("] ");
        uart_puts(mismatches == 0 ? "PASS\r\n" : "FAIL\r\n");
        lfsr_result[blk] = mismatches;
        __asm__ volatile ("fence rw,rw");
        lfsr_done[blk] = 1;
    }

    /* ── hart 0: drain results from secondary harts as they finish ── */
    if (num_harts > 1) {
        uart_puts("Waiting for secondary harts...\r\n");
        for (unsigned long h = 1; h < num_harts; h++) {
            while (!lfsr_done[h])
                __asm__ volatile ("fence r,r");
        }
    }

    uint64_t elapsed = *mtime - t_start;

    /* ── results table ── */
    uart_puts("\r\nBlock  Hart  Start addr          Size    Result\r\n");
    uart_puts("-----  ----  ------------------  ------  ------\r\n");

    uint64_t total_mismatches = 0;
    for (int blk = 0; blk < NUM_HARTS_MAX; blk++) {
        uart_puts("  ");
        uart_putc('0' + (char)(blk / 10));
        uart_putc('0' + (char)(blk % 10));
        uart_puts("     ");
        if ((unsigned long)blk < num_harts)
            uart_putc('0' + (char)blk);
        else
            uart_putc('0');
        uart_puts("   ");
        edu_print_hex64(block_starts[blk]);
        uart_puts("  ");
        edu_print_size((unsigned long)block_len);
        uart_puts("  ");
        if (lfsr_result[blk] == 0) {
            uart_puts("PASS\r\n");
        } else {
            uart_puts("FAIL (");
            edu_print_dec((unsigned long)lfsr_result[blk]);
            uart_puts(" err)\r\n");
            total_mismatches += lfsr_result[blk];
        }
    }

    uart_puts("-----  ----  ------------------  ------  ------\r\n");
    uart_puts("Total      : "); edu_print_size((unsigned long)total_bytes); uart_puts("\r\n");
    uart_puts("Elapsed    : "); edu_print_elapsed(elapsed);

    if (total_mismatches == 0) {
        uart_puts("Result     : PASS — all blocks match\r\n");
    } else {
        uart_puts("Result     : FAIL — ");
        edu_print_dec((unsigned long)total_mismatches);
        uart_puts(" total mismatches\r\n");
    }
    uart_puts("============================\r\n");
}

