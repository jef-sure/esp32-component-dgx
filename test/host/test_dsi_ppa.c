/*
 * A 16-bit picture put on a DSI display turned on its panel, or mixed with
 * it, through src/bus/dsi_esp32.c, against a model of what puts it: the
 * accelerator (PPA) and the 2D DMA of an ESP32-P4.
 *
 * The driver of the accelerator may refuse a turn, the memory being right
 * (the model refuses the one a test names), and a picture turned behind the
 * scan, in bands, may be refused part way. An opaque one is then put again
 * another way, whole; a mixed one stays as it is, for mixed twice it would
 * be wrong. Either way the put returns, nothing is written beside the
 * picture, and nothing is freed under the accelerator.
 */
#define CONFIG_DGX_DSI_PRIVATE_DMA2D 1
#define SOC_DMA2D_SUPPORTED          1
#define SOC_PPA_SUPPORTED            1

#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "check.h"

#include "bus/dsi_esp32.c"

#include "dgx_bands.h"
#include "dgx_draw.h"
#include "dgx_overlay.h"
#include "dgx_screen_functions.h"
#include "dgx_vscreen.h"
#include "drivers/jd9365.h"
#include "vscreen/dgx_overlay_priv.h"

/* the driver of the display */

static void *frame_buffers[2];

esp_err_t esp_lcd_new_dsi_bus(const esp_lcd_dsi_bus_config_t *config, esp_lcd_dsi_bus_handle_t *bus) { *bus = NULL; return ESP_OK; }
esp_err_t esp_lcd_del_dsi_bus(esp_lcd_dsi_bus_handle_t bus) { return ESP_OK; }
esp_err_t esp_lcd_new_panel_io_dbi(esp_lcd_dsi_bus_handle_t bus, const esp_lcd_dbi_io_config_t *config, esp_lcd_panel_io_handle_t *io)
{
    *io = NULL;
    return ESP_OK;
}
esp_err_t esp_lcd_panel_io_del(esp_lcd_panel_io_handle_t io) { return ESP_OK; }
esp_err_t esp_lcd_panel_io_tx_param(esp_lcd_panel_io_handle_t io, int cmd, const void *param, size_t size) { return ESP_OK; }
esp_err_t esp_lcd_panel_init(esp_lcd_panel_handle_t panel) { return ESP_OK; }
esp_err_t esp_lcd_panel_draw_bitmap(esp_lcd_panel_handle_t panel, int x0, int y0, int x1, int y1, const void *data) { return ESP_OK; }
esp_err_t esp_lcd_dpi_panel_register_event_callbacks(esp_lcd_panel_handle_t panel, const esp_lcd_dpi_panel_event_callbacks_t *callbacks, void *user)
{
    return ESP_OK;
}

esp_err_t esp_lcd_new_panel_dpi(esp_lcd_dsi_bus_handle_t bus, const esp_lcd_dpi_panel_config_t *config, esp_lcd_panel_handle_t *panel)
{
    const size_t size = (size_t)config->video_timing.h_size * config->video_timing.v_size * (config->in_color_format == LCD_COLOR_FMT_RGB888 ? 3u : 2u);
    for (int i = 0; i < config->num_fbs; ++i) frame_buffers[i] = calloc(1, size);
    *panel = (esp_lcd_panel_handle_t)(void *)frame_buffers;
    return ESP_OK;
}

esp_err_t esp_lcd_dpi_panel_get_frame_buffer(esp_lcd_panel_handle_t panel, uint32_t count, void **fb0, ...)
{
    *fb0 = frame_buffers[0];
    if (count == 2) {
        va_list more;
        va_start(more, fb0);
        *va_arg(more, void **) = frame_buffers[1];
        va_end(more);
    }
    return ESP_OK;
}

esp_err_t esp_lcd_panel_del(esp_lcd_panel_handle_t panel)
{
    for (int i = 0; i < 2; ++i) {
        free(frame_buffers[i]);
        frame_buffers[i] = NULL;
    }
    return ESP_OK;
}

/*
 * The test and the task of the bus, one at a time: each goes on until it waits
 * for what is not there, and then the other does. So a piece handed to the
 * task is copied as late as it can be.
 */
static struct {
    pthread_mutex_t lock;
    pthread_cond_t  turn;
    int             runs; /* 0: the test, 1: the task */
    int             tasks;
    void (*task)(void *);
    void *context;
} two = {.lock = PTHREAD_MUTEX_INITIALIZER, .turn = PTHREAD_COND_INITIALIZER};
static __thread int who;

static void other_goes_on(bool come_back)
{
    pthread_mutex_lock(&two.lock);
    two.runs = !who;
    pthread_cond_broadcast(&two.turn);
    while (come_back && two.runs != who) pthread_cond_wait(&two.turn, &two.lock);
    pthread_mutex_unlock(&two.lock);
}

SemaphoreHandle_t host_semaphore(int most, int count)
{
    SemaphoreHandle_t s = (SemaphoreHandle_t)calloc(2, sizeof(int));
    s[0] = count, s[1] = most;
    return s;
}

BaseType_t host_semaphore_give(SemaphoreHandle_t s)
{
    if (s[0] == s[1]) return pdFALSE;
    ++s[0];
    return pdTRUE;
}

BaseType_t host_semaphore_take(SemaphoreHandle_t s, uint32_t ticks)
{
    if (!s[0] && ticks != portMAX_DELAY) return pdFALSE;
    if (!s[0] && two.tasks) other_goes_on(true);
    if (!s[0]) {
        fprintf(stderr, "xSemaphoreTake: the semaphore was not given, the task would wait for ever\n");
        exit(EXIT_FAILURE);
    }
    --s[0];
    return pdTRUE;
}

static void *task_runs(void *arg)
{
    who = 1;
    pthread_mutex_lock(&two.lock);
    while (two.runs != 1) pthread_cond_wait(&two.turn, &two.lock);
    pthread_mutex_unlock(&two.lock);
    two.task(two.context);
    return NULL;
}

BaseType_t xTaskCreatePinnedToCore(void (*task)(void *), const char *name, uint32_t stack, void *context, unsigned priority, TaskHandle_t *handle,
                                   BaseType_t core)
{
    CHECK(!two.tasks && core == 1);
    pthread_t thread;
    two.task = task, two.context = context, two.tasks = 1;
    CHECK(!pthread_create(&thread, NULL, task_runs, NULL) && !pthread_detach(thread));
    return pdPASS;
}

void vTaskDelete(TaskHandle_t task)
{
    CHECK(who == 1 && !task);
    two.tasks = 0;
    other_goes_on(false);
    pthread_exit(NULL);
}

/* the clock goes on by a microsecond each time it is asked; a timer is waited for as soon as it is started */
static int64_t clock_us = 1000;
int64_t        esp_timer_get_time(void) { return ++clock_us; }

struct esp_timer_t {
    esp_timer_create_args_t args;
};
static int timers; /* made and not deleted */

esp_err_t esp_timer_create(const esp_timer_create_args_t *args, esp_timer_handle_t *timer)
{
    *timer = (esp_timer_handle_t)calloc(1, sizeof(struct esp_timer_t));
    (*timer)->args = *args;
    ++timers;
    return ESP_OK;
}
esp_err_t esp_timer_start_once(esp_timer_handle_t timer, uint64_t us)
{
    clock_us += (int64_t)us;
    timer->args.callback(timer->args.arg);
    return ESP_OK;
}
esp_err_t esp_timer_stop(esp_timer_handle_t timer) { return ESP_OK; }
esp_err_t esp_timer_delete(esp_timer_handle_t timer)
{
    free(timer);
    --timers;
    return ESP_OK;
}

bool efuse_hal_flash_encryption_enabled(void) { return false; }
bool esp_ptr_internal(const void *p) { return true; }
bool esp_ptr_external_ram(const void *p) { return false; }
bool esp_ptr_dma_capable(const void *p) { return true; }
bool esp_ptr_dma_ext_capable(const void *p) { return true; }

/* the pixel (x, y) of a 16-bit picture `width` pixels wide */
static uint8_t *pixel(const void *picture, uint32_t width, uint32_t x, uint32_t y)
{
    return (uint8_t *)(uintptr_t)picture + ((size_t)y * width + x) * 2u;
}
/* the same, of `bytes` a pixel */
static uint8_t *pixel_of(const void *picture, uint32_t width, uint32_t x, uint32_t y, uint32_t bytes)
{
    return (uint8_t *)(uintptr_t)picture + ((size_t)y * width + x) * bytes;
}

/* the 2D DMA: a transfer is done as soon as both of its channels are started */

struct dma2d_channel_t {
    const dma2d_descriptor_t  *desc;
    bool                       exchange;
    bool                       started;
    dma2d_rx_event_callbacks_t callbacks;
    void                      *user;
};
static struct dma2d_channel_t dma_tx, dma_rx;

esp_err_t dma2d_acquire_pool(const dma2d_pool_config_t *config, dma2d_pool_handle_t *pool)
{
    *pool = (dma2d_pool_handle_t)(void *)&dma_tx;
    return ESP_OK;
}
esp_err_t dma2d_release_pool(dma2d_pool_handle_t pool) { return ESP_OK; }
size_t    dma2d_get_trans_elm_size(void) { return 64; }
esp_err_t dma2d_connect(dma2d_channel_handle_t channel, const dma2d_trigger_t *trigger) { return ESP_OK; }

esp_err_t dma2d_register_rx_event_callbacks(dma2d_channel_handle_t channel, dma2d_rx_event_callbacks_t *callbacks, void *user)
{
    channel->callbacks = *callbacks;
    channel->user      = user;
    return ESP_OK;
}

esp_err_t dma2d_set_desc_addr(dma2d_channel_handle_t channel, intptr_t desc)
{
    channel->desc = (const dma2d_descriptor_t *)desc;
    return ESP_OK;
}

esp_err_t dma2d_configure_color_space_conversion(dma2d_channel_handle_t channel, const dma2d_csc_config_t *config)
{
    channel->exchange = config->tx_csc_option == DMA2D_CSC_TX_SCRAMBLE;
    return ESP_OK;
}

esp_err_t dma2d_start(dma2d_channel_handle_t channel)
{
    channel->started = true;
    if (!dma_tx.started || !dma_rx.started) return ESP_OK;
    const dma2d_descriptor_t *from = dma_tx.desc, *to = dma_rx.desc;
    const uint32_t bytes = from->pbyte;
    CHECK((bytes == 2 || bytes == 3) && to->pbyte == bytes && from->hb_length == to->hb_length && from->vb_size == to->vb_size);
    for (uint32_t y = 0; y < from->vb_size; ++y) {
        const uint8_t *in  = pixel_of(from->buffer, from->ha_length, from->x, from->y + y, bytes);
        uint8_t       *out = pixel_of(to->buffer, to->ha_length, to->x, to->y + y, bytes);
        for (uint32_t x = 0; x < from->hb_length * bytes; x += bytes) {
            for (uint32_t b = 0; b < bytes; ++b) out[x + b] = in[x + (dma_tx.exchange ? bytes - 1u - b : b)];
        }
    }
    dma2d_event_data_t event;
    dma_rx.callbacks.on_recv_eof(&dma_rx, &event, dma_rx.user);
    return ESP_OK;
}

esp_err_t dma2d_enqueue(dma2d_pool_handle_t pool, const dma2d_trans_config_t *config, dma2d_trans_t *trans)
{
    memset(&dma_tx, 0, sizeof(dma_tx));
    memset(&dma_rx, 0, sizeof(dma_rx));
    const dma2d_trans_channel_info_t channels[2] = {{&dma_tx, DMA2D_CHANNEL_DIRECTION_TX}, {&dma_rx, DMA2D_CHANNEL_DIRECTION_RX}};
    config->on_job_picked(2, channels, config->user_config);
    return ESP_OK;
}

/* the accelerator */

struct ppa_client_t {
    ppa_operation_t       type;
    ppa_event_callbacks_t events;
};

static struct {
    int asked;     /* turns asked for, refused ones too */
    int turned;    /* turns done */
    int refuse_at; /* the turn asked for that the driver refuses, from 1 on; 0: none */
} accelerator;

esp_err_t ppa_register_client(const ppa_client_config_t *config, ppa_client_handle_t *client)
{
    *client         = (ppa_client_handle_t)calloc(1, sizeof(struct ppa_client_t));
    (*client)->type = config->oper_type;
    return ESP_OK;
}

esp_err_t ppa_unregister_client(ppa_client_handle_t client)
{
    free(client);
    return ESP_OK;
}

esp_err_t ppa_client_register_event_callbacks(ppa_client_handle_t client, const ppa_event_callbacks_t *callbacks)
{
    client->events = *callbacks;
    return ESP_OK;
}

esp_err_t ppa_do_fill(ppa_client_handle_t client, const ppa_fill_oper_config_t *config)
{
    const uint16_t color = (uint16_t)(config->fill_argb_color.r >> 3 << 11 | config->fill_argb_color.g >> 2 << 5 | config->fill_argb_color.b >> 3);
    for (uint32_t y = 0; y < config->fill_block_h; ++y) {
        uint16_t *row = (uint16_t *)pixel(config->out.buffer, config->out.pic_w, config->out.block_offset_x, config->out.block_offset_y + y);
        for (uint32_t x = 0; x < config->fill_block_w; ++x) row[x] = color;
    }
    return ESP_OK;
}

static uint32_t mixed(uint32_t over, uint32_t under, uint32_t alpha, int shift, uint32_t mask)
{
    return ((over >> shift & mask) * alpha + (under >> shift & mask) * (255u - alpha) + 127u) / 255u << shift;
}

esp_err_t ppa_do_blend(ppa_client_handle_t client, const ppa_blend_oper_config_t *config)
{
    CHECK(config->in_fg.blend_cm == PPA_BLEND_COLOR_MODE_RGB565 && config->in_bg.buffer == config->out.buffer);
    for (uint32_t y = 0; y < config->in_fg.block_h; ++y) {
        const uint8_t *fg = pixel(config->in_fg.buffer, config->in_fg.pic_w, config->in_fg.block_offset_x, config->in_fg.block_offset_y + y);
        uint16_t      *bg = (uint16_t *)pixel(config->out.buffer, config->out.pic_w, config->out.block_offset_x, config->out.block_offset_y + y);
        for (uint32_t x = 0; x < config->in_fg.block_w; ++x) {
            const uint32_t over = config->fg_byte_swap ? fg[2u * x] << 8 | fg[2u * x + 1u] : fg[2u * x + 1u] << 8 | fg[2u * x];
            if (config->fg_ck_en && !over) continue;
            const uint32_t a = config->fg_alpha_fix_val, under = bg[x];
            bg[x] = (uint16_t)(mixed(over, under, a, 11, 0x1f) | mixed(over, under, a, 5, 0x3f) | mixed(over, under, a, 0, 0x1f));
        }
    }
    return ESP_OK;
}

/* the block turned a quarter counter-clockwise, or not, then mirrored, the bytes of every pixel exchanged */
static void turn_now(ppa_client_handle_t client, const ppa_srm_oper_config_t *config)
{
    const bool     quarter = config->rotation_angle == PPA_SRM_ROTATION_ANGLE_90;
    const uint32_t w = config->in.block_w, h = config->in.block_h, columns = quarter ? h : w, rows = quarter ? w : h;
    const uint32_t bytes = config->in.srm_cm == PPA_SRM_COLOR_MODE_RGB888 ? 3 : 2;
    const bool     exchange = bytes == 3 ? config->rgb_swap : config->byte_swap;
    CHECK(config->out.srm_cm == config->in.srm_cm);
    for (uint32_t y = 0; y < rows; ++y) {
        uint8_t *out = pixel_of(config->out.buffer, config->out.pic_w, config->out.block_offset_x, config->out.block_offset_y + y, bytes);
        for (uint32_t x = 0; x < columns; ++x) {
            const uint32_t tx = config->mirror_x ? columns - 1u - x : x, ty = config->mirror_y ? rows - 1u - y : y;
            const uint32_t u = quarter ? w - 1u - ty : tx, v = quarter ? tx : ty;
            const uint8_t *in = pixel_of(config->in.buffer, config->in.pic_w, config->in.block_offset_x + u, config->in.block_offset_y + v, bytes);
            for (uint32_t b = 0; b < bytes; ++b) out[bytes * x + b] = in[exchange ? bytes - 1u - b : b];
        }
    }
    ++accelerator.turned;
    ppa_event_data_t event;
    client->events.on_trans_done(client, &event, config->user_data);
}

esp_err_t ppa_do_scale_rotate_mirror(ppa_client_handle_t client, const ppa_srm_oper_config_t *config)
{
    CHECK(config->mode == PPA_TRANS_MODE_NON_BLOCKING);
    if (++accelerator.asked == accelerator.refuse_at) return ESP_FAIL;
    turn_now(client, config);
    return ESP_OK;
}

/* the display and what is put on it */

static uint32_t rnd(void)
{
    static uint32_t seed = 2463534242u;
    seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5;
    return seed;
}

/* 1280x800 on a panel of 800x1280, as a JC8012P4A1C is used, over one color; the turn `refuse_at` is refused */
static dgx_screen_t *display(dgx_dsi_frames_t frames, int refuse_at)
{
    memset(&accelerator, 0, sizeof(accelerator));
    accelerator.refuse_at    = refuse_at;
    dgx_bus_protocols_t *bus = dgx_dsi_init(0, 2, 1000, 3, 2500);
    dgx_screen_t        *scr = dgx_jd9365_init(bus, GPIO_NUM_NC, GPIO_NUM_NC, 16, DgxScreenRGB, frames);
    dgx_screen_orientation(scr, DgxScreenRightLeft, DgxScreenTopBottom, true);
    CHECK(scr->width == 1280 && scr->height == 800);
    dgx_screen_batch_begin(scr); /* with two frame buffers everything is read back from the one drawn into */
    dgx_fill_rectangle(scr, 0, 0, scr->width, scr->height, 0x1234);
    return scr;
}

/* a picture of noise, every tenth pixel of value 0 */
static dgx_screen_t *noise(int width, int height)
{
    dgx_screen_t *picture = dgx_vscreen_init(width, height, 16, DgxScreenRGB);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) dgx_set_pixel(picture, x, y, rnd() % 10u ? (rnd() & 0xffffu) | 1u : 0u);
    }
    return picture;
}

static int apart(uint32_t a, uint32_t b, int shift, int mask)
{
    return abs((int)(a >> shift) % (mask + 1) - (int)(b >> shift) % (mask + 1));
}

/*
 * How many pixels are wrong of the rectangle and of the 8 around it:
 * `alpha` of 255 of the picture over the color, a step of each channel
 * either way when mixed, the pixels of value 0 left out when `keyed`.
 */
static int wrong(dgx_screen_t *scr, int x0, int y0, dgx_screen_t *picture, uint32_t alpha, bool keyed)
{
    int bad = 0;
    for (int y = -8; y < picture->height + 8; ++y) {
        for (int x = -8; x < picture->width + 8; ++x) {
            const bool     inside = x >= 0 && y >= 0 && x < picture->width && y < picture->height;
            const uint32_t over   = inside ? dgx_get_pixel(picture, x, y) : 0u;
            const uint32_t got    = dgx_get_pixel(scr, x0 + x, y0 + y);
            uint32_t       want   = 0x1234;
            int            step   = 0;
            if (inside && !(keyed && !over)) {
                want = mixed(over, 0x1234, alpha, 11, 0x1f) | mixed(over, 0x1234, alpha, 5, 0x3f) | mixed(over, 0x1234, alpha, 0, 0x1f);
                step = alpha < 255u;
            }
            bad += apart(got, want, 11, 0x1f) > step || apart(got, want, 5, 0x3f) > step || apart(got, want, 0, 0x1f) > step;
        }
    }
    return bad;
}

static void done_with(dgx_screen_t *scr, dgx_screen_t *picture)
{
    dgx_screen_batch_end(scr);
    dgx_screen_destroy(&picture);
    dgx_bus_protocols_t *bus = ((dgx_screen_with_bus_t *)scr)->bus;
    dgx_screen_destroy(&scr);
    bus->dispose_bus(bus);
}

/* the model itself: a turned picture is turned by the accelerator and comes out right */
static void turned_by_the_accelerator(dgx_dsi_frames_t frames)
{
    dgx_screen_t *scr = display(frames, 0), *picture = noise(320, 240);
    dgx_vscreen_to_screen(scr, 100, 50, picture, 0);
    CHECK(accelerator.turned > 0 && accelerator.turned == accelerator.asked);
    CHECK(wrong(scr, 100, 50, picture, 255, false) == 0);
    done_with(scr, picture);
}

/* refused: the picture is there all the same, put another way */
static void refused(dgx_dsi_frames_t frames, int refuse_at, uint32_t flags, uint32_t alpha, bool keyed)
{
    dgx_screen_t *scr = display(frames, refuse_at), *picture = noise(320, 240);
    dgx_vscreen_to_screen(scr, 100, 50, picture, flags);
    CHECK(accelerator.asked >= refuse_at);
    CHECK(wrong(scr, 100, 50, picture, alpha, keyed) == 0);
    done_with(scr, picture);
}

/* mixed, refused after some bands were mixed: the put returns, with nothing written beside the picture */
static void refused_mixed_later(int refuse_at)
{
    dgx_screen_t *scr = display(DgxDsiOneFrame, refuse_at), *picture = noise(320, 240);
    dgx_vscreen_to_screen(scr, 100, 50, picture, DGX_VSCREEN_ALPHA(128));
    CHECK(accelerator.asked == refuse_at && accelerator.turned == refuse_at - 1);
    for (int y = -8; y < picture->height + 8; ++y) {
        for (int x = -8; x < picture->width + 8; ++x) {
            if (x < 0 || y < 0 || x >= picture->width || y >= picture->height) CHECK(dgx_get_pixel(scr, 100 + x, 50 + y) == 0x1234);
        }
    }
    done_with(scr, picture);
}

/* ---- a picture sent by bands into the one frame buffer ---- */

static int tasks(void) { return two.tasks; } /* a function here has a `two` of its own */

/* the frame of the panel has just ended */
static void frame_ends(dgx_dsi_bus_t *bus) { dgx_dsi_on_refresh(NULL, NULL, bus); }

/* whatever way the screen lies and whatever the pieces are, it shows what was drawn */
static void by_bands(dgx_dsi_frames_t frames, int color_bits)
{
    dgx_bus_protocols_t *_bus = dgx_dsi_init(0, 2, 1000, 3, 2500);
    dgx_dsi_bus_t       *bus  = (dgx_dsi_bus_t *)_bus;
    dgx_screen_t        *scr  = dgx_jd9365_init(_bus, GPIO_NUM_NC, GPIO_NUM_NC, (uint8_t)color_bits, DgxScreenRGB, frames);
    const bool two = frames == DgxDsiTwoFrames;
    memset(&accelerator, 0, sizeof(accelerator));
    accelerator.refuse_at = 7;
    if (!two) frame_ends(bus);
    CHECK(dgx_bands_start(scr) == ESP_OK && !scr->bands->way.scanned == two && timers == !two && tasks() == !two);
    CHECK(two || scr->bands->bander.buffers == DGX_BANDS_BUFFERS);
    for (int lies = 0; lies < 8 && !two; ++lies) {
        dgx_screen_orientation(scr, lies & 1 ? DgxScreenRightLeft : DgxScreenLeftRight, lies & 2 ? DgxScreenBottomTop : DgxScreenTopBottom, lies & 4);
        const int     w = scr->width, h = scr->height;
        dgx_screen_t *whole = dgx_vscreen_init(w, h, (uint8_t)color_bits, DgxScreenRGB), *layer = dgx_vscreen_init(200, 100, 8, DgxScreenRGB);
        uint16_t      lut[256];
        for (int i = 0; i < 256; ++i) lut[i] = (uint16_t)rnd();
        for (int f = 0; f < 3; ++f) {
            const uint32_t colors = color_bits == 16 ? 0xffffu : 0xffffffu;
            for (int i = 0; i < 40; ++i) {
                const int x = (int)(rnd() % (uint32_t)w), y = (int)(rnd() % (uint32_t)h), rw = 1 + (int)(rnd() % (f ? 90u : 600u)), rh = 1 + (int)(rnd() % 90u);
                dgx_fill_rectangle(whole, x, y, rw, rh, rnd() & colors);
                dgx_bands_mark(scr, x, y, rw, rh);
            }
            if (!f) dgx_bands_mark(scr, 0, 0, w, h);
            if (f == 2 && color_bits == 16) {
                dgx_fill_rectangle(layer, 0, 0, 200, 100, 7);
                CHECK(dgx_overlay_set(scr, layer, 50, 60, lut, 128) == ESP_OK);
            }
            /* a clip of the screen holds for the pieces too */
            if (f == 1) dgx_screen_clip(scr, 100, 100, 400, 300);
            dgx_screen_t *before = f == 1 ? dgx_vscreen_init(w, h, (uint8_t)color_bits, DgxScreenRGB) : NULL;
            for (int y = 0; before && y < h; ++y)
                for (int x = 0; x < w; ++x) dgx_set_pixel(before, x, y, dgx_get_pixel(scr, x, y));
            frame_ends(bus);
            CHECK(dgx_bands_begin(scr));
            dgx_band_t band;
            while (dgx_bands_next(scr, &band)) dgx_vscreen_region_to_screen(band.scr, 0, 0, whole, band.x, band.y, band.w, band.h, 0);
            dgx_screen_unclip(scr);
            const dgx_bus_overlay_t *over = dgx_overlay_over(scr, 0, 0, w - 1, h - 1);
            int                      bad  = 0;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    uint32_t want = dgx_get_pixel(before && (x < 100 || y < 100 || x >= 500 || y >= 400) ? before : whole, x, y);
                    if (over) want = dgx_overlay_pixel(over, x, y, (uint16_t)want);
                    bad += dgx_get_pixel(scr, x, y) != want;
                }
            CHECK(!bad);
            if (before) {
                /* what the clip kept back is drawn again */
                dgx_screen_destroy(&before);
                dgx_bands_mark(scr, 0, 0, w, h);
            }
        }
        dgx_overlay_clear(scr);
        int x, y, ow, oh;
        dgx_overlay_take_dirty(scr, &x, &y, &ow, &oh);
        dgx_screen_destroy(&layer);
        dgx_screen_destroy(&whole);
    }
    CHECK(two || accelerator.turned > 0);
    dgx_screen_destroy(&scr);
    _bus->dispose_bus(_bus);
    CHECK(!timers && !tasks());
}

/* where the scan is said to be: the rows of a JC8012P4A1C, 1280 and 44 of blanking, by the end of a frame */
static void the_scan(void)
{
    dgx_bus_protocols_t *_bus = dgx_dsi_init(0, 2, 1000, 3, 2500);
    dgx_dsi_bus_t       *bus  = (dgx_dsi_bus_t *)_bus;
    dgx_screen_t        *scr  = dgx_jd9365_init(_bus, GPIO_NUM_NC, GPIO_NUM_NC, 16, DgxScreenRGB, DgxDsiOneFrame);
    CHECK(dgx_bands_start(scr) == ESP_OK);
    dgx_bands_way_t  *way = &scr->bands->way;
    dgx_bands_scan_t  scan;
    CHECK(!way->scanned->scan(bus, &scan)); /* no frame has ended yet */
    frame_ends(bus);
    const uint32_t ended = bus->refresh_us, frame = dgx_dsi_frame_us(_bus);
    clock_us += 3000;
    CHECK(way->scanned->scan(bus, &scan) && scan.period_us == (int32_t)frame && !scan.reversed && !way->scanned->across(bus));
    CHECK(frame > 16000 && frame < 17500 && bus->lines_total - bus->area.fb_height == 44);
    /* the end may be told at the vertical sync, after the rows of the front porch */
    const int32_t row_ns = (int32_t)(frame * 1000u / bus->lines_total), late = (int32_t)(ended - (uint32_t)scan.at_us);
    CHECK(abs(late * 1000 - (44 - bus->lines_before) * row_ns) < 2000 && abs(scan.pause_us * 1000 - 44 * row_ns) < 2000);
    CHECK(scan.margin_us >= bus->tuning.scan_room_us + bus->tuning.scan_lead * row_ns / 1000 && scan.margin_us < 400);
    dgx_screen_orientation(scr, DgxScreenLeftRight, DgxScreenBottomTop, true);
    CHECK(way->scanned->scan(bus, &scan) && scan.reversed && way->scanned->across(bus));
    /* a piece waits until its time, and not when that has come */
    const dgx_band_t piece = {.w = 16, .h = 16};
    way->scanned->left(bus, &piece, clock_us + 5000);
    const int64_t then = clock_us;
    way->scanned->left(bus, &piece, then - 100);
    CHECK(clock_us - then < 5);
    way->scanned->left(bus, &piece, then + 40);
    CHECK(clock_us >= then + 40 && clock_us < then + 45);
    /* the display was stopped: where its scan is is not known */
    clock_us += 200000;
    CHECK(!way->scanned->scan(bus, &scan));
    dgx_screen_destroy(&scr);
    _bus->dispose_bus(_bus);
}

int main(void)
{
    the_scan();
    by_bands(DgxDsiOneFrame, 16);
    by_bands(DgxDsiOneFrameAfterScan, 16);
    by_bands(DgxDsiOneFrame, 24);
    by_bands(DgxDsiTwoFrames, 16);
    turned_by_the_accelerator(DgxDsiOneFrame);
    turned_by_the_accelerator(DgxDsiTwoFrames);
    turned_by_the_accelerator(DgxDsiOneFrameAfterScan);
    refused(DgxDsiOneFrame, 1, 0, 255, false);
    refused(DgxDsiTwoFrames, 1, 0, 255, false);
    /* behind the scan a picture is turned in bands of 128 rows of the panel: the second and the third refused */
    refused(DgxDsiOneFrameAfterScan, 1, 0, 255, false);
    refused(DgxDsiOneFrameAfterScan, 2, 0, 255, false);
    refused(DgxDsiOneFrameAfterScan, 3, 0, 255, false);
    /* turned and mixed: turned into a band of memory and mixed from there */
    refused(DgxDsiOneFrame, 1, DGX_VSCREEN_ALPHA(128), 128, false);
    refused(DgxDsiOneFrame, 1, DGX_VSCREEN_TRANSPARENT, 255, true);
    refused_mixed_later(2);
    refused_mixed_later(3);
    CHECK_DONE();
}
