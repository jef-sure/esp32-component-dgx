#include <stdlib.h>
#include <string.h>

#include "bus/dgx_i2c_esp32.h"
#include "dgx_bw_screen.h"
#include "drivers/ssd1306.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "../vscreen/dgx_bw_screen_priv.h"
#include "../vscreen/dgx_soft_turn_priv.h"
#include "dgx_oled_level_priv.h"
#include "../dgx_clip_priv.h"

// Control byte
#define SSD1306_CONTROL_BYTE_CMD_SINGLE  0x80
#define SSD1306_CONTROL_BYTE_CMD_STREAM  0x00
#define SSD1306_CONTROL_BYTE_DATA_STREAM 0x40

// Fundamental commands (pg.28)
#define SSD1306_CMD_SET_CONTRAST     0x81 // follow with 0x7F
#define SSD1306_CMD_DISPLAY_RAM      0xA4
#define SSD1306_CMD_DISPLAY_ALLON    0xA5
#define SSD1306_CMD_DISPLAY_NORMAL   0xA6
#define SSD1306_CMD_DISPLAY_INVERTED 0xA7
#define SSD1306_CMD_DISPLAY_OFF      0xAE
#define SSD1306_CMD_DISPLAY_ON       0xAF

// Addressing Command Table (pg.30)
#define SSD1306_CMD_SET_MEMORY_ADDR_MODE 0x20 // follow with 0x00 = HORZ mode = Behave like a KS108 graphic LCD
#define SSD1306_CMD_SET_COLUMN_RANGE     0x21 // can be used only in HORZ/VERT mode - follow with 0x00 and 0x7F = COL127
#define SSD1306_CMD_SET_PAGE_RANGE       0x22 // can be used only in HORZ/VERT mode - follow with 0x00 and 0x07 = PAGE7

#define SSD1306_CMD_DEACTIVATE_SCROLL 0x2E //

// Hardware Config (pg.31)
#define SSD1306_CMD_SET_DISPLAY_START_LINE 0x40
#define SSD1306_CMD_SET_SEGMENT_REMAP      0xA1
#define SSD1306_CMD_SET_MUX_RATIO          0xA8 // follow with 0x3F = 64 MUX
#define SSD1306_CMD_SET_COM_SCAN_MODE      0xC8
#define SSD1306_CMD_SET_DISPLAY_OFFSET     0xD3 // follow with 0x00
#define SSD1306_CMD_SET_COM_PIN_MAP        0xDA // follow with 0x12
#define SSD1306_CMD_NOP                    0xE3 // NOP

// Timing and Driving Scheme (pg.32)
#define SSD1306_CMD_SET_DISPLAY_CLK_DIV 0xD5 // follow with 0x80
#define SSD1306_CMD_SET_PRECHARGE       0xD9 // follow with 0xF1
#define SSD1306_CMD_SET_VCOMH_DESELCT   0xDB // follow with 0x30

// Charge Pump (pg.62)
#define SSD1306_CMD_SET_CHARGE_PUMP 0x8D // follow with 0x14

// The current reference inside the controller, of the SSD1315 and of the controllers on small glasses
#define SSD1306_CMD_SET_IREF 0xAD // follow with 0x30: inside, 30 uA; 0x10: inside, 19 uA; 0x00: the IREF pin

typedef struct
{
    uint8_t cmd;
    uint8_t databytes; // No of data in data; 0xFF = end of cmds.
    uint8_t delay;
    uint8_t data[16];
} lcd_init_cmd_t;

typedef struct _dgx_ssd1306_t
{
    dgx_bw_vscreen_t     base;
    dgx_bus_protocols_t *bus;
    gpio_num_t           rst;
} dgx_ssd1306_t;

static const lcd_init_cmd_t st_init_cmds[] = {
    //
    {SSD1306_CMD_DISPLAY_OFF,            0,    0, {0}   }, //
    {SSD1306_CMD_SET_MUX_RATIO,          1,    0, {31}  }, //
    {SSD1306_CMD_SET_DISPLAY_OFFSET,     1,    0, {0}   }, //
    {SSD1306_CMD_SET_DISPLAY_START_LINE, 0,    0, {0}   }, //
    {SSD1306_CMD_DEACTIVATE_SCROLL,      0,    0, {0}   }, //
    {SSD1306_CMD_SET_SEGMENT_REMAP,      0,    0, {0}   }, //
    {SSD1306_CMD_SET_COM_SCAN_MODE,      0,    0, {0}   }, //
    {SSD1306_CMD_SET_COM_PIN_MAP,        1,    0, {0x02}}, //
    {SSD1306_CMD_SET_CONTRAST,           1,    0, {0x8F}}, //
    {SSD1306_CMD_DISPLAY_RAM,            0,    0, {0}   }, //
    {SSD1306_CMD_DISPLAY_NORMAL,         0,    0, {0}   }, //
    {SSD1306_CMD_SET_DISPLAY_CLK_DIV,    1,    0, {0x80}}, //
    {SSD1306_CMD_SET_CHARGE_PUMP,        1,    0, {0x14}}, //
    {SSD1306_CMD_SET_MEMORY_ADDR_MODE,   1,    0, {0}   }, //
    {SSD1306_CMD_SET_PRECHARGE,          1,    0, {0xF1}}, //
    {SSD1306_CMD_SET_VCOMH_DESELCT,      1,    0, {0x40}}, //
    {SSD1306_CMD_DISPLAY_ON,             0,    0, {0}   }, //
    {0,                                  0xff, 0, {0}   }  // Stop
};

static const char TAG[] = "DGX SSD1306";

void dgx_ssd1306_update_screen(dgx_screen_t *scr_, int left, int right, int top, int bottom)
{
    dgx_ssd1306_t *scr = (dgx_ssd1306_t *)scr_;
    ESP_LOGD(TAG, "Updating screen: left=%d, top=%d, right=%d, bottom=%d", left, top, right, bottom);
    if (left > right) {
        int t = left;
        left  = right;
        right = t;
    }
    if (top > bottom) {
        int t  = top;
        top    = bottom;
        bottom = t;
    }
    // clipped to the screen and turned to the panel: from here on the columns and rows are those of the panel
    int pw, ph;
    dgx_soft_turn_panel(scr_, &pw, &ph);
    if (!dgx_soft_turn_rect(scr_, pw, ph, &left, &right, &top, &bottom)) return;
    uint8_t page_s    = (uint16_t)top >> 3;
    uint8_t page_e    = (uint16_t)bottom >> 3;
    /*
     * The first of the 128 segments the glass is wired to, with the segments
     * remapped as the init commands have them: a 64x48 and a 72x40 sit in the
     * middle, a 96x16 starts at the first one, as Adafruit_SSD1306 and u8g2
     * address them.
     */
    uint8_t seg_shift = pw == 96 ? 0 : (uint8_t)((128 - pw) >> 1);
    uint8_t clo       = left + seg_shift;
    uint8_t chi       = right + seg_shift;
    uint8_t crset[6]  = {
        SSD1306_CMD_SET_COLUMN_RANGE, //
        clo,                          //
        chi,                          //
        SSD1306_CMD_SET_PAGE_RANGE,   //
        page_s,                       //
        page_e                        //
    };
    scr->bus->write_commands(scr->bus, crset, 6 * 8u);
    if (dgx_soft_turned(scr_)) {
        // the screen turned: every page of the panel gathered bit by bit
        uint8_t bytes[128];
        for (; page_s <= page_e; ++page_s) {
            dgx_soft_turn_page(scr_, scr->base.v_array, pw, ph, page_s, left, right, bytes);
            scr->bus->write_data(scr->bus, bytes, (right - left + 1) * 8u);
        }
    } else if (left == 0 && right == (pw - 1) && page_s == 0 && page_e == ((uint16_t)(ph - 1) >> 3)) {
        uint8_t *pb    = scr->base.v_array;
        uint32_t bsize = pw * (page_e + 1);
        scr->bus->write_data(scr->bus, pb, bsize * 8u);
    } else {
        for (; page_s <= page_e; ++page_s) {
            uint8_t *pb = scr->base.v_array + page_s * pw + left;
            scr->bus->write_data(scr->bus, pb, (right - left + 1) * 8u);
        }
    }
}

static void ssd1306_orientation(dgx_screen_t *scr_, dgx_orientation_t dir_x, dgx_orientation_t dir_y, bool swap_xy)
{
    dgx_ssd1306_t *scr = (dgx_ssd1306_t *)scr_;
    int            pw, ph;
    dgx_soft_turn_panel(scr_, &pw, &ph);
    dgx_soft_turn_set(scr_, scr->base.v_array, pw, ph, dir_x, dir_y, swap_xy);
    dgx_bw_set_area(scr_, 0, (uint16_t)(scr_->width - 1), 0, (uint16_t)(scr_->height - 1));
    dgx_ssd1306_update_screen(scr_, 0, scr_->width - 1, 0, scr_->height - 1);
}

void dgx_ssd1306_contrast(dgx_screen_t *scr_, uint8_t contrast)
{
    dgx_ssd1306_t *scr     = (dgx_ssd1306_t *)scr_;
    uint8_t        cset[2] = {
        SSD1306_CMD_SET_CONTRAST, //
        contrast                  //
    };
    scr->bus->write_commands(scr->bus, cset, 2 * 8u);
}

/* the picture on or off, the memory of the controller kept: no pixel is lit while it is off */
static esp_err_t dgx_ssd1306_display(dgx_screen_t *scr_, bool on)
{
    dgx_ssd1306_t *scr = (dgx_ssd1306_t *)scr_;
    const uint8_t  cmd = on ? SSD1306_CMD_DISPLAY_ON : SSD1306_CMD_DISPLAY_OFF;
    scr->bus->write_commands(scr->bus, &cmd, 8u);
    return ESP_OK;
}

static esp_err_t dgx_ssd1306_brightness(dgx_screen_t *scr_, uint8_t level)
{
    dgx_ssd1306_contrast(scr_, dgx_oled_level_to_contrast(level));
    return ESP_OK;
}

static const dgx_screen_control_t dgx_ssd1306_control = {
    .orientation = ssd1306_orientation,
    .display     = dgx_ssd1306_display,
    .brightness  = dgx_ssd1306_brightness,
};

static void dgx_ssd1306_destroy_screen(dgx_screen_t **pscr)
{
    dgx_bw_destroy_screen(pscr);
}

dgx_screen_t *dgx_ssd1306_init(dgx_bus_protocols_t *bus, gpio_num_t rst, dgx_ssd1306_resolution_t resolution, bool ext_vcc)
{
    if ((int)rst >= DGX_SSD1306_128X32) {
        ESP_LOGE(TAG, "dgx_ssd1306_init: rst %d is a resolution: since DGX 0.12 the order is (bus, rst, resolution, ext_vcc)", (int)rst);
        return NULL;
    }
    int16_t width;
    int16_t height;
    switch (resolution) {
    case DGX_SSD1306_128X32:
        width  = 128;
        height = 32;
        break;
    case DGX_SSD1306_128X64:
        width  = 128;
        height = 64;
        break;
    case DGX_SSD1306_96X16:
        width  = 96;
        height = 16;
        break;
    case DGX_SSD1306_64X48:
        width  = 64;
        height = 48;
        break;
    case DGX_SSD1306_72X40:
        width  = 72;
        height = 40;
        break;
    default:
        ESP_LOGE(TAG, "Unsupported SSD1306 resolution");
        return NULL;
    }
    dgx_bw_vscreen_t *bw_scr = (dgx_bw_vscreen_t *)dgx_bw_init_with(width, height, bus->memory_allocator);
    if (bw_scr == NULL) {
        ESP_LOGE(TAG, "BW screen initialization failed");
        return NULL;
    }
    dgx_ssd1306_t *scr = (dgx_ssd1306_t *)calloc(1, sizeof(dgx_ssd1306_t));
    if (scr == NULL) {
        ESP_LOGE(TAG, "SSD1306 screen structure memory allocation failed");
        bw_scr->base.destroy((dgx_screen_t **)&bw_scr);
        return NULL;
    }
    scr->base = *bw_scr;
    free(bw_scr);
    scr->base.base.screen_name    = "SSD1306";
    scr->base.base.screen_subtype = DgxVirtualBackScreen;
    dgx_screen_dirty_clear(&scr->base.base); /* nothing changed yet */
    scr->base.base.update_screen  = dgx_ssd1306_update_screen;
    scr->base.base.destroy        = dgx_ssd1306_destroy_screen;
    scr->base.base.control        = &dgx_ssd1306_control;
    scr->rst                      = rst;
    scr->bus                      = bus;
    if (bus->bus_type == DGX_BUS_I2C) {
        dgx_i2c_bus_t *i2c_bus = (dgx_i2c_bus_t *)bus;
        i2c_bus->data_stream   = SSD1306_CONTROL_BYTE_DATA_STREAM;
        i2c_bus->cmd_stream    = SSD1306_CONTROL_BYTE_CMD_STREAM;
        i2c_bus->cmd_single    = SSD1306_CONTROL_BYTE_CMD_SINGLE;
        if (bus->buffer_len == 0) {
            bus->buffer_len = 1 + width * ((height + 7) / 8);
            bus->buffer     = bus->memory_allocator((uint32_t)bus->buffer_len); /* the bus grows it with realloc() and frees it */
            if (bus->buffer == NULL) {
                ESP_LOGE(TAG, "SSD1306 I2C buffer allocation failed");
                bus->buffer_len = 0;
                dgx_ssd1306_destroy_screen((dgx_screen_t **)&scr);
                return NULL;
            }
        }
    }
    const lcd_init_cmd_t *lcd_init_cmds = st_init_cmds;

    if (rst != GPIO_NUM_NC) {
        // Initialize non-SPI GPIOs
        dgx_gpio_set_direction(rst, GPIO_MODE_OUTPUT);
        // Reset the display
        dgx_gpio_set_level(rst, 1);
        dgx_delay(10);
        dgx_gpio_set_level(rst, 0);
        dgx_delay(10);
        dgx_gpio_set_level(rst, 1);
    }
    // Send all the commands
    uint8_t adj_data[1];
    for (uint8_t cidx = 0; lcd_init_cmds[cidx].databytes != 0xff; ++cidx) {
        uint8_t cmd = lcd_init_cmds[cidx].cmd;
        if (cmd == SSD1306_CMD_DISPLAY_ON && resolution == DGX_SSD1306_72X40) {
            /*
             * The 0.42" glass of 72x40 has nothing at the IREF pin of its controller: with the reference taken
             * from the pin, as after a reset, the picture is dim and the contrast changes nothing but 0, which
             * turns it off. With the reference inside the controller it is as bright as it is meant to be.
             */
            static const uint8_t iref[2] = {SSD1306_CMD_SET_IREF, 0x30};
            bus->write_commands(scr->bus, iref, 16u);
        }
        ESP_LOGD(TAG, "Sending init command: 0x%02x", cmd);
        scr->bus->write_command(scr->bus, cmd);
        uint8_t const *data = lcd_init_cmds[cidx].data;
        if (cmd == SSD1306_CMD_SET_CHARGE_PUMP) {
            data = adj_data;
            if (ext_vcc) {
                *adj_data = 0x10;
            } else {
                *adj_data = 0x14;
            }
            // } else if (cmd == SSD1306_CMD_SET_DISPLAY_OFFSET) {
        } else if (cmd == SSD1306_CMD_SET_MUX_RATIO) {
            *adj_data = height - 1;
            data      = adj_data;
        } else if (cmd == SSD1306_CMD_SET_COM_PIN_MAP) {
            if (height == 64 || height == 48 || height == 40) {
                *adj_data = 0x12;
                data      = adj_data;
            }
        } else if (cmd == SSD1306_CMD_SET_CONTRAST) {
            if (height == 64 || height == 48) {
                data = adj_data;
                if (ext_vcc) {
                    *adj_data = 0x9f;
                } else {
                    *adj_data = 0xcf;
                }
            } else if (height != 32) {
                data = adj_data;
                if (ext_vcc) {
                    *adj_data = 0x10;
                } else {
                    *adj_data = 0xaf;
                }
            }
        } else if (cmd == SSD1306_CMD_SET_PRECHARGE) {
            data = adj_data;
            if (ext_vcc) {
                *adj_data = 0x22;
            } else {
                *adj_data = 0xF1;
            }
        }
        if (lcd_init_cmds[cidx].databytes != 0) {
            bus->write_commands(scr->bus, data, lcd_init_cmds[cidx].databytes * 8u);
        }
        if (lcd_init_cmds[cidx].delay) {
            int ms = lcd_init_cmds[cidx].delay == 255 ? 500 : lcd_init_cmds[cidx].delay;
            dgx_delay(ms);
        }
    }
    return (dgx_screen_t *)scr;
}

/* deprecated until DGX 1.0: dgx_screen_orientation() */
void dgx_ssd1306_orientation(dgx_screen_t *scr, dgx_orientation_t dir_x, dgx_orientation_t dir_y, bool swap_xy)
{
    ssd1306_orientation(scr, dir_x, dir_y, swap_xy);
}
