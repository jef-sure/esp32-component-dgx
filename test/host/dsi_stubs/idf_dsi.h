#pragma once
/*
 * What dsi_esp32.c takes of ESP-IDF on an ESP32-P4, as far as it uses it:
 * the names of the headers beside this one, each of which brings this. The
 * functions are those of a test: it stands for the drivers of IDF, the 2D
 * DMA, the accelerator and the display behind them.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define IRAM_ATTR

static inline BaseType_t xSemaphoreGive(SemaphoreHandle_t s) { return xSemaphoreGiveFromISR(s, NULL); }

/*
 * The bus may have a task, and a task waits: the test has a second one, see
 * test_dsi_ppa.c. A semaphore is its count and the most it may be.
 */
SemaphoreHandle_t host_semaphore(int most, int count);
BaseType_t        host_semaphore_give(SemaphoreHandle_t s);
BaseType_t        host_semaphore_take(SemaphoreHandle_t s, uint32_t ticks);
#define xSemaphoreCreateBinary()              host_semaphore(1, 0)
#define xSemaphoreCreateCounting(most, count) host_semaphore((int)(most), (int)(count))
#define xSemaphoreGive(s)                     host_semaphore_give(s)
#define xSemaphoreGiveFromISR(s, woken)       (*(woken) = pdFALSE, host_semaphore_give(s))
#define xSemaphoreTake(s, ticks)              host_semaphore_take(s, ticks)

#define pdPASS               1
#define portNUM_PROCESSORS   2
#define configMAX_PRIORITIES 25
#define xPortGetCoreID()     0
typedef void *TaskHandle_t;
BaseType_t xTaskCreatePinnedToCore(void (*task)(void *), const char *name, uint32_t stack, void *context, unsigned priority, TaskHandle_t *handle,
                                   BaseType_t core);
void       vTaskDelete(TaskHandle_t task);

int64_t esp_timer_get_time(void);
typedef struct esp_timer_t *esp_timer_handle_t;
typedef struct {
    void      (*callback)(void *arg);
    void       *arg;
    const char *name;
} esp_timer_create_args_t;
esp_err_t esp_timer_create(const esp_timer_create_args_t *args, esp_timer_handle_t *timer);
esp_err_t esp_timer_start_once(esp_timer_handle_t timer, uint64_t us);
esp_err_t esp_timer_stop(esp_timer_handle_t timer);
esp_err_t esp_timer_delete(esp_timer_handle_t timer);
bool    esp_ptr_internal(const void *p);

static inline void *heap_caps_aligned_calloc(size_t alignment, size_t n, size_t size, unsigned caps)
{
    void *p = heap_caps_aligned_alloc(alignment, n * size, caps);
    if (p) __builtin_memset(p, 0, n * size);
    return p;
}
#define heap_caps_malloc_prefer(size, count, ...) malloc(size)

/* the cache: on the computer memory is what it is */
#define ESP_CACHE_MSYNC_FLAG_INVALIDATE 1
#define ESP_CACHE_MSYNC_FLAG_UNALIGNED  2
#define ESP_CACHE_MSYNC_FLAG_DIR_C2M    4
static inline esp_err_t esp_cache_msync(void *p, size_t size, int flags) { (void)p, (void)size, (void)flags; return ESP_OK; }

typedef struct {
    uint16_t revision;
} esp_chip_info_t;
static inline void esp_chip_info(esp_chip_info_t *chip) { chip->revision = 302; }

typedef struct esp_ldo_channel_t *esp_ldo_channel_handle_t;
typedef struct {
    int chan_id;
    int voltage_mv;
} esp_ldo_channel_config_t;
static inline esp_err_t esp_ldo_acquire_channel(const esp_ldo_channel_config_t *config, esp_ldo_channel_handle_t *channel)
{
    (void)config;
    *channel = NULL;
    return ESP_OK;
}
static inline esp_err_t esp_ldo_release_channel(esp_ldo_channel_handle_t channel) { (void)channel; return ESP_OK; }

/* the display */
typedef struct esp_lcd_dsi_bus_t *esp_lcd_dsi_bus_handle_t;
typedef struct esp_lcd_panel_t   *esp_lcd_panel_handle_t;
#define MIPI_DSI_DPI_CLK_SRC_DEFAULT 0
#define LCD_COLOR_FMT_RGB565         0
#define LCD_COLOR_FMT_RGB888         1
typedef struct {
    int      bus_id;
    uint8_t  num_data_lanes;
    int      phy_clk_src;
    uint32_t lane_bit_rate_mbps;
} esp_lcd_dsi_bus_config_t;
typedef struct {
    uint8_t virtual_channel;
    int     lcd_cmd_bits;
    int     lcd_param_bits;
} esp_lcd_dbi_io_config_t;
typedef struct {
    uint8_t virtual_channel;
    int     dpi_clk_src;
    float   dpi_clock_freq_mhz;
    int     in_color_format;
    uint8_t num_fbs;
    struct {
        uint32_t h_size, v_size;
        uint32_t hsync_pulse_width, hsync_back_porch, hsync_front_porch;
        uint32_t vsync_pulse_width, vsync_back_porch, vsync_front_porch;
    } video_timing;
} esp_lcd_dpi_panel_config_t;
typedef struct {
    int unused;
} esp_lcd_dpi_panel_event_data_t;
typedef bool (*esp_lcd_dpi_panel_event_cb_t)(esp_lcd_panel_handle_t panel, esp_lcd_dpi_panel_event_data_t *edata, void *user_ctx);
typedef struct {
    esp_lcd_dpi_panel_event_cb_t on_refresh_done;
} esp_lcd_dpi_panel_event_callbacks_t;
esp_err_t esp_lcd_new_dsi_bus(const esp_lcd_dsi_bus_config_t *config, esp_lcd_dsi_bus_handle_t *bus);
esp_err_t esp_lcd_del_dsi_bus(esp_lcd_dsi_bus_handle_t bus);
esp_err_t esp_lcd_new_panel_io_dbi(esp_lcd_dsi_bus_handle_t bus, const esp_lcd_dbi_io_config_t *config, esp_lcd_panel_io_handle_t *io);
esp_err_t esp_lcd_new_panel_dpi(esp_lcd_dsi_bus_handle_t bus, const esp_lcd_dpi_panel_config_t *config, esp_lcd_panel_handle_t *panel);
esp_err_t esp_lcd_dpi_panel_get_frame_buffer(esp_lcd_panel_handle_t panel, uint32_t count, void **fb0, ...);
esp_err_t esp_lcd_dpi_panel_register_event_callbacks(esp_lcd_panel_handle_t panel, const esp_lcd_dpi_panel_event_callbacks_t *callbacks, void *user);
esp_err_t esp_lcd_panel_init(esp_lcd_panel_handle_t panel);
esp_err_t esp_lcd_panel_del(esp_lcd_panel_handle_t panel);
esp_err_t esp_lcd_panel_draw_bitmap(esp_lcd_panel_handle_t panel, int x0, int y0, int x1, int y1, const void *data);

static struct {
    struct {
        uint32_t raw_buf_depth;
    } fifo_flow_status;
} MIPI_DSI_BRIDGE __attribute__((unused));

/* the 2D DMA */
typedef struct dma2d_channel_t *dma2d_channel_handle_t;
typedef struct dma2d_pool_t    *dma2d_pool_handle_t;
typedef struct dma2d_trans_t    dma2d_trans_t;
typedef struct {
    uint32_t pool_id;
} dma2d_pool_config_t;
/* its fields are packed as those of the chip: two of them fit in 64 bytes here too */
typedef struct {
    uint32_t vb_size : 14, hb_length : 14, err_eof : 1, dma2d_en : 1, suc_eof : 1, owner : 1;
    uint32_t va_size : 14, ha_length : 14, pbyte : 4;
    uint32_t y : 14, x : 14, mode : 1;
    void    *buffer, *next;
} dma2d_descriptor_t;
_Static_assert(2u * sizeof(dma2d_descriptor_t) <= 64u, "two descriptors are kept in 64 bytes");
#define DMA2D_DESCRIPTOR_PBYTE_2B0_PER_PIXEL    2
#define DMA2D_DESCRIPTOR_PBYTE_3B0_PER_PIXEL    3
#define DMA2D_DESCRIPTOR_BLOCK_RW_MODE_SINGLE   0
#define DMA2D_DESCRIPTOR_BUFFER_OWNER_DMA       1
#define DMA2D_CHANNEL_FUNCTION_FLAG_SIBLING     1u
#define DMA2D_CHANNEL_FUNCTION_FLAG_TX_CSC      2u
#define DMA2D_TRIG_PERIPH_M2M                   0
#define SOC_DMA2D_TRIG_PERIPH_M2M_TX            4
#define SOC_DMA2D_TRIG_PERIPH_M2M_RX            4
typedef enum { DMA2D_CHANNEL_DIRECTION_TX, DMA2D_CHANNEL_DIRECTION_RX } dma2d_channel_direction_t;
typedef struct {
    dma2d_channel_handle_t    chan;
    dma2d_channel_direction_t dir;
} dma2d_trans_channel_info_t;
typedef bool (*dma2d_trans_callback_t)(uint32_t count, const dma2d_trans_channel_info_t *channels, void *user);
typedef struct {
    uint32_t               tx_channel_num, rx_channel_num, channel_flags;
    dma2d_trans_callback_t on_job_picked;
    void                  *user_config;
} dma2d_trans_config_t;
typedef struct {
    int periph, periph_sel_id;
} dma2d_trigger_t;
typedef struct {
    int unused;
} dma2d_event_data_t;
typedef struct {
    bool (*on_recv_eof)(dma2d_channel_handle_t channel, dma2d_event_data_t *event, void *user);
} dma2d_rx_event_callbacks_t;
typedef enum { DMA2D_CSC_TX_NONE, DMA2D_CSC_TX_SCRAMBLE } dma2d_csc_tx_option_t;
typedef enum { DMA2D_SCRAMBLE_ORDER_BYTE2_1_0, DMA2D_SCRAMBLE_ORDER_BYTE2_0_1, DMA2D_SCRAMBLE_ORDER_BYTE0_1_2 } dma2d_scramble_order_t;
typedef struct {
    dma2d_csc_tx_option_t  tx_csc_option;
    dma2d_scramble_order_t pre_scramble;
} dma2d_csc_config_t;
static struct {
    struct {
        struct {
            uint32_t outlink_addr_chn;
        } out_link_addr;
        struct {
            uint32_t out_color_input_sel_chn;
        } out_color_convert;
    } out_channel[4];
} DMA2D __attribute__((unused));
esp_err_t dma2d_acquire_pool(const dma2d_pool_config_t *config, dma2d_pool_handle_t *pool);
esp_err_t dma2d_release_pool(dma2d_pool_handle_t pool);
size_t    dma2d_get_trans_elm_size(void);
esp_err_t dma2d_enqueue(dma2d_pool_handle_t pool, const dma2d_trans_config_t *config, dma2d_trans_t *trans);
esp_err_t dma2d_connect(dma2d_channel_handle_t channel, const dma2d_trigger_t *trigger);
esp_err_t dma2d_register_rx_event_callbacks(dma2d_channel_handle_t channel, dma2d_rx_event_callbacks_t *callbacks, void *user);
esp_err_t dma2d_set_desc_addr(dma2d_channel_handle_t channel, intptr_t desc);
esp_err_t dma2d_configure_color_space_conversion(dma2d_channel_handle_t channel, const dma2d_csc_config_t *config);
esp_err_t dma2d_start(dma2d_channel_handle_t channel);

/* the accelerator */
typedef struct ppa_client_t *ppa_client_handle_t;
typedef enum { PPA_OPERATION_SRM, PPA_OPERATION_BLEND, PPA_OPERATION_FILL } ppa_operation_t;
typedef enum { PPA_TRANS_MODE_BLOCKING, PPA_TRANS_MODE_NON_BLOCKING } ppa_trans_mode_t;
typedef enum { PPA_ALPHA_NO_CHANGE, PPA_ALPHA_FIX_VALUE } ppa_alpha_update_mode_t;
typedef enum { PPA_SRM_ROTATION_ANGLE_0, PPA_SRM_ROTATION_ANGLE_90 } ppa_srm_rotation_angle_t;
enum { PPA_SRM_COLOR_MODE_RGB565, PPA_SRM_COLOR_MODE_RGB888, PPA_BLEND_COLOR_MODE_RGB565, PPA_BLEND_COLOR_MODE_A8, PPA_FILL_COLOR_MODE_RGB565, PPA_FILL_COLOR_MODE_RGB888 };
typedef struct {
    int unused;
} ppa_event_data_t;
typedef struct {
    bool (*on_trans_done)(ppa_client_handle_t client, ppa_event_data_t *event, void *user);
} ppa_event_callbacks_t;
typedef struct {
    ppa_operation_t oper_type;
    uint32_t        max_pending_trans_num;
} ppa_client_config_t;
typedef struct {
    uint8_t b, g, r;
} color_pixel_rgb888_data_t;
typedef struct {
    const void *buffer;
    uint32_t    pic_w, pic_h, block_w, block_h, block_offset_x, block_offset_y;
    int         srm_cm, blend_cm;
} ppa_in_pic_t;
typedef struct {
    void    *buffer;
    uint32_t buffer_size, pic_w, pic_h, block_offset_x, block_offset_y;
    int      srm_cm, blend_cm, fill_cm;
} ppa_out_pic_t;
typedef struct {
    ppa_out_pic_t out;
    uint32_t      fill_block_w, fill_block_h;
    struct {
        uint32_t b : 8, g : 8, r : 8, a : 8;
    } fill_argb_color;
    ppa_trans_mode_t mode;
} ppa_fill_oper_config_t;
typedef struct {
    ppa_in_pic_t              in_bg, in_fg;
    ppa_out_pic_t             out;
    bool                      fg_byte_swap, fg_ck_en;
    ppa_alpha_update_mode_t   bg_alpha_update_mode, fg_alpha_update_mode;
    uint32_t                  bg_alpha_fix_val, fg_alpha_fix_val;
    color_pixel_rgb888_data_t fg_fix_rgb_val;
    ppa_trans_mode_t          mode;
} ppa_blend_oper_config_t;
typedef struct {
    ppa_in_pic_t             in;
    ppa_out_pic_t            out;
    ppa_srm_rotation_angle_t rotation_angle;
    float                    scale_x, scale_y;
    bool                     mirror_x, mirror_y, byte_swap, rgb_swap;
    ppa_trans_mode_t         mode;
    void                    *user_data;
} ppa_srm_oper_config_t;
esp_err_t ppa_register_client(const ppa_client_config_t *config, ppa_client_handle_t *client);
esp_err_t ppa_unregister_client(ppa_client_handle_t client);
esp_err_t ppa_client_register_event_callbacks(ppa_client_handle_t client, const ppa_event_callbacks_t *callbacks);
esp_err_t ppa_do_fill(ppa_client_handle_t client, const ppa_fill_oper_config_t *config);
esp_err_t ppa_do_blend(ppa_client_handle_t client, const ppa_blend_oper_config_t *config);
esp_err_t ppa_do_scale_rotate_mirror(ppa_client_handle_t client, const ppa_srm_oper_config_t *config);
