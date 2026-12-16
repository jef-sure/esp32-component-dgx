#include "drivers/st7920.h"

#include <string.h>

#include "dgx_arch.h"
#include "dgx_bits.h"
#include "dgx_screen_functions.h"
#include "drivers/dgx_lcd_init.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "dgx_vscreen.h"
#include "../vscreen/dgx_soft_turn_priv.h"
#include "dgx_backlight_priv.h"
#include "../dgx_clip_priv.h"

/**
 * @brief chip information definition
 */

#define CHIP_NAME          "Sitronix ST7920" /**< chip name */
#define MANUFACTURER_NAME  "Sitronix"        /**< manufacturer name */
#define SUPPLY_VOLTAGE_MIN 2.7f              /**< chip min supply voltage */
#define SUPPLY_VOLTAGE_MAX 4.5f              /**< chip max supply voltage */
#define MAX_CURRENT        0.45f             /**< chip max current */
#define TEMPERATURE_MIN    -30.0f            /**< chip min operating temperature */
#define TEMPERATURE_MAX    85.0f             /**< chip max operating temperature */
#define DRIVER_VERSION     1000              /**< driver version */

// ST7920 Commands

/**
 * @brief command definition
 */
#define ST7920_CMD_BASIC_DISPLAY_CLEAR                 0x01 /**< display clear command */
#define ST7920_CMD_BASIC_RETURN_HOME                   0x02 /**< return home command */
#define ST7920_CMD_BASIC_ENTRY_MODE_SET                0x04 /**< entry mode set command */
#define ST7920_CMD_BASIC_ENTRY_MODE_SET_LR             0x06 /**< entry mode set command */
#define ST7920_CMD_BASIC_DISPLAY_CONTROL               0x08 /**< display control command */
#define ST7920_CMD_BASIC_DISPLAY_CONTROL_ON_NORM       0x0C /**< display control command */
#define ST7920_CMD_BASIC_CURSOR_DISPLAY_CONTROL        0x10 /**< cursor display control command */
#define ST7920_CMD_BASIC_FUNCTION_SET                  0x20 /**< function set command */
#define ST7920_CMD_BASIC_FUNCTION_8BIT                 0x30 /**< function set command */
#define ST7920_CMD_BASIC_EXT_FUNCTION_SET              0x24 /**< function set command */
#define ST7920_CMD_BASIC_SET_CGRAM                     0x40 /**< set cgram command */
#define ST7920_CMD_BASIC_SET_DDRAM                     0x80 /**< set ddram command */
#define ST7920_CMD_EXT_STANFBY                         0x01 /**< standby command */
#define ST7920_CMD_EXT_SCROLL_RAM_ADDRESS_SELECT       0x02 /**< scroll or ram address select command */
#define ST7920_CMD_EXT_REVERSE                         0x04 /**< reverse command */
#define ST7920_CMD_EXT_FUNCTION_SET                    0x20 /**< extended function command */
#define ST7920_CMD_EXT_FUNCTION_8BIT                   0x34 /**< extended function command */
#define ST7920_CMD_EXT_GRAPHICS_ON                     0x36 /**< extended function command */
#define ST7920_CMD_EXT_SET_SCROLL_ADDRESS              0x40 /**< set scroll address command */
#define ST7920_CMD_EXT_SET_GRAPHIC_DISPLAY_RAM_ADDRESS 0x80 /**< set graphic display ram address command */

#define ST7920_COMMAND_DATA_DELAY_US 10

/*
Graphic RAM(GDRAM)
Graphic display RAM supports 64x256 bits bit-mapped memory space. GDRAM address is set by writing 2
consecutive bytes for vertical address and horizontal address. Two-bytes data write to GDRAM for one address.
Address counter will automatically increase by one for the next two-byte data. The procedure is as followings.
    1. Set vertical address(Y)for GDRAM
    2. Set horizontal address(X)for GDRAM
    3. Write D15〜D8 to GDRAM 中(first byte)
    4. Write D7〜D0 to GDRAM 中(second byte)
*/

#define LCD_LINE0 0x80
#define LCD_LINE1 0x90
#define LCD_LINE2 0x88
#define LCD_LINE3 0x98

#define ST7920_INTERFACE_BUS_BIT_4 0x00 /**< 4 bit */
#define ST7920_INTERFACE_BUS_BIT_8 0x01 /**< 8 bit */

// ST7920 display is 128x64, GDRAM is organized as 64 rows x 8 addresses (each address = 2 bytes = 16 pixels)
#define ST7920_WIDTH              128
#define ST7920_HEIGHT             64
#define ST7920_BYTES_PER_ROW      (ST7920_WIDTH / 8)
#define ST7920_ADDRESSES_PER_ROW  8  // 128 pixels / 16 pixels per address = 8 addresses
#define ST7920_PIXELS_PER_ADDRESS 16 // Each address = 2 bytes = 16 pixels

typedef struct _dgx_st7920_t
{
    dgx_vscreen_t        base;
    dgx_bus_protocols_t *bus;
    gpio_num_t           rst;
    gpio_num_t           cs;
    gpio_num_t           backlight;
} dgx_st7920_t;

static const char TAG[] = "DGX ST7920";

static const struct
{
    uint8_t cmd;
    int32_t delay; // in microseconds
} st_init_cmds[] = {
    //
    {ST7920_CMD_BASIC_FUNCTION_8BIT,           150 }, //
    {ST7920_CMD_BASIC_FUNCTION_8BIT,           150 }, //
    {ST7920_CMD_BASIC_DISPLAY_CLEAR,           150 }, //
    {ST7920_CMD_BASIC_ENTRY_MODE_SET_LR,       2000}, //
    {ST7920_CMD_BASIC_DISPLAY_CONTROL_ON_NORM, 2000}, //
    {ST7920_CMD_EXT_FUNCTION_8BIT,             2000}, //
    {ST7920_CMD_EXT_GRAPHICS_ON,               2000}, //
    {0,                                        -1  }  // Stop
};

// END OF COMMAND LIST

/* the chip select around a transfer, when it is wired: a panel with its CS tied high takes every transfer */
static void dgx_st7920_select(const dgx_st7920_t *scr, uint32_t level)
{
    if (scr->cs >= 0) dgx_gpio_set_level(scr->cs, level);
}

/*
 * A transfer with the panel selected. Its chip select is high for "selected",
 * which the SPI driver cannot give, so it is a pin of its own; the bus is
 * taken before it goes up and let go of after it is down, so a transfer of
 * another device on the bus never reaches the panel selected.
 */
static void dgx_st7920_send(dgx_st7920_t *scr, const uint8_t *data, uint32_t bits)
{
    dgx_bus_protocols_t *bus = scr->bus;
    if (bus->hold) bus->hold(bus);
    dgx_st7920_select(scr, 1);
    bus->write_data(bus, data, bits);
    if (bus->sync_write) bus->sync_write(bus);
    dgx_st7920_select(scr, 0);
    if (bus->release) bus->release(bus);
}

static void dgx_st7920_send_byte(dgx_st7920_t *scr, uint8_t data, uint8_t rs)
{
    uint8_t command[3];
    command[0] = 0xf8 | (rs ? 0x02 : 0x00); // RS = 1 for data, 0 for command
    command[1] = data & 0xf0;               // upper nibble
    command[2] = (data << 4) & 0xf0;        // lower nibble
    dgx_st7920_send(scr, command, 3 * 8);
}

static void dgx_st7920_send_command(dgx_st7920_t *scr, uint8_t cmd)
{
    dgx_st7920_send_byte(scr, cmd, 0);
}

// Set GDRAM address (vertical Y: 0-63, horizontal X: 0-15, each address holds 2 bytes = ST7920_PIXELS_PER_ADDRESS
// pixels) Note: Address setting uses RS=0 (command mode), but data writes use RS=1 (data mode)
static void dgx_st7920_set_gdram_address(dgx_st7920_t *scr, uint8_t y, uint8_t x)
{
    /*
     * A 128x64 panel is driven as two halves of 128x32 side by side in the
     * GDRAM: its rows 32 to 63 are rows 0 to 31, eight addresses (128
     * pixels) to the right. The datasheet does not say so; it was found on
     * the panel.
     */
    if (y >= 32) {
        y -= 32;
        x += 8;
    }
    dgx_st7920_send_command(scr, ST7920_CMD_EXT_SET_GRAPHIC_DISPLAY_RAM_ADDRESS | (y & 0x3F));
    dgx_st7920_send_command(scr, ST7920_CMD_EXT_SET_GRAPHIC_DISPLAY_RAM_ADDRESS | (x & 0x0f));
}

/*
 * The controller cannot turn the picture: the screen is turned in software
 * while it is sent, see dgx_soft_turn_priv.h. The memory of the screen is
 * always rows of the screen, 128 bits each or 64 with the axes swapped, and
 * a row of the panel is gathered from it bit by bit.
 */
static inline bool dgx_st7920_panel_pixel(const dgx_screen_t *scr, const uint8_t *bits, int px, int py)
{
    int sx, sy;
    dgx_soft_turn_pixel(scr, ST7920_WIDTH, ST7920_HEIGHT, px, py, &sx, &sy);
    const size_t at = (size_t)sy * (size_t)scr->width + (size_t)sx;
    return (bits[at >> 3] & (0x80u >> (at & 7))) != 0;
}

// Update physical display from virtual buffer
static void dgx_st7920_update_screen(dgx_screen_t *_scr, int left, int right, int top, int bottom)
{
    dgx_st7920_t  *scr     = (dgx_st7920_t *)_scr;
    dgx_vscreen_t *vscreen = &scr->base;

    ESP_LOGD(TAG, "Updating screen: left=%d, right=%d, top=%d, bottom=%d", left, right, top, bottom);

    // Clip to the screen and turn to the panel
    if (!dgx_soft_turn_rect(_scr, ST7920_WIDTH, ST7920_HEIGHT, &left, &right, &top, &bottom)) return;
    const bool turned = dgx_soft_turned(_scr);

    int     addr_start = left / ST7920_PIXELS_PER_ADDRESS;
    int     addr_end   = right / ST7920_PIXELS_PER_ADDRESS;
    uint8_t row_bytes[ST7920_BYTES_PER_ROW * 2 + 1];
    for (int y = top; y <= bottom; y++) {
        // Set GDRAM address for the start of this row
        dgx_st7920_set_gdram_address(scr, y, addr_start);
        int idx_buf  = 1;
        row_bytes[0] = 0xfa; // Data write command
        for (int addr_x = addr_start; addr_x <= addr_end; addr_x++) {
            uint8_t pair[2];
            if (!turned) {
                uint32_t byte_offset = (addr_x * 2) + (y * ST7920_BYTES_PER_ROW);
                pair[0] = vscreen->v_array[byte_offset];
                pair[1] = vscreen->v_array[byte_offset + 1];
            } else {
                pair[0] = pair[1] = 0;
                for (int bit = 0; bit < ST7920_PIXELS_PER_ADDRESS; ++bit) {
                    if (dgx_st7920_panel_pixel(_scr, vscreen->v_array, addr_x * ST7920_PIXELS_PER_ADDRESS + bit, y)) {
                        pair[bit >> 3] |= (uint8_t)(0x80u >> (bit & 7));
                    }
                }
            }
            row_bytes[idx_buf++] = pair[0] & 0xf0;        //
            row_bytes[idx_buf++] = (pair[0] << 4) & 0xf0; //
            row_bytes[idx_buf++] = pair[1] & 0xf0;        //
            row_bytes[idx_buf++] = (pair[1] << 4) & 0xf0; //
        }
        // Send the row data
        dgx_st7920_send(scr, row_bytes, idx_buf * 8);
    }
}

// Initialize the display
/*
 * The picture off or on by the bit G of the extended function set, where the controller is left after the
 * start: off, the glass shows its text memory, which is empty. The memory of the picture is kept, and what is
 * written into it meanwhile is there when the picture is on again.
 */
static esp_err_t dgx_st7920_display(dgx_screen_t *scr_, bool on)
{
    dgx_st7920_send_command((dgx_st7920_t *)scr_, on ? ST7920_CMD_EXT_GRAPHICS_ON : ST7920_CMD_EXT_FUNCTION_8BIT);
    return ESP_OK;
}

static void st7920_orientation(dgx_screen_t *scr_, dgx_orientation_t dir_x, dgx_orientation_t dir_y, bool swap_xy);
static esp_err_t st7920_backlight(dgx_screen_t *scr, bool on);
static const dgx_screen_control_t dgx_st7920_control = {
    .orientation = st7920_orientation,
    .backlight   = st7920_backlight,
    .display     = dgx_st7920_display,
};

dgx_screen_t *dgx_st7920_init(dgx_bus_protocols_t *bus, gpio_num_t rst, gpio_num_t backlight, gpio_num_t cs)
{
    dgx_st7920_t *scr = (dgx_st7920_t *)calloc(1, sizeof(dgx_st7920_t));
    if (!scr) {
        ESP_LOGE(TAG, "Screen structure memory allocation failed");
        return NULL;
    }

    scr->cs        = cs;
    scr->rst       = rst;
    scr->backlight = backlight;
    scr->bus       = bus;

    // Initialize virtual screen (128x64, 1 bit per pixel, monochrome)
    dgx_screen_t *vscreen = dgx_vscreen_init(ST7920_WIDTH, ST7920_HEIGHT, 1, DgxScreenRGB);
    if (!vscreen) {
        ESP_LOGE(TAG, "Virtual screen initialization failed");
        free(scr);
        return NULL;
    }

    // Copy the vscreen structure
    scr->base = *(dgx_vscreen_t *)vscreen;
    free(vscreen);
    scr->base.base.screen_subtype = DgxVirtualBackScreen;
    dgx_screen_dirty_clear(&scr->base.base); /* nothing changed yet */
    scr->base.base.screen_name    = "ST7920";
    // Setup GPIO
    if (cs >= 0) {
        dgx_gpio_set_direction(cs, GPIO_MODE_OUTPUT);
        dgx_gpio_set_level(cs, 0);
    }

    // Reset the display
    if (rst >= 0) {
        dgx_delay(150); // wait for power to stabilize
        dgx_gpio_set_direction(rst, GPIO_MODE_OUTPUT);
        dgx_gpio_set_level(rst, 0);
        dgx_delay(100);
        dgx_gpio_set_level(rst, 1);
        dgx_delay(100);
    } else {
        /* no reset: the controller takes no command for 40 ms after its power comes up, and the program may start sooner */
        dgx_delay(50);
    }

    // Send initialization commands
    for (size_t cmd_idx = 0; st_init_cmds[cmd_idx].delay != -1; cmd_idx++) {
        dgx_delay_us(st_init_cmds[cmd_idx].delay);
        ESP_LOGD(TAG, "Sending init command: 0x%02x", st_init_cmds[cmd_idx].cmd);
        dgx_st7920_send_command(scr, st_init_cmds[cmd_idx].cmd);
    }
    dgx_delay(2);

    // Wire up function pointers - only override what's needed
    // vscreen already provides: set_area, write_area, set_pixel, get_pixel,
    //                            fill_rectangle, draw_line, circle, solid_circle, wait_buffer, destroy
    scr->base.base.update_screen = dgx_st7920_update_screen;
    scr->base.base.control       = &dgx_st7920_control;
    dgx_backlight_on_start(backlight);

    return (dgx_screen_t *)scr;
}

static void st7920_orientation(dgx_screen_t *scr_, dgx_orientation_t dir_x, dgx_orientation_t dir_y, bool swap_xy)
{
    dgx_soft_turn_set(scr_, ((dgx_st7920_t *)scr_)->base.v_array, ST7920_WIDTH, ST7920_HEIGHT, dir_x, dir_y, swap_xy);
    dgx_st7920_update_screen(scr_, 0, scr_->width - 1, 0, scr_->height - 1);
}

static esp_err_t st7920_backlight(dgx_screen_t *scr, bool on)
{
    return dgx_backlight_set(((dgx_st7920_t *)scr)->backlight, on);
}

/* deprecated until DGX 1.0: dgx_screen_orientation() and dgx_screen_backlight() */
void dgx_st7920_orientation(dgx_screen_t *scr, dgx_orientation_t dir_x, dgx_orientation_t dir_y, bool swap_xy)
{
    st7920_orientation(scr, dir_x, dir_y, swap_xy);
}

esp_err_t dgx_st7920_backlight(dgx_screen_t *scr, bool on)
{
    return st7920_backlight(scr, on);
}
