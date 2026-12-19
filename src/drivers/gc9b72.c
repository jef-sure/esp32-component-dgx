/*
 * gc9b72.c
 *
 *  The GC9B72 of round 360x360 panels, such as the 2.1" modules on SPI.
 *  The glass fills the controller memory, so the window always starts at
 *  the memory origin and every orientation is a change of MADCTL alone.
 *
 *  The init sequence is the one of VIEWE's esp_lcd_gc9b72 component
 *  (vendor_specific_init_default, for 360x360 panels): the inter registers
 *  opened by FEh and EFh, the timings, the power and the gamma, TE on, the
 *  inter registers closed by FEh and EEh, then sleep out. That component
 *  sends MADCTL and COLMOD ahead of its table; here they open it. A module
 *  with other glass passes its own table to dgx_panel_init() in a copy of
 *  dgx_panel_gc9b72.
 *
 *  With the columns split into pairs, 0 and 1, 2 and 3 and so on, a window
 *  one row high whose pixels fall into exactly three pairs (5 pixels from
 *  any column, 4 from an odd one or 6 from an even one) comes out wrong on
 *  the glass when it comes on the row below the window before it: pixels of it
 *  go missing or shift sideways. The runs
 *  of a letter are such windows, one under another. Any other width, a
 *  window of two rows or more, and the same windows written from the bottom
 *  row up come out right, at any SPI clock from 5 to 40 MHz. The panel gets
 *  such a window as two, of one pair and of two
 *  (DGX_PANEL_SPLIT_THREE_PAIRS); checked on a 2.1" module.
 */

#include "drivers/gc9b72.h"

#include "drivers/dgx_lcd_init.h"
#include "drivers/dgx_panel.h"

// GC9B72 commands of the MIPI set
#define GC9B72_SLPOUT 0x11 // Sleep out
#define GC9B72_DISPON 0x29 // Display on
#define GC9B72_TEON   0x35 // Tearing effect line on
#define GC9B72_MADCTL 0x36 // Memory data access control
#define GC9B72_COLMOD 0x3A // Interface pixel format
#define GC9B72_INTER  0xFE // with EFh after it opens the inter registers, with EEh closes them

/* the parameters of 6Eh: 32 bytes, more than a command of the table holds, so they come from here */
static uint8_t *gc9b72_6e(dgx_screen_with_bus_t *scr, const struct _dgx_lcd_init_cmd_t *init_cmd)
{
    static const uint8_t data[32] = {0x0B, 0x0B, 0x09, 0x09, 0x13, 0x13, 0x11, 0x11, 0x16, 0x15, 0x01, 0x04, 0x00, 0x0D, 0x1D, 0x00,
                                     0x00, 0x1D, 0x0D, 0x00, 0x04, 0x08, 0x15, 0x16, 0x12, 0x12, 0x14, 0x14, 0x0A, 0x0A, 0x0C, 0x0C};
    (void)scr;
    (void)init_cmd;
    return (uint8_t *)data;
}

static const dgx_lcd_init_cmd_t gc9b72_init_cmds[] = {
    {GC9B72_MADCTL, dgx_panel_adj_madctl, 1,    0,   {0}                                                                       }, // upright, in the color order of the screen
    {GC9B72_COLMOD, dgx_panel_adj_colmod, 1,    0,   {0x55}                                                                    }, // 55h for 16 bits, 66h for 18
    {GC9B72_INTER,  0,                    0,    0,   {0}                                                                       }, //
    {0xEF,          0,                    0,    0,   {0}                                                                       }, // the inter registers open
    {0x80,          0,                    1,    0,   {0x19}                                                                    }, //
    {0x82,          0,                    1,    0,   {0x09}                                                                    }, //
    {0x83,          0,                    1,    0,   {0x03}                                                                    }, //
    {0x88,          0,                    1,    0,   {0x00}                                                                    }, //
    {0x89,          0,                    1,    0,   {0x38}                                                                    }, //
    {0x8A,          0,                    1,    0,   {0x40}                                                                    }, //
    {0x8B,          0,                    1,    0,   {0x0A}                                                                    }, //
    {0x8C,          0,                    1,    0,   {0x00}                                                                    }, //
    {0x81,          0,                    1,    0,   {0xFF}                                                                    }, //
    {0x84,          0,                    1,    0,   {0xFF}                                                                    }, //
    {0x85,          0,                    1,    0,   {0xFF}                                                                    }, //
    {0x86,          0,                    1,    0,   {0xFF}                                                                    }, //
    {0x87,          0,                    1,    0,   {0xFF}                                                                    }, //
    {0x8E,          0,                    1,    0,   {0xFF}                                                                    }, //
    {0x8F,          0,                    1,    0,   {0xFF}                                                                    }, //
    {0x98,          0,                    1,    0,   {0x3E}                                                                    }, //
    {0x99,          0,                    1,    0,   {0x3E}                                                                    }, //
    {0x7D,          0,                    1,    0,   {0x72}                                                                    }, //
    {0x70,          0,                    10,   0,   {0x02, 0x03, 0x03, 0x06, 0x03, 0x03, 0x09, 0x07, 0x09, 0x03}              }, //
    {0x90,          0,                    4,    0,   {0x06, 0x06, 0x01, 0x01}                                                  }, //
    {0x93,          0,                    3,    0,   {0x02, 0xFF, 0x00}                                                        }, //
    {0xCB,          0,                    1,    0,   {0x02}                                                                    }, //
    {0xFB,          0,                    2,    0,   {0x00, 0x00}                                                              }, //
    {0xF6,          0,                    1,    0,   {0xC0}                                                                    }, //
    {0x6C,          0,                    7,    0,   {0x00, 0x00, 0x22, 0x00, 0xCC, 0x04, 0x58}                                }, //
    {0xAA,          0,                    2,    0,   {0x0B, 0x00}                                                              }, //
    {0xEC,          0,                    1,    0,   {0x07}                                                                    }, //
    {0xF9,          0,                    1,    0,   {0x40}                                                                    }, //
    {0xEB,          0,                    2,    0,   {0x01, 0x67}                                                              }, //
    {0x74,          0,                    6,    0,   {0x01, 0x60, 0x00, 0x00, 0x00, 0x00}                                      }, //
    {0xB5,          0,                    3,    0,   {0x14, 0x14, 0x14}                                                        }, //
    {0x6E,          gc9b72_6e,            32,   0,   {0}                                                                       }, // 32 bytes, more than the table holds
    {0x60,          0,                    4,    0,   {0x38, 0x1C, 0x13, 0x56}                                                  }, //
    {0x61,          0,                    4,    0,   {0xF8, 0x0A, 0x13, 0x56}                                                  }, //
    {0x62,          0,                    4,    0,   {0xF8, 0x0B, 0x13, 0x56}                                                  }, //
    {0x63,          0,                    4,    0,   {0x38, 0x1C, 0x13, 0x56}                                                  }, //
    {0x64,          0,                    6,    0,   {0x38, 0x20, 0x72, 0xF8, 0x13, 0x56}                                      }, //
    {0x65,          0,                    6,    0,   {0x78, 0x1A, 0x70, 0x0B, 0x56, 0x13}                                      }, //
    {0x66,          0,                    6,    0,   {0x38, 0x24, 0x72, 0xFC, 0x13, 0x56}                                      }, //
    {0x68,          0,                    7,    0,   {0xB3, 0x08, 0x0E, 0x08, 0x0E, 0x0A, 0x0A}                                }, //
    {0x69,          0,                    7,    0,   {0xB3, 0x08, 0x0E, 0x08, 0x0E, 0x0A, 0x0A}                                }, //
    {0x6A,          0,                    2,    0,   {0x00, 0x00}                                                              }, //
    {0x7C,          0,                    2,    0,   {0xB6, 0x29}                                                              }, //
    {0xAC,          0,                    1,    0,   {0x40}                                                                    }, //
    {0xC3,          0,                    1,    0,   {0x1A}                                                                    }, // power
    {0xC4,          0,                    1,    0,   {0x24}                                                                    }, //
    {0xC9,          0,                    1,    0,   {0x2F}                                                                    }, //
    {0xF0,          0,                    6,    0,   {0x11, 0x17, 0x08, 0x06, 0x05, 0x38}                                      }, // gamma
    {0xF1,          0,                    6,    0,   {0x4D, 0x72, 0x72, 0x2D, 0x34, 0x8F}                                      }, //
    {0xF2,          0,                    6,    0,   {0x11, 0x17, 0x08, 0x06, 0x05, 0x38}                                      }, //
    {0xF3,          0,                    6,    0,   {0x4D, 0x72, 0x72, 0x2D, 0x34, 0x8F}                                      }, //
    {0xB4,          0,                    1,    0,   {0x0A}                                                                    }, //
    {GC9B72_TEON,   0,                    1,    0,   {0x00}                                                                    }, // TE: a pulse at the start of every frame
    {GC9B72_INTER,  0,                    0,    0,   {0}                                                                       }, //
    {0xEE,          0,                    0,    0,   {0}                                                                       }, // the inter registers closed
    {GC9B72_SLPOUT, 0,                    0,    120, {0}                                                                       }, //
    {0,             0,                    0xff, 0,   {0}                                                                       }  // Stop
};

/* the display is turned on once its memory is cleared, so whatever was left in it is never shown */
static const dgx_lcd_init_cmd_t gc9b72_on_cmds[] = {
    {GC9B72_DISPON, 0, 0,    20, {0}}, //
    {0,             0, 0xff, 0,  {0}}  // Stop
};

/*
 * The controller memory is 360 columns by 360 rows, the size of the glass.
 * Upright is MADCTL 0 with the colors in RGB order, as VIEWE's component
 * sets it up.
 */
const dgx_panel_t dgx_panel_gc9b72 = {
    .name           = "GC9B72",
    .width          = 360,
    .height         = 360,
    .colmod         = {0, 0x55, 0x66},
    .madctl         = 0x00,
    .reset_low_ms   = 10,
    .reset_after_ms = 120,
    .flags          = DGX_PANEL_CLEAR_FIRST | DGX_PANEL_SPLIT_THREE_PAIRS,
    .init           = gc9b72_init_cmds,
    .on             = gc9b72_on_cmds,
};

dgx_screen_t *dgx_gc9b72_init(dgx_bus_protocols_t *bus, gpio_num_t rst, gpio_num_t backlight, uint8_t color_bits, dgx_color_order_t cbo)
{
    return dgx_panel_init(bus, &dgx_panel_gc9b72, rst, backlight, color_bits, cbo);
}
