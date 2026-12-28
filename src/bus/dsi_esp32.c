/*
 * dsi_esp32.c
 *
 *  Created on: 11.10.2026
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *  MIPI-DSI bus on the esp_lcd driver. The display is in video mode: the
 *  chip sends it a frame buffer over and over. The bus takes the commands
 *  of the window and the pixels itself and puts them into that buffer.
 */

#include <stdarg.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_cache.h"
#include "esp_chip_info.h"
#include "esp_heap_caps.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_attr.h"
#include "esp_ldo_regulator.h"
#include "esp_log.h"
#include "esp_memory_utils.h"
#include "esp_timer.h"
#include "hal/efuse_hal.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "sdkconfig.h"
#if CONFIG_DGX_DSI_LOCK_INTERRUPT_CODE
#include "rom/cache.h"
#endif
#include "soc/mipi_dsi_bridge_struct.h"
#include "soc/soc_caps.h"

#include "bus/dgx_dsi_driver.h"
#include "bus/dgx_dsi_esp32.h"
#include "dgx_fb_area_priv.h"
#include "dgx_fb_flip_priv.h"
#include "dgx_fb_tiles_priv.h"
#include "dgx_dsi_scan_priv.h"
#include "../screen/dgx_bands_priv.h"
#include "dgx_screen_functions.h"
#include "dgx_screen_with_bus.h"
#include "../dgx_clip_priv.h"

#define DGX_DSI_BUFFER_LEN 4096

/*
 * The 2D DMA of the chip moves a rectangle from one picture into another
 * past the processor and its cache, and can exchange the two bytes of a
 * 16-bit pixel on the way. How fast against the display depends on the
 * board: from PSRAM to PSRAM twice as fast as the display of a JC1060P470
 * (7-inch) reads, hardly faster than that of a JC8012P4A1C (10.1-inch) with
 * the PSRAM at 200 MHz, 127 to 139 KB a millisecond against 124. Only the private
 * interface of IDF gives that: the public one, esp_async_color_convert.h of
 * IDF 6.0.3 and 6.1, copies and converts colors but does not exchange bytes.
 * A private interface may change in any release of IDF, so there is a way
 * out: with CONFIG_DGX_DSI_PRIVATE_DMA2D off (it is on by default) this code
 * is not built, and the processor moves the pieces.
 */
#if defined(__has_include) && SOC_DMA2D_SUPPORTED && CONFIG_DGX_DSI_PRIVATE_DMA2D
#if __has_include("esp_private/dma2d.h")
#include "esp_private/dma2d.h"
#include "hal/dma2d_types.h"
#include "soc/dma2d_channel.h"
#include "soc/dma2d_struct.h"
#define DGX_DSI_DMA2D 1
#endif
#endif

/*
 * What a finished picture lacks may be copied after the display has taken
 * it, started from two interrupts: the one where a frame ends and that of
 * the 2D DMA. The end of a frame is the interrupt of the DW-GDMA that
 * carries the frame to the display. With CONFIG_DW_GDMA_ISR_IRAM_SAFE or
 * CONFIG_DMA2D_ISR_IRAM_SAFE they run while the cache of the flash is off,
 * as it is while the flash is written, and the functions of the 2D DMA are
 * in IRAM only with CONFIG_DMA2D_OPERATION_FUNC_IN_IRAM. Without it nothing
 * is left for those interrupts: a picture is given all it lacks when it is
 * finished, as at 24 bits. CONFIG_LCD_DSI_ISR_CACHE_SAFE turns the first on,
 * and so do the camera options CONFIG_CAM_CTLR_MIPI_CSI_ISR_CACHE_SAFE and
 * CONFIG_CAM_CTLR_ISP_DVP_ISR_CACHE_SAFE.
 */
#if (defined(CONFIG_LCD_DSI_ISR_CACHE_SAFE) || defined(CONFIG_LCD_DSI_ISR_IRAM_SAFE) || defined(CONFIG_DW_GDMA_ISR_IRAM_SAFE) || \
     defined(CONFIG_DMA2D_ISR_IRAM_SAFE)) &&                                                                                    \
    !defined(CONFIG_DMA2D_OPERATION_FUNC_IN_IRAM)
#define DGX_DSI_LATE_FROM_ISR 0
#else
#define DGX_DSI_LATE_FROM_ISR 1
#endif

/*
 * The pixel processing accelerator of the chip fills a rectangle of a
 * picture with a color past the processor and its cache: four times as fast
 * as the display of a JC1060P470 reads, two and a half to three times as
 * fast as that of a JC8012P4A1C, 307 to 383 KB a millisecond.
 * This one has a public interface.
 */
#if defined(__has_include) && SOC_PPA_SUPPORTED
#if __has_include("driver/ppa.h")
#include "driver/ppa.h"
#define DGX_DSI_PPA_FILL 1
/*
 * The same accelerator mixes two colors by an 8-bit picture of how much of
 * the second there is: what a table of two colors does for an 8-bit screen.
 * It rounds in its own way, so a color between the two may differ from the
 * table by ±1 in red, green or blue; a program that wants the colors of its
 * table and nothing else says so when it sends the screen, DGX_VSCREEN_EXACT.
 */
#define DGX_DSI_PPA_MIX 1
#endif
#endif

/*
 * The driver of the display tells where it takes the frame buffer for the
 * next frame by on_frame_buf_complete, on every chip: IDF 5.5.5, 6.0.3 and
 * 6.1 have it, the release branches got it at different times. So it is
 * told by the header and not by the number of the IDF: CMakeLists.txt looks
 * for the name there and defines DGX_DSI_FRAME_BUF_COMPLETE.
 */

/*
 * The end of a frame is told where the display takes the frame buffer for
 * the next one: where the last row has been read. With the older name,
 * on_refresh_done, a chip of revision 3 and later tells it at the vertical
 * sync that follows, which is later.
 */
#if DGX_DSI_FRAME_BUF_COMPLETE || !(defined(CONFIG_ESP32P4_REV_MIN_FULL) && CONFIG_ESP32P4_REV_MIN_FULL >= 300)
#define DGX_DSI_REFRESH_AT_SWITCH 1
#endif

/*
 * What is written to the frame buffer lies in the cache of the chip until it
 * is brought out, or until the chip puts lines out on its own, in an order
 * of its own: a long drawing left to the cache shows with holes that fill
 * later. So when pixels and rectangles are drawn, the bus brings out what was
 * written each time it has written as much as the L2 cache holds, and the
 * drawing shows in the order it is made. Bringing out more often shows no
 * better and costs time: a line of the cache written again after it was
 * brought out goes to memory again, many times over on a screen turned on
 * the panel, where one row of pixels crosses many lines. Pixels sent through
 * the window go one after another in memory and leave the cache in that
 * order by themselves; bringing them out by force only costs time, a tenth
 * on a whole screen.
 */
#ifdef CONFIG_CACHE_L2_CACHE_SIZE
#define DGX_DSI_SHOW_WEIGHT CONFIG_CACHE_L2_CACHE_SIZE
#else
#define DGX_DSI_SHOW_WEIGHT (128 * 1024)
#endif

/*
 * The cache takes the frame buffer in lines of this many bytes, the longer
 * of its two levels: on the ESP32-P4 the L2 cache has lines of 64 or 128
 * bytes, the L1 cache of 64.
 */
#ifdef CONFIG_CACHE_L2_CACHE_LINE_SIZE
#define DGX_DSI_CACHE_LINE CONFIG_CACHE_L2_CACHE_LINE_SIZE
#else
#define DGX_DSI_CACHE_LINE 64u
#endif

/*
 * Under flash encryption the PSRAM is encrypted by 16 bytes, and the 2D DMA,
 * which the accelerator uses too, reads and writes it only in whole blocks
 * of them: an address and a length in PSRAM are to be multiples of this
 * (SOC_MEMSPI_ENCRYPTION_ALIGNMENT, dsi_lcd.rst of IDF).
 */
#ifdef SOC_MEMSPI_ENCRYPTION_ALIGNMENT
#define DGX_DSI_ENCRYPTED_ALIGN SOC_MEMSPI_ENCRYPTION_ALIGNMENT
#else
#define DGX_DSI_ENCRYPTED_ALIGN 16u
#endif

/*
 * bytes of a band of internal memory: a picture of indices is made into two
 * of them on its way to the frame buffer, a turned picture is turned into
 * one before it is mixed, a move goes through one
 */
#ifndef DGX_DSI_INDEXED_BAND_BYTES
#ifdef CONFIG_DGX_DSI_INDEXED_BAND_KB
#define DGX_DSI_INDEXED_BAND_BYTES (CONFIG_DGX_DSI_INDEXED_BAND_KB * 1024u)
#else
#define DGX_DSI_INDEXED_BAND_BYTES 65536u
#endif
#endif

typedef struct dgx_dsi_bus_t dgx_dsi_bus_t;
typedef struct dgx_dsi_bands_t dgx_dsi_bands_t; /* the copies of a picture sent by bands, see dgx_dsi_bands() */
/*
 * What writes behind the scan of the display, each at a speed of its own,
 * which the bus measures as it goes: the 2D DMA copying from PSRAM and from
 * internal memory, which on a JC8012P4A1C differ threefold, the accelerator
 * filling, the accelerator mixing a band into the frame buffer, the
 * accelerator turning a picture into it.
 */
typedef enum {
    DGX_DSI_SCAN_COPY,
    DGX_DSI_SCAN_COPY_RAM,
    DGX_DSI_SCAN_FILL,
    DGX_DSI_SCAN_MIX,
    DGX_DSI_SCAN_TURN,
    DGX_DSI_SCAN_KINDS,
} dgx_dsi_scan_kind_t;
#if DGX_DSI_DMA2D || DGX_DSI_PPA_FILL
static bool dgx_dsi_wait_scan_outside(dgx_dsi_bus_t *bus, uint32_t first, uint32_t last, dgx_dsi_scan_kind_t kind, uint32_t bytes);
static void dgx_dsi_scan_timed(dgx_dsi_bus_t *bus, dgx_dsi_scan_kind_t kind, uint32_t bytes, uint32_t us);
#endif
static void dgx_dsi_bands_free(dgx_dsi_bands_t *bands);
static inline bool dgx_dsi_margin_short(const dgx_dsi_tuning_t *tuning);
static inline bool dgx_dsi_lanes_full(const dgx_dsi_tuning_t *tuning);

/*
 * With two frame buffers a large piece a finished picture lacks is not
 * copied when the picture is finished. The display reads a frame buffer row
 * after row, so the piece is in time when it is there before the display
 * comes to its rows: it is copied after the display has taken the picture,
 * by the 2D DMA, started in the interrupt that tells the end of the frame.
 * On a JC1060P470 it writes twice as fast as the display reads, on a
 * JC8012P4A1C hardly faster; a piece is left for later only where its
 * measured speed keeps it ahead, see dgx_dsi_late_arm(). Until then
 * another batch may draw over the piece, and then it is not copied at all:
 * so tasks that redraw each its own part of the screen cost no copy.
 *
 * The pieces go one after another from the top. Two at once would each be
 * hardly faster than the display reads: 83 KB in a millisecond against 77,
 * measured on an ESP32-P4. A transfer or a fill a task starts meanwhile
 * slows a piece down the same way. So it is reckoned beforehand whether the
 * pieces stay ahead of the display when they are slowed down so; when they
 * do not, such a transfer waits until they are all there, otherwise only
 * what would write over a piece waits for that piece.
 *
 * How fast the 2D DMA copies depends on the chip, its memory and what else
 * runs, so it is not assumed: every piece that was copied with nothing else
 * moved is timed, and the slowest of the last ones is what is reckoned
 * with. How fast the display reads follows from the time of a frame. Until
 * a piece has been timed the pieces are taken as needing all the speed.
 */
/*
 * A piece is timed when it is at least this large: a small one tells more
 * of the starting than of the copying.
 */
#define DGX_DSI_LATE_TIMED_FROM 65536u
/*
 * A piece copied while something else is moved takes this many halves of
 * its time: twice as long was measured, some more is taken.
 */
#define DGX_DSI_LATE_SHARED_HALVES 5u
#if DGX_DSI_DMA2D
#define DGX_DSI_LATE_PIECES 6

typedef struct {
    dgx_dsi_bus_t *bus;
    uint8_t        piece;
} dgx_dsi_late_context_t;

typedef struct {
    uint16_t left, top, width, rows; /* on the panel */
} dgx_dsi_late_piece_t;

typedef struct {
    dma2d_descriptor_t    *desc;       /* two a piece: of the picture read and of the picture written */
    uint8_t               *trans;      /* a transfer a piece */
    uint32_t               trans_size; /* of one of them */
    dma2d_trans_config_t   config[DGX_DSI_LATE_PIECES];
    dgx_dsi_late_context_t context[DGX_DSI_LATE_PIECES];
    dgx_dsi_late_piece_t   piece[DGX_DSI_LATE_PIECES];
    uint8_t                count;      /* pieces left for later when the picture was last finished */
    uint8_t                into;       /* the frame buffer they go into */
    /* they stay ahead of the display only when nothing else is moved meanwhile */
    bool                   alone;
    /* something else was moved while they were copied: their time tells nothing */
    volatile bool          shared;
    uint32_t               piece_us;   /* when the piece being copied was started */
    /* microseconds the 2D DMA takes for a megabyte, the slowest of the last pieces; 0 until one is timed */
    uint32_t               mb_us;
    /*
     * Set when the display is told of the picture; whoever takes it
     * away owns the pieces: the interrupt where a frame ends, which
     * starts them, or a task that draws into the same picture.
     */
    _Atomic uint32_t       armed;
    volatile uint8_t       left;       /* a bit a piece that is not copied yet */
    SemaphoreHandle_t      step;       /* given when a piece has been copied */
    uint32_t               from_us;    /* when the frame ended they were started at */
    /* counted since the start */
    uint32_t               bytes;      /* copied so */
    uint32_t               behind;     /* pieces that ended when the display had read past them */
    uint32_t               waits;      /* times drawing waited for a piece */
    uint32_t               wait_us;    /* and how long in all */
} dgx_dsi_late_t;

static void dgx_dsi_late_frame_end(dgx_dsi_bus_t *bus, uint32_t now);
static void dgx_dsi_late_now(dgx_dsi_bus_t *bus);
static void dgx_dsi_late_idle(dgx_dsi_bus_t *bus);
static void dgx_dsi_late_shares(dgx_dsi_bus_t *bus);
static void dgx_dsi_late_timed(dgx_dsi_late_t *late, uint32_t bytes, uint32_t us);
static void dgx_dsi_late_back(dgx_dsi_bus_t *bus);
static void dgx_dsi_late_moved(dgx_dsi_bus_t *bus);
static void dgx_dsi_late_clear(dgx_dsi_bus_t *bus, uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);
#if DGX_DSI_PPA_MIX
static bool dgx_dsi_ppa_blend_band(dgx_dsi_bus_t *bus, const uint8_t *band, uint32_t x0, uint32_t y0, uint32_t columns, uint32_t rows,
                                   uint32_t under);
static bool dgx_dsi_ppa_mask_band(dgx_dsi_bus_t *bus, const uint8_t *band, uint8_t *opacity, uint32_t x0, uint32_t y0, uint32_t columns,
                                  uint32_t rows, const uint8_t *unders, uint16_t ink);
static bool dgx_dsi_ppa_picture(dgx_dsi_bus_t *bus, uint16_t left, uint16_t top, uint16_t width, uint16_t height, const dgx_bus_indexed_t *picture);
static bool dgx_dsi_ppa_turned(ppa_client_handle_t client, ppa_event_data_t *event, void *user);
#endif
#endif

struct dgx_dsi_bus_t {
    dgx_bus_protocols_t       protocols;
    esp_lcd_dsi_bus_handle_t  dsi;
    esp_lcd_panel_io_handle_t io;
    esp_lcd_panel_handle_t    panel;
    esp_ldo_channel_handle_t  phy_power;
    dgx_fb_area_t             area; /* the frame buffer drawing goes into; fb is NULL until dgx_dsi_video_setup() */
    uint8_t                   data_lanes;
    uint16_t                  lane_mbps; /* the bit rate of a lane */
    /*
     * With two frame buffers drawing goes into the one the display is not
     * reading. A batch of drawing ends with the display told to read that
     * one from the next frame on; when it does, the other one is free and
     * becomes the one drawing goes into. Until it does, batches of other
     * tasks go into the same picture: `flip` keeps that. The frame buffer
     * that becomes free lacks what was drawn since it was last drawn into:
     * `tiles` keeps where that is, and it is taken from the frame buffer
     * the display reads tile by tile, when a tile is drawn in or read, and
     * the rest when the picture is finished: small pieces at once, large
     * ones after the display has taken the picture, see `late`.
     */
    uint8_t          *frame[2];
    dgx_fb_tiles_t    tiles;        /* the maps are there with two frame buffers only */
    dgx_fb_flip_t     flip;         /* which of them drawing goes into, and whether the display was told to read it */
#if DGX_DSI_DMA2D
    /*
     * The 2D DMA: a place among those who use it, two descriptors (of the
     * picture read and of the picture written), a transfer, and the word
     * that it is done.
     */
    dma2d_pool_handle_t dma_pool; /* NULL when there is none: the processor copies then */
    dma2d_descriptor_t *dma_desc;
    dma2d_trans_t      *dma_trans;
    SemaphoreHandle_t   dma_done;
    bool                dma_exchange; /* the transfer under way exchanges the bytes of its pixels, as DGX and the frame buffer keep them */
    /* the transfer under way: no piece was being copied when it started, its bytes, when it started */
    bool                dma_undisturbed;
    bool                dma_behind_scan; /* it was started behind the scan, and its time is taken for those */
    uint8_t             dma_scan_kind;   /* of copy: from PSRAM or from internal memory */
    uint32_t            dma_bytes;
    uint32_t            dma_started_us;
    volatile uint32_t   dma_done_us;     /* and when it was done, from the interrupt */
    /*
     * What the transfer under way asks of the 2D DMA. The driver keeps the
     * address and reads it when it starts the transfer, which is later, in
     * an interrupt, when other users of the 2D DMA hold the channels: so it
     * is kept here, as that of a piece left for later is.
     */
    dma2d_trans_config_t dma_config;
#endif
#if DGX_DSI_PPA_FILL
    /* the accelerator that fills rectangles; NULL when there is none: the processor fills then */
    ppa_client_handle_t filler;
#if DGX_DSI_PPA_MIX
    /* the same accelerator mixing two colors by an amount of ink; NULL when there is none */
    ppa_client_handle_t mixer;
    /* and turning and mirroring a picture as it copies it; NULL when there is none */
    ppa_client_handle_t turner;
    SemaphoreHandle_t   turn_done; /* given when it has turned one */
#endif
#endif
    /* pixels were put into the frame buffer past the processor: there is something to show */
    bool              rows_written;
    /* the screen does not lie on the panel pixel for pixel: mirrored, or its axes swapped */
    bool              turned;
    /* the flash, and so the PSRAM, is encrypted: see DGX_DSI_ENCRYPTED_ALIGN */
    bool              encrypted;
    /* pixels are being sent into the window from its first one on: its tiles wait to be told how far they went */
    bool              window_open;
    uint32_t          window_got;   /* how many came */
    uint8_t           frames;       /* 1 or 2 */
    /* the tiles of two frame buffers are 1 << this pixels wide, or wider when the panel makes them so */
    uint8_t           tile_shift_x;
    uint8_t           tile_shift_y; /* and 1 << this rows high */
    bool              started;      /* the display is being sent the frame buffer */
    bool              after_scan;   /* one frame buffer, a batch brought out behind the scan of the display */
    /* a part of the batch being drawn is on the display already: holding the rest back would split it */
    bool              batch_seen;
    uint16_t          lines_total;  /* rows of a frame with the blanking */
    /* rows of blanking between the end of a frame, where it is counted, and its first row */
    uint16_t          lines_before;
    SemaphoreHandle_t refreshed;
    dgx_dsi_bands_t  *bands; /* NULL until a picture is sent by bands */
    volatile uint32_t refreshes;         /* frames the display has been sent, counted where a frame ends */
    /* when the last one ended, the low 32 bits of the time: read whole from a task */
    volatile uint32_t refresh_us;
    volatile uint32_t refresh_period_us; /* and how long it took */
    /* how long a frame takes, in 1/256 us: by the timings of the panel, then by the frames counted */
    volatile uint32_t frame_us_256;
    /* the count of frames and the time where the frames now being timed start; 0 when none yet */
    uint32_t          frames_from;
    uint32_t          frames_from_us;
#if DGX_DSI_DMA2D
    /* what a finished picture lacks and is given after the display has taken it; NULL when nothing is left for later */
    dgx_dsi_late_t *late;
    /* dgx_dsi_bench(): a transfer by the 2D DMA is waited for by looking at the FIFO of the bridge */
    struct dgx_dsi_fifo_watch_t *watch;
#endif
    /* the numbers the bus decides by: those of the board it was written on, until a program gives its own */
    dgx_dsi_tuning_t tuning;
    /* the columns of the panel of the last rectangle filled narrower than a line of the cache; none: from UINT16_MAX to 0 */
    uint16_t narrow_from;
    uint16_t narrow_to;
    /* how many rows of one column of the frame buffer the cache holds: all of it, or few when a row is a round number of bytes */
    uint16_t column_rows;
    /* with one frame buffer: the rows written in each band of the panel, see dgx_fb_area_count_rows() */
    dgx_fb_area_rows_t *dirty_rows;
    /* counted since the start, for dgx_dsi_counters() */
    uint32_t batches;      /* batches of drawing that ended with something drawn */
    uint32_t scan_waits;   /* behind the scan: times a write waited for the scan */
    uint32_t scan_wait_us; /* and how long in all */
    uint32_t scan_late;    /* behind the scan: writes too slow for any moment the scan is out of their rows long enough */
    /*
     * Behind the scan: microseconds a megabyte takes to write, by kind, the
     * slowest of the last writes; a guess until one is timed, and a bit of
     * `scan_timed` set by kind when one has been.
     */
    uint32_t scan_mb_us[DGX_DSI_SCAN_KINDS];
    uint8_t  scan_timed;
    /*
     * A DSI packet carries a command together with its parameters, so a
     * command is held back until its data comes, or until it is known that
     * there is none: another command, or sync_write().
     */
    uint8_t command;
    bool    command_pending;
};

static const char TAG[] = "DGX DSI BUS";

/*
 * Whether the 2D DMA, alone or under the accelerator, takes a rectangle of
 * `width` pixels of `bytes` by `rows` from the column `x` of a picture
 * whose rows lie `pitch` bytes apart. It reaches the PSRAM and internal
 * memory, but not the TCM or the RAM of the low-power part, which a plain
 * allocation may give when the rest is full. In encrypted PSRAM every row
 * of the rectangle has to start on DGX_DSI_ENCRYPTED_ALIGN bytes and to be
 * a multiple of them long. What it does not take, the processor moves.
 */
static inline __attribute__((unused)) bool dgx_dsi_dma_takes(const dgx_dsi_bus_t *bus, const uint8_t *picture, size_t pitch, uint32_t x,
                                                               uint32_t width, uint32_t rows, uint32_t bytes)
{
    if (!width || !rows) return false;
    const uint8_t *first = picture + (size_t)x * bytes;
    const uint8_t *last  = first + (size_t)(rows - 1u) * pitch + (size_t)width * bytes - 1u;
    if (!(esp_ptr_dma_capable(first) || esp_ptr_dma_ext_capable(first))) return false;
    if (!(esp_ptr_dma_capable(last) || esp_ptr_dma_ext_capable(last))) return false;
    return !(bus->encrypted && esp_ptr_external_ram(first) && ((uintptr_t)first | pitch | (size_t)width * bytes) % DGX_DSI_ENCRYPTED_ALIGN);
}

static void dgx_dsi_send_pending(dgx_dsi_bus_t *bus)
{
    if (!bus->command_pending) return;
    bus->command_pending = false;
    esp_err_t ret        = esp_lcd_panel_io_tx_param(bus->io, bus->command, NULL, 0);
    if (ret != ESP_OK) ESP_LOGE(TAG, "command 0x%02x failed: %s", bus->command, esp_err_to_name(ret));
}

/*
 * The tiles the panel is cut into to tell what one of two frame buffers
 * lacks, unless dgx_dsi_tiles() gives another size: see the header for the
 * size and docs/dsi-display-en.md for what it was chosen by. A row of tiles
 * is a word of each of the two maps.
 */
#define DGX_DSI_TILE_SHIFT_X __builtin_ctz(DGX_DSI_TILE_WIDTH)
#define DGX_DSI_TILE_SHIFT_Y __builtin_ctz(DGX_DSI_TILE_HEIGHT)

/*
 * The numbers below are what a bus starts with, see dgx_dsi_tuning_t: those
 * of the board it was written on. dgx_dsi_bench() measures them on another.
 */

/*
 * How close to the end of a frame a word to the display is not relied on:
 * told to change the frame buffer it may not do it at once, told to stay
 * with the one it reads it may have changed already.
 */
#define DGX_DSI_FLIP_GUARD_US 2000

/*
 * A rectangle goes to the 2D DMA when it is large enough. Measured on an
 * ESP32-P4 with the display running: the DMA takes 7 us a KB and about
 * 0.2 ms to be asked, with the cache of the rows it writes taken out and
 * the wait for it; the processor 1.6 us a row and 1.4 us for every 32
 * pixels of it. A rectangle of 64x48 is still faster by the processor, one
 * of 320x100 or a bar of 40x548 twice as fast by the DMA.
 */
#define DGX_DSI_DMA2D_COPY_FROM 8000u
/*
 * In that count a row costs the processor as much as this many pixels of
 * it: rows * (width + this) is compared with the number above.
 */
#define DGX_DSI_DMA2D_COPY_ROW_PX 53u

/*
 * A rectangle is filled by the accelerator when rows + bytes / 64 is this
 * or more. Measured on an ESP32-P4: the accelerator takes 57 us to be asked,
 * 0.2 us a row and 3 us a KB, the processor 0.9 us a row and 14 us a KB.
 * They meet at about 80; more is taken, for what the accelerator has filled
 * is not in the cache, and what is drawn over it next has to fetch it.
 * A square of 48x48 stays with the processor, one of 100x100 and a strip of
 * 4x548 go to the accelerator.
 */
#define DGX_DSI_PPA_FILL_FROM 200u
#define DGX_DSI_PPA_FILL_DIV 64u
/*
 * No rectangle the accelerator takes has less than this in its width and
 * height together: a cheap test that lets the short runs of figures and
 * letters by.
 */
#define DGX_DSI_PPA_FILL_SUM 64u

/*
 * Rows of pixels from a program go to the 2D DMA from this many bytes on:
 * through the window the processor moves about 36 KB in a millisecond, so
 * less than this it has moved before the DMA is asked.
 */
#define DGX_DSI_DMA2D_ROWS_FROM 16384u

#if DGX_DSI_PPA_MIX
static bool dgx_dsi_write_ink(struct dgx_bus_protocols_t *_bus, uint16_t left, uint16_t top, uint16_t width, uint16_t height, const uint8_t *ink,
                              uint32_t pitch, uint32_t paper, uint32_t color);
#endif

/*
 * A frame has been sent: the display starts the next one from the frame
 * buffer it was last told to read.
 */
static IRAM_ATTR bool dgx_dsi_on_refresh(esp_lcd_panel_handle_t panel, esp_lcd_dpi_panel_event_data_t *edata, void *user_ctx)
{
    dgx_dsi_bus_t *bus   = (dgx_dsi_bus_t *)user_ctx;
    uint32_t       now   = (uint32_t)esp_timer_get_time();
    BaseType_t     woken = pdFALSE;
    /*
     * The count first, as soon as can be: the display has taken the frame
     * buffer for the next frame already, and a task on the other core that
     * tells it of a picture meanwhile goes by the count, see
     * DGX_FB_FLIP_SWITCH_US. And the count before the time: a task that
     * reads the time and then the count, and finds the count as it was, has
     * the time of that frame.
     */
    const uint32_t count   = ++bus->refreshes;
    bus->refresh_period_us = now - bus->refresh_us;
    /*
     * How long a frame takes: many of them timed together, so that a late
     * interrupt hardly counts. 16 frames at first, to have a number soon,
     * then 256 at a time.
     */
    if (!(count & (count < 256u ? 15u : 255u))) {
        const uint32_t frames  = count - bus->frames_from;
        const uint32_t took_us = now - bus->frames_from_us;
        const uint32_t nominal = bus->frame_us_256;
        if (bus->frames_from && frames <= 256u && took_us < (1u << 24)) {
            const uint32_t frame_us_256 = took_us * 256u / frames;
            /*
             * What is far from the timings of the panel is not a frame: the
             * display was stopped meanwhile, or the clock is not what was
             * asked. Within half the nominal either way is taken.
             */
            if (frame_us_256 - (nominal >> 1) < nominal) bus->frame_us_256 = frame_us_256;
        }
        bus->frames_from    = count;
        bus->frames_from_us = now;
    }
    bus->refresh_us        = now;
#if DGX_DSI_DMA2D
    /*
     * The display has taken the frame buffer it was told: what the picture
     * lacks goes into it ahead of its scan. A task that sees the count
     * before the pieces are taken here takes them itself, see
     * dgx_dsi_late_moved().
     */
    if (bus->late) dgx_dsi_late_frame_end(bus, now);
#endif
    xSemaphoreGiveFromISR(bus->refreshed, &woken);
    return woken == pdTRUE;
}

static void dgx_dsi_bring_out(uint8_t *from, size_t length)
{
    esp_cache_msync(from, length, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
}

/*
 * What the two frame buffers that change places are told of the display:
 * see dgx_fb_flip_priv.h.
 */

static void dgx_dsi_flip_show(void *context, uint8_t frame)
{
    dgx_dsi_bus_t *bus = (dgx_dsi_bus_t *)context;
    /*
     * A frame buffer of its own given to the panel is not copied: the panel
     * reads it from the next frame on.
     */
    esp_lcd_panel_draw_bitmap(bus->panel, 0, 0, bus->area.fb_width, 1, bus->frame[frame]);
}

static bool dgx_dsi_flip_frames(void *context, uint32_t *ended, uint32_t *since_us, uint32_t *period_us)
{
    const dgx_dsi_bus_t *bus = (const dgx_dsi_bus_t *)context;
    /* the time before the count, the other way round from where they are set */
    const uint32_t at = bus->refresh_us;
    *ended            = bus->refreshes;
    /*
     * The time a frame takes over many of them, not the time between the
     * last two ends: after an interrupt that came late that one is longer
     * by as much as the time since it is shorter, and the two together ate
     * twice the lateness out of the guard against a word come too late.
     */
    *period_us        = bus->frame_us_256 ? (bus->frame_us_256 + 128u) >> 8 : bus->refresh_period_us;
    *since_us         = (uint32_t)esp_timer_get_time() - at;
    return *period_us >= 1000u && *period_us <= 100000u && *since_us <= 2u * *period_us;
}

static bool dgx_dsi_flip_wait(void *context)
{
    dgx_dsi_bus_t *bus = (dgx_dsi_bus_t *)context;
#if DGX_DSI_DMA2D
    /*
     * The task has to wait for the display anyway: what the picture lacks is
     * copied meanwhile, when there is time for it.
     */
    dgx_dsi_late_now(bus);
#endif
    return xSemaphoreTake(bus->refreshed, pdMS_TO_TICKS(200)) == pdTRUE;
}

static uint32_t dgx_dsi_flip_now(void *context)
{
    return (uint32_t)esp_timer_get_time();
}

static const dgx_fb_flip_display_t dgx_dsi_flip_display = {
    .show   = dgx_dsi_flip_show,
    .frames = dgx_dsi_flip_frames,
    .wait   = dgx_dsi_flip_wait,
    .now_us = dgx_dsi_flip_now,
};

/*
 * The display was told to read the frame buffer drawing went into, and
 * something is about to be drawn. The batch goes into the same picture when
 * the display has not taken it and the frame does not end soon; otherwise
 * this waits until the display reads it and drawing goes into the other
 * frame buffer, which lacks what was drawn since it was last drawn into.
 */
static void dgx_dsi_draw_moved(dgx_dsi_bus_t *bus)
{
    if (!dgx_fb_flip_draw(&bus->flip)) {
#if DGX_DSI_DMA2D
        dgx_dsi_late_back(bus);
#endif
        return;
    }
#if DGX_DSI_DMA2D
    dgx_dsi_late_moved(bus);
#endif
    bus->area.fb = bus->frame[bus->flip.drawn];
    dgx_fb_tiles_changed(&bus->tiles);
}

/* before anything is drawn */
static inline void dgx_dsi_draw_ready(dgx_dsi_bus_t *bus)
{
    if (bus->flip.told) dgx_dsi_draw_moved(bus);
}

/*
 * The frame buffer the display reads, or is about to: it has what the one
 * drawn into lacks.
 */
static inline const uint8_t *dgx_dsi_other(const dgx_dsi_bus_t *bus)
{
    return bus->frame[bus->flip.drawn ^ 1u];
}

/*
 * Pixels were being sent into the window, and now something else comes. If
 * they did not fill it, what they did not reach is as old as the frame
 * buffer was: it is taken from the other one. The pixels came row after row
 * of the screen, so that is the rest of a row and the rows after it.
 */
static void dgx_dsi_window_close(dgx_dsi_bus_t *bus)
{
    if (!bus->window_open) return;
    bus->window_open = false;
    const dgx_fb_area_t *area   = &bus->area;
    const uint32_t       width  = (uint32_t)area->right - area->left + 1u;
    const uint32_t       height = (uint32_t)area->bottom - area->top + 1u;
    /* the window on the panel, and the part of it the pixels did not reach */
    uint16_t x0, y0, x1, y1, px0, py0, px1, py1;
    dgx_fb_area_to_panel(area, area->left, area->right, area->top, area->bottom, &x0, &y0, &x1, &y1);
    uint32_t full_rows = bus->window_got / width;
    uint32_t rest      = bus->window_got % width;
    if (full_rows < height) {
        if (rest) {
            /* the rest of the row the pixels stopped in */
            const int row = (int)(area->top + full_rows);
            dgx_fb_area_to_panel(area, (int)(area->left + rest), area->right, row, row, &px0, &py0, &px1, &py1);
            dgx_fb_tiles_unwritten(&bus->tiles, area->fb, dgx_dsi_other(bus), x0, y0, x1, y1, px0, py0, px1, py1);
            ++full_rows;
        }
        if (full_rows < height) {
            /* the rows after it */
            dgx_fb_area_to_panel(area, area->left, area->right, (int)(area->top + full_rows), area->bottom, &px0, &py0, &px1, &py1);
            dgx_fb_tiles_unwritten(&bus->tiles, area->fb, dgx_dsi_other(bus), x0, y0, x1, y1, px0, py0, px1, py1);
        }
    }
    dgx_fb_tiles_close(&bus->tiles, x0, y0, x1, y1);
}

/*
 * With two frame buffers, before a rectangle of the screen is written or
 * read: the frame buffer drawing goes into gets what it lacks there.
 * `whole` tells that every pixel of the rectangle is about to be written.
 */
static void dgx_dsi_tiles_ready(dgx_dsi_bus_t *bus, int left, int right, int top, int bottom, bool whole, bool drawn)
{
    uint16_t x0, y0, x1, y1;
    dgx_dsi_window_close(bus);
    dgx_fb_area_to_panel(&bus->area, left, right, top, bottom, &x0, &y0, &x1, &y1);
    dgx_fb_tiles_ready(&bus->tiles, bus->area.fb, dgx_dsi_other(bus), x0, y0, x1, y1, whole, drawn);
}

/*
 * A look at a finished picture has copied tiles into it: no batch is there
 * to bring them out of the cache, so it is done here.
 */
static inline void dgx_dsi_read_out(dgx_dsi_bus_t *bus)
{
    uint32_t from, length;
    if (dgx_fb_tiles_take_copied(&bus->tiles, &from, &length)) dgx_dsi_bring_out(bus->area.fb + from, length);
}

#if DGX_DSI_DMA2D
/* the 2D DMA has finished a transfer */
static IRAM_ATTR bool dgx_dsi_dma_done(dma2d_channel_handle_t channel, dma2d_event_data_t *event, void *user)
{
    BaseType_t woken = pdFALSE;
    ((dgx_dsi_bus_t *)user)->dma_done_us = (uint32_t)esp_timer_get_time();
    xSemaphoreGiveFromISR(((dgx_dsi_bus_t *)user)->dma_done, &woken);
    return woken == pdTRUE;
}

/*
 * The 2D DMA has given the channels for a transfer from memory to memory:
 * take the one that reads and the one that writes and connect both to
 * memory. The channels are left with the bursts they are given when
 * connected, 128 bytes: the structure that sets them is not the same in
 * every IDF.
 */
static IRAM_ATTR void dgx_dsi_dma_channels(uint32_t count, const dma2d_trans_channel_info_t *channels, dma2d_channel_handle_t *tx,
                                            dma2d_channel_handle_t *rx)
{
    *tx = NULL;
    *rx = NULL;
    for (uint32_t i = 0; i < count; i++) {
        if (channels[i].dir == DMA2D_CHANNEL_DIRECTION_TX) *tx = channels[i].chan;
        if (channels[i].dir == DMA2D_CHANNEL_DIRECTION_RX) *rx = channels[i].chan;
    }
    dma2d_trigger_t memory = {.periph = DMA2D_TRIG_PERIPH_M2M, .periph_sel_id = SOC_DMA2D_TRIG_PERIPH_M2M_TX};
    dma2d_connect(*tx, &memory);
    memory.periph_sel_id = SOC_DMA2D_TRIG_PERIPH_M2M_RX;
    dma2d_connect(*rx, &memory);
}

/* the 2D DMA has channels for the transfer: set them up and start it */
static IRAM_ATTR bool dgx_dsi_dma_picked(uint32_t count, const dma2d_trans_channel_info_t *channels, void *user)
{
    dgx_dsi_bus_t         *bus = (dgx_dsi_bus_t *)user;
    dma2d_channel_handle_t tx, rx;
    dgx_dsi_dma_channels(count, channels, &tx, &rx);
    const bool three = bus->area.pixel_bytes == 3;
    if (bus->dma_exchange) {
        /*
         * Of the three bytes the DMA may put in another order a 16-bit
         * pixel has the lower two: they change places. A 24-bit pixel has
         * all three, red, green, blue in DGX and blue, green, red in the
         * frame buffer: the first and the last change places.
         */
        dma2d_csc_config_t exchange = {
            .tx_csc_option = DMA2D_CSC_TX_SCRAMBLE,
            .pre_scramble  = three ? DMA2D_SCRAMBLE_ORDER_BYTE0_1_2 : DMA2D_SCRAMBLE_ORDER_BYTE2_0_1,
        };
        dma2d_configure_color_space_conversion(tx, &exchange);
    }
    dma2d_rx_event_callbacks_t callbacks = {.on_recv_eof = dgx_dsi_dma_done};
    dma2d_register_rx_event_callbacks(rx, &callbacks, bus);
    dma2d_set_desc_addr(tx, (intptr_t)&bus->dma_desc[0]);
    dma2d_set_desc_addr(rx, (intptr_t)&bus->dma_desc[1]);
    if (bus->dma_exchange) {
        /*
         * The chip has two ways to take pixels whose bytes it puts in
         * another order: 2, "other 2 byte/pixel type", and 3, the same for
         * 3 bytes, each right for its own pixels only. IDF 5.5.4 sets 2
         * whatever the pixels, and 3-byte pixels come out garbled; IDF 6.1
         * sets 3, and with 2-byte pixels the transfer never ends (esp-idf
         * issue 19226). So the field is set here by the size of a pixel, in
         * the channel that was given the descriptor: the driver does not
         * tell its number.
         */
        for (size_t i = 0; i < sizeof(DMA2D.out_channel) / sizeof(DMA2D.out_channel[0]); ++i) {
            if (DMA2D.out_channel[i].out_link_addr.outlink_addr_chn == (uint32_t)(intptr_t)&bus->dma_desc[0]) {
                DMA2D.out_channel[i].out_color_convert.out_color_input_sel_chn = three ? 3 : 2;
            }
        }
    }
    dma2d_start(tx);
    dma2d_start(rx);
    return false;
}

/*
 * Describe to the DMA a picture that is `rows` rows of `stride` pixels from
 * `first` on, and in it the rectangle `width` wide from its column `x`.
 */
static void dgx_dsi_dma_describe(dma2d_descriptor_t *desc, const uint8_t *first, uint32_t stride, uint32_t x, uint32_t width, uint32_t rows,
                                 uint8_t pixel_bytes)
{
    memset(desc, 0, sizeof(*desc));
    desc->buffer    = (void *)first;
    desc->dma2d_en  = 1;
    desc->suc_eof   = 1;
    desc->ha_length = stride;
    desc->va_size   = rows;
    desc->hb_length = width;
    desc->vb_size   = rows;
    desc->x         = x;
    desc->pbyte     = pixel_bytes == 2 ? DMA2D_DESCRIPTOR_PBYTE_2B0_PER_PIXEL : DMA2D_DESCRIPTOR_PBYTE_3B0_PER_PIXEL;
    desc->mode      = DMA2D_DESCRIPTOR_BLOCK_RW_MODE_SINGLE;
    desc->owner     = DMA2D_DESCRIPTOR_BUFFER_OWNER_DMA;
}

/*
 * How full the FIFO of the bridge in front of the DSI host is, looked at
 * again and again: with nothing drawn it is empty once a frame, in the
 * vertical blank. A drop to empty besides that one is data the display came
 * short of, and a blank drop longer than usual is a frame that started short.
 */
typedef struct dgx_dsi_fifo_watch_t {
    uint32_t looks;   /* times the FIFO was looked at */
    uint32_t drops;   /* times it was found empty after being not */
    uint32_t run;     /* looks in a row it is empty now */
    uint32_t longest; /* the most looks in a row it was empty */
} dgx_dsi_fifo_watch_t;

static inline void dgx_dsi_fifo_look(dgx_dsi_fifo_watch_t *watch)
{
    if (!MIPI_DSI_BRIDGE.fifo_flow_status.raw_buf_depth) {
        ++watch->run;
    } else if (watch->run) {
        ++watch->drops;
        if (watch->run > watch->longest) watch->longest = watch->run;
        watch->run = 0;
    }
    ++watch->looks;
}

/*
 * Start moving a rectangle of `width` by `rows` pixels by the 2D DMA;
 * dgx_dsi_dma_wait() waits until it is there, and nothing else may be moved
 * by the DMA of the bus before that. `from` and `to` are the first rows of
 * the rectangle in their pictures, rows of `from_stride` and `to_stride`
 * pixels, and the rectangle starts at the columns `from_x` and `to_x` of
 * them. Behind the scan `to` is in the frame buffer.
 *
 * The DMA reads and writes memory itself, so what the cache holds of the
 * source is brought out first, and what it holds of the place written is
 * brought out and forgotten: what is read there afterwards comes from
 * memory.
 *
 * `behind_scan` makes it start when the display is not reading the rows:
 * the DMA writes faster than the display reads and stays ahead of it.
 */
static bool dgx_dsi_dma_start_to(dgx_dsi_bus_t *bus, const uint8_t *from, uint32_t from_stride, uint32_t from_x, uint8_t *to, uint32_t to_stride,
                                 uint32_t to_x, uint32_t width, uint32_t rows, bool exchange, bool behind_scan)
{
    const uint32_t bytes      = bus->area.pixel_bytes;
    const size_t   to_pitch   = (size_t)to_stride * bytes;
    const size_t   from_pitch = (size_t)from_stride * bytes;
    const size_t   row_bytes  = (size_t)width * bytes;
    /* memory the DMA cannot take as it lies, the processor moves */
    if (!dgx_dsi_dma_takes(bus, from, from_pitch, from_x, width, rows, bytes) || !dgx_dsi_dma_takes(bus, to, to_pitch, to_x, width, rows, bytes)) {
        return false;
    }
    /*
     * Pieces that are only just ahead of the scan of the display are not
     * slowed down by another transfer: they are waited for first.
     */
    dgx_dsi_late_shares(bus);
    /* from the first byte of the rectangle to its last, in each picture */
    esp_cache_msync((void *)(from + (size_t)from_x * bytes), (size_t)(rows - 1u) * from_pitch + row_bytes,
                    ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
    esp_cache_msync(to + (size_t)to_x * bytes, (size_t)(rows - 1u) * to_pitch + row_bytes,
                    ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_INVALIDATE | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
    dgx_dsi_dma_describe(&bus->dma_desc[0], from, from_stride, from_x, width, rows, (uint8_t)bytes);
    dgx_dsi_dma_describe(&bus->dma_desc[1], to, to_stride, to_x, width, rows, (uint8_t)bytes);
    esp_cache_msync(bus->dma_desc, 2u * sizeof(dma2d_descriptor_t),
                    ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_INVALIDATE | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
    bus->dma_exchange = exchange;
    bus->dma_scan_kind = esp_ptr_external_ram(from) ? DGX_DSI_SCAN_COPY : DGX_DSI_SCAN_COPY_RAM;
    if (behind_scan) {
        const uint32_t first_row = (uint32_t)((size_t)(to - bus->area.fb) / to_pitch);
        dgx_dsi_wait_scan_outside(bus, first_row, first_row + rows - 1u, (dgx_dsi_scan_kind_t)bus->dma_scan_kind, width * rows * bytes);
    }
    bus->dma_config = (dma2d_trans_config_t){
        .tx_channel_num = 1,
        .rx_channel_num = 1,
        .channel_flags  = DMA2D_CHANNEL_FUNCTION_FLAG_SIBLING | (exchange ? DMA2D_CHANNEL_FUNCTION_FLAG_TX_CSC : 0u),
        .on_job_picked  = dgx_dsi_dma_picked,
        .user_config    = bus,
    };
    xSemaphoreTake(bus->dma_done, 0); /* nothing is left over from a transfer that was given up */
    /* a transfer with no piece being copied meanwhile tells how fast the 2D DMA is here */
    bus->dma_undisturbed = bus->late && !bus->late->left;
    bus->dma_behind_scan = behind_scan;
    bus->dma_bytes       = width * rows * bytes;
    bus->dma_started_us  = (uint32_t)esp_timer_get_time();
    return dma2d_enqueue(bus->dma_pool, &bus->dma_config, bus->dma_trans) == ESP_OK;
}

/* the same into the frame buffer, or into a picture as wide as the panel */
static inline bool dgx_dsi_dma_start(dgx_dsi_bus_t *bus, const uint8_t *from, uint32_t from_stride, uint32_t from_x, uint8_t *to, uint32_t to_x,
                                     uint32_t width, uint32_t rows, bool exchange, bool behind_scan)
{
    return dgx_dsi_dma_start_to(bus, from, from_stride, from_x, to, bus->area.fb_width, to_x, width, rows, exchange, behind_scan);
}

/* wait until what dgx_dsi_dma_start() has started is there */
static void dgx_dsi_dma_wait(dgx_dsi_bus_t *bus)
{
    if (bus->watch) {
        /* dgx_dsi_bench() looks at the FIFO of the bridge all the while */
        while (!uxSemaphoreGetCount(bus->dma_done)) {
            for (int i = 0; i < 64; ++i) dgx_dsi_fifo_look(bus->watch);
        }
    }
    xSemaphoreTake(bus->dma_done, portMAX_DELAY);
    /*
     * How fast the 2D DMA is here is what tells whether a piece may be left
     * for later; timed to the end its interrupt saw, as the task may come
     * here later, having made the next band meanwhile.
     */
    if (bus->dma_undisturbed && !bus->late->left) dgx_dsi_late_timed(bus->late, bus->dma_bytes, bus->dma_done_us - bus->dma_started_us);
    /* and behind the scan how long a copy takes */
    if (bus->dma_behind_scan) dgx_dsi_scan_timed(bus, (dgx_dsi_scan_kind_t)bus->dma_scan_kind, bus->dma_bytes, bus->dma_done_us - bus->dma_started_us);
}

/* move a rectangle by the 2D DMA as dgx_dsi_dma_start() tells, and wait until it is there */
static bool dgx_dsi_dma(dgx_dsi_bus_t *bus, const uint8_t *from, uint32_t from_stride, uint32_t from_x, uint8_t *to, uint32_t to_x, uint32_t width,
                        uint32_t rows, bool exchange, bool behind_scan)
{
    if (!dgx_dsi_dma_start(bus, from, from_stride, from_x, to, to_x, width, rows, exchange, behind_scan)) return false;
    dgx_dsi_dma_wait(bus);
    return true;
}

/*
 * The rectangle `columns` by `rows` of the panel at (fx, fy) moved by the 2D
 * DMA to (tx, ty), when it is large enough to be worth it. Where the two
 * places do not overlap it goes in one transfer. Where they do, it goes in
 * bands of rows through internal memory, each read out whole before it is
 * written back, the bands taken from the side the picture moves towards: no
 * pixel is written before it is read, and the PSRAM is read and written
 * once as in a plain copy. Returns false when it has not been done and
 * nothing was moved: the processor moves it then.
 */
static bool dgx_dsi_dma_move(dgx_dsi_bus_t *bus, uint32_t fx, uint32_t fy, uint32_t tx, uint32_t ty, uint32_t columns, uint32_t rows)
{
    if (rows * (columns + bus->tuning.copy_row_px) < bus->tuning.copy_from) return false;
    const uint32_t bytes = bus->area.pixel_bytes, stride = bus->area.fb_width;
    const size_t   pitch = (size_t)stride * bytes, row_bytes = (size_t)columns * bytes;
    uint8_t       *fb = bus->area.fb;
    if (fx + columns <= tx || tx + columns <= fx || fy + rows <= ty || ty + rows <= fy) {
        if (!dgx_dsi_dma(bus, fb + (size_t)fy * pitch, stride, fx, fb + (size_t)ty * pitch, tx, columns, rows, false, bus->after_scan)) return false;
        bus->rows_written = true;
        return true;
    }
    if (!dgx_dsi_dma_takes(bus, fb + (size_t)fy * pitch, pitch, fx, columns, rows, bytes)) return false;
    if (!dgx_dsi_dma_takes(bus, fb + (size_t)ty * pitch, pitch, tx, columns, rows, bytes)) return false;
    uint32_t band_rows = (uint32_t)(DGX_DSI_INDEXED_BAND_BYTES / row_bytes);
    if (!band_rows) return false;
    if (band_rows > rows) band_rows = rows;
    uint8_t *band = heap_caps_malloc((size_t)band_rows * row_bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    if (!band) return false;
    if (!dgx_dsi_dma_takes(bus, band, row_bytes, 0, columns, band_rows, bytes)) {
        free(band);
        return false;
    }
    /* moved down, the bands go from the bottom up: a band is written only over rows that have been read */
    const bool up = ty > fy;
    for (uint32_t i = 0, n; i < rows; i += n) {
        n                   = rows - i < band_rows ? rows - i : band_rows;
        const uint32_t r    = up ? rows - i - n : i;
        bool           done = dgx_dsi_dma_start_to(bus, fb + (size_t)(fy + r) * pitch, stride, fx, band, columns, 0, columns, n, false, false);
        if (done) {
            dgx_dsi_dma_wait(bus);
            done = dgx_dsi_dma(bus, band, columns, 0, fb + (size_t)(ty + r) * pitch, tx, columns, n, false, bus->after_scan);
        }
        if (!done) {
            free(band);
            if (!i) return false;
            /* the memory was checked: only the driver of the 2D DMA refuses so, and part of the picture has moved already */
            ESP_LOGE(TAG, "the 2D DMA stopped at row %u of %u of a move", (unsigned)i, (unsigned)rows);
            bus->rows_written = true;
            return true;
        }
    }
    free(band);
    bus->rows_written = true;
    return true;
}

/*
 * For the tiles: what is left to copy from one frame buffer into the other
 * before they change places goes by the 2D DMA when it is large enough.
 */
static bool dgx_dsi_dma2d_copy(void *context, uint8_t *to, const uint8_t *from, uint32_t left, uint32_t top, uint32_t width, uint32_t rows)
{
    dgx_dsi_bus_t *bus = (dgx_dsi_bus_t *)context;
    if (rows * (width + bus->tuning.copy_row_px) < bus->tuning.copy_from) return false;
    const size_t pitch = (size_t)bus->area.fb_width * bus->area.pixel_bytes;
    const size_t at    = (size_t)top * pitch;
    return dgx_dsi_dma(bus, from + at, bus->area.fb_width, left, to + at, left, width, rows, false, false);
}

static void dgx_dsi_dma_free(dgx_dsi_bus_t *bus)
{
    if (bus->dma_pool) dma2d_release_pool(bus->dma_pool);
    if (bus->dma_done) vSemaphoreDelete(bus->dma_done);
    free(bus->dma_trans);
    free(bus->dma_desc);
    bus->dma_pool  = NULL;
    bus->dma_done  = NULL;
    bus->dma_trans = NULL;
    bus->dma_desc  = NULL;
}

/* take a place among the users of the 2D DMA; without it the processor does the work */
static void dgx_dsi_dma_init(dgx_dsi_bus_t *bus)
{
    const dma2d_pool_config_t pool_config = {0};
    /* the descriptors are read by the DMA: memory it can reach, on a boundary of a cache line */
    bus->dma_desc  = (dma2d_descriptor_t *)heap_caps_aligned_calloc(64, 1, 64, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    bus->dma_trans = (dma2d_trans_t *)heap_caps_calloc(1, dma2d_get_trans_elm_size(), MALLOC_CAP_INTERNAL);
    bus->dma_done  = xSemaphoreCreateBinary();
    if (!bus->dma_desc || !bus->dma_trans || !bus->dma_done || dma2d_acquire_pool(&pool_config, &bus->dma_pool) != ESP_OK) {
        ESP_LOGW(TAG, "no 2D DMA: the processor copies");
        bus->dma_pool = NULL;
        dgx_dsi_dma_free(bus);
    }
}
#endif

/*
 * Measured on an ESP32-P4: what the cache brings out in a millisecond and
 * what a window takes in from a buffer in one, in KB, with room; and how far
 * ahead of the row it shows the display reads memory (it takes the first
 * rows of a frame as soon as the frame before has ended).
 */
#define DGX_DSI_OUT_KB_A_MS  256u
#define DGX_DSI_IN_KB_A_MS   28u
#define DGX_DSI_SCAN_LEAD    6u
#define DGX_DSI_SCAN_ROOM_US 150u
/* from the moment the 2D DMA or the accelerator is asked to the first byte it writes, at most */
#define DGX_DSI_DMA_START_US 400u
/*
 * Behind the scan, before a write of the kind has been timed: KB the 2D DMA
 * copies, the accelerator fills, mixes and turns in a millisecond,
 * taken lower than any measured. A write is timed from this size on.
 */
#define DGX_DSI_SCAN_COPY_KB_A_MS     100u
#define DGX_DSI_SCAN_COPY_RAM_KB_A_MS 200u
#define DGX_DSI_SCAN_FILL_KB_A_MS     150u
#define DGX_DSI_SCAN_MIX_KB_A_MS      60u
#define DGX_DSI_SCAN_TURN_KB_A_MS     60u
#define DGX_DSI_SCAN_TIMED_FROM       32768u

/* where the scan of the display is, dgx_dsi_scan_t, and when a write behind it may start: dgx_dsi_scan_priv.h */

/* false when no frames are counted: the one-buffer way without the scan, or no display yet */
static bool dgx_dsi_scan_rows(const dgx_dsi_bus_t *bus, uint32_t first, uint32_t last, dgx_dsi_scan_t *scan)
{
    const uint32_t now    = (uint32_t)esp_timer_get_time();
    const uint32_t period = bus->refresh_period_us;
    uint32_t       since  = now - bus->refresh_us;
    if (period < 1000u || period > 100000u || since > 2u * period) return false;
    if (since >= period) since -= period; /* the end of a frame is being counted right now */
    const uint64_t row_us_65536 = ((uint64_t)period << 16) / bus->lines_total; /* a row in 1/65536 us */
    const uint32_t first_row    = bus->lines_before + first;
    scan->period_us             = period;
    scan->since_us              = since;
    scan->now_us                = now;
    scan->enter_us = first < bus->tuning.scan_lead ? 0u : (uint32_t)(((first_row - bus->tuning.scan_lead) * row_us_65536) >> 16);
    scan->last_us  = last < bus->tuning.scan_lead ? 0u : (uint32_t)(((bus->lines_before + last - bus->tuning.scan_lead) * row_us_65536) >> 16);
    scan->leave_us = (uint32_t)(((bus->lines_before + last + 1u) * row_us_65536) >> 16);
    return true;
}

/* wait `wait_us` from `start_us`: sleeping while that is longer than two ticks, then spinning */
static void dgx_dsi_wait_us(dgx_dsi_bus_t *bus, uint32_t start_us, uint32_t wait_us)
{
    ++bus->scan_waits;
    bus->scan_wait_us += wait_us;
    if (wait_us > 2u * portTICK_PERIOD_MS * 1000u) vTaskDelay(wait_us / (portTICK_PERIOD_MS * 1000u) - 1u);
    while ((uint32_t)esp_timer_get_time() - start_us < wait_us) {
    }
}

/*
 * Wait, if needed, for the moment the rows `first`..`last` of the frame
 * buffer can be changed for `takes_us` microseconds without the display
 * reading them meanwhile. The best moment is when it has just left the
 * rows: then it is a whole frame away from them. False when there is no
 * such moment, or nothing to go by.
 */
static bool dgx_dsi_wait_scan(dgx_dsi_bus_t *bus, uint32_t first, uint32_t last, uint32_t takes_us)
{
    dgx_dsi_scan_t scan;
    if (!dgx_dsi_scan_rows(bus, first, last, &scan)) return false;
    const uint32_t period = scan.period_us, since = scan.since_us, enter = scan.enter_us, leave = scan.leave_us;
    takes_us += bus->tuning.scan_room_us;
    if (takes_us >= period - (leave - enter)) return false;               /* too much for any moment */
    if (since + takes_us < enter) return true;                            /* done before the scan comes */
    if (since >= leave && since + takes_us < enter + period) return true; /* the scan has left and is not back in time */
    /*
     * The scan is in the rows, or comes too soon: wait until it has left
     * them, in this frame or in the next.
     */
    const uint32_t until = since < leave ? leave : leave + period;
    dgx_dsi_wait_us(bus, scan.now_us, until - since);
    return true;
}

/*
 * The same for the rows of the frame buffer that `length` bytes from `from`
 * on lie in, before they are brought out of the cache.
 */
static void dgx_dsi_wait_scan_bytes(dgx_dsi_bus_t *bus, uint32_t from, uint32_t length)
{
    const uint32_t pitch = (uint32_t)bus->area.fb_width * bus->area.pixel_bytes;
    /* only what is still in the cache takes time to bring out */
    uint32_t in_cache = length;
#ifdef CONFIG_CACHE_L2_CACHE_SIZE
    if (in_cache > (uint32_t)CONFIG_CACHE_L2_CACHE_SIZE) in_cache = (uint32_t)CONFIG_CACHE_L2_CACHE_SIZE;
#endif
    const uint32_t takes_us = in_cache / bus->tuning.out_kb_a_ms * 1000u / 1024u;
    dgx_dsi_wait_scan(bus, from / pitch, (from + length - 1u) / pitch, takes_us);
}

/*
 * Pixels are about to be sent for the whole window: wait until the scan has
 * left its rows. The cache keeps only so much, and what it lets out during
 * the transfer is seen at once; sent behind the scan, it is seen whole in
 * the next frame all the same. A window that cannot be sent before the scan
 * is back goes as it comes, and the batch with it.
 */
static void dgx_dsi_wait_scan_window(dgx_dsi_bus_t *bus)
{
    uint16_t x0, y0, x1, y1;
    dgx_fb_area_to_panel(&bus->area, bus->area.left, bus->area.right, bus->area.top, bus->area.bottom, &x0, &y0, &x1, &y1);
    const uint32_t bytes    = (uint32_t)(x1 - x0 + 1u) * (uint32_t)(y1 - y0 + 1u) * bus->area.pixel_bytes;
    const uint32_t takes_us = bytes / bus->tuning.window_kb_a_ms * 1000u / 1024u;
    if (!dgx_dsi_wait_scan(bus, y0, y1, takes_us)) bus->batch_seen = true;
}

#if DGX_DSI_DMA2D || DGX_DSI_PPA_FILL

/*
 * Wait, if needed, for the moment `bytes` can be written into the rows
 * `first`..`last` by the 2D DMA or the accelerator, row after row from the
 * top, so that the display comes to each row only after it is written: the
 * rows are seen whole in the frame that follows. How long the write takes
 * is reckoned at the speed measured for its kind. A write that keeps up
 * with the scan only has to start before the scan comes to the rows; a
 * slower one has to start earlier by what it loses on them, and may have no
 * such moment at all: it is then started when the scan has just left the
 * rows, and counted in scan_late.
 */
static bool dgx_dsi_wait_scan_outside(dgx_dsi_bus_t *bus, uint32_t first, uint32_t last, dgx_dsi_scan_kind_t kind, uint32_t bytes)
{
    dgx_dsi_scan_t scan;
    if (!dgx_dsi_scan_rows(bus, first, last, &scan)) return false;
    const uint32_t takes_us = (uint32_t)(((uint64_t)bytes * bus->scan_mb_us[kind]) >> 20);
    bool           in_time;
    /* the DMA or the accelerator takes a moment to start, and some room is kept */
    const uint32_t wait_us =
        dgx_dsi_scan_wait_for(&scan, last - first + 1u, (uint32_t)bus->tuning.dma_start_us + bus->tuning.scan_room_us, takes_us, &in_time);
    if (!in_time) ++bus->scan_late;
    if (wait_us) dgx_dsi_wait_us(bus, scan.now_us, wait_us);
    return true;
}

/*
 * A write behind the scan of `bytes` took `us` from when it was asked for:
 * the slowest of the last ones is kept, forgotten by an eighth a write. A
 * small one tells more of the starting than of the writing and is not
 * counted.
 */
static void dgx_dsi_scan_timed(dgx_dsi_bus_t *bus, dgx_dsi_scan_kind_t kind, uint32_t bytes, uint32_t us)
{
    if (bytes < DGX_DSI_SCAN_TIMED_FROM) return;
    uint32_t      *mb_us = &bus->scan_mb_us[kind];
    const uint32_t took = (uint32_t)(((uint64_t)us << 20) / bytes), less = *mb_us - (*mb_us >> 3);
    /* the first one timed replaces the guess, which may be far either way */
    *mb_us = !(bus->scan_timed >> kind & 1u) || took > less ? took : less;
    bus->scan_timed |= (uint8_t)(1u << kind);
}
#endif

#if DGX_DSI_DMA2D
/*
 * What a finished picture lacks and is given after the display has taken
 * it. See the note where dgx_dsi_late_piece_t is declared.
 */

static inline dma2d_trans_t *dgx_dsi_late_trans(const dgx_dsi_bus_t *bus, uint32_t piece)
{
    return (dma2d_trans_t *)(bus->late->trans + piece * bus->late->trans_size);
}

static IRAM_ATTR void dgx_dsi_late_start(dgx_dsi_bus_t *bus, uint32_t piece)
{
    /* a piece the DMA does not take stays marked as not copied: a task that waits for it waits on and says so, see dgx_dsi_late_step() */
    dma2d_enqueue(bus->dma_pool, &bus->late->config[piece], dgx_dsi_late_trans(bus, piece));
}

/*
 * A copy of `bytes` by the 2D DMA took `us` microseconds with no other
 * transfer or fill going on: the slowest of the last ones is kept,
 * forgotten by an eighth a copy. A small one tells more of the starting
 * than of the copying and is not counted.
 */
static IRAM_ATTR void dgx_dsi_late_timed(dgx_dsi_late_t *late, uint32_t bytes, uint32_t us)
{
    if (bytes < DGX_DSI_LATE_TIMED_FROM) return;
    const uint32_t took = (uint32_t)(((uint64_t)us << 20) / bytes), less = late->mb_us - (late->mb_us >> 3);
    late->mb_us         = took > less ? took : less;
}

/* in the interrupt of the 2D DMA: a piece has been copied */
static IRAM_ATTR bool dgx_dsi_late_done(dma2d_channel_handle_t channel, dma2d_event_data_t *event, void *user)
{
    dgx_dsi_bus_t *bus   = ((dgx_dsi_late_context_t *)user)->bus;
    const uint32_t piece = ((dgx_dsi_late_context_t *)user)->piece;
    const dgx_dsi_late_piece_t *part  = &bus->late->piece[piece];
    const uint32_t              now   = (uint32_t)esp_timer_get_time();
    const uint32_t              bytes = (uint32_t)part->width * part->rows * bus->area.pixel_bytes;
    bus->late->bytes += bytes;
    if (!bus->late->shared) dgx_dsi_late_timed(bus->late, bytes, now - bus->late->piece_us);
    /*
     * Where the display reads now, by the time since the frame ended and the
     * rows it reads ahead: has it come past the piece before the copy was
     * there? The row it reads is since / period * lines_total, counted from
     * the end of the frame; compared by multiplying out.
     */
    const uint32_t period_us = bus->refresh_period_us;
    const uint32_t since_us  = now - bus->late->from_us;
    const uint32_t past_row  = bus->lines_before + part->top + part->rows - bus->tuning.scan_lead;
    if (period_us >= 1000u && (uint64_t)since_us * bus->lines_total >= (uint64_t)past_row * period_us) ++bus->late->behind;
    /*
     * The count first: once the last piece is marked copied, a task that
     * waits for it finishes the next picture and sets new pieces, and the
     * count read after that would start one of them before its time.
     */
    const uint32_t count = bus->late->count;
    atomic_thread_fence(memory_order_seq_cst);
    bus->late->left = (uint8_t)(bus->late->left & ~(1u << piece));
    if (piece + 1u < count) dgx_dsi_late_start(bus, piece + 1u);
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(bus->late->step, &woken);
    return woken == pdTRUE;
}

/* the 2D DMA has channels for a piece: set them up and start */
static IRAM_ATTR bool dgx_dsi_late_picked(uint32_t count, const dma2d_trans_channel_info_t *channels, void *user)
{
    dgx_dsi_bus_t         *bus   = ((dgx_dsi_late_context_t *)user)->bus;
    const uint32_t         piece = ((dgx_dsi_late_context_t *)user)->piece;
    dma2d_channel_handle_t tx, rx;
    dgx_dsi_dma_channels(count, channels, &tx, &rx);
    dma2d_rx_event_callbacks_t callbacks = {.on_recv_eof = dgx_dsi_late_done};
    dma2d_register_rx_event_callbacks(rx, &callbacks, user);
    dma2d_set_desc_addr(tx, (intptr_t)&bus->late->desc[2u * piece]);
    dma2d_set_desc_addr(rx, (intptr_t)&bus->late->desc[2u * piece + 1u]);
    bus->late->piece_us = (uint32_t)esp_timer_get_time();
    dma2d_start(tx);
    dma2d_start(rx);
    return false;
}

/* in the interrupt where a frame ends */
static IRAM_ATTR void dgx_dsi_late_frame_end(dgx_dsi_bus_t *bus, uint32_t now)
{
    if (!atomic_exchange(&bus->late->armed, 0u)) return;
    bus->late->from_us = now;
    dgx_dsi_late_start(bus, 0);
}

/* copy a piece here and now, from one frame buffer into the other */
static void dgx_dsi_late_copy(dgx_dsi_bus_t *bus, const uint8_t *from, uint8_t *to, const dgx_dsi_late_piece_t *part)
{
    const uint32_t bytes     = bus->area.pixel_bytes;
    const size_t   pitch     = (size_t)bus->area.fb_width * bytes;
    const size_t   top_at    = (size_t)part->top * pitch;
    const size_t   row_bytes = (size_t)part->width * bytes;
    if (dgx_dsi_dma(bus, from + top_at, bus->area.fb_width, part->left, to + top_at, part->left, part->width, part->rows, false, false)) return;
    /* no DMA: the processor, row by row */
    const size_t first_at = top_at + (size_t)part->left * bytes;
    for (uint32_t y = 0; y < part->rows; ++y) {
        memcpy(to + first_at + y * pitch, from + first_at + y * pitch, row_bytes);
    }
    dgx_dsi_bring_out(to + first_at, (size_t)(part->rows - 1u) * pitch + row_bytes);
}

/* copy the pieces of `mask` here and now, from the frame buffer they were to come from */
static void dgx_dsi_late_by_hand(dgx_dsi_bus_t *bus, uint32_t mask)
{
    const uint8_t *from = bus->frame[bus->late->into ^ 1u];
    uint8_t       *to   = bus->frame[bus->late->into];
    for (uint32_t i = 0; i < bus->late->count; ++i) {
        if (mask & (1u << i)) dgx_dsi_late_copy(bus, from, to, &bus->late->piece[i]);
    }
}

/*
 * Wait until a piece more has been copied than when `left` was read. The
 * 2D DMA copies a piece within a frame. One not copied for a quarter of a
 * second is told of in the log, once, and still waited for: a 2D DMA or an
 * interrupt that does not answer is a fault of the driver or of the chip,
 * and a task that stops on it shows it plainer than one that copies the
 * pieces itself while the DMA may still copy them later.
 */
static void dgx_dsi_late_step(dgx_dsi_bus_t *bus, uint32_t left)
{
    const uint32_t from = (uint32_t)esp_timer_get_time();
    bool           told = false;
    while (bus->late->left == left) {
        xSemaphoreTake(bus->late->step, pdMS_TO_TICKS(4) + 1);
        if (!told && bus->late->left == left && (uint32_t)esp_timer_get_time() - from >= 250000u) {
            told = true;
            ESP_LOGW(TAG, "a piece left for the 2D DMA has not been copied for a quarter of a second: the 2D DMA or its interrupt does not answer");
        }
    }
}

/* wait until nothing is being copied behind the back of the tasks */
static void dgx_dsi_late_idle(dgx_dsi_bus_t *bus)
{
    if (!bus->late || !bus->late->left) return;
    const uint32_t from = (uint32_t)esp_timer_get_time();
    ++bus->late->waits;
    for (uint32_t left = bus->late->left; left; left = bus->late->left) dgx_dsi_late_step(bus, left);
    const uint32_t waited = (uint32_t)esp_timer_get_time() - from;
    bus->late->wait_us += waited;
    /* only the first batch of a picture waits so: a batch that joins it comes when the pieces are long there */
    dgx_fb_flip_idled(&bus->flip, waited);
}

/*
 * Before a rectangle of the panel is written, both ends included. A piece
 * that is not copied yet is read from the frame buffer drawing goes into
 * now: writing over it has to wait until it has gone.
 */
static void dgx_dsi_late_clear(dgx_dsi_bus_t *bus, uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    uint32_t from_us = 0;
    bool     waited  = false;
    for (;;) {
        /* is a piece not copied yet in the way of the rectangle? */
        const uint32_t left  = bus->late->left;
        bool           meets = false;
        for (uint32_t i = 0; i < bus->late->count && !meets; ++i) {
            const dgx_dsi_late_piece_t *part = &bus->late->piece[i];
            if (!(left & (1u << i))) continue;
            const bool columns_meet = x0 < (uint32_t)part->left + part->width && x1 >= part->left;
            const bool rows_meet    = y0 < (uint32_t)part->top + part->rows && y1 >= part->top;
            meets                   = columns_meet && rows_meet;
        }
        if (!meets) break;
        if (!waited) {
            waited  = true;
            from_us = (uint32_t)esp_timer_get_time();
            ++bus->late->waits;
        }
        dgx_dsi_late_step(bus, left);
    }
    if (waited) {
        const uint32_t took_us = (uint32_t)esp_timer_get_time() - from_us;
        bus->late->wait_us += took_us;
        dgx_fb_flip_idled(&bus->flip, took_us);
    }
}

/*
 * A batch goes into the picture that was finished, and the display has been
 * told to stay with the frame buffer it reads: the pieces are not to start,
 * the batch may draw over them.
 */
static void dgx_dsi_late_back(dgx_dsi_bus_t *bus)
{
    if (!bus->late || !bus->late->count) return;
    if (atomic_exchange(&bus->late->armed, 0u)) {
        bus->late->left = 0;
    } else {
        /*
         * A frame has ended this very moment and its interrupt has started
         * the pieces: they are let through, they do no harm.
         */
        dgx_dsi_late_idle(bus);
    }
    bus->late->count = 0;
}

/*
 * A task waits until the display has taken the picture, and nothing is
 * drawn meanwhile. The time is used: the pieces are copied now, when the
 * frame lasts long enough for all of them, and then nothing has to be
 * copied behind the back of the tasks, and the task that draws next does
 * not find a piece in its way.
 */
static void dgx_dsi_late_now(dgx_dsi_bus_t *bus)
{
    if (!bus->late || !bus->late->count || !atomic_load(&bus->late->armed)) return;
    const uint32_t period_us = bus->refresh_period_us;
    const uint32_t since_us  = (uint32_t)esp_timer_get_time() - bus->refresh_us;
    uint32_t       bytes     = 0;
    for (uint32_t i = 0; i < bus->late->count; ++i) {
        bytes += (uint32_t)bus->late->piece[i].width * bus->late->piece[i].rows * bus->area.pixel_bytes;
    }
    /*
     * Nothing else is moved while the task waits, so the copy goes at the
     * speed that was measured; it is to be over before the frame ends.
     */
    const uint32_t copy_us  = (uint32_t)(((uint64_t)bytes * bus->late->mb_us) >> 20);
    const uint32_t takes_us = copy_us + (bus->late->count + 1u) * bus->tuning.dma_start_us;
    if (!bus->late->mb_us || period_us < 1000u || period_us > 100000u || since_us + takes_us >= period_us) return;
    if (!atomic_exchange(&bus->late->armed, 0u)) return; /* a frame has ended this moment: the interrupt has them */
    bus->late->left = 0;
    dgx_dsi_late_by_hand(bus, (1u << bus->late->count) - 1u);
    bus->late->count = 0;
}

/* the display reads the picture: its pieces are being copied into it, or have been */
static void dgx_dsi_late_moved(dgx_dsi_bus_t *bus)
{
    if (!bus->late || !bus->late->count || !atomic_exchange(&bus->late->armed, 0u)) return;
    /* no interrupt has taken them: no frames are sent, or the interrupt has counted the frame and not come to them yet */
    bus->late->left = 0;
    dgx_dsi_late_by_hand(bus, (1u << bus->late->count) - 1u);
    bus->late->count = 0;
}

/*
 * Asked by the tiles of every rectangle a finished picture lacks: how many
 * of its rows, from the top, are to be copied at once. The rest is left
 * for later.
 */
static uint32_t dgx_dsi_late_take(void *context, uint32_t left, uint32_t top, uint32_t width, uint32_t rows)
{
    dgx_dsi_bus_t *bus = (dgx_dsi_bus_t *)context;
    if (bus->late->count == DGX_DSI_LATE_PIECES) return rows;
    /*
     * While a piece is copied, the processor reads the frame buffer it goes
     * into for the tiles the other one lacks, and a tile beside the piece
     * may share a line of the cache with it. Read before the copy is there,
     * the line holds what was there before, and written back later, when
     * something is drawn beside the piece, it brings that back over the
     * copy. So a piece is left for later only when its rows begin and end
     * on lines of the cache: always so with tiles 32 pixels wide at 16 bits,
     * lines of 64 bytes and rows of a whole number of lines. Otherwise it
     * is copied now.
     */
    const uint32_t  bytes = bus->area.pixel_bytes;
    const uintptr_t edges = (uintptr_t)bus->frame[0] | (uintptr_t)bus->frame[1] | (uintptr_t)bus->area.fb_width * bytes | left * bytes |
                            (left + width) * bytes;
    if (edges % DGX_DSI_CACHE_LINE) return rows;
    /*
     * The display reads the first rows of a frame as soon as the frame
     * before has ended: nothing is ahead of it there, so those rows are
     * copied now, whole tiles of them.
     */
    uint32_t now_rows = 0;
    if (top < bus->tuning.scan_lead) {
        const uint32_t tile_rows = 1u << bus->tiles.shift_y;
        now_rows = (bus->tuning.scan_lead - top + tile_rows - 1u) / tile_rows * tile_rows;
    }
    const uint32_t later_rows = rows > now_rows ? rows - now_rows : 0;
    if (!later_rows || later_rows * (width + bus->tuning.copy_row_px) < bus->tuning.copy_from) return rows;
    dgx_dsi_late_piece_t *part = &bus->late->piece[bus->late->count++];
    part->left                 = (uint16_t)left;
    part->top                  = (uint16_t)(top + now_rows);
    part->width                = (uint16_t)width;
    part->rows                 = (uint16_t)later_rows;
    return now_rows;
}

/*
 * The picture has been finished but for the pieces left for later, and the
 * display is about to be told of it.
 *
 * A piece stays for later only when it is sure to be ahead of the display:
 * it starts when those above it are done, has to start before the display
 * comes to its first row and to end before it comes to its last one, by
 * the speed the 2D DMA was measured at and a quarter more time. One that
 * is not sure, and every one as long as no speed is known, is copied now.
 * Those that stay remain lacked in the maps of the tiles, and all is made
 * ready for the interrupt to start them.
 */
/*
 * When, counted from the end of a frame, the display reads the row `row` of
 * the panel: with the rows of blanking before the first one, and less the
 * rows it reads ahead.
 */
static inline uint32_t dgx_dsi_scan_reaches_us(const dgx_dsi_bus_t *bus, uint32_t row, uint32_t period_us)
{
    return (uint32_t)((uint64_t)(bus->lines_before + row - bus->tuning.scan_lead) * period_us / bus->lines_total);
}

static void dgx_dsi_late_arm(dgx_dsi_bus_t *bus)
{
    dgx_dsi_late_t *late = bus->late;
    if (!late || !late->count) return;
    const uint32_t bytes     = bus->area.pixel_bytes;
    const uint32_t period_us = bus->refresh_period_us;
    const size_t   pitch     = (size_t)bus->area.fb_width * bytes;
    const uint8_t *from      = dgx_dsi_other(bus);
    uint8_t       *to        = bus->area.fb;
    /* the speed of the DMA and the time of a frame are known: without them nothing is left for later */
    const bool known = late->mb_us && period_us >= 1000u && period_us <= 100000u;
    /*
     * When a piece can start, counted from the end of the frame: when the
     * pieces above it are done, with a quarter more time each. `shared` is
     * the same when something else is moved meanwhile and slows them down.
     */
    uint32_t alone_free_us  = bus->tuning.dma_start_us;
    uint32_t shared_free_us = bus->tuning.dma_start_us;
    uint32_t kept           = 0; /* pieces that stay for later */
    late->alone             = false;
    for (uint32_t i = 0; i < late->count; ++i) {
        const dgx_dsi_late_piece_t part     = late->piece[i];
        const uint32_t             takes_us = (uint32_t)(((uint64_t)part.width * part.rows * bytes * late->mb_us) >> 20);
        /* when the display comes to the first row of the piece, and when it has read the last one */
        const uint32_t enters_us = known ? dgx_dsi_scan_reaches_us(bus, part.top, period_us) : 0;
        const uint32_t leaves_us = known ? dgx_dsi_scan_reaches_us(bus, part.top + part.rows, period_us) : 0;
        if (!known || alone_free_us >= enters_us || alone_free_us + takes_us + takes_us / 4u >= leaves_us) {
            dgx_dsi_late_copy(bus, from, to, &part);
            continue;
        }
        /*
         * Would it stay ahead if something else were moved at the same time?
         * If not, such a thing waits until the pieces are there.
         */
        const uint32_t shared_takes_us = takes_us * bus->tuning.shared_halves / 2u;
        if (shared_free_us >= enters_us || shared_free_us + shared_takes_us >= leaves_us) late->alone = true;
        alone_free_us += takes_us + takes_us / 4u;
        shared_free_us += shared_takes_us;
        /* the piece stays lacked in the maps, and its descriptors are made ready */
        const size_t top_at   = (size_t)part.top * pitch;
        const size_t first_at = top_at + (size_t)part.left * bytes;
        const size_t span     = (size_t)(part.rows - 1u) * pitch + (size_t)part.width * bytes;
        dgx_fb_tiles_lack(&bus->tiles, part.left, part.top, (uint16_t)(part.left + part.width - 1u), (uint16_t)(part.top + part.rows - 1u));
        /* the DMA reads and writes memory: what the cache holds of the place written is brought out and forgotten */
        esp_cache_msync((void *)(from + first_at), span, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
        esp_cache_msync(to + first_at, span, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_INVALIDATE | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
        dgx_dsi_dma_describe(&late->desc[2u * kept], from + top_at, bus->area.fb_width, part.left, part.width, part.rows, (uint8_t)bytes);
        dgx_dsi_dma_describe(&late->desc[2u * kept + 1u], to + top_at, bus->area.fb_width, part.left, part.width, part.rows, (uint8_t)bytes);
        late->piece[kept++] = part;
    }
    late->count = (uint8_t)kept;
    if (!kept) return;
    esp_cache_msync(late->desc, 2u * DGX_DSI_LATE_PIECES * sizeof(dma2d_descriptor_t),
                    ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_INVALIDATE | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
    late->shared = false;
    late->into   = bus->flip.drawn;
    late->left   = (uint8_t)((1u << kept) - 1u);
    xSemaphoreTake(late->step, 0);
    atomic_store(&late->armed, 1u);
}

static void dgx_dsi_late_free(dgx_dsi_bus_t *bus)
{
    dgx_dsi_late_t *late = bus->late;
    bus->late        = NULL;
    bus->tiles.later = NULL;
    if (!late) return;
    if (late->step) vSemaphoreDelete(late->step);
    free(late->trans);
    free(late->desc);
    free(late);
}

/*
 * With two frame buffers and the 2D DMA at hand. Without the memory for it
 * everything is copied when the picture is finished.
 */
static void dgx_dsi_late_init(dgx_dsi_bus_t *bus)
{
    dgx_dsi_late_t *late = (dgx_dsi_late_t *)heap_caps_calloc(1, sizeof(dgx_dsi_late_t), MALLOC_CAP_INTERNAL);
    if (!late) return;
    /* the descriptors are read by the DMA: whole cache lines of memory it can reach */
    const size_t desc_bytes = (2u * DGX_DSI_LATE_PIECES * sizeof(dma2d_descriptor_t) + 63u) & ~63u;
    late->trans_size        = (uint32_t)dma2d_get_trans_elm_size();
    late->desc  = (dma2d_descriptor_t *)heap_caps_aligned_calloc(64, 1, desc_bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    late->trans = (uint8_t *)heap_caps_calloc(DGX_DSI_LATE_PIECES, late->trans_size, MALLOC_CAP_INTERNAL);
    late->step  = xSemaphoreCreateBinary();
    bus->late   = late;
    if (!late->desc || !late->trans || !late->step) {
        dgx_dsi_late_free(bus);
        return;
    }
    for (uint32_t i = 0; i < DGX_DSI_LATE_PIECES; ++i) {
        late->context[i].bus   = bus;
        late->context[i].piece = (uint8_t)i;
        late->config[i] = (dma2d_trans_config_t){
            .tx_channel_num = 1,
            .rx_channel_num = 1,
            .channel_flags  = DMA2D_CHANNEL_FUNCTION_FLAG_SIBLING,
            .on_job_picked  = dgx_dsi_late_picked,
            .user_config    = &late->context[i],
        };
    }
    bus->tiles.later         = dgx_dsi_late_take;
    bus->tiles.later_context = bus;
}

static inline bool dgx_dsi_late_busy(const dgx_dsi_bus_t *bus)
{
    return bus->late && bus->late->left != 0;
}

/* a task is about to move much memory by other means than the processor */
static void dgx_dsi_late_shares(dgx_dsi_bus_t *bus)
{
    if (!bus->late || !bus->late->left) return;
    if (bus->late->alone) {
        dgx_dsi_late_idle(bus);
    } else {
        bus->late->shared = true;
    }
}
#else
static inline bool dgx_dsi_late_busy(const dgx_dsi_bus_t *bus)
{
    return false;
}

static inline void dgx_dsi_late_shares(dgx_dsi_bus_t *bus)
{
}

static inline void dgx_dsi_late_clear(dgx_dsi_bus_t *bus, uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
}

static inline void dgx_dsi_late_idle(dgx_dsi_bus_t *bus)
{
}
#endif

#if DGX_DSI_DMA2D
/*
 * Rows of pixels of a program, kept as DGX keeps them, straight into a
 * rectangle of the screen by the 2D DMA. It does what sending them through
 * the window does, several times as fast, when the screen lies on the panel
 * as it is and the rectangle is not small; the pixels are of 16 or 24 bits.
 */
static bool dgx_dsi_write_rows(struct dgx_bus_protocols_t *_bus, uint16_t left, uint16_t top, uint16_t width, uint16_t height, const uint8_t *rows,
                               uint32_t pitch)
{
    dgx_dsi_bus_t *bus   = (dgx_dsi_bus_t *)_bus;
    const uint32_t bytes = bus->area.pixel_bytes;
    if (!bus->area.fb || (bytes != 2 && bytes != 3) || bus->area.swap_rb || bus->turned || pitch % bytes) return false;
    if ((uint32_t)width * height * bytes < bus->tuning.rows_from) return false;
    if ((uint32_t)left + width > bus->area.fb_width || (uint32_t)top + height > bus->area.fb_height) return false;
    if (bus->frames == 2) {
        dgx_dsi_draw_ready(bus);
        if (dgx_dsi_late_busy(bus)) dgx_dsi_late_clear(bus, left, top, (uint16_t)(left + width - 1u), (uint16_t)(top + height - 1u));
        /* every pixel of the rectangle is written: of its tiles only what lies outside it is brought up to date */
        dgx_dsi_tiles_ready(bus, left, left + width - 1, top, top + height - 1, true, true);
    }
    uint8_t *to = bus->area.fb + (size_t)top * bus->area.fb_width * bytes;
    /* `pitch` is in bytes, the DMA wants the stride in pixels; the bytes of every pixel change places on the way */
    if (!dgx_dsi_dma(bus, rows, pitch / bytes, 0, to, left, width, height, true, bus->after_scan)) return false;
    bus->rows_written = true;
    return true;
}

/*
 * Two bands of internal RAM for `rows` rows of `row_bytes` each, as large
 * as DGX_DSI_INDEXED_BAND_BYTES, else half and a quarter of it; only when
 * none of them fits, in the PSRAM, which is slower. The 2D DMA reads them:
 * internal RAM it reaches, not the TCM or the RAM of the low-power part,
 * which an allocation of internal memory may give when the rest is full.
 * Returns the rows of a band, 0 with no memory at all.
 */
static uint32_t dgx_dsi_indexed_bands(uint32_t row_bytes, uint32_t rows, uint8_t *band[2])
{
    for (uint32_t bytes = DGX_DSI_INDEXED_BAND_BYTES;; bytes /= 2u) {
        const bool last      = bytes < DGX_DSI_INDEXED_BAND_BYTES / 4u + 1u;
        uint32_t   band_rows = bytes / row_bytes;
        if (band_rows < 1) band_rows = 1;
        if (band_rows > rows) band_rows = rows;
        const size_t size = (size_t)band_rows * row_bytes;
        if (!last) {
            band[0] = (uint8_t *)heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
            band[1] = band[0] ? (uint8_t *)heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA) : NULL;
        } else {
            band[0] = (uint8_t *)heap_caps_malloc_prefer(size, 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA, MALLOC_CAP_SPIRAM);
            band[1] = band[0] ? (uint8_t *)heap_caps_malloc_prefer(size, 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA, MALLOC_CAP_SPIRAM) : NULL;
        }
        if (band[0] && band[1]) return band_rows;
        free(band[0]);
        band[0] = band[1] = NULL;
        if (last) return 0;
    }
}

/*
 * A band of rows of the panel mixed by the processor with the rows of the
 * frame buffer it goes to, `under` of 32 of them, as the overlay layer is
 * mixed: the columns x0.. of the rows y0.. of the panel.
 */
static void dgx_dsi_mix_band(const dgx_dsi_bus_t *bus, uint8_t *band, uint32_t x0, uint32_t y0, uint32_t columns, uint32_t rows, uint32_t under)
{
    const size_t pitch = (size_t)bus->area.fb_width * 2u;
    for (uint32_t i = 0; i < rows; ++i) {
        uint16_t       *out  = (uint16_t *)(void *)(band + (size_t)i * columns * 2u);
        const uint16_t *fb   = (const uint16_t *)(const void *)(bus->area.fb + (size_t)(y0 + i) * pitch + (size_t)x0 * 2u);
        const uint32_t  over = 32u - under;
        for (uint32_t j = 0; j < columns; ++j) {
            const uint32_t pre = ((out[j] | (uint32_t)out[j] << 16) & 0x07E0F81Fu) * over;
            out[j]             = dgx_bus_overlay_mix(fb[j], pre, under);
        }
    }
}

/*
 * A band of the indices of a mask, made through a table that gives every
 * index itself, mixed by the processor with the rows of the frame buffer it
 * goes to: `ink` over them, unders[index] of 32 of them left.
 */
static void dgx_dsi_mask_band(const dgx_dsi_bus_t *bus, uint8_t *band, uint32_t x0, uint32_t y0, uint32_t columns, uint32_t rows,
                              const uint8_t *unders, uint16_t ink)
{
    const size_t   pitch  = (size_t)bus->area.fb_width * 2u;
    const uint32_t spread = (ink | (uint32_t)ink << 16) & 0x07E0F81Fu;
    for (uint32_t i = 0; i < rows; ++i) {
        uint16_t       *out = (uint16_t *)(void *)(band + (size_t)i * columns * 2u);
        const uint16_t *fb  = (const uint16_t *)(const void *)(bus->area.fb + (size_t)(y0 + i) * pitch + (size_t)x0 * 2u);
        for (uint32_t j = 0; j < columns; ++j) {
            const uint32_t below = unders[out[j] & 0xffu];
            out[j]               = dgx_bus_overlay_mix(fb[j], spread * (32u - below), below);
        }
    }
}

/*
 * A picture of 8-bit indices through a table of colors, every index a
 * square of `scale` pixels, smoothed when asked, turned on the screen when
 * asked. Rows of the panel are made by the processor in a band of internal
 * memory, in the order the panel has them however the screen lies on it,
 * and the 2D DMA moves the band into the frame buffer while the processor
 * makes the next one. A turned screen this way is not written pixel by
 * pixel through the window, each pixel a row of the panel away from the one
 * before.
 *
 * Mixed with what the frame buffer has, `under` of the picture, a band is
 * mixed into it by the accelerator, which reads both and writes the result
 * in one pass, or by the processor before the band is moved: when the
 * colors are to be exact, and under an overlay layer, which is mixed over
 * the result.
 */
static bool dgx_dsi_write_indexed(struct dgx_bus_protocols_t *_bus, uint16_t left, uint16_t top, uint16_t width, uint16_t height,
                                  const dgx_bus_indexed_t *picture)
{
    dgx_dsi_bus_t *bus = (dgx_dsi_bus_t *)_bus;
    if (!bus->area.fb || bus->area.pixel_bytes != 2 || bus->area.swap_rb || !picture->scale || picture->under > 32u) return false;
    /* colors of 16 bits come in squares; smoothed they go the other way; a mask is of indices */
    if (picture->bytes > 2 || (picture->bytes == 2 && (picture->smooth || picture->unders))) return false;
    if ((uint32_t)left + width > dgx_fb_area_width(&bus->area) || (uint32_t)top + height > dgx_fb_area_height(&bus->area)) return false;
#if DGX_DSI_PPA_MIX
    /* colors of 16 bits as they are, turned, mixed or transparent: the accelerator takes them from where they lie */
    if (dgx_dsi_ppa_picture(bus, left, top, width, height, picture)) return true;
#endif
    /* the bands do not leave pixels as they were */
    if (picture->transparent) return false;
    if (!picture->under && !picture->unders && (uint32_t)width * height * 2u < bus->tuning.rows_from) return false;
    const uint32_t under = picture->under;
    const bool     reads = under || picture->unders; /* what the frame buffer has is mixed in */
#if DGX_DSI_PPA_MIX
    const bool by_accelerator = reads && bus->mixer && !picture->exact && !picture->overlay;
#else
    const bool by_accelerator = false;
#endif
    uint16_t x0, y0, x1, y1;
    dgx_fb_area_to_panel(&bus->area, left, left + width - 1, top, top + height - 1, &x0, &y0, &x1, &y1);
    const uint32_t columns   = (uint32_t)x1 - x0 + 1u;
    const uint32_t rows      = (uint32_t)y1 - y0 + 1u;
    const uint32_t row_bytes = columns * 2u;
    /*
     * Two bands, and what a smoothed picture is made in on its way, each a
     * block of its own: smaller blocks find room in internal memory where
     * one large one may not, and a band left to the PSRAM is slower both to
     * make and to move.
     */
    uint8_t       *band[2];
    const uint32_t band_rows = dgx_dsi_indexed_bands(row_bytes, rows, band);
    if (!band_rows) return false;
    const size_t band_bytes = (size_t)band_rows * row_bytes;
    uint8_t     *scratch    = bus->protocols.memory_allocator((uint32_t)dgx_fb_area_indexed_scratch(picture, columns));
    if (!scratch) {
        free(band[0]);
        free(band[1]);
        return false;
    }
    static bool told;
    if (!told && (!esp_ptr_internal(band[0]) || !esp_ptr_internal(band[1]))) {
        told = true;
        ESP_LOGW(TAG, "no %u bytes of internal memory for a band of indices, the largest block is %u: the band is in the PSRAM, which is slower",
                 (unsigned)band_bytes, (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
    }
    if (bus->frames == 2) {
        dgx_dsi_draw_ready(bus);
        if (dgx_dsi_late_busy(bus)) dgx_dsi_late_clear(bus, x0, y0, x1, y1);
        /*
         * Every pixel of the rectangle is written: of its tiles only what lies outside it is brought up to date. Mixed
         * with what is there, the inside too.
         */
        dgx_dsi_tiles_ready(bus, left, left + width - 1, top, top + height - 1, !reads, true);
    }
    /* the lines of a smoothed picture are begun once: the bands share what they are made of */
    dgx_scale_lines_t lines;
    dgx_fb_area_indexed_lines(&bus->area, &lines, left, top, width, height, picture, scratch);
    const size_t pitch_fb = (size_t)bus->area.fb_width * 2u;
    bool         moving   = false;
    for (uint32_t r = 0, k = 0; r < rows; r += band_rows, k ^= 1u) {
        const uint32_t n    = rows - r < band_rows ? rows - r : band_rows;
        /* made while the DMA moves the band before it */
        dgx_fb_area_indexed_rows(&bus->area, band[k], left, top, width, height, picture, (uint16_t)r, (uint16_t)n, &lines);
#if DGX_DSI_PPA_MIX
        if (by_accelerator) {
            /* the accelerator mixes the band into the frame buffer, the one before it being there */
            if (moving) dgx_dsi_dma_wait(bus);
            moving = false;
            /* the opacity of a mask goes into the other band, which nothing moves now: this one stays for the processor */
            if (picture->unders ? dgx_dsi_ppa_mask_band(bus, band[k], band[k ^ 1u], x0, y0 + r, columns, n, picture->unders, picture->ink)
                                : dgx_dsi_ppa_blend_band(bus, band[k], x0, y0 + r, columns, n, under))
                continue;
        }
#endif
        if (under) dgx_dsi_mix_band(bus, band[k], x0, y0 + r, columns, n, under);
        if (picture->unders) dgx_dsi_mask_band(bus, band[k], x0, y0 + r, columns, n, picture->unders, picture->ink);
        if (picture->overlay) dgx_fb_area_overlay_rows(&bus->area, band[k], left, top, width, height, picture->overlay, (uint16_t)r, (uint16_t)n);
        if (moving) dgx_dsi_dma_wait(bus);
        uint8_t *to = bus->area.fb + (size_t)(y0 + r) * pitch_fb;
        moving      = dgx_dsi_dma_start(bus, band[k], columns, 0, to, x0, columns, n, false, bus->after_scan);
        if (!moving) {
            /* the DMA has not taken it: the processor copies the band */
            for (uint32_t i = 0; i < n; ++i) memcpy(to + (size_t)i * pitch_fb + (size_t)x0 * 2u, band[k] + (size_t)i * row_bytes, row_bytes);
            dgx_dsi_bring_out(to + (size_t)x0 * 2u, (size_t)(n - 1u) * pitch_fb + row_bytes);
        }
    }
    if (moving) dgx_dsi_dma_wait(bus);
    free(band[0]);
    free(band[1]);
    free(scratch);
    bus->rows_written = true;
    return true;
}
#endif

static inline void dgx_dsi_written(dgx_dsi_bus_t *bus)
{
    /* with two frame buffers what is drawn is not seen until it is shown: nothing to bring out on the way */
    if (bus->frames != 1 || bus->area.dirty_weight <= DGX_DSI_SHOW_WEIGHT) return;
    /*
     * More than the cache keeps to itself: it goes to the display as it is
     * drawn. Behind the scan that means the batch is not held back at its
     * end either: a part of it is seen, the rest must not come a frame
     * later.
     */
    uint32_t from, length;
    bus->batch_seen = true;
    if (dgx_fb_area_take_dirty(&bus->area, &from, &length)) dgx_dsi_bring_out(bus->area.fb + from, length);
}

static void dgx_dsi_send_command(struct dgx_bus_protocols_t *_bus, uint8_t cmd)
{
    dgx_dsi_bus_t *bus = (dgx_dsi_bus_t *)_bus;
    dgx_dsi_send_pending(bus);
    /* the window is about to change, or to be written from its first pixel again */
    if (bus->window_open && cmd != DGX_FB_AREA_WRITE_CONTINUE) dgx_dsi_window_close(bus);
    /*
     * The frame buffer answers the commands of the window once the display
     * is started. Before that a driver sets its controller up, and there
     * the same numbers may be registers of the controller: JD9165 has 0x2A,
     * 0x2B and 0x2C on its page 1. They go to the display.
     */
    if (bus->started && dgx_fb_area_command(&bus->area, cmd)) return;
    bus->command         = cmd;
    bus->command_pending = true;
}

static void dgx_dsi_send_commands(struct dgx_bus_protocols_t *_bus, const uint8_t *cmds, uint32_t len)
{
    uint32_t byte_len = (len + 7u) / 8u;
    for (uint32_t i = 0; i < byte_len; i++) {
        dgx_dsi_send_command(_bus, cmds[i]);
    }
    dgx_dsi_send_pending((dgx_dsi_bus_t *)_bus);
}

static void dgx_dsi_send_data(struct dgx_bus_protocols_t *_bus, const uint8_t *data, uint32_t len)
{
    dgx_dsi_bus_t *bus      = (dgx_dsi_bus_t *)_bus;
    uint32_t       byte_len = (len + 7u) / 8u;
    if (byte_len == 0) return;
    if (bus->area.fb) {
        if (bus->after_scan && bus->area.command == DGX_FB_AREA_WRITE && bus->area.x == bus->area.left && bus->area.y == bus->area.top) {
            dgx_dsi_wait_scan_window(bus);
        }
        if (bus->frames == 2 && (bus->area.command == DGX_FB_AREA_WRITE || bus->area.command == DGX_FB_AREA_WRITE_CONTINUE)) {
            const uint32_t pixels = byte_len / bus->area.pixel_bytes;
            uint16_t       x0, y0, x1, y1; /* the window on the panel */
            dgx_dsi_draw_ready(bus);
            if (dgx_dsi_late_busy(bus)) {
                dgx_fb_area_to_panel(&bus->area, bus->area.left, bus->area.right, bus->area.top, bus->area.bottom, &x0, &y0, &x1, &y1);
                dgx_dsi_late_clear(bus, x0, y0, x1, y1);
            }
            if (bus->window_open) {
                bus->window_got += pixels;
            } else if (bus->area.command == DGX_FB_AREA_WRITE && bus->area.x == bus->area.left && bus->area.y == bus->area.top) {
                /*
                 * Pixels for the window from its first one on: most likely
                 * for all of it, which is known when they end.
                 */
                dgx_fb_area_to_panel(&bus->area, bus->area.left, bus->area.right, bus->area.top, bus->area.bottom, &x0, &y0, &x1, &y1);
                dgx_fb_tiles_open(&bus->tiles, bus->area.fb, dgx_dsi_other(bus), x0, y0, x1, y1);
                bus->window_open = true;
                bus->window_got  = pixels;
            } else {
                dgx_dsi_tiles_ready(bus, bus->area.left, bus->area.right, bus->area.top, bus->area.bottom, false, true);
            }
        }
        if (dgx_fb_area_data(&bus->area, data, byte_len)) return;
    }
    bus->command_pending = false;
    ESP_LOGD(TAG, "command 0x%02x with %u bytes, the first 0x%02x", bus->command, (unsigned)byte_len, data[0]);
    esp_err_t ret = esp_lcd_panel_io_tx_param(bus->io, bus->command, data, byte_len);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "command 0x%02x with %u bytes failed: %s", bus->command, (unsigned)byte_len, esp_err_to_name(ret));
    }
}

static void dgx_dsi_sync_write(struct dgx_bus_protocols_t *_bus)
{
    dgx_dsi_send_pending((dgx_dsi_bus_t *)_bus);
}

/*
 * Memory for pixels on their way to the display: the buffer of the window
 * and the bands a picture is made ready in for the 2D DMA. Internal memory
 * when there is any: what the processor writes here it should not have to
 * carry through the cache of the PSRAM, where malloc() puts a large block.
 */
static uint8_t *dgx_dsi_memory_allocator(uint32_t len)
{
    uint8_t *memory = (uint8_t *)heap_caps_malloc(len, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    return memory ? memory : (uint8_t *)malloc(len);
}

/*
 * What dgx_dsi_video_setup() made, let go: the panel with its frame buffers,
 * what tells of the end of a frame, the tiles, the 2D DMA with the copy after
 * a flip, and the clients of the accelerator. The bus is then as
 * dgx_dsi_init() made it, and takes a display again.
 */
static void dgx_dsi_video_drop(dgx_dsi_bus_t *bus)
{
    dgx_dsi_bands_free(bus->bands); /* its task copies into the frame buffer */
    bus->bands = NULL;
#if DGX_DSI_DMA2D
    /*
     * No piece left for after a flip may be copied once the panel has freed
     * the frame buffers: as for a batch drawn over them, pieces not started
     * are dropped and those the end of a frame has started are waited for.
     */
    if (bus->late) dgx_dsi_late_back(bus);
#endif
    if (bus->panel) esp_lcd_panel_del(bus->panel);
    if (bus->refreshed) vSemaphoreDelete(bus->refreshed);
    if (bus->tiles.owed) dgx_fb_tiles_free(&bus->tiles);
    dgx_fb_area_count_rows(&bus->area, NULL);
    free(bus->dirty_rows);
    bus->dirty_rows = NULL;
#if DGX_DSI_DMA2D
    if (bus->late) dgx_dsi_late_free(bus);
    dgx_dsi_dma_free(bus);
#endif
#if DGX_DSI_PPA_FILL
    if (bus->filler) ppa_unregister_client(bus->filler);
    bus->filler = NULL;
#if DGX_DSI_PPA_MIX
    if (bus->mixer) ppa_unregister_client(bus->mixer);
    bus->mixer = NULL;
    if (bus->turner) ppa_unregister_client(bus->turner);
    bus->turner = NULL;
    if (bus->turn_done) vSemaphoreDelete(bus->turn_done);
    bus->turn_done = NULL;
#endif
#endif
    bus->panel                   = NULL;
    bus->refreshed               = NULL;
    bus->started                 = false;
    bus->frame[0]                = NULL;
    bus->frame[1]                = NULL;
    bus->area.fb                 = NULL;
    bus->protocols.write_rows    = NULL;
    bus->protocols.write_indexed = NULL;
    bus->protocols.write_ink     = NULL;
}

static void dgx_dsi_dispose_bus_func(struct dgx_bus_protocols_t *_bus)
{
    dgx_dsi_bus_t *bus = (dgx_dsi_bus_t *)_bus;
    dgx_dsi_video_drop(bus);
    if (bus->io) esp_lcd_panel_io_del(bus->io);
    if (bus->dsi) esp_lcd_del_dsi_bus(bus->dsi);
    if (bus->phy_power) esp_ldo_release_channel(bus->phy_power);
    free(bus->protocols.buffer);
    free(bus);
}

#if CONFIG_DGX_DSI_LOCK_INTERRUPT_CODE
/*
 * The code every interrupt runs, kept in the instruction caches of both
 * cores. On a JC8012P4A1C (ESP32-P4 v3.2), under the load a DSI display
 * makes with the 2D DMA and the accelerator, a line of that cache now and
 * then came from internal memory as zeros, and the program stopped with
 * "Illegal instruction" in the spinlock of a critical section an interrupt
 * entered: about once a minute or never, by where the code lay after a
 * build, at a PSRAM of 200 MHz as of 250. A workaround: the cause is not
 * known, and the errata of the chip tell of nothing like it. A line kept in
 * the cache is not read again. Kept are the port of FreeRTOS from its first function to its
 * last (critical sections, the entry and exit of an interrupt, the tick),
 * 2.6 KB in IDF 6.1, the handler every interrupt starts in and the atomic
 * exchange of a spinlock: one way of the four in about 45 of the 64 sets.
 * The names are those of IDF, taken weakly: one a version of IDF does not
 * have is 0 and left out. Measured in docs/dsi-display-en.md.
 */
extern const char dgx_dsi_code_clear_mask[] __asm__("vPortClearInterruptMaskFromISR") __attribute__((weak));
extern const char dgx_dsi_code_exit[] __asm__("vPortExitCriticalMultiCore") __attribute__((weak));
extern const char dgx_dsi_code_enter[] __asm__("xPortEnterCriticalTimeout") __attribute__((weak));
extern const char dgx_dsi_code_tick[] __asm__("SysTickIsrHandler") __attribute__((weak));
extern const char dgx_dsi_code_int_enter[] __asm__("rtos_int_enter") __attribute__((weak));
extern const char dgx_dsi_code_int_exit[] __asm__("rtos_int_exit") __attribute__((weak));
extern const char dgx_dsi_code_handler[] __asm__("_interrupt_handler") __attribute__((weak));
extern const char dgx_dsi_code_exchange[] __asm__("esp_cpu_compare_and_set") __attribute__((weak));

/*
 * `size` bytes from `from` kept in both instruction caches; 0 when they are.
 * A lock takes only the lines a cache holds at the moment, and a line pushed
 * out before it is lost to it: locked so after the display had started, the
 * code was still read again now and then. A section of prelock, `section` 0
 * or 1 of the two each cache has, locks a line of it whenever it is loaded.
 * So the section is set, the lines are dropped and loaded again, now with
 * their lock, and are locked by hand as well; a piece for no section, -1, is
 * only loaded and locked. Nothing runs on this core in between.
 */
static int dgx_dsi_lock_code(int section, uintptr_t from, uint32_t size)
{
    const uint32_t      start = (uint32_t)from & ~63u, bytes = (size + ((uint32_t)from & 63u) + 63u) & ~63u;
    static portMUX_TYPE lock  = portMUX_INITIALIZER_UNLOCKED;
    portENTER_CRITICAL(&lock);
    if (section >= 0) {
        const struct lock_config config = {.gid = 0, .addr = start, .size = (uint16_t)bytes, .group = (uint16_t)section};
        Cache_Enable_L1_CORE0_ICache_PreLock(&config);
        Cache_Enable_L1_CORE1_ICache_PreLock(&config);
        Cache_Invalidate_Addr(CACHE_MAP_L1_ICACHE_MASK, start, bytes);
    }
    uint32_t autoload = Cache_Start_L1_CORE0_ICache_Preload(start, bytes, 0);
    while (!Cache_L1_CORE0_ICache_Preload_Done()) {
    }
    Cache_End_L1_CORE0_ICache_Preload(autoload);
    autoload = Cache_Start_L1_CORE1_ICache_Preload(start, bytes, 0);
    while (!Cache_L1_CORE1_ICache_Preload_Done()) {
    }
    Cache_End_L1_CORE1_ICache_Preload(autoload);
    const int refused = Cache_Lock_Addr(CACHE_MAP_L1_ICACHE_MASK, start, bytes);
    portEXIT_CRITICAL(&lock);
    return refused;
}

static void dgx_dsi_lock_interrupt_code(void)
{
    static bool locked; /* once for every bus: the caches are those of the chip */
    if (locked) return;
    locked = true;
    const uintptr_t port[] = {(uintptr_t)dgx_dsi_code_clear_mask, (uintptr_t)dgx_dsi_code_exit, (uintptr_t)dgx_dsi_code_enter,
                              (uintptr_t)dgx_dsi_code_tick,       (uintptr_t)dgx_dsi_code_int_enter, (uintptr_t)dgx_dsi_code_int_exit};
    uintptr_t       low = UINTPTR_MAX, high = 0;
    for (size_t i = 0; i < sizeof(port) / sizeof(port[0]); ++i) {
        if (!port[i]) continue;
        low  = port[i] < low ? port[i] : low;
        high = port[i] > high ? port[i] : high;
    }
    int refused = 0;
    if (high) {
        /* the last of them is short: 256 bytes from its start cover it; one way of the cache, 4 KB, at most */
        const uint32_t span = (uint32_t)(high - low) + 256u;
        if (span <= 4096u) {
            refused += dgx_dsi_lock_code(0, low, span) != 0;
        } else {
            /* the port is not in one piece in this build: each function on its own, the longest is 532 bytes in IDF 6.1 */
            for (size_t i = 0; i < sizeof(port) / sizeof(port[0]); ++i)
                if (port[i]) refused += dgx_dsi_lock_code(-1, port[i], 640u) != 0;
        }
    }
    if (dgx_dsi_code_handler) refused += dgx_dsi_lock_code(1, (uintptr_t)dgx_dsi_code_handler, 256u) != 0;
    if (dgx_dsi_code_exchange) refused += dgx_dsi_lock_code(-1, (uintptr_t)dgx_dsi_code_exchange, 64u) != 0;
    if (refused) ESP_LOGW(TAG, "the code of interrupts: %d pieces not kept in the instruction cache", refused);
    else ESP_LOGI(TAG, "the code of interrupts kept in the instruction cache from 0x%08x, %u bytes", (unsigned)low, high ? (unsigned)(high - low) + 256u : 0u);
}
#endif

dgx_bus_protocols_t *dgx_dsi_init(int bus_id, uint8_t data_lanes, uint32_t lane_bit_rate_mbps, int phy_ldo_chan, int phy_ldo_mv)
{
    dgx_dsi_bus_t *bus = (dgx_dsi_bus_t *)calloc(1, sizeof(dgx_dsi_bus_t));
    if (!bus) {
        ESP_LOGE(TAG, "dgx_dsi_init failed to allocate dgx_dsi_bus_t");
        return NULL;
    }
    esp_err_t ret;
    if (phy_ldo_chan >= 0) {
        /* without it the PHY has no power and the bus cannot be made */
        esp_ldo_channel_config_t ldo_config = {
            .chan_id    = phy_ldo_chan,
            .voltage_mv = phy_ldo_mv,
        };
        ret = esp_ldo_acquire_channel(&ldo_config, &bus->phy_power);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "esp_ldo_acquire_channel failed: %s", esp_err_to_name(ret));
            dgx_dsi_dispose_bus_func(&bus->protocols);
            return NULL;
        }
    }
    esp_lcd_dsi_bus_config_t bus_config = {
        .bus_id             = bus_id,
        .num_data_lanes     = data_lanes,
        .phy_clk_src        = 0, /* the default of the chip revision */
        .lane_bit_rate_mbps = lane_bit_rate_mbps,
    };
    ret = esp_lcd_new_dsi_bus(&bus_config, &bus->dsi);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_lcd_new_dsi_bus failed: %s", esp_err_to_name(ret));
        dgx_dsi_dispose_bus_func(&bus->protocols);
        return NULL;
    }
    esp_lcd_dbi_io_config_t io_config = {
        .virtual_channel = 0,
        .lcd_cmd_bits    = 8,
        .lcd_param_bits  = 8,
    };
    ret = esp_lcd_new_panel_io_dbi(bus->dsi, &io_config, &bus->io);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_lcd_new_panel_io_dbi failed: %s", esp_err_to_name(ret));
        dgx_dsi_dispose_bus_func(&bus->protocols);
        return NULL;
    }
    bus->data_lanes                 = data_lanes;
    bus->lane_mbps                  = (uint16_t)lane_bit_rate_mbps;
    bus->tile_shift_x               = (uint8_t)DGX_DSI_TILE_SHIFT_X;
    bus->tile_shift_y               = (uint8_t)DGX_DSI_TILE_SHIFT_Y;
    bus->tuning = (dgx_dsi_tuning_t){
        .version        = DGX_DSI_TUNING_VERSION,
        .size           = sizeof(dgx_dsi_tuning_t),
        .scan_lead      = DGX_DSI_SCAN_LEAD,
        .shared_halves  = DGX_DSI_LATE_SHARED_HALVES,
        .window_kb_a_ms = DGX_DSI_IN_KB_A_MS,
        .out_kb_a_ms    = DGX_DSI_OUT_KB_A_MS,
        .dma_start_us   = DGX_DSI_DMA_START_US,
        .scan_room_us   = DGX_DSI_SCAN_ROOM_US,
        .guard_us       = DGX_DSI_FLIP_GUARD_US,
        .copy_row_px    = DGX_DSI_DMA2D_COPY_ROW_PX,
        .fill_sum       = DGX_DSI_PPA_FILL_SUM,
        .fill_div       = DGX_DSI_PPA_FILL_DIV,
        .fill_from      = DGX_DSI_PPA_FILL_FROM,
        .copy_from      = DGX_DSI_DMA2D_COPY_FROM,
        .rows_from      = DGX_DSI_DMA2D_ROWS_FROM,
        .fifo_drops     = DGX_DSI_NOT_MEASURED,
#ifdef CONFIG_SPIRAM_SPEED
        .psram_mhz = CONFIG_SPIRAM_SPEED,
#endif
    };
    bus->scan_mb_us[DGX_DSI_SCAN_COPY]     = 1024000u / DGX_DSI_SCAN_COPY_KB_A_MS;
    bus->scan_mb_us[DGX_DSI_SCAN_COPY_RAM] = 1024000u / DGX_DSI_SCAN_COPY_RAM_KB_A_MS;
    bus->scan_mb_us[DGX_DSI_SCAN_FILL] = 1024000u / DGX_DSI_SCAN_FILL_KB_A_MS;
    bus->scan_mb_us[DGX_DSI_SCAN_MIX]  = 1024000u / DGX_DSI_SCAN_MIX_KB_A_MS;
    bus->scan_mb_us[DGX_DSI_SCAN_TURN] = 1024000u / DGX_DSI_SCAN_TURN_KB_A_MS;
    {
        /* a fact about the board for whoever reads the numbers, dgx_dsi_tuning_text() */
        esp_chip_info_t chip;
        esp_chip_info(&chip);
        bus->tuning.chip_revision = chip.revision;
    }
    bus->protocols.bus_type         = DGX_BUS_DSI;
    bus->protocols.bus_name         = "DSI";
    bus->protocols.write_command    = dgx_dsi_send_command;
    bus->protocols.write_commands   = dgx_dsi_send_commands;
    bus->protocols.write_data       = dgx_dsi_send_data;
    bus->protocols.write_data_async = dgx_dsi_send_data; /* a copy into the frame buffer: done when it returns */
    bus->protocols.sync_write       = dgx_dsi_sync_write;
    bus->protocols.dispose_bus          = dgx_dsi_dispose_bus_func;
    bus->protocols.memory_allocator = dgx_dsi_memory_allocator;
    bus->protocols.buffer_len       = DGX_DSI_BUFFER_LEN;
    bus->protocols.buffer           = bus->protocols.memory_allocator(bus->protocols.buffer_len);
    if (!bus->protocols.buffer) {
        ESP_LOGE(TAG, "dgx_dsi_init buffer allocation failed");
        dgx_dsi_dispose_bus_func(&bus->protocols);
        return NULL;
    }
#if CONFIG_DGX_DSI_LOCK_INTERRUPT_CODE
    dgx_dsi_lock_interrupt_code();
#endif
    return (dgx_bus_protocols_t *)bus;
}

esp_err_t dgx_dsi_video_setup(dgx_bus_protocols_t *_bus, const dgx_dsi_video_t *video, uint8_t color_bits, bool swap_rb, dgx_dsi_frames_t frames)
{
    dgx_dsi_bus_t *bus = (dgx_dsi_bus_t *)_bus;
    if (bus->panel) {
        ESP_LOGE(TAG, "the bus already has a display");
        return ESP_ERR_INVALID_STATE;
    }
    if (color_bits != 16 && color_bits != 24) {
        ESP_LOGE(TAG, "%u bits a pixel: only 16 and 24 are supported", color_bits);
        return ESP_ERR_INVALID_ARG;
    }
    if (frames != DgxDsiOneFrame && frames != DgxDsiTwoFrames && frames != DgxDsiOneFrameAfterScan) {
        ESP_LOGE(TAG, "%d is not a way to update the display", (int)frames);
        return ESP_ERR_INVALID_ARG;
    }
    const bool two = frames == DgxDsiTwoFrames, after_scan = frames == DgxDsiOneFrameAfterScan;
    esp_lcd_dpi_panel_config_t dpi_config = {
        .virtual_channel    = 0,
        .dpi_clk_src        = MIPI_DSI_DPI_CLK_SRC_DEFAULT,
        .dpi_clock_freq_mhz = (float)video->pixel_clock_khz / 1000.0f,
        .in_color_format    = color_bits == 16 ? LCD_COLOR_FMT_RGB565 : LCD_COLOR_FMT_RGB888,
        .num_fbs            = two ? 2 : 1,
        .video_timing = {
            .h_size            = video->width,
            .v_size            = video->height,
            .hsync_pulse_width = video->hsync_pulse_width,
            .hsync_back_porch  = video->hsync_back_porch,
            .hsync_front_porch = video->hsync_front_porch,
            .vsync_pulse_width = video->vsync_pulse_width,
            .vsync_back_porch  = video->vsync_back_porch,
            .vsync_front_porch = video->vsync_front_porch,
        },
    };
    esp_err_t ret = esp_lcd_new_panel_dpi(bus->dsi, &dpi_config, &bus->panel);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_lcd_new_panel_dpi failed: %s", esp_err_to_name(ret));
        bus->panel = NULL;
        return ret;
    }
    void *fb = NULL, *fb2 = NULL;
    if (two) {
        ret = esp_lcd_dpi_panel_get_frame_buffer(bus->panel, 2, &fb, &fb2);
    } else {
        ret = esp_lcd_dpi_panel_get_frame_buffer(bus->panel, 1, &fb);
    }
    if (ret == ESP_OK) {
        /*
         * Told where a frame ends: to know when the display has changed the
         * frame buffer it reads, or where its scan is.
         */
        bus->refreshed = xSemaphoreCreateBinary();
#if DGX_DSI_FRAME_BUF_COMPLETE
        esp_lcd_dpi_panel_event_callbacks_t callbacks = {.on_frame_buf_complete = dgx_dsi_on_refresh};
#else
        esp_lcd_dpi_panel_event_callbacks_t callbacks = {.on_refresh_done = dgx_dsi_on_refresh};
#endif
        ret = bus->refreshed ? esp_lcd_dpi_panel_register_event_callbacks(bus->panel, &callbacks, bus) : ESP_ERR_NO_MEM;
        if (ret != ESP_OK && !two && !after_scan) {
            /* the plain way does without: only a picture sent by bands is not kept to the scan then */
            if (bus->refreshed) vSemaphoreDelete(bus->refreshed);
            bus->refreshed = NULL;
            ret            = ESP_OK;
        }
    }
    if (ret == ESP_OK && two) {
        const bool made = dgx_fb_tiles_init(&bus->tiles, video->width, video->height, color_bits / 8u, bus->tile_shift_x, bus->tile_shift_y);
        if (!made) ret = ESP_ERR_NO_MEM;
    }
    if (ret != ESP_OK || !fb || (two && !fb2)) {
        ESP_LOGE(TAG, "the frame buffers of the display: %s", esp_err_to_name(ret));
        dgx_dsi_video_drop(bus);
        return ret != ESP_OK ? ret : ESP_FAIL;
    }
    bus->frames             = two ? 2 : 1;
    bus->after_scan         = after_scan;
    bus->narrow_from        = UINT16_MAX;
    bus->narrow_to          = 0;
    bus->tuning.width       = video->width;
    bus->tuning.height      = video->height;
    bus->tuning.pixel_bytes = (uint8_t)(color_bits / 8u);
    if (two) bus->tile_shift_x = bus->tiles.shift_x; /* as wide as the panel made it */
    bus->lines_total = (uint16_t)(video->height + video->vsync_front_porch + video->vsync_pulse_width + video->vsync_back_porch);
    {
        /* how much of what the lanes carry the pixels take, for dgx_dsi_tuning_text() */
        const uint64_t lanes_kbps = (uint64_t)bus->data_lanes * bus->lane_mbps * 1000u;
        const uint64_t percent    = lanes_kbps ? (uint64_t)video->pixel_clock_khz * color_bits * 100u / lanes_kbps : 0;
        bus->tuning.lanes_percent = (uint8_t)(percent > 255u ? 255u : percent);
    }
    {
        /* how long a frame takes by the timings, in 1/256 us, until frames are counted */
        const uint64_t row_pixels = (uint64_t)video->width + video->hsync_front_porch + video->hsync_pulse_width + video->hsync_back_porch;
        bus->frame_us_256 = video->pixel_clock_khz ? (uint32_t)(row_pixels * bus->lines_total * 256000u / video->pixel_clock_khz) : 0;
    }
    /*
     * The end of a frame is counted where the last row has been read, on a
     * chip of revision 3 and later at the vertical sync that follows.
     */
#if DGX_DSI_REFRESH_AT_SWITCH
    bus->lines_before = (uint16_t)(video->vsync_front_porch + video->vsync_pulse_width + video->vsync_back_porch);
#else
    bus->lines_before = (uint16_t)(video->vsync_pulse_width + video->vsync_back_porch);
#endif
#if DGX_DSI_DMA2D
    dgx_dsi_dma_init(bus);
    if (bus->dma_pool) {
        bus->protocols.write_rows    = dgx_dsi_write_rows;
        bus->protocols.write_indexed = dgx_dsi_write_indexed;
        if (two) {
            bus->tiles.copier         = dgx_dsi_dma2d_copy;
            bus->tiles.copier_context = bus;
            /*
             * At 24 bits a row is half as many bytes more, and so the
             * display reads half as fast again, while the 2D DMA copies as
             * it does: the pieces fell behind the scan now and then. So
             * there everything a picture lacks is copied when it is
             * finished, and so it is where the interrupts may not start the
             * 2D DMA, see DGX_DSI_LATE_FROM_ISR.
             */
            if (color_bits == 16 && DGX_DSI_LATE_FROM_ISR) dgx_dsi_late_init(bus);
        }
    }
#endif
#if DGX_DSI_PPA_FILL
    {
        const ppa_client_config_t filler_config = {.oper_type = PPA_OPERATION_FILL, .max_pending_trans_num = 1};
        if (ppa_register_client(&filler_config, &bus->filler) != ESP_OK) {
            ESP_LOGW(TAG, "no accelerator to fill rectangles: the processor fills");
            bus->filler = NULL;
        }
#if DGX_DSI_PPA_MIX
        const ppa_client_config_t mixer_config = {.oper_type = PPA_OPERATION_BLEND, .max_pending_trans_num = 1};
        if (bus->filler && color_bits == 16 && ppa_register_client(&mixer_config, &bus->mixer) == ESP_OK) {
            bus->protocols.write_ink = dgx_dsi_write_ink;
        } else {
            bus->mixer = NULL;
        }
#if DGX_DSI_DMA2D
        /* it turns 16-bit pictures for dgx_dsi_write_indexed(), which is there with the 2D DMA, and the pieces of one sent by bands */
        const ppa_client_config_t   turner_config = {.oper_type = PPA_OPERATION_SRM, .max_pending_trans_num = 1};
        const ppa_event_callbacks_t turner_events = {.on_trans_done = dgx_dsi_ppa_turned};
        if (bus->filler && ppa_register_client(&turner_config, &bus->turner) == ESP_OK) {
            bus->turn_done = xSemaphoreCreateBinary();
            if (!bus->turn_done || ppa_client_register_event_callbacks(bus->turner, &turner_events) != ESP_OK) {
                ppa_unregister_client(bus->turner);
                if (bus->turn_done) vSemaphoreDelete(bus->turn_done);
                bus->turner    = NULL;
                bus->turn_done = NULL;
            }
        }
#endif
#endif
    }
#endif
    bus->frame[0]  = (uint8_t *)fb;
    bus->frame[1]  = (uint8_t *)fb2;
    bus->encrypted = efuse_hal_flash_encryption_enabled();
    /* the display starts with the first one: with two, drawing goes into the second */
#if DGX_DSI_REFRESH_AT_SWITCH
    dgx_fb_flip_init(&bus->flip, &dgx_dsi_flip_display, bus, two ? 1 : 0, true, bus->tuning.guard_us);
#else
    dgx_fb_flip_init(&bus->flip, &dgx_dsi_flip_display, bus, two ? 1 : 0, false, bus->tuning.guard_us);
#endif
    dgx_fb_area_init(&bus->area, bus->frame[bus->flip.drawn], video->width, video->height, color_bits / 8u, swap_rb);
    /*
     * With one frame buffer what is drawn is brought out of the cache as the
     * cache fills, see dgx_dsi_written(). How full it is the writes are
     * counted for, and the rows of a figure on a screen turned on the panel
     * by the lines they take: they lie in the lines of the rows before them,
     * and fill the cache a twentieth as fast as their pixels counted one by
     * one tell.
     */
    /*
     * The pixels of a column of the frame buffer lie a row apart, and fall
     * into as many sets of the cache as the length of a row leaves them:
     * a row of 2048 bytes, a panel 1024 pixels wide at 16 bits, leaves 64
     * lines of a cache of 128 KB for a column, a row of 1600 bytes all 2048.
     */
    const uint32_t row_bytes = (uint32_t)video->width * (color_bits / 8u), power = row_bytes & (0u - row_bytes);
    const uint32_t held      = (uint32_t)DGX_DSI_SHOW_WEIGHT / (power > DGX_DSI_CACHE_LINE ? power : DGX_DSI_CACHE_LINE);
    bus->column_rows         = (uint16_t)(held > UINT16_MAX ? UINT16_MAX : held);
    const size_t rows_size = two ? 0 : dgx_fb_area_rows_size(&bus->area);
    if (rows_size) bus->dirty_rows = (dgx_fb_area_rows_t *)heap_caps_malloc(rows_size, MALLOC_CAP_INTERNAL);
    dgx_fb_area_count_rows(&bus->area, bus->dirty_rows);
    return ESP_OK;
}

esp_err_t dgx_dsi_video_start(dgx_bus_protocols_t *_bus)
{
    dgx_dsi_bus_t *bus = (dgx_dsi_bus_t *)_bus;
    if (!bus->panel) {
        ESP_LOGE(TAG, "dgx_dsi_video_start before dgx_dsi_video_setup");
        return ESP_ERR_INVALID_STATE;
    }
    dgx_dsi_send_pending(bus);
    esp_err_t ret = esp_lcd_panel_init(bus->panel);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_lcd_panel_init failed: %s", esp_err_to_name(ret));
        /* the display is let go: its constructor may be called again on this bus */
        dgx_dsi_video_drop(bus);
        return ret;
    }
    bus->started = true;
    return ESP_OK;
}

void dgx_dsi_orientation(dgx_bus_protocols_t *_bus, bool mirror_x, bool mirror_y, bool swap_xy)
{
    dgx_dsi_bus_t *bus = (dgx_dsi_bus_t *)_bus;
    dgx_dsi_window_close(bus); /* where the window lies on the panel is told by the orientation it was sent in */
    dgx_fb_area_orientation(&bus->area, mirror_x, mirror_y, swap_xy);
    bus->turned = mirror_x || mirror_y || swap_xy;
}

void dgx_dsi_show(dgx_bus_protocols_t *_bus)
{
    dgx_dsi_bus_t *bus = (dgx_dsi_bus_t *)_bus;
    uint32_t       from, length;
    const bool     drawn = dgx_fb_area_take_dirty(&bus->area, &from, &length);
    if (drawn) {
        if (bus->after_scan && !bus->batch_seen) dgx_dsi_wait_scan_bytes(bus, from, length);
        dgx_dsi_bring_out(bus->area.fb + from, length);
    }
    bus->batch_seen = false;
    /* what the 2D DMA has put is in memory already, but with two frame buffers it is still to be shown */
    if (!drawn && !bus->rows_written) return;
    bus->rows_written = false;
    ++bus->batches;
    if (bus->frames == 2) {
        /*
         * The picture is finished: the frame buffer gets what it still
         * lacks, but for the large pieces, which are left for after the
         * display has taken it, and the display is told that there is
         * something to show.
         */
        dgx_dsi_window_close(bus);
        dgx_fb_flip_drawn(&bus->flip);
#if DGX_DSI_DMA2D
        /* the pieces of the picture before go by the same means: they have to be there first */
        dgx_dsi_late_idle(bus);
        if (bus->late) bus->late->count = 0;
#endif
        dgx_fb_tiles_complete(&bus->tiles, bus->area.fb, dgx_dsi_other(bus));
        if (dgx_fb_tiles_take_copied(&bus->tiles, &from, &length)) dgx_dsi_bring_out(bus->area.fb + from, length);
#if DGX_DSI_DMA2D
        dgx_dsi_late_arm(bus);
#endif
        dgx_fb_flip_finished(&bus->flip);
    }
}

uint8_t dgx_dsi_data_lanes(dgx_bus_protocols_t *_bus)
{
    return ((dgx_dsi_bus_t *)_bus)->data_lanes;
}

void dgx_dsi_counters(dgx_bus_protocols_t *_bus, dgx_dsi_counters_t *counters)
{
    const dgx_dsi_bus_t *bus = (const dgx_dsi_bus_t *)_bus;
    counters->frames       = bus->refreshes;
    counters->batches      = bus->batches;
    counters->flips        = bus->flip.flips;
    counters->joined       = bus->flip.joined;
    counters->kept_back    = bus->flip.kept_back;
    counters->flip_waits   = bus->flip.waits;
    counters->flip_wait_us = bus->flip.wait_us;
    counters->scan_waits   = bus->scan_waits;
    counters->scan_wait_us = bus->scan_wait_us;
    counters->copied_bytes = bus->tiles.copied_bytes;
    counters->copied_late_bytes  = 0;
    counters->copied_late_behind = 0;
    counters->copy_waits         = 0;
    counters->copy_wait_us       = 0;
    counters->copy_kb_a_ms       = 0;
    counters->scan_late          = bus->scan_late;
    /* behind the scan, the speeds that have been measured */
    uint32_t kb[DGX_DSI_SCAN_KINDS];
    for (int k = 0; k < DGX_DSI_SCAN_KINDS; ++k) kb[k] = bus->scan_timed >> k & 1u ? (1024u * 1000u) / bus->scan_mb_us[k] : 0u;
    if (bus->after_scan) counters->copy_kb_a_ms = kb[DGX_DSI_SCAN_COPY];
    counters->copy_ram_kb_a_ms = kb[DGX_DSI_SCAN_COPY_RAM];
    counters->fill_kb_a_ms = kb[DGX_DSI_SCAN_FILL];
    counters->mix_kb_a_ms  = kb[DGX_DSI_SCAN_MIX];
    counters->turn_kb_a_ms = kb[DGX_DSI_SCAN_TURN];
#if DGX_DSI_DMA2D
    if (bus->late) {
        counters->copied_bytes += bus->late->bytes;
        counters->copied_late_bytes  = bus->late->bytes;
        counters->copied_late_behind = bus->late->behind;
        counters->copy_waits         = bus->late->waits;
        counters->copy_wait_us       = bus->late->wait_us;
        counters->copy_kb_a_ms       = bus->late->mb_us ? (1024u * 1000u) / bus->late->mb_us : 0;
    }
#endif
}

#if DGX_DSI_PPA_FILL
/*
 * The size of a picture the accelerator writes into, as it takes it: a
 * multiple of a line of the cache, or it refuses the picture with an error
 * in the log. A frame buffer is allocated from the start of a line, and the
 * accelerator writes only the rectangle it is given, so the rest of the last
 * line is not written; what the cache holds of it is written out first.
 */
static inline uint32_t dgx_dsi_ppa_size(size_t bytes)
{
    return (uint32_t)((bytes + DGX_DSI_CACHE_LINE - 1u) / DGX_DSI_CACHE_LINE * DGX_DSI_CACHE_LINE);
}

/*
 * Fill by the accelerator the columns x0..x1 of the rows y0..y1 of a picture
 * that has the rows of the panel, `rows` of them: a frame buffer, or the
 * memory dgx_dsi_bench() measures in. `behind_scan` makes it start when the
 * display is not reading the rows. Returns false when it has not been done.
 */
static bool dgx_dsi_ppa_fill(dgx_dsi_bus_t *bus, uint8_t *picture, uint32_t rows, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint32_t color,
                             bool behind_scan)
{
    const dgx_fb_area_t *area  = &bus->area;
    const uint32_t       bytes = area->pixel_bytes;
    /*
     * The color as 8 bits of red, green and blue; 5 and 6 bits are spread
     * so that the accelerator gets the same 5 and 6 back.
     */
    uint32_t r, g, b;
    if (bytes == 2) {
        r = (color >> 11) & 0x1fu, g = (color >> 5) & 0x3fu, b = color & 0x1fu;
        r = r << 3 | r >> 2, g = g << 2 | g >> 4, b = b << 3 | b >> 2;
    } else {
        r = (color >> 16) & 0xffu, g = (color >> 8) & 0xffu, b = color & 0xffu;
    }
    const size_t pitch = (size_t)area->fb_width * bytes;
    if (!dgx_dsi_dma_takes(bus, picture + (size_t)y0 * pitch, pitch, x0, x1 - x0 + 1u, y1 - y0 + 1u, bytes)) return false;
    uint8_t     *first = picture + (size_t)y0 * pitch + (size_t)x0 * bytes;
    const size_t span  = (size_t)(y1 - y0) * pitch + (size_t)(x1 - x0 + 1u) * bytes;
    /* what the cache holds of the place goes out before the wait for the scan, not after it */
    esp_cache_msync(first, span, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_INVALIDATE | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
    /* behind the scan: started so that the display comes to every row after it is filled */
    const uint32_t filled = (x1 - x0 + 1u) * (y1 - y0 + 1u) * bytes;
    if (behind_scan) dgx_dsi_wait_scan_outside(bus, y0, y1, DGX_DSI_SCAN_FILL, filled);
    const ppa_fill_oper_config_t fill = {
        .out = {
            .buffer         = picture,
            .buffer_size    = dgx_dsi_ppa_size(pitch * rows),
            .pic_w          = area->fb_width,
            .pic_h          = rows,
            .block_offset_x = x0,
            .block_offset_y = y0,
            .fill_cm        = bytes == 2 ? PPA_FILL_COLOR_MODE_RGB565 : PPA_FILL_COLOR_MODE_RGB888,
        },
        .fill_block_w    = x1 - x0 + 1u,
        .fill_block_h    = y1 - y0 + 1u,
        .fill_argb_color = {.a = 0xff, .r = area->swap_rb ? b : r, .g = g, .b = area->swap_rb ? r : b},
        .mode            = PPA_TRANS_MODE_BLOCKING,
    };
    const uint32_t asked_us = (uint32_t)esp_timer_get_time();
    if (ppa_do_fill(bus->filler, &fill) != ESP_OK) return false;
    if (behind_scan) dgx_dsi_scan_timed(bus, DGX_DSI_SCAN_FILL, filled, (uint32_t)esp_timer_get_time() - asked_us);
    return true;
}

#if DGX_DSI_PPA_MIX
/*
 * A color of 16 bits as the 8 bits of red, green and blue the accelerator
 * takes, with the screen's own order of red and blue.
 */
static color_pixel_rgb888_data_t dgx_dsi_color_888(const dgx_dsi_bus_t *bus, uint32_t color)
{
    uint32_t r = (color >> 11) & 0x1fu, g = (color >> 5) & 0x3fu, b = color & 0x1fu;
    r = r << 3 | r >> 2, g = g << 2 | g >> 4, b = b << 3 | b >> 2;
    const color_pixel_rgb888_data_t rgb = {
        .r = (uint8_t)(bus->area.swap_rb ? b : r),
        .g = (uint8_t)g,
        .b = (uint8_t)(bus->area.swap_rb ? r : b),
    };
    return rgb;
}

/*
 * A picture of amounts of ink put into a rectangle of the frame buffer by
 * the accelerator: the rectangle is filled with the color of the paper, and
 * then the ink is mixed into it, the picture being how opaque the ink is in
 * every pixel. The processor carries no pixel. Returns false when it has not
 * been done; the rectangle may be left filled with paper then, and is to be
 * sent whole another way.
 */
static bool dgx_dsi_write_ink(struct dgx_bus_protocols_t *_bus, uint16_t left, uint16_t top, uint16_t width, uint16_t height, const uint8_t *ink,
                              uint32_t pitch, uint32_t paper, uint32_t color)
{
    dgx_dsi_bus_t *bus = (dgx_dsi_bus_t *)_bus;
    if (!bus->mixer || !bus->filler || !bus->area.fb || bus->area.pixel_bytes != 2 || bus->turned || pitch < width) return false;
    /*
     * Between the paper and the ink the rectangle is paper alone. With two
     * frame buffers nobody sees it; with one the display would show it now
     * and then, so there it is not done this way.
     */
    if (bus->frames != 2) return false;
    if ((uint32_t)left + width > bus->area.fb_width || (uint32_t)top + height > bus->area.fb_height) return false;
    /* the ink is read by the 2D DMA of the accelerator as well, the frame buffer is checked by the fill */
    if (!dgx_dsi_dma_takes(bus, ink, pitch, 0, width, height, 1u)) return false;
    dgx_dsi_draw_ready(bus);
    if (dgx_dsi_late_busy(bus)) dgx_dsi_late_clear(bus, left, top, (uint16_t)(left + width - 1u), (uint16_t)(top + height - 1u));
    /* every pixel of the rectangle is written: of its tiles only what lies outside it is brought up to date */
    dgx_dsi_tiles_ready(bus, left, left + width - 1, top, top + height - 1, true, true);
    dgx_dsi_late_shares(bus);
    /* first the paper */
    if (!dgx_dsi_ppa_fill(bus, bus->area.fb, bus->area.fb_height, left, top, left + width - 1u, top + height - 1u, paper, bus->after_scan)) {
        return false;
    }
    /* then the ink into it */
    const uint32_t                size = dgx_dsi_ppa_size((size_t)bus->area.fb_width * bus->area.fb_height * 2u);
    const ppa_blend_oper_config_t mix = {
        .in_bg = {
            .buffer         = bus->area.fb,
            .pic_w          = bus->area.fb_width,
            .pic_h          = bus->area.fb_height,
            .block_w        = width,
            .block_h        = height,
            .block_offset_x = left,
            .block_offset_y = top,
            .blend_cm       = PPA_BLEND_COLOR_MODE_RGB565,
        },
        .in_fg = {
            .buffer   = ink,
            .pic_w    = pitch,
            .pic_h    = height,
            .block_w  = width,
            .block_h  = height,
            .blend_cm = PPA_BLEND_COLOR_MODE_A8,
        },
        .out = {
            .buffer         = bus->area.fb,
            .buffer_size    = size,
            .pic_w          = bus->area.fb_width,
            .pic_h          = bus->area.fb_height,
            .block_offset_x = left,
            .block_offset_y = top,
            .blend_cm       = PPA_BLEND_COLOR_MODE_RGB565,
        },
        .bg_alpha_update_mode = PPA_ALPHA_FIX_VALUE,
        .bg_alpha_fix_val     = 255,
        .fg_alpha_update_mode = PPA_ALPHA_NO_CHANGE,
        .fg_fix_rgb_val       = dgx_dsi_color_888(bus, color),
        .mode                 = PPA_TRANS_MODE_BLOCKING,
    };
    if (ppa_do_blend(bus->mixer, &mix) != ESP_OK) return false;
    bus->rows_written = true;
    return true;
}
#endif /* DGX_DSI_PPA_MIX */

/* what follows mixes and turns for dgx_dsi_write_indexed(), which is there with the 2D DMA */
#if DGX_DSI_PPA_MIX && DGX_DSI_DMA2D
/* the accelerator mixes as `mix` tells, `bytes` of the frame buffer; behind the scan the time is taken */
static bool dgx_dsi_ppa_mix_timed(dgx_dsi_bus_t *bus, const ppa_blend_oper_config_t *mix, uint32_t bytes)
{
    const uint32_t asked_us = (uint32_t)esp_timer_get_time();
    if (ppa_do_blend(bus->mixer, mix) != ESP_OK) return false;
    if (bus->after_scan) dgx_dsi_scan_timed(bus, DGX_DSI_SCAN_MIX, bytes, (uint32_t)esp_timer_get_time() - asked_us);
    return true;
}

/*
 * A rectangle of a 16-bit picture mixed into the frame buffer by the
 * accelerator, `under` of 32 of what the frame buffer has, at the columns
 * x0.. of the rows y0..: it reads the picture and the frame buffer and
 * writes the result back in one pass. The rectangle starts at (fg_x, fg_y)
 * of the picture, which is `fg_width` pixels wide and `fg_height` high, its
 * pixels the high byte first, as DGX keeps them, or the low one, as the
 * frame buffer does. `keyed`: a pixel of value 0 leaves the frame buffer as
 * it is. It rounds in its own way, so a channel may differ from the
 * processor's mix by a step. Returns false when it has not been done.
 */
static bool dgx_dsi_ppa_over(dgx_dsi_bus_t *bus, const uint8_t *fg, uint32_t fg_width, uint32_t fg_height, uint32_t fg_x, uint32_t fg_y,
                             bool high_first, uint32_t x0, uint32_t y0, uint32_t columns, uint32_t rows, uint32_t under, bool keyed)
{
    const size_t pitch = (size_t)bus->area.fb_width * 2u;
    if (!dgx_dsi_dma_takes(bus, fg + (size_t)fg_y * fg_width * 2u, (size_t)fg_width * 2u, fg_x, columns, rows, 2u)) return false;
    if (!dgx_dsi_dma_takes(bus, bus->area.fb + (size_t)y0 * pitch, pitch, x0, columns, rows, 2u)) return false;
    dgx_dsi_late_shares(bus);
    if (bus->after_scan) dgx_dsi_wait_scan_outside(bus, y0, y0 + rows - 1u, DGX_DSI_SCAN_MIX, columns * rows * 2u);
    const uint32_t                size = dgx_dsi_ppa_size(pitch * bus->area.fb_height);
    const ppa_blend_oper_config_t mix  = {
         .in_bg = {
            .buffer         = bus->area.fb,
            .pic_w          = bus->area.fb_width,
            .pic_h          = bus->area.fb_height,
            .block_w        = columns,
            .block_h        = rows,
            .block_offset_x = x0,
            .block_offset_y = y0,
            .blend_cm       = PPA_BLEND_COLOR_MODE_RGB565,
        },
         .in_fg = {
            .buffer         = fg,
            .pic_w          = fg_width,
            .pic_h          = fg_height,
            .block_w        = columns,
            .block_h        = rows,
            .block_offset_x = fg_x,
            .block_offset_y = fg_y,
            .blend_cm       = PPA_BLEND_COLOR_MODE_RGB565,
        },
         .out = {
            .buffer         = bus->area.fb,
            .buffer_size    = size,
            .pic_w          = bus->area.fb_width,
            .pic_h          = bus->area.fb_height,
            .block_offset_x = x0,
            .block_offset_y = y0,
            .blend_cm       = PPA_BLEND_COLOR_MODE_RGB565,
        },
         .fg_byte_swap         = high_first,
         .bg_alpha_update_mode = PPA_ALPHA_FIX_VALUE,
         .bg_alpha_fix_val     = 255,
         .fg_alpha_update_mode = PPA_ALPHA_FIX_VALUE,
         .fg_alpha_fix_val     = ((32u - under) * 255u + 16u) / 32u,
         /* a pixel of the picture in the range 0..0 takes that of the frame buffer */
         .fg_ck_en = keyed,
         .mode     = PPA_TRANS_MODE_BLOCKING,
    };
    return dgx_dsi_ppa_mix_timed(bus, &mix, columns * rows * 2u);
}

/* a band of rows of the panel, made by the processor, mixed into the frame buffer by the accelerator: see dgx_dsi_ppa_over() */
static bool dgx_dsi_ppa_blend_band(dgx_dsi_bus_t *bus, const uint8_t *band, uint32_t x0, uint32_t y0, uint32_t columns, uint32_t rows,
                                   uint32_t under)
{
    return dgx_dsi_ppa_over(bus, band, columns, rows, 0, 0, false, x0, y0, columns, rows, under, false);
}

/*
 * A block of a picture of 16 bits kept the high byte first, or of 24, turned and mirrored
 * as `block` tells, put by the accelerator into `out`, a picture of
 * `out_width` by `out_height` pixels in the byte order of the frame buffer:
 * the frame buffer, or a band of rows of the panel. The block goes to the
 * pixel (out_x, out_y) of it. The accelerator reads and writes it by
 * squares of 16 or 32 pixels, not row after row. `behind_scan` makes it
 * start when the display is not reading the rows. With `wait` it is there
 * when this returns; without, bus->turn_done is given when it is, and the
 * processor and the mixing part of the accelerator may do something else
 * meanwhile. Returns false when it has not been started.
 */
static bool dgx_dsi_ppa_turn(dgx_dsi_bus_t *bus, const dgx_bus_indexed_t *picture, const dgx_fb_area_block_t *block, uint8_t *out,
                             uint32_t out_width, uint32_t out_height, uint32_t out_x, uint32_t out_y, bool behind_scan, bool wait)
{
    const uint32_t columns = block->quarters ? block->h : block->w, rows = block->quarters ? block->w : block->h;
    const uint32_t bytes     = picture->bytes;
    const size_t   out_pitch = (size_t)out_width * bytes;
    if (!dgx_dsi_dma_takes(bus, picture->pixels + (size_t)block->v * picture->pitch, picture->pitch, block->u, block->w, block->h, bytes)) return false;
    if (!dgx_dsi_dma_takes(bus, out + (size_t)out_y * out_pitch, out_pitch, out_x, columns, rows, bytes)) return false;
    /*
     * The driver forgets what the cache holds of the lines the block is
     * written into, the pixels beside the block in them too: written out
     * first, they are not lost.
     */
    uint8_t *first = out + (size_t)out_y * out_pitch + (size_t)out_x * bytes;
    esp_cache_msync(first, (size_t)(rows - 1u) * out_pitch + (size_t)columns * bytes,
                    ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_INVALIDATE | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
    if (behind_scan) dgx_dsi_wait_scan_outside(bus, out_y, out_y + rows - 1u, DGX_DSI_SCAN_TURN, columns * rows * bytes);
    const ppa_srm_oper_config_t srm = {
        .in = {
            .buffer         = picture->pixels,
            .pic_w          = picture->pitch / bytes,
            .pic_h          = picture->height,
            .block_w        = block->w,
            .block_h        = block->h,
            .block_offset_x = block->u,
            .block_offset_y = block->v,
            .srm_cm         = bytes == 3u ? PPA_SRM_COLOR_MODE_RGB888 : PPA_SRM_COLOR_MODE_RGB565,
        },
        .out = {
            .buffer         = out,
            .buffer_size    = dgx_dsi_ppa_size(out_pitch * out_height),
            .pic_w          = out_width,
            .pic_h          = out_height,
            .block_offset_x = out_x,
            .block_offset_y = out_y,
            .srm_cm         = bytes == 3u ? PPA_SRM_COLOR_MODE_RGB888 : PPA_SRM_COLOR_MODE_RGB565,
        },
        .rotation_angle = block->quarters ? PPA_SRM_ROTATION_ANGLE_90 : PPA_SRM_ROTATION_ANGLE_0,
        .scale_x        = 1.0f,
        .scale_y        = 1.0f,
        .mirror_x       = block->mirror_x,
        .mirror_y       = block->mirror_y,
        .byte_swap      = bytes == 2u,
        .rgb_swap       = bytes == 3u,
        .mode           = PPA_TRANS_MODE_NON_BLOCKING,
        .user_data      = bus->turn_done,
    };
    xSemaphoreTake(bus->turn_done, 0); /* nothing is left over from a turn that was given up */
    const uint32_t asked_us = (uint32_t)esp_timer_get_time();
    if (ppa_do_scale_rotate_mirror(bus->turner, &srm) != ESP_OK) return false;
    if (!wait) return true;
    xSemaphoreTake(bus->turn_done, portMAX_DELAY);
    if (behind_scan) dgx_dsi_scan_timed(bus, DGX_DSI_SCAN_TURN, columns * rows * bytes, (uint32_t)esp_timer_get_time() - asked_us);
    return true;
}

/* the accelerator has turned a picture: from its interrupt */
static IRAM_ATTR bool dgx_dsi_ppa_turned(ppa_client_handle_t client, ppa_event_data_t *event, void *user)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR((SemaphoreHandle_t)user, &woken);
    return woken == pdTRUE;
}

/*
 * A band of the indices of a mask mixed into the frame buffer by the
 * accelerator: the indices become how opaque `ink` is over each pixel, a
 * byte each in `opacity`, and the accelerator puts the ink over the frame
 * buffer by them, as dgx_dsi_write_ink() does over its paper. It rounds in
 * its own way. Returns false when it has not been done; the band of indices
 * is left as it was.
 */
static bool dgx_dsi_ppa_mask_band(dgx_dsi_bus_t *bus, const uint8_t *band, uint8_t *opacity, uint32_t x0, uint32_t y0, uint32_t columns,
                                  uint32_t rows, const uint8_t *unders, uint16_t ink)
{
    const size_t pitch = (size_t)bus->area.fb_width * 2u;
    if (!dgx_dsi_dma_takes(bus, opacity, columns, 0, columns, rows, 1u)) return false;
    if (!dgx_dsi_dma_takes(bus, bus->area.fb + (size_t)y0 * pitch, pitch, x0, columns, rows, 2u)) return false;
    uint8_t opaque[256];
    for (int i = 0; i < 256; ++i) opaque[i] = (uint8_t)(((32u - unders[i]) * 255u + 16u) / 32u);
    const uint16_t *index = (const uint16_t *)(const void *)band;
    for (size_t i = 0, all = (size_t)columns * rows; i < all; ++i) opacity[i] = opaque[index[i] & 0xffu];
    dgx_dsi_late_shares(bus);
    if (bus->after_scan) dgx_dsi_wait_scan_outside(bus, y0, y0 + rows - 1u, DGX_DSI_SCAN_MIX, columns * rows * 2u);
    const uint32_t                size = dgx_dsi_ppa_size(pitch * bus->area.fb_height);
    const ppa_blend_oper_config_t mix  = {
         .in_bg = {
            .buffer         = bus->area.fb,
            .pic_w          = bus->area.fb_width,
            .pic_h          = bus->area.fb_height,
            .block_w        = columns,
            .block_h        = rows,
            .block_offset_x = x0,
            .block_offset_y = y0,
            .blend_cm       = PPA_BLEND_COLOR_MODE_RGB565,
        },
         .in_fg = {
            .buffer   = opacity,
            .pic_w    = columns,
            .pic_h    = rows,
            .block_w  = columns,
            .block_h  = rows,
            .blend_cm = PPA_BLEND_COLOR_MODE_A8,
        },
         .out = {
            .buffer         = bus->area.fb,
            .buffer_size    = size,
            .pic_w          = bus->area.fb_width,
            .pic_h          = bus->area.fb_height,
            .block_offset_x = x0,
            .block_offset_y = y0,
            .blend_cm       = PPA_BLEND_COLOR_MODE_RGB565,
        },
         .bg_alpha_update_mode = PPA_ALPHA_FIX_VALUE,
         .bg_alpha_fix_val     = 255,
         .fg_alpha_update_mode = PPA_ALPHA_NO_CHANGE,
         .fg_fix_rgb_val       = dgx_dsi_color_888(bus, ink),
         .mode                 = PPA_TRANS_MODE_BLOCKING,
    };
    return dgx_dsi_ppa_mix_timed(bus, &mix, columns * rows * 2u);
}

/* rows of the panel a write behind the scan is cut into: a band of indices as large, whole squares of the accelerator */
static uint32_t dgx_dsi_ppa_band_rows(uint32_t columns)
{
    uint32_t rows = DGX_DSI_INDEXED_BAND_BYTES / (columns * 2u);
    if (rows > 32u) rows &= ~31u;
    return rows ? rows : 1u;
}

/*
 * A 16-bit picture, not made larger, put by the accelerator straight from
 * the memory it lies in, where the processor would otherwise carry every
 * pixel: turned or mirrored on the panel, by the screen or by the transfer;
 * mixed with what the frame buffer has; transparent. Turned and mixed, it is
 * turned into a band of internal memory first and mixed from there. Behind
 * the scan it goes in bands of rows, for the accelerator turns by squares
 * and would write the whole height of the rectangle at once. Returns false
 * when it has not been done, and the bus does it another way then: nothing
 * was written, or only pixels of an opaque picture, which are written again.
 */
static bool dgx_dsi_ppa_picture(dgx_dsi_bus_t *bus, uint16_t left, uint16_t top, uint16_t width, uint16_t height, const dgx_bus_indexed_t *picture)
{
    if (picture->bytes != 2 || picture->scale != 1 || picture->smooth || picture->overlay || picture->unders) return false;
    /* what the frame buffer has is read: the picture is mixed with it, or leaves some of it */
    const bool reads  = picture->under || picture->transparent;
    const bool turned = bus->turned || picture->orientation;
    if (reads ? !bus->mixer || (picture->under && picture->exact) : !turned) return false;
    /* the accelerator turns by squares, which flash encryption of the PSRAM does not let it */
    if (turned && (!bus->turner || bus->encrypted)) return false;
    /* a small one costs more to ask for than to carry: as for rows of memory; transparent, 32 by 32 is worth it */
    if (!reads && (uint32_t)width * height * 2u < bus->tuning.rows_from) return false;
    if (picture->transparent && !picture->under && (uint32_t)width * height < 1024u) return false;
    uint16_t x0, y0, x1, y1;
    dgx_fb_area_to_panel(&bus->area, left, left + width - 1, top, top + height - 1, &x0, &y0, &x1, &y1);
    const uint32_t      columns = (uint32_t)x1 - x0 + 1u, rows = (uint32_t)y1 - y0 + 1u;
    const size_t        pitch   = (size_t)bus->area.fb_width * 2u;
    dgx_fb_area_block_t whole;
    dgx_fb_area_picture_block(&bus->area, left, top, width, height, picture, 0, (uint16_t)rows, &whole);
    /* the memory has to be what the accelerator reaches, all of it, before anything is written */
    if (!dgx_dsi_dma_takes(bus, picture->pixels + (size_t)whole.v * picture->pitch, picture->pitch, whole.u, whole.w, whole.h, 2u)) return false;
    if (!dgx_dsi_dma_takes(bus, bus->area.fb + (size_t)y0 * pitch, pitch, x0, columns, rows, 2u)) return false;
    uint32_t band_rows = bus->after_scan ? dgx_dsi_ppa_band_rows(columns) : rows;
    /*
     * Turned and mixed: two bands, so that the next one is turned while this
     * one is mixed; with room for only one, the two take turns.
     */
    uint8_t *band[2] = {NULL, NULL};
    uint32_t bands   = 0;
    if (turned && reads) {
        band_rows = dgx_dsi_ppa_band_rows(columns);
        if (band_rows > rows) band_rows = rows;
        /* the accelerator writes into them whole lines of the cache */
        const size_t band_bytes = dgx_dsi_ppa_size((size_t)band_rows * columns * 2u);
        for (; bands < (band_rows < rows ? 2u : 1u); ++bands) {
            band[bands] = heap_caps_aligned_alloc(DGX_DSI_CACHE_LINE, band_bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
            if (!band[bands]) break;
        }
        if (!bands) return false;
    }
    if (bus->frames == 2) {
        dgx_dsi_draw_ready(bus);
        if (dgx_dsi_late_busy(bus)) dgx_dsi_late_clear(bus, x0, y0, x1, y1);
        /* every pixel of the rectangle is written: of its tiles only what lies outside it is brought up to date; read, the inside too */
        dgx_dsi_tiles_ready(bus, left, left + width - 1, top, top + height - 1, !reads, true);
    }
    dgx_dsi_late_shares(bus);
    dgx_fb_area_block_t block;
    bool                done = true, turning = false;
    if (bands) {
        dgx_fb_area_picture_block(&bus->area, left, top, width, height, picture, 0, (uint16_t)band_rows, &block);
        done = turning = dgx_dsi_ppa_turn(bus, picture, &block, band[0], columns, band_rows, 0, 0, false, false);
    }
    for (uint32_t r = 0, k = 0, n; r < rows && done; r += n, k ^= bands - 1u) {
        n = rows - r < band_rows ? rows - r : band_rows;
        if (!reads) {
            dgx_fb_area_picture_block(&bus->area, left, top, width, height, picture, (uint16_t)r, (uint16_t)n, &block);
            done = dgx_dsi_ppa_turn(bus, picture, &block, bus->area.fb, bus->area.fb_width, bus->area.fb_height, x0, y0 + r, bus->after_scan, true);
        } else if (!bands) {
            dgx_fb_area_picture_block(&bus->area, left, top, width, height, picture, (uint16_t)r, (uint16_t)n, &block);
            done = dgx_dsi_ppa_over(bus, picture->pixels, picture->pitch / 2u, picture->height, block.u, block.v, true, x0, y0 + r, columns, n,
                                    picture->under, picture->transparent);
        } else {
            /* this band is turned; the next one is turned into the other band while this one is mixed */
            xSemaphoreTake(bus->turn_done, portMAX_DELAY);
            turning                    = false;
            const uint32_t next        = r + n, next_n = rows - next < band_rows ? rows - next : band_rows;
            uint8_t       *next_band   = band[k ^ (bands - 1u)];
            const bool     turn_next   = next < rows;
            if (turn_next && bands == 2u) {
                dgx_fb_area_picture_block(&bus->area, left, top, width, height, picture, (uint16_t)next, (uint16_t)next_n, &block);
                done = turning = dgx_dsi_ppa_turn(bus, picture, &block, next_band, columns, next_n, 0, 0, false, false);
            }
            done = dgx_dsi_ppa_over(bus, band[k], columns, n, 0, 0, false, x0, y0 + r, columns, n, picture->under, picture->transparent) && done;
            if (done && turn_next && bands == 1u) {
                dgx_fb_area_picture_block(&bus->area, left, top, width, height, picture, (uint16_t)next, (uint16_t)next_n, &block);
                done = turning = dgx_dsi_ppa_turn(bus, picture, &block, next_band, columns, next_n, 0, 0, false, false);
            }
        }
        /*
         * The memory was checked: only the driver of the accelerator refuses so, and part of the picture may be there already.
         * An opaque picture is put again another way; a mixed one would be mixed twice, so what is there of it stays.
         */
        if (!done && reads && (r || bands)) {
            ESP_LOGE(TAG, "the accelerator stopped at row %u of %u of a picture", (unsigned)r, (unsigned)rows);
            done = true;
            break;
        }
    }
    /* nothing is freed under the accelerator */
    if (turning) xSemaphoreTake(bus->turn_done, portMAX_DELAY);
    free(band[0]);
    free(band[1]);
    if (done) bus->rows_written = true;
    return done;
}
#endif /* DGX_DSI_PPA_MIX && DGX_DSI_DMA2D */

/*
 * Fill a rectangle of the screen, which lies inside it, by the accelerator.
 * Returns false when it has not been done: the processor fills then.
 */
static bool dgx_dsi_ppa_fill_screen(dgx_dsi_bus_t *bus, int x, int y, int w, int h, uint32_t color)
{
    uint16_t x0, y0, x1, y1;
    dgx_fb_area_to_panel(&bus->area, x, x + w - 1, y, y + h - 1, &x0, &y0, &x1, &y1);
    /* pieces that are only just ahead of the scan of the display are not slowed down by a fill */
    dgx_dsi_late_shares(bus);
    return dgx_dsi_ppa_fill(bus, bus->area.fb, bus->area.fb_height, x0, y0, x1, y1, color, bus->after_scan);
}
#endif

uint32_t dgx_dsi_frame_us(dgx_bus_protocols_t *_bus)
{
    return (((const dgx_dsi_bus_t *)_bus)->frame_us_256 + 128u) >> 8;
}

bool dgx_dsi_frame_ended(dgx_bus_protocols_t *_bus, int64_t *ended_us)
{
    const dgx_dsi_bus_t *bus = (const dgx_dsi_bus_t *)_bus;
    if (!bus->refreshed || !bus->refreshes) return false;
    /*
     * The time of the end first: a frame that ends between the two readings
     * leaves the one before it, which is still an end of a frame.
     */
    const uint32_t ended = bus->refresh_us;
    const int64_t  now   = esp_timer_get_time();
    const uint32_t since = (uint32_t)now - ended;
    /* no frame for several frames: the display was stopped, and where its frames end now is not known */
    if (since > 4u * (((bus->frame_us_256 + 128u) >> 8) + 1u)) return false;
    *ended_us = now - (int64_t)since;
    return true;
}

void dgx_dsi_tuning(dgx_bus_protocols_t *_bus, dgx_dsi_tuning_t *tuning)
{
    *tuning = ((const dgx_dsi_bus_t *)_bus)->tuning;
}

/*
 * Tiles of another size, between two batches. The maps tell what the frame
 * buffer drawing goes into lacks and what was drawn in it, and neither can
 * be told by tiles of another size. So first there is nothing to tell: the
 * picture that is finished goes to the display, the frame buffer that
 * becomes free gets all it lacks, and nothing is drawn in it yet. Then the
 * new maps, which are empty, are right.
 */
static esp_err_t dgx_dsi_tiles_resize(dgx_dsi_bus_t *bus, uint8_t shift_x, uint8_t shift_y)
{
    dgx_fb_tiles_t tiles;
    if (bus->frames != 2) return ESP_OK;
    if (!dgx_fb_tiles_init(&tiles, bus->tiles.width, bus->tiles.height, bus->tiles.pixel_bytes, shift_x, shift_y)) return ESP_ERR_NO_MEM;
    if (tiles.shift_x == bus->tiles.shift_x && tiles.shift_y == bus->tiles.shift_y) {
        dgx_fb_tiles_free(&tiles);
        return ESP_OK;
    }
    dgx_dsi_window_close(bus);
    if (bus->flip.told) {
        /* no more is drawn into the picture: the display takes it, and the wait is for that */
        bus->flip.closed = true;
        dgx_dsi_draw_moved(bus);
        /* the time from here to the next drawing is not the time of a batch */
        bus->flip.timed = false;
    }
    for (uint32_t row = 0; row < bus->tiles.rows; ++row) {
        if (bus->tiles.fresh[row]) {
            /* a batch is under way: what it drew cannot be told from what it lacks without the maps */
            dgx_fb_tiles_free(&tiles);
            return ESP_ERR_INVALID_STATE;
        }
    }
#if DGX_DSI_DMA2D
    /* what the picture on the display was left lacking has to be there first, and nothing more is left for later */
    dgx_dsi_late_idle(bus);
    if (bus->late) bus->late->count = 0;
#endif
    const dgx_fb_tiles_later_t later = bus->tiles.later;
    uint32_t                   from, length;
    bus->tiles.later                 = NULL;
    dgx_fb_tiles_complete(&bus->tiles, bus->area.fb, dgx_dsi_other(bus));
    if (dgx_fb_tiles_take_copied(&bus->tiles, &from, &length)) dgx_dsi_bring_out(bus->area.fb + from, length);
    tiles.copier         = bus->tiles.copier;
    tiles.copier_context = bus->tiles.copier_context;
    tiles.later          = later;
    tiles.later_context  = bus->tiles.later_context;
    tiles.copied_bytes   = bus->tiles.copied_bytes;
    dgx_fb_tiles_free(&bus->tiles);
    bus->tiles = tiles;
    return ESP_OK;
}

esp_err_t dgx_dsi_tiles(dgx_bus_protocols_t *_bus, uint16_t width, uint16_t height)
{
    dgx_dsi_bus_t *bus = (dgx_dsi_bus_t *)_bus;
    if (!bus) return ESP_ERR_INVALID_ARG;
    const bool width_ok  = width >= DGX_DSI_TILE_WIDTH_LEAST && width <= DGX_DSI_TILE_WIDTH_MOST && !(width & (width - 1u));
    const bool height_ok = height && height <= DGX_DSI_TILE_HEIGHT_MOST && !(height & (height - 1u));
    if (!width_ok || !height_ok) {
        ESP_LOGW(TAG, "dgx_dsi_tiles: %ux%u is not a size of tiles, they stay as they are", width, height);
        return ESP_ERR_INVALID_ARG;
    }
    const uint8_t shift_x = (uint8_t)__builtin_ctz(width), shift_y = (uint8_t)__builtin_ctz(height);
    /* a display made already has maps: they are made anew */
    const esp_err_t ret = bus->panel ? dgx_dsi_tiles_resize(bus, shift_x, shift_y) : ESP_OK;
    if (ret != ESP_OK) {
        const char *why = ret == ESP_ERR_NO_MEM ? "no memory for the maps" : "a batch of drawing is under way";
        ESP_LOGW(TAG, "dgx_dsi_tiles: %s, the tiles stay as they are", why);
        return ret;
    }
    bus->tile_shift_x = bus->panel && bus->frames == 2 ? bus->tiles.shift_x : shift_x;
    bus->tile_shift_y = shift_y;
    return ESP_OK;
}

esp_err_t dgx_dsi_tune(dgx_bus_protocols_t *_bus, const dgx_dsi_tuning_t *tuning)
{
    dgx_dsi_bus_t          *bus = (dgx_dsi_bus_t *)_bus;
    const dgx_dsi_tuning_t *has = &bus->tuning;
    const char *why = NULL;
    if (!bus->panel) {
        why = "the bus has no display yet";
    } else if (tuning->version != DGX_DSI_TUNING_VERSION || tuning->size != sizeof(dgx_dsi_tuning_t)) {
        why = "they are of another version of DGX";
    } else if (tuning->width != has->width || tuning->height != has->height || tuning->pixel_bytes != has->pixel_bytes) {
        why = "they are of another panel or color depth";
    } else if (tuning->psram_mhz != has->psram_mhz) {
        why = "they were measured with the PSRAM at another clock";
    } else if (tuning->lanes_percent != has->lanes_percent) {
        /* the share of the lanes is the bus's own, by the timings: another one is of the lanes at another bit rate */
        why = "they were measured with the DSI lanes at another bit rate";
    } else {
        /* what the bus divides by, and what would make it wait for ever or never */
        const bool divisors_ok = tuning->window_kb_a_ms && tuning->out_kb_a_ms && tuning->fill_div && tuning->shared_halves >= 2u;
        const bool waits_ok    = tuning->scan_lead < tuning->height && tuning->guard_us < 20000u && tuning->dma_start_us < 20000u
                              && tuning->scan_room_us < 20000u;
        if (!divisors_ok || !waits_ok) why = "one of them makes no sense";
    }
    if (why) {
        ESP_LOGW(TAG, "dgx_dsi_tune: the numbers are not taken, %s", why);
        return bus->panel ? ESP_ERR_INVALID_ARG : ESP_ERR_INVALID_STATE;
    }
    bus->tuning        = *tuning;
    bus->flip.guard_us = tuning->guard_us;
#if DGX_DSI_DMA2D
    /* pieces are left for later from the first picture on, not from the first copy that was timed */
    if (bus->late && tuning->dma_kb_a_ms) bus->late->mb_us = 1024000u / tuning->dma_kb_a_ms;
    /* and behind the scan, until a copy there has been timed */
    if (tuning->dma_kb_a_ms && !(bus->scan_timed & 1u << DGX_DSI_SCAN_COPY)) bus->scan_mb_us[DGX_DSI_SCAN_COPY] = 1024000u / tuning->dma_kb_a_ms;
#endif
    return ESP_OK;
}

/*
 * dgx_dsi_bench(): two pictures of the width of the panel and 128 rows, in
 * memory of the kind the frame buffer is in. What the bus does to the frame
 * buffers it does to them, a few shapes of each, and the time is taken: the
 * middle one of nine goes, or the longest of three where the number is one
 * to be on the safe side of. Every go starts with nothing of the pictures
 * in the cache, and ends with what it wrote brought out of it.
 */
#define DGX_DSI_BENCH_ROWS  128u
#define DGX_DSI_BENCH_GOES  9
#define DGX_DSI_BENCH_ALIGN 128u

typedef struct {
    dgx_dsi_bus_t *bus;
    dgx_fb_area_t  area;   /* the picture written, as a frame buffer of its own */
    uint8_t       *from;   /* the picture read */
    uint8_t       *to;     /* the picture written */
    uint8_t       *pixels; /* DGX_DSI_BUFFER_LEN bytes as a screen sends them through the window */
    uint32_t       width;  /* of a row, in pixels: that of the panel */
    uint32_t       bytes;  /* a pixel */
    size_t         pitch;  /* a row, in bytes */
    size_t         size;   /* a picture, in bytes */
} dgx_dsi_bench_t;

/* one go of an operation on a rectangle `width` by `rows` of the pictures; false when it cannot be done */
typedef bool (*dgx_dsi_bench_go_t)(dgx_dsi_bench_t *bench, uint32_t width, uint32_t rows);

static void dgx_dsi_bench_forget(const dgx_dsi_bench_t *bench)
{
    esp_cache_msync(bench->from, bench->size, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_INVALIDATE);
    esp_cache_msync(bench->to, bench->size, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_INVALIDATE);
}

/* what was written into the picture goes out of the cache, as it does when a batch ends */
static void dgx_dsi_bench_out(dgx_dsi_bench_t *bench)
{
    uint32_t from, length;
    if (dgx_fb_area_take_dirty(&bench->area, &from, &length)) dgx_dsi_bring_out(bench->to + from, length);
}

#if DGX_DSI_DMA2D
/* the processor copies a rectangle as the tiles do */
static bool dgx_dsi_bench_copy(dgx_dsi_bench_t *bench, uint32_t width, uint32_t rows)
{
    for (uint32_t y = 0; y < rows; ++y) {
        memcpy(bench->to + y * bench->pitch, bench->from + y * bench->pitch, (size_t)width * bench->bytes);
    }
    dgx_dsi_bring_out(bench->to, (size_t)(rows - 1u) * bench->pitch + (size_t)width * bench->bytes);
    return true;
}

static bool dgx_dsi_bench_dma(dgx_dsi_bench_t *bench, uint32_t width, uint32_t rows)
{
    return dgx_dsi_dma(bench->bus, bench->from, bench->width, 0, bench->to, 0, width, rows, false, false);
}
#endif

#if DGX_DSI_PPA_FILL
/* the processor fills a rectangle */
static bool dgx_dsi_bench_fill(dgx_dsi_bench_t *bench, uint32_t width, uint32_t rows)
{
    dgx_fb_area_fill(&bench->area, 0, 0, (uint16_t)width, (uint16_t)rows, 0x18c3u);
    dgx_dsi_bench_out(bench);
    return true;
}

static bool dgx_dsi_bench_ppa(dgx_dsi_bench_t *bench, uint32_t width, uint32_t rows)
{
    return dgx_dsi_ppa_fill(bench->bus, bench->to, DGX_DSI_BENCH_ROWS, 0, 0, width - 1u, rows - 1u, 0x18c3u, false);
}
#endif

/*
 * Pixels come through a window, a buffer of the bus at a time, and the
 * buffer is filled from the other picture, as a virtual screen kept in the
 * same kind of memory fills it.
 */
static bool dgx_dsi_bench_window(dgx_dsi_bench_t *bench, uint32_t width, uint32_t rows)
{
    const uint8_t *from = bench->from;
    dgx_fb_area_set_columns(&bench->area, 0, (uint16_t)(width - 1u));
    dgx_fb_area_set_rows(&bench->area, 0, (uint16_t)(rows - 1u));
    dgx_fb_area_rewind(&bench->area);
    for (uint32_t left = width * rows; left;) {
        const uint32_t pixels = left < DGX_DSI_BUFFER_LEN / bench->bytes ? left : DGX_DSI_BUFFER_LEN / bench->bytes;
        memcpy(bench->pixels, from, (size_t)pixels * bench->bytes);
        dgx_fb_area_write(&bench->area, bench->pixels, pixels);
        from += (size_t)pixels * bench->bytes;
        left -= pixels;
    }
    dgx_dsi_bench_out(bench);
    return true;
}

/* the cache brings out what was written: the writing itself is not timed, see dgx_dsi_bench_time() */
static bool dgx_dsi_bench_bring_out(dgx_dsi_bench_t *bench, uint32_t width, uint32_t rows)
{
    dgx_dsi_bring_out(bench->to, (size_t)width * rows * bench->bytes);
    return true;
}

/*
 * Microseconds a go takes: the middle one of nine goes, or the longest of
 * three when `longest` is asked; 0 when it cannot be done.
 */
static uint32_t dgx_dsi_bench_time(dgx_dsi_bench_t *bench, dgx_dsi_bench_go_t go, uint32_t width, uint32_t rows, bool longest)
{
    uint32_t  took_us[DGX_DSI_BENCH_GOES]; /* sorted as they come */
    const int goes = longest ? 3 : DGX_DSI_BENCH_GOES;
    for (int i = 0; i < goes; ++i) {
        dgx_dsi_bench_forget(bench);
        /* bringing out of the cache needs something written there first; the writing is not timed */
        if (go == dgx_dsi_bench_bring_out) memset(bench->to, i, (size_t)width * rows * bench->bytes);
        const uint32_t from_us = (uint32_t)esp_timer_get_time();
        if (!go(bench, width, rows)) return 0;
        uint32_t us = (uint32_t)esp_timer_get_time() - from_us;
        if (!us) us = 1;
        int at = i;
        for (; at > 0 && took_us[at - 1] > us; --at) took_us[at] = took_us[at - 1];
        took_us[at] = us;
    }
    return took_us[longest ? goes - 1 : goes / 2];
}

#if DGX_DSI_DMA2D || DGX_DSI_PPA_FILL
/*
 * An operation costs so much a row and so much a byte. Two rectangles of
 * different shapes were timed: rectangle A of `rows_a` rows and `bytes_a`
 * bytes took `took_a` microseconds, B likewise. Two equations, two unknowns:
 * the cost of a row and of a byte come out, in 1/65536 us. A cost that comes
 * out below nothing is nothing.
 */
static void dgx_dsi_bench_costs(uint32_t took_a, uint32_t rows_a, uint32_t bytes_a, uint32_t took_b, uint32_t rows_b, uint32_t bytes_b,
                                int64_t *row_cost, int64_t *byte_cost)
{
    const int64_t det = (int64_t)rows_a * bytes_b - (int64_t)rows_b * bytes_a;
    *row_cost         = (((int64_t)took_a * bytes_b - (int64_t)took_b * bytes_a) << 16) / det;
    *byte_cost        = (((int64_t)took_b * rows_a - (int64_t)took_a * rows_b) << 16) / det;
    if (*row_cost < 0) *row_cost = 0;
    if (*byte_cost < 0) *byte_cost = 0;
}
#endif

#if DGX_DSI_DMA2D
/*
 * The margin the display has in PSRAM: the FIFO of the bridge is looked at
 * for a few frames with nothing else going on, then for a dozen while the 2D
 * DMA copies the pictures of the bench one after another, as fast as it can,
 * the heaviest load the bus itself puts on that memory.
 */
#define DGX_DSI_BENCH_IDLE_FRAMES 3u
#define DGX_DSI_BENCH_LOAD_FRAMES 12u

/* `drops` of the FIFO beyond the one a frame, over `frames` frames of copying at `kb_a_ms` */
static void dgx_dsi_bench_margin(dgx_dsi_bench_t *bench, uint32_t *drops, uint32_t *frames, uint32_t *kb_a_ms)
{
    /* frames are counted by time: with one frame buffer the bus does not count them */
    dgx_dsi_bus_t       *bus      = bench->bus;
    const int64_t        frame_us = (bus->frame_us_256 + 128u) >> 8;
    dgx_dsi_fifo_watch_t idle     = {0};
    dgx_dsi_fifo_watch_t load     = {0};
    /* with nothing going on */
    const int64_t idle_from_us = esp_timer_get_time();
    while (esp_timer_get_time() - idle_from_us < DGX_DSI_BENCH_IDLE_FRAMES * frame_us) {
        for (int i = 0; i < 64; ++i) dgx_dsi_fifo_look(&idle);
    }
    /* while the 2D DMA copies one picture into the other as fast as it can */
    const int64_t load_from_us = esp_timer_get_time();
    uint32_t      copies       = 0;
    bus->watch                 = &load;
    while (esp_timer_get_time() - load_from_us < DGX_DSI_BENCH_LOAD_FRAMES * frame_us) {
        if (!dgx_dsi_dma(bus, bench->from, bench->width, 0, bench->to, 0, bench->width, DGX_DSI_BENCH_ROWS, false, false)) break;
        ++copies;
    }
    bus->watch            = NULL;
    const int64_t load_us = esp_timer_get_time() - load_from_us;
    *frames               = frame_us ? (uint32_t)((load_us + frame_us / 2) / frame_us) : 0;
    /* the blank of a frame is a drop of its own, loaded or not */
    *drops   = load.drops > *frames ? load.drops - *frames : 0;
    *kb_a_ms = load_us ? (uint32_t)((int64_t)copies * bench->size * 1000 / 1024 / load_us) : 0;
    ESP_LOGD(TAG, "margin: idle, %u drops of the FIFO in %u frames, the longest %u looks; loaded, %u drops in %u frames, the longest %u looks",
             (unsigned)idle.drops, (unsigned)DGX_DSI_BENCH_IDLE_FRAMES, (unsigned)idle.longest, (unsigned)load.drops, (unsigned)*frames,
             (unsigned)load.longest);
}
#endif

/* `value` kept between `from` and `to` */
static inline uint32_t dgx_dsi_bench_within(int64_t value, uint32_t from, uint32_t to)
{
    return value < (int64_t)from ? from : value > (int64_t)to ? to : (uint32_t)value;
}

/* the pictures of the bench, in memory of the kind the frame buffer is in */
static esp_err_t dgx_dsi_bench_open(dgx_dsi_bus_t *bus, dgx_dsi_bench_t *bench, const char *who)
{
    if (!bus->panel || !bus->started) {
        ESP_LOGE(TAG, "%s before dgx_dsi_video_start", who);
        return ESP_ERR_INVALID_STATE;
    }
    *bench              = (dgx_dsi_bench_t){.bus = bus, .width = bus->area.fb_width, .bytes = bus->area.pixel_bytes};
    bench->pitch        = (size_t)bench->width * bench->bytes;
    bench->size         = (bench->pitch * DGX_DSI_BENCH_ROWS + DGX_DSI_BENCH_ALIGN - 1u) & ~(size_t)(DGX_DSI_BENCH_ALIGN - 1u);
    const uint32_t caps = esp_ptr_external_ram(bus->frame[0]) ? MALLOC_CAP_SPIRAM : MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA;
    bench->from         = (uint8_t *)heap_caps_aligned_alloc(DGX_DSI_BENCH_ALIGN, bench->size, caps);
    bench->to           = (uint8_t *)heap_caps_aligned_alloc(DGX_DSI_BENCH_ALIGN, bench->size, caps);
    bench->pixels       = (uint8_t *)heap_caps_malloc(DGX_DSI_BUFFER_LEN, MALLOC_CAP_INTERNAL);
    if (!bench->from || !bench->to || !bench->pixels) {
        ESP_LOGE(TAG, "%s: no memory", who);
        heap_caps_free(bench->from);
        heap_caps_free(bench->to);
        heap_caps_free(bench->pixels);
        return ESP_ERR_NO_MEM;
    }
    /* what a finished picture still lacks is not copied in the middle of the measuring */
    dgx_dsi_late_idle(bus);
    memset(bench->from, 0x5a, bench->size);
    memset(bench->to, 0, bench->size);
    memset(bench->pixels, 0xa5, DGX_DSI_BUFFER_LEN);
    dgx_fb_area_init(&bench->area, bench->to, (uint16_t)bench->width, DGX_DSI_BENCH_ROWS, (uint8_t)bench->bytes, bus->area.swap_rb);
    return ESP_OK;
}

static void dgx_dsi_bench_close(dgx_dsi_bench_t *bench)
{
    heap_caps_free(bench->from);
    heap_caps_free(bench->to);
    heap_caps_free(bench->pixels);
}

/*
 * Through the window and out of the cache: what the processor puts through
 * a window in a millisecond, and what the cache brings out in one, both in
 * KB and less a quarter, to be on the safe side. Returns how long the whole
 * picture took through the window: the copy wants it.
 */
static uint32_t dgx_dsi_bench_window_numbers(dgx_dsi_bench_t *bench, dgx_dsi_tuning_t *tuning)
{
    const uint32_t bytes = bench->bytes, wide = bench->width, all = DGX_DSI_BENCH_ROWS;
    /* through the window: the whole picture, more than the cache keeps to itself */
    const uint32_t window_us = dgx_dsi_bench_time(bench, dgx_dsi_bench_window, wide, all, true);
    tuning->window_kb_a_ms   = (uint16_t)dgx_dsi_bench_within((int64_t)wide * all * bytes * 750 / 1024 / window_us, 1, 65535);
    /* out of the cache: as much as it surely holds */
    const uint32_t picture_bytes = wide * all * bytes;
    const uint32_t in_cache      = 32u * 1024u < picture_bytes ? 32u * 1024u : picture_bytes;
    const uint32_t out_us        = dgx_dsi_bench_time(bench, dgx_dsi_bench_bring_out, in_cache / bytes, 1, true);
    tuning->out_kb_a_ms          = (uint16_t)dgx_dsi_bench_within((int64_t)in_cache * 750 / 1024 / out_us, 1, 65535);
    ESP_LOGD(TAG, "bench: a window of %ux%u in %u us, %u KB out of the cache in %u us", (unsigned)wide, (unsigned)all, (unsigned)window_us,
             (unsigned)(in_cache / 1024u), (unsigned)out_us);
    return window_us;
}

#if DGX_DSI_DMA2D
/*
 * The copy: from what size a rectangle goes to the 2D DMA rather than the
 * processor (copy_row_px, copy_from), from what size rows of a program go
 * to it rather than through the window (rows_from), how fast it copies
 * (dma_kb_a_ms) and how long it takes to start (dma_start_us). Then the
 * margin of the PSRAM under it (fifo_drops).
 */
static void dgx_dsi_bench_copy_numbers(dgx_dsi_bench_t *bench, dgx_dsi_tuning_t *tuning, uint32_t window_us)
{
    const uint32_t bytes = bench->bytes, wide = bench->width, all = DGX_DSI_BENCH_ROWS;
    const uint32_t half = wide / 2u, narrow = wide < 32u ? wide : 32u;

    /* the processor: many short rows and a few long ones tell a row from a byte */
    const uint32_t cpu_tall_us = dgx_dsi_bench_time(bench, dgx_dsi_bench_copy, narrow, all, false);
    const uint32_t cpu_flat_us = dgx_dsi_bench_time(bench, dgx_dsi_bench_copy, half, 16, false);
    int64_t        cpu_row_cost, cpu_byte_cost; /* in 1/65536 us */
    dgx_dsi_bench_costs(cpu_tall_us, all, narrow * all * bytes, cpu_flat_us, 16, half * 16u * bytes, &cpu_row_cost, &cpu_byte_cost);
    /* a byte through the window, in 1/65536 us */
    const int64_t window_byte_cost = ((int64_t)window_us << 16) / (wide * all * bytes);

    /* the 2D DMA: a small one tells what asking it costs, two large ones what a byte does */
    const uint32_t dma_small_us   = dgx_dsi_bench_time(bench, dgx_dsi_bench_dma, narrow, 8, false);
    const uint32_t dma_quarter_us = dgx_dsi_bench_time(bench, dgx_dsi_bench_dma, wide, all / 4u, false);
    const uint32_t dma_full_us    = dgx_dsi_bench_time(bench, dgx_dsi_bench_dma, wide, all, false);
    ESP_LOGD(TAG, "bench: the processor copies %ux%u in %u us, %ux%u in %u us; the 2D DMA %ux8 in %u us, %ux%u in %u us, %ux%u in %u us",
             (unsigned)narrow, (unsigned)all, (unsigned)cpu_tall_us, (unsigned)half, 16u, (unsigned)cpu_flat_us, (unsigned)narrow, (unsigned)dma_small_us,
             (unsigned)wide, (unsigned)(all / 4u), (unsigned)dma_quarter_us, (unsigned)wide, (unsigned)all, (unsigned)dma_full_us);
    if (dma_small_us && dma_quarter_us && dma_full_us > dma_quarter_us) {
        /* a byte by the DMA, in 1/65536 us, from the difference of the two large ones */
        const int64_t dma_byte_cost = ((int64_t)(dma_full_us - dma_quarter_us) << 16) / (wide * (all - all / 4u) * bytes);
        /* asking the DMA, in us: the small one less its bytes */
        int64_t asked_us = (int64_t)dma_small_us - ((dma_byte_cost * narrow * 8u * bytes) >> 16);
        if (asked_us < 1) asked_us = 1;
        tuning->dma_kb_a_ms  = (uint16_t)dgx_dsi_bench_within((int64_t)wide * all * bytes * 1000 / 1024 / dma_full_us, 1, 65535);
        tuning->dma_start_us = (uint16_t)dgx_dsi_bench_within(2 * asked_us, 100, 19999);
        /*
         * The processor takes rows * cpu_row_cost + pixels * bytes *
         * cpu_byte_cost, the DMA asked_us + pixels * bytes * dma_byte_cost.
         * So the DMA is the faster one from rows * (width + cpu_row_cost /
         * gain) = asked_us / gain on, where gain is what a pixel costs the
         * processor more than the DMA. A fifth is added: near the boundary
         * neither is much faster. At 24 bits it is doubled: there the piece
         * is copied when the picture is finished and the batch waits for
         * it, and what was drawn a moment ago is still in the cache, where
         * the processor reads it four times as fast as measured here. At
         * 16 bits a piece for the DMA is left for later, and the batch does
         * not wait.
         */
        const int64_t gain = (cpu_byte_cost - dma_byte_cost) * bytes;
        if (gain > 0) {
            const int64_t room_fifths = bytes == 2u ? 6 : 10;
            tuning->copy_row_px       = (uint16_t)dgx_dsi_bench_within(cpu_row_cost / gain, 0, 65535);
            tuning->copy_from         = dgx_dsi_bench_within((asked_us << 16) * room_fifths / 5 / gain, 1, UINT32_MAX);
        } else {
            tuning->copy_from = UINT32_MAX; /* the processor is as fast: nothing goes to the DMA */
        }
        /*
         * Rows of a program: the window against the DMA, with more room,
         * 1.6: what comes through a window stays in the cache, to be drawn
         * over.
         */
        if (window_byte_cost > dma_byte_cost) {
            tuning->rows_from = dgx_dsi_bench_within((asked_us << 16) * 8 / 5 / (window_byte_cost - dma_byte_cost), 1, UINT32_MAX);
        } else {
            tuning->rows_from = UINT32_MAX;
        }
    }

    uint32_t drops, frames, kb_a_ms;
    dgx_dsi_bench_margin(bench, &drops, &frames, &kb_a_ms);
    tuning->fifo_drops = (uint16_t)dgx_dsi_bench_within(frames ? drops / frames : 0, 0, DGX_DSI_NOT_MEASURED - 1u);
    ESP_LOGD(TAG, "bench: while the 2D DMA copies (%u KB/ms) the display runs short of data %u times a frame", (unsigned)kb_a_ms,
             (unsigned)tuning->fifo_drops);
}
#endif

#if DGX_DSI_PPA_FILL
/*
 * The fill: from what size a rectangle goes to the accelerator rather than
 * the processor. The rule is rows + bytes / fill_div >= fill_from, and
 * before it a cheap sieve, width + height >= fill_sum.
 */
static void dgx_dsi_bench_fill_numbers(dgx_dsi_bench_t *bench, dgx_dsi_tuning_t *tuning)
{
    const uint32_t bytes = bench->bytes, wide = bench->width, all = DGX_DSI_BENCH_ROWS;
    const uint32_t half = wide / 2u, narrow = (wide < 32u ? wide : 32u) / 2u;

    /* the processor: a tall rectangle and a flat one */
    const uint32_t cpu_tall_us = dgx_dsi_bench_time(bench, dgx_dsi_bench_fill, narrow, all, false);
    const uint32_t cpu_flat_us = dgx_dsi_bench_time(bench, dgx_dsi_bench_fill, half, 16, false);
    int64_t        cpu_row_cost, cpu_byte_cost; /* in 1/65536 us */
    dgx_dsi_bench_costs(cpu_tall_us, all, narrow * all * bytes, cpu_flat_us, 16, half * 16u * bytes, &cpu_row_cost, &cpu_byte_cost);

    /* the accelerator: a small one, then a tall one and a wide one less the small one */
    const uint32_t ppa_small_us = dgx_dsi_bench_time(bench, dgx_dsi_bench_ppa, narrow, 16, false);
    const uint32_t ppa_tall_us  = dgx_dsi_bench_time(bench, dgx_dsi_bench_ppa, narrow, all, false);
    const uint32_t ppa_wide_us  = dgx_dsi_bench_time(bench, dgx_dsi_bench_ppa, wide, all / 2u, false);
    ESP_LOGD(TAG, "bench: the processor fills %ux%u in %u us, %ux%u in %u us; the accelerator %ux16 in %u us, %ux%u in %u us, %ux%u in %u us",
             (unsigned)narrow, (unsigned)all, (unsigned)cpu_tall_us, (unsigned)half, 16u, (unsigned)cpu_flat_us, (unsigned)narrow, (unsigned)ppa_small_us,
             (unsigned)narrow, (unsigned)all, (unsigned)ppa_tall_us, (unsigned)wide, (unsigned)(all / 2u), (unsigned)ppa_wide_us);
    if (!ppa_small_us || !ppa_tall_us || !ppa_wide_us) return;

    /* what the accelerator takes beyond the small one: a row and a byte, in 1/65536 us */
    int64_t ppa_row_cost, ppa_byte_cost;
    dgx_dsi_bench_costs(ppa_tall_us > ppa_small_us ? ppa_tall_us - ppa_small_us : 0, all - 16u, narrow * (all - 16u) * bytes,
                        ppa_wide_us > ppa_small_us ? ppa_wide_us - ppa_small_us : 0, all / 2u - 16u, (wide * (all / 2u) - narrow * 16u) * bytes,
                        &ppa_row_cost, &ppa_byte_cost);
    /* asking the accelerator, in us: the small one less its rows and bytes */
    int64_t asked_us = (int64_t)ppa_small_us - ((ppa_row_cost * 16 + ppa_byte_cost * (narrow * 16u * bytes)) >> 16);
    if (asked_us < 1) asked_us = 1;
    /*
     * As with the copy: the accelerator is the faster one from rows + bytes
     * / (row_gain / byte_gain) = asked_us / row_gain on. Two and a half
     * times that is taken: what the accelerator has filled is not in the
     * cache, and what is drawn over it next has to fetch it.
     */
    int64_t       row_gain  = cpu_row_cost - ppa_row_cost;
    const int64_t byte_gain = cpu_byte_cost - ppa_byte_cost;
    if (row_gain < 3277) row_gain = 3277; /* a twentieth of a microsecond: the sum has a row in it all the same */
    if (byte_gain <= 0) {
        tuning->fill_from = tuning->fill_sum = 65535; /* the processor is as fast: nothing goes to the accelerator */
        return;
    }
    tuning->fill_div  = (uint16_t)dgx_dsi_bench_within(row_gain / byte_gain, 1, 65535);
    tuning->fill_from = (uint16_t)dgx_dsi_bench_within((asked_us << 16) * 5 / 2 / row_gain, 1, 65535);
    /*
     * The sieve: the least width and height together of a rectangle that
     * passes the rule, whichever of them runs along the rows.
     */
    uint32_t sum = 65535;
    for (uint32_t rows = 1; rows < sum && rows < tuning->fill_from; ++rows) {
        const uint64_t other = ((uint64_t)(tuning->fill_from - rows) * tuning->fill_div + rows * bytes - 1u) / (rows * bytes);
        if (rows + other < sum) sum = (uint32_t)(rows + other);
    }
    if (tuning->fill_from < sum) sum = tuning->fill_from; /* rows alone pass: a strip one pixel wide */
    tuning->fill_sum = (uint16_t)sum;
}
#endif

esp_err_t dgx_dsi_bench(dgx_bus_protocols_t *_bus, dgx_dsi_tuning_t *tuning)
{
    dgx_dsi_bus_t  *bus = (dgx_dsi_bus_t *)_bus;
    dgx_dsi_bench_t bench;
    const esp_err_t ret = dgx_dsi_bench_open(bus, &bench, "dgx_dsi_bench");
    if (ret != ESP_OK) return ret;
    *tuning                  = bus->tuning;
    const uint32_t window_us = dgx_dsi_bench_window_numbers(&bench, tuning);
#if DGX_DSI_DMA2D
    if (bus->dma_pool) dgx_dsi_bench_copy_numbers(&bench, tuning, window_us);
#else
    (void)window_us;
#endif
#if DGX_DSI_PPA_FILL
    if (bus->filler) dgx_dsi_bench_fill_numbers(&bench, tuning);
#endif
    dgx_dsi_bench_close(&bench);
    /* what the numbers say about the board, for the developer: a warning when there is little margin */
    char text[400];
    dgx_dsi_tuning_text(tuning, text, sizeof(text));
    if (dgx_dsi_margin_short(tuning) || dgx_dsi_lanes_full(tuning)) {
        ESP_LOGW(TAG, "%s", text);
    } else {
        ESP_LOGI(TAG, "%s", text);
    }
    return ESP_OK;
}

/*
 * dgx_dsi_advise() and dgx_dsi_tuning_text(): the limits were found on a
 * JC8012P4A1C (800x1280, chip revision 3.2, IDF 6.0.1) by eye. At 16 bits
 * the test of the bench gave 28 to 33 drops a frame with PSRAM at 200 MHz,
 * where a moving picture with one frame buffer flashed and with two did not,
 * and 8 to 11 at 250 MHz, where it did not flash. At 24 bits the pixels took
 * 96% of the lanes, and the display flashed now and then with nothing drawn.
 */
#define DGX_DSI_ADVISE_DROPS         15u
#define DGX_DSI_ADVISE_LANES_PERCENT 85u

/* the display ran short of data under the 2D DMA more often than one frame buffer bears */
static inline bool dgx_dsi_margin_short(const dgx_dsi_tuning_t *tuning)
{
    return tuning->fifo_drops != DGX_DSI_NOT_MEASURED && tuning->fifo_drops > DGX_DSI_ADVISE_DROPS;
}

/* the pixels take so much of the lanes that the display may run short with nothing drawn */
static inline bool dgx_dsi_lanes_full(const dgx_dsi_tuning_t *tuning)
{
    return tuning->lanes_percent > DGX_DSI_ADVISE_LANES_PERCENT;
}

uint8_t dgx_dsi_advise(const dgx_dsi_tuning_t *tuning)
{
    return dgx_dsi_margin_short(tuning) ? DGX_DSI_ADVISE_TWO_FRAMES : 0;
}

/* append to a text that may be cut: `*at` and `*left` move on, `*length` counts the whole */
static void dgx_dsi_text_add(char **at, size_t *left, int *length, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    const int n = vsnprintf(*at, *left, format, args);
    va_end(args);
    if (n < 0) return;
    *length += n;
    const size_t taken = (size_t)n < *left ? (size_t)n : (*left ? *left - 1u : 0u);
    *at += taken;
    *left -= taken;
}

int dgx_dsi_tuning_text(const dgx_dsi_tuning_t *tuning, char *text, size_t size)
{
    char  *at     = text;
    size_t left   = size;
    int    length = 0;
    if (size) text[0] = 0;
    if (tuning->psram_mhz) {
        dgx_dsi_text_add(&at, &left, &length, "PSRAM at %u MHz", (unsigned)tuning->psram_mhz);
    } else {
        dgx_dsi_text_add(&at, &left, &length, "No PSRAM");
    }
    if (tuning->chip_revision) {
        dgx_dsi_text_add(&at, &left, &length, ", chip revision v%u.%u", (unsigned)(tuning->chip_revision / 100u), (unsigned)(tuning->chip_revision % 100u));
    }
    dgx_dsi_text_add(&at, &left, &length, ". ");
    if (tuning->fifo_drops == DGX_DSI_NOT_MEASURED) {
        dgx_dsi_text_add(&at, &left, &length, "The margin of the PSRAM was not measured. ");
    } else {
        dgx_dsi_text_add(&at, &left, &length, "Under the 2D DMA the display ran short of data %u times a frame: ", (unsigned)tuning->fifo_drops);
        if (dgx_dsi_margin_short(tuning)) {
            dgx_dsi_text_add(&at, &left, &length,
                             "with one frame buffer heavy drawing leaves it short, and the screen flashes for a frame. Two frame buffers "
                             "(DgxDsiTwoFrames) mend that, as may a faster PSRAM clock (CONFIG_SPIRAM_SPEED) if the chip has one. ");
        } else {
            dgx_dsi_text_add(&at, &left, &length, "margin enough. ");
        }
    }
    if (tuning->lanes_percent) {
        dgx_dsi_text_add(&at, &left, &length, "The pixels take %u%% of what the DSI lanes carry", (unsigned)tuning->lanes_percent);
        if (dgx_dsi_lanes_full(tuning)) {
            dgx_dsi_text_add(&at, &left, &length,
                             ": too much, the display may run short with nothing drawn. Fewer bits a pixel, or more lanes, or a faster lane rate.");
        } else {
            dgx_dsi_text_add(&at, &left, &length, ".");
        }
    }
    return length;
}


/*
 * Drawing functions of a screen on this bus. The pixels are memory at hand,
 * so a pixel and a rectangle go straight into it, past the window a display
 * behind a bus is drawn through; lines, circles and the rest are made of
 * these two.
 */

static inline dgx_dsi_bus_t *dgx_dsi_bus_of(dgx_screen_t *scr)
{
    return (dgx_dsi_bus_t *)((dgx_screen_with_bus_t *)scr)->bus;
}

/* a pixel inside the clip the long way: with two frame buffers, or into a frame buffer that is not plain 16 bits */
static __attribute__((noinline)) void dgx_dsi_set_pixel_any(dgx_screen_t *scr, int x, int y, uint32_t color)
{
    dgx_dsi_bus_t *bus = dgx_dsi_bus_of(scr);
    if (bus->frames == 2) {
        uint16_t px = (uint16_t)x, py = (uint16_t)y;
        dgx_dsi_draw_ready(bus);
        if (bus->window_open) dgx_dsi_window_close(bus);
        if (bus->turned) dgx_fb_area_point_to_panel(&bus->area, x, y, &px, &py);
        if (dgx_dsi_late_busy(bus)) dgx_dsi_late_clear(bus, px, py, px, py);
        dgx_fb_tiles_pixel(&bus->tiles, bus->area.fb, dgx_dsi_other(bus), px, py);
    }
    dgx_fb_area_set_pixel(&bus->area, (uint16_t)x, (uint16_t)y, color);
    dgx_dsi_written(bus);
    dgx_screen_touch_inside(scr, x, x, y, y);
}

/* a pixel has filled the cache: what was written is brought out, then the screen is told of the pixel */
static __attribute__((noinline)) void dgx_dsi_pixel_shown(dgx_screen_t *scr, int x, int y)
{
    dgx_dsi_written(dgx_dsi_bus_of(scr));
    dgx_screen_touch_inside(scr, x, x, y, y);
}

static void dgx_dsi_scr_set_pixel(dgx_screen_t *scr, int x, int y, uint32_t color)
{
    if (!dgx_clip_has(scr, x, y)) return;
    dgx_dsi_bus_t *bus = dgx_dsi_bus_of(scr);
    /*
     * One frame buffer of 16 bits as the panel takes them is the usual one,
     * and its pixel is set here in place. Whatever else there is to do is
     * called last of all, so that this function keeps no registers over a
     * call: with the two frame buffers handled here it saved eleven and
     * restored them for every pixel, and a pixel went through three more
     * functions of the frame buffer.
     */
    if (bus->frames != 1 || !bus->area.plain_16) {
        dgx_dsi_set_pixel_any(scr, x, y, color);
        return;
    }
    dgx_fb_area_set_pixel_16(&bus->area, (uint32_t)x, (uint32_t)y, color);
    if (bus->area.dirty_weight > DGX_DSI_SHOW_WEIGHT) {
        dgx_dsi_pixel_shown(scr, x, y);
        return;
    }
    dgx_screen_touch_inside(scr, x, x, y, y);
}

static uint32_t dgx_dsi_scr_get_pixel(dgx_screen_t *scr, int x, int y)
{
    if (x < 0 || x >= scr->width || y < 0 || y >= scr->height) return 0;
    dgx_dsi_bus_t *bus = dgx_dsi_bus_of(scr);
    if (bus->frames == 2) {
        uint16_t px = (uint16_t)x, py = (uint16_t)y;
        if (bus->window_open) dgx_dsi_window_close(bus);
        if (bus->turned) dgx_fb_area_point_to_panel(&bus->area, x, y, &px, &py);
        /* a finished picture may still lack a piece left for later: it is brought as anything lacked is */
        dgx_fb_tiles_pixel_read(&bus->tiles, bus->area.fb, dgx_dsi_other(bus), px, py);
        if (bus->flip.told) dgx_dsi_read_out(bus);
    }
    return dgx_fb_area_get_pixel(&bus->area, (uint16_t)x, (uint16_t)y);
}

static void dgx_dsi_scr_fill_rectangle(dgx_screen_t *scr, int x, int y, int w, int h, uint32_t color)
{
    if (w < 0) {
        x += w;
        w = -w;
    }
    const int cl = dgx_clip_left(scr), cr = dgx_clip_right(scr), ct = dgx_clip_top(scr), cb = dgx_clip_bottom(scr);
    if (x < cl) {
        w -= cl - x;
        x = cl;
    }
    if (x + w > cr) w = cr - x;
    if (h < 0) {
        y += h;
        h = -h;
    }
    if (y < ct) {
        h -= ct - y;
        y = ct;
    }
    if (y + h > cb) h = cb - y;
    if (w <= 0 || h <= 0) return;
    dgx_dsi_bus_t *bus = dgx_dsi_bus_of(scr);
    if (bus->frames == 2) {
        dgx_dsi_draw_ready(bus);
        if (dgx_dsi_late_busy(bus)) {
            uint16_t x0, y0, x1, y1;
            dgx_fb_area_to_panel(&bus->area, x, x + w - 1, y, y + h - 1, &x0, &y0, &x1, &y1);
            dgx_dsi_late_clear(bus, x0, y0, x1, y1);
        }
        dgx_dsi_tiles_ready(bus, x, x + w - 1, y, y + h - 1, true, true);
    }
#if DGX_DSI_PPA_FILL
    /*
     * Most rectangles are the short runs figures and letters are made of:
     * they are told apart by one sum, for no rectangle the accelerator takes
     * has less than 64 in it. Then the rows the rectangle takes on the
     * panel, its width when the axes are swapped, and its bytes.
     */
    if (w + h >= bus->tuning.fill_sum && bus->filler) {
        const uint32_t panel_rows = bus->area.swap_xy ? w : h, panel_columns = bus->area.swap_xy ? h : w;
        const uint32_t bytes      = (uint32_t)w * h * bus->area.pixel_bytes;
        /*
         * A rectangle narrower on the panel than a line of the cache, as a
         * row of a figure is on a screen turned on the panel, costs the
         * accelerator as much as a large one. Next to the one filled before,
         * as the rows of a figure follow each other, it falls into lines of
         * the cache the processor holds already, and the processor fills it
         * faster. How wide it is on the panel its size tells; where it lies
         * there is asked only of a narrow one, so that the rows of a figure
         * on a screen that is not turned do not pay for the question.
         *
         * That holds while the cache holds the rows of a column. A narrow
         * rectangle of more rows than that finds none of its lines there:
         * each of its pixels loads a line and has another written out, a
         * microsecond a pixel, and the accelerator is the faster from the
         * first such row on, whatever the size.
         */
        bool next = false, too_long = false;
        if (panel_columns * bus->area.pixel_bytes < DGX_DSI_CACHE_LINE && panel_rows <= bus->column_rows) {
            uint16_t x0, y0, x1, y1;
            dgx_fb_area_to_panel(&bus->area, x, x + w - 1, y, y + h - 1, &x0, &y0, &x1, &y1);
            next             = x0 <= bus->narrow_to + 1u && x1 + 1u >= bus->narrow_from;
            bus->narrow_from = x0;
            bus->narrow_to   = x1;
        } else {
            too_long         = panel_columns * bus->area.pixel_bytes < DGX_DSI_CACHE_LINE;
            bus->narrow_from = UINT16_MAX;
            bus->narrow_to   = 0;
        }
        if (!next && (too_long || panel_rows + bytes / bus->tuning.fill_div >= bus->tuning.fill_from) &&
            dgx_dsi_ppa_fill_screen(bus, x, y, w, h, color)) {
            bus->rows_written = true;
            dgx_screen_touch_inside(scr, x, x + w - 1, y, y + h - 1);
            return;
        }
    }
#endif
    dgx_fb_area_fill(&bus->area, (uint16_t)x, (uint16_t)y, (uint16_t)w, (uint16_t)h, color);
    dgx_dsi_written(bus);
    dgx_screen_touch_inside(scr, x, x + w - 1, y, y + h - 1);
}

/*
 * A rectangle of the screen moved to another place of it, for dgx_scroll():
 * the rows of the frame buffer are moved, each at once. With two frame
 * buffers the one drawing goes into gets what it lacks first, where the
 * picture is taken from and where it goes.
 */
static bool dgx_dsi_move(struct dgx_bus_protocols_t *_bus, uint16_t left, uint16_t top, uint16_t width, uint16_t height, uint16_t to_left,
                         uint16_t to_top)
{
    dgx_dsi_bus_t *bus = (dgx_dsi_bus_t *)_bus;
    if (!bus->area.fb || !width || !height) return false;
    if (bus->frames == 2) {
        /* the rectangle that holds both where the picture is and where it goes */
        const int x0 = left < to_left ? left : to_left;
        const int x1 = (left < to_left ? to_left : left) + width - 1;
        const int y0 = top < to_top ? top : to_top;
        const int y1 = (top < to_top ? to_top : top) + height - 1;
        dgx_dsi_draw_ready(bus);
        if (dgx_dsi_late_busy(bus)) {
            uint16_t px0, py0, px1, py1;
            dgx_fb_area_to_panel(&bus->area, x0, x1, y0, y1, &px0, &py0, &px1, &py1);
            dgx_dsi_late_clear(bus, px0, py0, px1, py1);
        }
        dgx_dsi_tiles_ready(bus, x0, x1, y0, y1, false, true);
    }
#if DGX_DSI_DMA2D
    if (bus->dma_pool) {
        uint16_t fx, fy, tx, ty, x1, y1;
        dgx_fb_area_to_panel(&bus->area, left, left + width - 1, top, top + height - 1, &fx, &fy, &x1, &y1);
        dgx_fb_area_to_panel(&bus->area, to_left, to_left + width - 1, to_top, to_top + height - 1, &tx, &ty, &x1, &y1);
        if (dgx_dsi_dma_move(bus, fx, fy, tx, ty, (uint32_t)x1 - tx + 1u, (uint32_t)y1 - ty + 1u)) return true;
    }
#endif
    dgx_fb_area_move(&bus->area, left, top, width, height, to_left, to_top);
    dgx_dsi_written(bus);
    return true;
}

/*
 * A picture sent by bands into one frame buffer, see dgx_bands_scanned_t: a
 * piece is copied once the scan has left its rows. Where the scan is, is
 * told by the time since the end of the last frame. The display reads the
 * first rows of a frame as soon as the one before has ended, `scan_lead` of
 * them, and every other one that many rows before it is shown.
 *
 * The 2D DMA and the accelerator copy past the processor, so a task of the
 * bus waits for the scan and for the copy, and the program draws the next
 * piece meanwhile. The pieces come to it one behind another; while any is
 * there nothing else uses the bus.
 */

/* what starting a copy takes, by the 2D DMA or the accelerator; and a pixel on top of it before one has been copied, a little more than on a turned screen */
#define DGX_DSI_BANDS_COPY_US 45u
#define DGX_DSI_BANDS_COPY_PS 20000u
/*
 * A piece lies in internal memory, 16 rows of it at most. The processor is
 * the faster only while it is small: on an ESP32-P4 at 400 MHz with the PSRAM
 * at 250 MHz 480x16 pixels of 16 bits take it 264 us and the 2D DMA 88, and
 * 200x16 on a turned screen 167 us and the accelerator 113.
 */
#define DGX_DSI_BANDS_DMA_FROM  2048u /* bytes */
#define DGX_DSI_BANDS_TURN_FROM 1600u /* pixels */
/* a wait shorter than this is not worth a timer */
#define DGX_DSI_BANDS_SPIN_US 60

/* the task sleeps but for starting a copy, or making a small one: it goes before the program, and after what the system does in time */
#define DGX_DSI_BANDS_PRIORITY (configMAX_PRIORITIES - 5)
#define DGX_DSI_BANDS_STACK    4096

typedef struct {
    dgx_band_t piece;
    uint8_t   *pixels; /* NULL: there will be no more, and the task ends */
    int64_t    at_us;
    uint32_t   took_us;
} dgx_dsi_piece_t;

struct dgx_dsi_bands_t {
    dgx_dsi_bus_t     *bus;
    esp_timer_handle_t timer; /* ends a wait for the scan to leave the rows of a piece, */
    SemaphoreHandle_t  time;  /* and gives this */
    dgx_dsi_piece_t    piece[DGX_BANDS_BUFFERS]; /* in turn */
    SemaphoreHandle_t  handed, copied;           /* a count of them each, from the program to the task and back */
    int                put, told;                /* the next one to hand over, and to tell of */
};

static int64_t dgx_dsi_bands_now(void *context)
{
    return esp_timer_get_time();
}

static bool dgx_dsi_bands_scan(void *context, dgx_bands_scan_t *scan)
{
    const dgx_dsi_bus_t *bus    = (const dgx_dsi_bus_t *)context;
    const uint32_t       period = (bus->frame_us_256 + 128u) >> 8;
    int64_t              ended;
    if (!period || !dgx_dsi_frame_ended((dgx_bus_protocols_t *)&bus->protocols, &ended)) return false;
    const uint32_t blank = (uint32_t)bus->lines_total - bus->area.fb_height, lead = bus->tuning.scan_lead;
    *scan = (dgx_bands_scan_t){
        .at_us     = ended - (int64_t)(blank - bus->lines_before) * period / bus->lines_total, /* the last row was read then */
        .period_us = (int32_t)period,
        .pause_us  = (int32_t)((uint64_t)blank * period / bus->lines_total),
        .margin_us = (int32_t)(lead * period / bus->lines_total + bus->tuning.scan_room_us),
        .pause_row = (int)lead,
        .reversed  = bus->area.mirror_y,
    };
    return true;
}

static bool dgx_dsi_bands_across(void *context)
{
    return ((const dgx_dsi_bus_t *)context)->area.swap_xy;
}

static void dgx_dsi_bands_timer(void *context)
{
    xSemaphoreGive(((dgx_dsi_bands_t *)context)->time);
}

static void dgx_dsi_bands_left(void *context, const dgx_band_t *piece, int64_t at_us)
{
    dgx_dsi_bands_t *bands = ((dgx_dsi_bus_t *)context)->bands;
    const int64_t    wait  = at_us - esp_timer_get_time();
    if (wait > DGX_DSI_BANDS_SPIN_US) {
        xSemaphoreTake(bands->time, 0);
        if (esp_timer_start_once(bands->timer, (uint64_t)wait) == ESP_OK) xSemaphoreTake(bands->time, portMAX_DELAY);
    }
    while (esp_timer_get_time() < at_us) {
    }
}

/* the 2D DMA takes what is not small, on a turned screen the accelerator; the rest goes through the cache and is brought out of it at once */
static void dgx_dsi_bands_put(void *context, const dgx_band_t *piece, uint8_t *pixels)
{
    dgx_dsi_bus_t  *bus   = (dgx_dsi_bus_t *)context;
    dgx_fb_area_t  *area  = &bus->area;
    const uint32_t  bytes = area->pixel_bytes, pitch = (uint32_t)area->fb_width * bytes;
    const uint16_t  x = (uint16_t)piece->x, y = (uint16_t)piece->y, w = (uint16_t)piece->w, h = (uint16_t)piece->h;
    bus->rows_written = true;
#if DGX_DSI_DMA2D
    if (bus->dma_pool && !bus->turned && (uint32_t)w * h * bytes >= DGX_DSI_BANDS_DMA_FROM &&
        dgx_dsi_dma(bus, pixels, w, 0, area->fb + (size_t)y * pitch, x, w, h, true, false))
        return;
#endif
    uint16_t x0, y0, x1, y1;
    dgx_fb_area_to_panel(area, x, x + w - 1, y, y + h - 1, &x0, &y0, &x1, &y1);
#if DGX_DSI_DMA2D && DGX_DSI_PPA_MIX
    if (bus->turner && bus->turned && !bus->encrypted && (uint32_t)w * h >= DGX_DSI_BANDS_TURN_FROM) {
        const dgx_bus_indexed_t picture = {.pixels = pixels, .pitch = w * bytes, .width = w, .height = h, .bytes = (uint8_t)bytes, .scale = 1};
        dgx_fb_area_block_t     block;
        dgx_fb_area_picture_block(area, x, y, w, h, &picture, 0, (uint16_t)(y1 - y0 + 1u), &block);
        if (dgx_dsi_ppa_turn(bus, &picture, &block, area->fb, area->fb_width, area->fb_height, x0, y0, false, true)) return;
    }
#endif
    dgx_fb_area_put_rows(area, x, y, w, h, pixels, w * bytes);
    dgx_dsi_bring_out(area->fb + (size_t)y0 * pitch + x0 * bytes, (size_t)(y1 - y0) * pitch + (x1 - x0 + 1u) * bytes);
}

static void dgx_dsi_bands_task(void *context)
{
    dgx_dsi_bands_t *bands = (dgx_dsi_bands_t *)context;
    for (int next = 0;; next = (next + 1) % DGX_BANDS_BUFFERS) {
        xSemaphoreTake(bands->handed, portMAX_DELAY);
        dgx_dsi_piece_t *piece = &bands->piece[next];
        if (!piece->pixels) break;
        dgx_dsi_bands_left(bands->bus, &piece->piece, piece->at_us);
        const int64_t from = esp_timer_get_time();
        dgx_dsi_bands_put(bands->bus, &piece->piece, piece->pixels);
        piece->took_us = (uint32_t)(esp_timer_get_time() - from);
        xSemaphoreGive(bands->copied);
    }
    xSemaphoreGive(bands->copied);
    vTaskDelete(NULL);
}

static void dgx_dsi_bands_hand(void *context, const dgx_band_t *piece, uint8_t *pixels, int64_t at_us)
{
    dgx_dsi_bands_t *bands   = ((dgx_dsi_bus_t *)context)->bands;
    bands->piece[bands->put] = (dgx_dsi_piece_t){.piece = *piece, .pixels = pixels, .at_us = at_us};
    bands->put               = (bands->put + 1) % DGX_BANDS_BUFFERS;
    xSemaphoreGive(bands->handed);
}

static uint32_t dgx_dsi_bands_copied(void *context)
{
    dgx_dsi_bands_t *bands = ((dgx_dsi_bus_t *)context)->bands;
    xSemaphoreTake(bands->copied, portMAX_DELAY);
    const uint32_t took_us = bands->piece[bands->told].took_us;
    bands->told            = (bands->told + 1) % DGX_BANDS_BUFFERS;
    return took_us;
}

/* what there is of it: the task, which is made last, is there with all of the rest */
static void dgx_dsi_bands_drop(dgx_dsi_bands_t *bands)
{
    if (bands->timer) esp_timer_delete(bands->timer);
    if (bands->time) vSemaphoreDelete(bands->time);
    if (bands->handed) vSemaphoreDelete(bands->handed);
    if (bands->copied) vSemaphoreDelete(bands->copied);
    free(bands);
}

/* no piece is on its way: whoever sent them has waited for the last one */
static void dgx_dsi_bands_free(dgx_dsi_bands_t *bands)
{
    if (!bands) return;
    dgx_dsi_bands_hand(bands->bus, &(dgx_band_t){0}, NULL, 0);
    xSemaphoreTake(bands->copied, portMAX_DELAY);
    dgx_dsi_bands_drop(bands);
}

static dgx_dsi_bands_t *dgx_dsi_bands_new(dgx_dsi_bus_t *bus)
{
    dgx_dsi_bands_t *bands = (dgx_dsi_bands_t *)calloc(1, sizeof(dgx_dsi_bands_t));
    if (!bands) return NULL;
    const esp_timer_create_args_t timer = {.callback = dgx_dsi_bands_timer, .arg = bands, .name = "dgx_dsi_bands"};
    bands->bus    = bus;
    bands->time   = xSemaphoreCreateBinary();
    bands->handed = xSemaphoreCreateCounting(DGX_BANDS_BUFFERS, 0);
    bands->copied = xSemaphoreCreateCounting(DGX_BANDS_BUFFERS, 0);
    /* on the other processor, where there is one: the program draws on this one */
    const BaseType_t core = portNUM_PROCESSORS > 1 ? !xPortGetCoreID() : 0;
    if (!bands->time || !bands->handed || !bands->copied || esp_timer_create(&timer, &bands->timer) != ESP_OK ||
        xTaskCreatePinnedToCore(dgx_dsi_bands_task, "dgx dsi", DGX_DSI_BANDS_STACK, bands, DGX_DSI_BANDS_PRIORITY, NULL, core) != pdPASS) {
        dgx_dsi_bands_drop(bands);
        return NULL;
    }
    return bands;
}

static const dgx_bands_scanned_t dgx_dsi_bands_scanned = {
    .now     = dgx_dsi_bands_now,
    .scan    = dgx_dsi_bands_scan,
    .across  = dgx_dsi_bands_across,
    .left    = dgx_dsi_bands_left,
    .put     = dgx_dsi_bands_put,
    .hand    = dgx_dsi_bands_hand,
    .copied  = dgx_dsi_bands_copied,
    .copy_ps = DGX_DSI_BANDS_COPY_PS,
    .copy_us = DGX_DSI_BANDS_COPY_US,
};

void dgx_dsi_bands(dgx_screen_t *scr, struct dgx_bands_way_t *way)
{
    dgx_dsi_bus_t *bus = dgx_dsi_bus_of(scr);
    if (bus->frames != 1 || !bus->refreshed || bus->area.swap_rb) return;
    if (!bus->bands) bus->bands = dgx_dsi_bands_new(bus);
    if (!bus->bands) return;
    way->scanned = &dgx_dsi_bands_scanned;
    way->context = bus;
}

static void dgx_dsi_scr_update_screen(dgx_screen_t *scr, int left, int right, int top, int bottom)
{
    dgx_dsi_show(&dgx_dsi_bus_of(scr)->protocols);
}

void dgx_dsi_screen_functions(dgx_screen_t *scr)
{
    dgx_scr_init_slow_bus_optimized_funcs(scr);
    scr->set_pixel      = dgx_dsi_scr_set_pixel;
    scr->get_pixel      = dgx_dsi_scr_get_pixel;
    scr->fill_rectangle = dgx_dsi_scr_fill_rectangle;
    scr->update_screen  = dgx_dsi_scr_update_screen;
    /* the pixels are memory: a rectangle is moved in it */
    ((dgx_screen_with_bus_t *)scr)->bus->move = dgx_dsi_move;
}
