#pragma once
/*
 * The registers of an SPI host, as far as DGX sends by them: what a transfer
 * by the registers asks to be set, and its bytes. The setters are here; the
 * start of a transfer and whether one is under way are the model's, in the
 * tests that build the SPI bus.
 */
#include <stdlib.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "soc/soc_caps.h"

typedef struct {
    uint8_t cmd_lines;
    uint8_t addr_lines;
    uint8_t data_lines;
} spi_line_mode_t;

typedef struct spi_dev_t {
    spi_line_mode_t lines;
    struct {
        bool fwrite_quad; /* the data written on four lines: the field every chip sets for it */
    } user;
    union { /* the clock: the source as it is, or divided by (clkdiv_pre + 1) * (clkcnt_n + 1) */
        struct {
            uint32_t clkcnt_n       : 6;
            uint32_t clkdiv_pre     : 13;
            uint32_t reserved       : 12;
            uint32_t clk_equ_sysclk : 1;
        };
        uint32_t val;
    } clock;
    int             command_bits, addr_bits, dummy;
    uint16_t        command; /* the opcode of a command phase, as given */
    uint64_t        address; /* the address of an address phase, as given */
    bool            miso, mosi, dma_tx, dma_rx;
    bool            half_duplex; /* what is read comes after what is sent, not with it */
    bool            keep_cs; /* chip select stays active after a transfer */
    int             miso_delay;
    size_t          bitlen, miso_bitlen;
    uint32_t        data_buf[SOC_SPI_MAXIMUM_BUFFER_SIZE / 4];
    bool            applied; /* spi_ll_apply_config() since the last start */
    bool            running; /* a transfer is under way */
} spi_dev_t;

extern spi_dev_t model_spi_hw[SOC_SPI_PERIPH_NUM];
#define SPI_LL_GET_HW(ID) (&model_spi_hw[(ID)])

typedef uint32_t spi_ll_clock_val_t;

/* the clock the register gives from a source of fapb */
static inline int spi_ll_model_clock(const spi_dev_t *hw, int fapb)
{
    return hw->clock.clk_equ_sysclk ? fapb : fapb / (int)((hw->clock.clkdiv_pre + 1u) * (hw->clock.clkcnt_n + 1u));
}

/* the register for the clock nearest to the one asked for, a faster one perhaps, as IDF has it */
static inline int spi_ll_master_cal_clock(int fapb, int hz, int duty_cycle, spi_ll_clock_val_t *out_reg)
{
    (void)duty_cycle;
    spi_dev_t d = {0};
    if (hz > fapb / 4 * 3) {
        d.clock.clk_equ_sysclk = 1;
    } else {
        int least = -1;
        for (int n = 2; n <= 64; ++n) {
            int pre = (fapb / n + hz / 2) / hz;
            pre     = pre < 1 ? 1 : pre > 8192 ? 8192 : pre;
            const int off = abs(fapb / (pre * n) - hz);
            if (least < 0 || off <= least) least = off, d.clock.clkdiv_pre = (uint32_t)pre - 1u, d.clock.clkcnt_n = (uint32_t)n - 1u;
        }
    }
    *out_reg = d.clock.val;
    return spi_ll_model_clock(&d, fapb);
}

static inline void spi_ll_master_set_line_mode(spi_dev_t *hw, spi_line_mode_t line_mode)
{
    hw->lines            = line_mode;
    hw->user.fwrite_quad = line_mode.data_lines == 4;
}

static inline void spi_ll_set_command_bitlen(spi_dev_t *hw, int bitlen)
{
    hw->command_bits = bitlen;
}

static inline void spi_ll_set_addr_bitlen(spi_dev_t *hw, int bitlen)
{
    hw->addr_bits = bitlen;
}

static inline void spi_ll_set_command(spi_dev_t *hw, uint16_t cmd, int cmdlen, bool lsbfirst)
{
    (void)cmdlen, (void)lsbfirst;
    hw->command = cmd;
}

static inline void spi_ll_set_address(spi_dev_t *hw, uint64_t addr, int addrlen, uint32_t lsbfirst)
{
    (void)addrlen, (void)lsbfirst;
    hw->address = addr;
}

static inline void spi_ll_set_dummy(spi_dev_t *hw, int dummy_n)
{
    hw->dummy = dummy_n;
}

static inline void spi_ll_enable_miso(spi_dev_t *hw, int enable)
{
    hw->miso = enable;
}

static inline void spi_ll_enable_mosi(spi_dev_t *hw, int enable)
{
    hw->mosi = enable;
}

static inline void spi_ll_dma_tx_enable(spi_dev_t *hw, bool enable)
{
    hw->dma_tx = enable;
}

static inline void spi_ll_dma_rx_enable(spi_dev_t *hw, bool enable)
{
    hw->dma_rx = enable;
}

static inline void spi_ll_set_half_duplex(spi_dev_t *hw, bool half_duplex)
{
    hw->half_duplex = half_duplex;
}

static inline void spi_ll_master_keep_cs(spi_dev_t *hw, int keep_active)
{
    hw->keep_cs = keep_active;
}

static inline void spi_ll_set_miso_delay(spi_dev_t *hw, int delay_mode, int delay_num)
{
    hw->miso_delay = delay_mode || delay_num;
}

static inline void spi_ll_set_miso_bitlen(spi_dev_t *hw, size_t bitlen)
{
    hw->miso_bitlen = bitlen;
}

static inline void spi_ll_set_mosi_bitlen(spi_dev_t *hw, size_t bitlen)
{
    hw->bitlen = bitlen;
}

/* as the driver's: whole words, read from the bytes given */
static inline void spi_ll_write_buffer(spi_dev_t *hw, const uint8_t *buffer_to_send, size_t bitlen)
{
    for (size_t x = 0; x < bitlen; x += 32) memcpy(&hw->data_buf[x / 32], &buffer_to_send[x / 8], 4);
}

/* as the driver's: of the last word only the bytes that bitlen reaches */
static inline void spi_ll_read_buffer(spi_dev_t *hw, uint8_t *buffer_to_rcv, size_t bitlen)
{
    for (size_t x = 0; x < bitlen; x += 32) memcpy(&buffer_to_rcv[x / 8], &hw->data_buf[x / 32], bitlen - x < 32 ? (bitlen - x + 7) / 8 : 4);
}

static inline void spi_ll_apply_config(spi_dev_t *hw)
{
    hw->applied = true;
}

void     spi_ll_user_start(spi_dev_t *hw);
void     spi_ll_master_set_clock_by_reg(spi_dev_t *hw, const spi_ll_clock_val_t *val);
uint32_t spi_ll_get_running_cmd(spi_dev_t *hw);
