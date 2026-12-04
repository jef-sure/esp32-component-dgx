#include "drivers/ssd1351.h"

#include <stdlib.h>
#include <string.h>

#include "dgx_arch.h"
#include "dgx_bits.h"
#include "dgx_screen_functions.h"
#include "dgx_spi_area_protocol.h"
#include "drivers/dgx_lcd_init.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "../dgx_clip_priv.h"

#define SSD1351_CMD_SETCOLUMN 0x15       ///< See datasheet
#define SSD1351_CMD_SETROW 0x75          ///< See datasheet
#define SSD1351_CMD_WRITERAM 0x5C        ///< See datasheet
#define SSD1351_CMD_READRAM 0x5D         ///< Not currently used
#define SSD1351_CMD_SETREMAP 0xA0        ///< See datasheet
#define SSD1351_CMD_STARTLINE 0xA1       ///< See datasheet
#define SSD1351_CMD_DISPLAYOFFSET 0xA2   ///< See datasheet
#define SSD1351_CMD_DISPLAYALLOFF 0xA4   ///< Not currently used
#define SSD1351_CMD_DISPLAYALLON 0xA5    ///< Not currently used
#define SSD1351_CMD_NORMALDISPLAY 0xA6   ///< See datasheet
#define SSD1351_CMD_INVERTDISPLAY 0xA7   ///< See datasheet
#define SSD1351_CMD_FUNCTIONSELECT 0xAB  ///< See datasheet
#define SSD1351_CMD_DISPLAYOFF 0xAE      ///< See datasheet
#define SSD1351_CMD_DISPLAYON 0xAF       ///< See datasheet
#define SSD1351_CMD_PRECHARGE 0xB1       ///< See datasheet
#define SSD1351_CMD_DISPLAYENHANCE 0xB2  ///< Not currently used
#define SSD1351_CMD_CLOCKDIV 0xB3        ///< See datasheet
#define SSD1351_CMD_SETVSL 0xB4          ///< See datasheet
#define SSD1351_CMD_SETGPIO 0xB5         ///< See datasheet
#define SSD1351_CMD_PRECHARGE2 0xB6      ///< See datasheet
#define SSD1351_CMD_SETGRAY 0xB8         ///< Not currently used
#define SSD1351_CMD_USELUT 0xB9          ///< Not currently used
#define SSD1351_CMD_PRECHARGELEVEL 0xBB  ///< Not currently used
#define SSD1351_CMD_VCOMH 0xBE           ///< See datasheet
#define SSD1351_CMD_CONTRASTABC 0xC1     ///< See datasheet
#define SSD1351_CMD_CONTRASTMASTER 0xC7  ///< See datasheet
#define SSD1351_CMD_MUXRATIO 0xCA        ///< See datasheet
#define SSD1351_CMD_COMMANDLOCK 0xFD     ///< See datasheet
#define SSD1351_CMD_HORIZSCROLL 0x96     ///< Not currently used
#define SSD1351_CMD_STOPSCROLL 0x9E      ///< Not currently used
#define SSD1351_CMD_STARTSCROLL 0x9F     ///< Not currently used

/*
 * The remap of the upright picture: 64K colors (bits 7:6 01b), the COM lines
 * split odd and even (bit 5) and scanned from the last one (bit 4), the
 * colors C, B, A (bit 2). Adafruit_SSD1351 starts its modules so, with the
 * start line at 128, and the demo of the Waveshare module sends the same
 * remap: the top row of their glass is on the last COM line. The rows of the
 * screen going up scan from the first one.
 */
#define SSD1351_REMAP_UPRIGHT 0b01110100

typedef struct _dgx_ssd1351_t {
    dgx_screen_with_bus_t base;
    gpio_num_t rst;
    /* at 18 bits: the bytes of the pixels on their way, and how a screen with a bus sends them and is destroyed */
    uint8_t                    *wire;
    dgx_scr_write_area_func     send;
    dgx_scr_screen_destroy_func destroy;
} dgx_ssd1351_t;

static const char TAG[] = "DGX SSD 1351";

/*
 * At 18 bits the SSD1351 takes each channel in the low six bits of its byte
 * (Table 8-8 of its datasheet), where the panels of the display command set
 * take it in the high six, as DGX keeps it. The bytes go shifted down
 * through a buffer of the driver, and the pixels passed in are left as they
 * are.
 */
#define DGX_SSD1351_WIRE_BYTES 768u /* 256 pixels */

static void dgx_ssd1351_write_area_18(dgx_screen_t *_scr, uint8_t *data, uint32_t lenbits)
{
    dgx_ssd1351_t *scr   = (dgx_ssd1351_t *)_scr;
    uint32_t       bytes = lenbits / 8u;
    while (bytes) {
        const uint32_t n = bytes < DGX_SSD1351_WIRE_BYTES ? bytes : DGX_SSD1351_WIRE_BYTES;
        /* what was sent from the buffer before has gone */
        _scr->wait(_scr);
        for (uint32_t i = 0; i < n; ++i)
            scr->wire[i] = data[i] >> 2;
        scr->send(_scr, scr->wire, n * 8u);
        data += n;
        bytes -= n;
    }
}

static void dgx_ssd1351_destroy(dgx_screen_t **pscr)
{
    dgx_ssd1351_t *scr = (dgx_ssd1351_t *)*pscr;
    if (!scr) return;
    /* the last bytes may still be on their way */
    (*pscr)->wait(*pscr);
    free(scr->wire);
    scr->destroy(pscr);
}

static uint8_t *dgx_ssd1351_adj_madctl(dgx_screen_with_bus_t *scr, const struct _dgx_lcd_init_cmd_t *init_cmd) {
    static uint8_t adj_data[1];
    if (scr->scr.rgb_order == DgxScreenBGR)
        adj_data[0] = init_cmd->data[0] & ~0x4;
    else
        adj_data[0] = init_cmd->data[0];
    if (scr->scr.color_bits == 18) {
        adj_data[0] |= 0x80;
        adj_data[0] &= ~0x40;
    }  // else 16 bits
    return adj_data;
}

static const dgx_lcd_init_cmd_t st_init_cmds[] = {
    //
    {SSD1351_CMD_COMMANDLOCK, 0, 1, 0, {0x12}},                          //
    {SSD1351_CMD_COMMANDLOCK, 0, 1, 0, {0xB1}},                          //
    {SSD1351_CMD_DISPLAYOFF, 0, 0, 0, {0x00}},                           // Display off, no args
    {SSD1351_CMD_CLOCKDIV, 0, 1, 0, {0xF1}},                             // 7:4 = Oscillator Freq, 3:0 = CLK Div Ratio (A[3:0]+1 = 1..16)
    {SSD1351_CMD_MUXRATIO, 0, 1, 0, {127}},                              //
    {SSD1351_CMD_DISPLAYOFFSET, 0, 1, 0, {0x0}},                         //
    {SSD1351_CMD_SETGPIO, 0, 1, 0, {0x00}},                              //
    {SSD1351_CMD_FUNCTIONSELECT, 0, 1, 0, {0x01}},                       // internal (diode drop)
    {SSD1351_CMD_PRECHARGE, 0, 1, 0, {0x32}},                            //
    {SSD1351_CMD_VCOMH, 0, 1, 0, {0x05}},                                //
    {SSD1351_CMD_NORMALDISPLAY, 0, 0, 0, {0x00}},                        //
    {SSD1351_CMD_CONTRASTABC, 0, 3, 0, {0xD0, 0xD0, 0xD0}},              //
    {SSD1351_CMD_CONTRASTMASTER, 0, 1, 0, {0x0F}},                       //
    {SSD1351_CMD_SETVSL, 0, 3, 0, {0xA0, 0xB5, 0x55}},                   //
    {SSD1351_CMD_PRECHARGE2, 0, 1, 0, {0x01}},                           //
    {SSD1351_CMD_DISPLAYON, 0, 0, 255, {0x00}},                          // Main screen turn on
    {SSD1351_CMD_SETREMAP, dgx_ssd1351_adj_madctl, 1, 0, {SSD1351_REMAP_UPRIGHT}},  // 64K, enable split, scan from COM127, CBA (RGB)
    {SSD1351_CMD_STARTLINE, 0, 1, 0, {0x80}},                                       // as Adafruit_SSD1351 has it with that scan
    {0, 0, 0xff, 0, {0}}                                                 // Stop
};

// END OF COMMAND LIST

// Initialize the display
/* the picture on or off, the memory of the controller kept: no pixel is lit while it is off */
static esp_err_t dgx_ssd1351_display(dgx_screen_t *_scr, bool on) {
    dgx_ssd1351_t *scr = (dgx_ssd1351_t *)_scr;
    scr->base.bus->write_command(scr->base.bus, on ? SSD1351_CMD_DISPLAYON : SSD1351_CMD_DISPLAYOFF);
    /* a bus that sends a command together with its data holds it back until it knows there is none */
    if (scr->base.bus->sync_write) scr->base.bus->sync_write(scr->base.bus);
    return ESP_OK;
}

static esp_err_t dgx_ssd1351_level(dgx_screen_t *_scr, uint8_t level) {
    dgx_ssd1351_brightness(_scr, level);
    return ESP_OK;
}

static void ssd1351_orientation(dgx_screen_t *_scr, dgx_orientation_t dir_x, dgx_orientation_t dir_y, bool swap_xy);
static const dgx_screen_control_t dgx_ssd1351_control = {
    .orientation = ssd1351_orientation,
    .display     = dgx_ssd1351_display,
    .brightness  = dgx_ssd1351_level,
};

dgx_screen_t *dgx_ssd1351_init(dgx_bus_protocols_t *bus, gpio_num_t rst, uint8_t color_bits, dgx_color_order_t cbo) {
    if (!bus) {
        ESP_LOGE(TAG, "the bus of the display is not initialized");
        return NULL;
    }
    if (color_bits != 16 && color_bits != 18) {
        ESP_LOGE(TAG, "%u-bit color is not set up by this driver, only 16 and 18", (unsigned)color_bits);
        return NULL;
    }
    // Attach the LCD to the SPI bus
    dgx_ssd1351_t *scr = (dgx_ssd1351_t *)calloc(1, sizeof(dgx_ssd1351_t));
    if (!scr) {
        ESP_LOGE(TAG, "Screen structure memory allocation failed");
        return NULL;
    }
    if (color_bits == 18) {
        scr->wire = bus->memory_allocator(DGX_SSD1351_WIRE_BYTES);
        if (!scr->wire) {
            ESP_LOGE(TAG, "no memory for the bytes of 18-bit pixels");
            free(scr);
            return NULL;
        }
    }
    scr->rst = rst;
    scr->base.bus = bus;
    scr->base.scr.cg_row_shift = 0;
    scr->base.scr.cg_col_shift = 0;
    scr->base.scr.width = 128;
    scr->base.scr.height = 128;
    scr->base.scr.color_bits = color_bits;
    scr->base.scr.rgb_order = cbo;
    scr->base.scr.screen_name = "SSD 1351";
    scr->base.scr.screen_submodel = 0;
    scr->base.scr.screen_subtype = DgxPhysicalScreenWithBus;
    dgx_screen_dirty_clear(&scr->base.scr); /* nothing changed yet */
    scr->base.scr.control = &dgx_ssd1351_control;
    dgx_screen_with_bus_init_area(&scr->base, SSD1351_CMD_SETCOLUMN, SSD1351_CMD_SETROW, SSD1351_CMD_WRITERAM,
                                  DGX_SCREEN_AREA_PROTO_STD8);
    // Initialize non-SPI GPIOs
    if (rst >= 0) {
        dgx_gpio_set_direction(rst, GPIO_MODE_OUTPUT);
        // Reset the display
        dgx_gpio_set_level(rst, 1);
        dgx_delay(100);
        dgx_gpio_set_level(rst, 0);
        dgx_delay(100);
        dgx_gpio_set_level(rst, 1);
    }
    // Send all the commands
    dgx_lcd_init(&scr->base, st_init_cmds);
    dgx_scr_init_slow_bus_optimized_funcs((dgx_screen_t *)scr);
    if (scr->wire) {
        scr->send                = scr->base.scr.write_area;
        scr->destroy             = scr->base.scr.destroy;
        scr->base.scr.write_area = dgx_ssd1351_write_area_18;
        scr->base.scr.destroy    = dgx_ssd1351_destroy;
    }
    return (dgx_screen_t *)scr;
}

static void ssd1351_orientation(dgx_screen_t *_scr, dgx_orientation_t dir_x, dgx_orientation_t dir_y, bool swap_xy) {
    dgx_ssd1351_t *scr = (dgx_ssd1351_t *)_scr;
    uint8_t cmd = SSD1351_CMD_SETREMAP;
    uint8_t adj_data[1] = {
        SSD1351_REMAP_UPRIGHT  // 64K, enable split, scan from COM127, CBA (RGB)
    };
    _scr->dir_x = dir_x;
    _scr->dir_y = dir_y;
    _scr->swap_xy = swap_xy;
    dgx_screen_unclip(_scr);
    if (scr->base.scr.rgb_order == DgxScreenBGR) {
        adj_data[0] &= ~0x4;
    }
    if (_scr->color_bits == 18) {
        adj_data[0] |= 0x80;
        adj_data[0] &= ~0x40;
    }  // else 16 bits
    if (dir_x == DgxScreenRightLeft) {
        adj_data[0] |= 0x02;
    }
    if (dir_y == DgxScreenBottomTop) {
        adj_data[0] ^= 0x10;
    }
    if (swap_xy) {
        adj_data[0] |= 0x01;
    }
    scr->base.bus->write_command(scr->base.bus, cmd);
    scr->base.bus->write_data(scr->base.bus, adj_data, 8);
    cmd = SSD1351_CMD_STARTLINE;
    /* the start line goes with the scan, as Adafruit_SSD1351 sets it: 128 from the last COM line, 0 from the first */
    if (dir_y == DgxScreenBottomTop) {
        adj_data[0] = 0x00;
    } else {
        adj_data[0] = 0x80;
    }
    scr->base.bus->write_command(scr->base.bus, cmd);
    scr->base.bus->write_data(scr->base.bus, adj_data, 8);
    /*
     * With the axes swapped the SSD1351 writes its window a column of the
     * panel first, by the vertical increment of the address, and the window
     * stays one of panel columns and panel rows. A column of the panel is a
     * row of the screen then: the window is kept in the coordinates of the
     * screen, where the pixels come row after row, and goes to the panel
     * with its x bounds in the command of the rows and its y bounds in that
     * of the columns. So a window sent in pieces, as on P8, goes on where the
     * controller goes on. The bounds the controller holds belong to the
     * other command now, and none is taken as sent.
     */
    scr->base.xcmd_set = swap_xy ? SSD1351_CMD_SETROW : SSD1351_CMD_SETCOLUMN;
    scr->base.ycmd_set = swap_xy ? SSD1351_CMD_SETCOLUMN : SSD1351_CMD_SETROW;
    scr->base.cached_area.left = scr->base.cached_area.right = scr->base.cached_area.top = scr->base.cached_area.bottom = 0xffff;
}

void dgx_ssd1351_brightness(dgx_screen_t *_scr, uint8_t brightness) {
    dgx_ssd1351_t *scr = (dgx_ssd1351_t *)_scr;
    uint8_t cmd = SSD1351_CMD_CONTRASTMASTER;
    uint8_t adj_data[1] = {brightness >> 4};
    scr->base.bus->write_command(scr->base.bus, cmd);
    scr->base.bus->write_data(scr->base.bus, adj_data, 8);
}

/* deprecated until DGX 1.0: dgx_screen_orientation() */
void dgx_ssd1351_orientation(dgx_screen_t *scr, dgx_orientation_t dir_x, dgx_orientation_t dir_y, bool swap_xy)
{
    ssd1351_orientation(scr, dir_x, dir_y, swap_xy);
}
