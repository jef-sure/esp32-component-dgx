#pragma once
#include "dgx_screen.h"
#include "bus/dgx_bus_protocols.h"
#include "dgx_arch.h"
#include "driver/gpio.h"

#ifdef __cplusplus
// @formatter:off
extern "C" {
// @formatter:on
#endif

/**
 * @brief How the panel changes to a new picture: the waveforms of the controller.
 *
 * The times are those of the whole panel of an M5Paper, 960x540, at room
 * temperature; a small area takes nearly as long. A mode of fewer grays
 * gets those of the picture rounded to its own.
 *
 * The values are the numbers of the controller. LovyanGFX and ESPHome call
 * mode 6 DU4 and mode 7 A2; on the panel 6 is the one of black and white
 * and 7 the one of four grays.
 */
typedef enum dgx_it8951_mode_t {
    DGX_IT8951_DU   = 1, ///< black and white, 0.25 s, no flash: input, a clock
    DGX_IT8951_GC16 = 2, ///< 16 grays, 0.47 s, the area flashes: pictures; leaves the least of the picture before
    DGX_IT8951_GL16 = 3, ///< 16 grays, 0.47 s: text on white
    DGX_IT8951_A2   = 6, ///< black and white, 0.15 s: fast changes; leaves the most of the picture before
    DGX_IT8951_DU4  = 7, ///< 4 grays, 0.31 s: text with soft edges in menus
} dgx_it8951_mode_t;

/**
 * @brief Show what has been drawn since the last refresh.
 *
 * The rectangle around everything drawn is sent to the controller, 112 ms
 * for the whole of 960x540 at 20 MHz, and the panel starts changing it.
 * The call returns then; dgx_it8951_busy() tells when the panel has
 * finished. With nothing drawn it does nothing.
 *
 * Areas that do not overlap change at the same time, up to 16 of them. An
 * area over one that is still changing waits until the panel has finished,
 * and so may one in black and white after one in grays, or the other way
 * round. Drawing never waits.
 *
 * Grays that a mode rounded are still in the picture: the next refresh in
 * a mode of 16 grays shows them as well.
 *
 * DU, GC16 and GL16 take the panel from any gray; A2 only from black and
 * white, so show the area by DU or GC16 in black and white before the first A2.
 *
 * @param scr  Screen created by dgx_it8951_init().
 * @param mode How the panel changes, one of dgx_it8951_mode_t.
 */
void dgx_it8951_refresh(dgx_screen_t *scr, dgx_it8951_mode_t mode);

/**
 * @brief Show a rectangle of the screen, drawn on or not.
 *
 * As dgx_it8951_refresh(), for a rectangle of the program's choice, cut by
 * the screen. What was drawn outside it waits for the next refresh. The
 * whole screen in DGX_IT8951_GC16, twice in a row, clears the traces of the
 * pictures before; once leaves some of them.
 *
 * @param scr  Screen created by dgx_it8951_init().
 * @param x,y  The top-left corner.
 * @param w,h  The size; nothing happens when either is not positive.
 * @param mode How the panel changes, one of dgx_it8951_mode_t.
 */
void dgx_it8951_refresh_area(dgx_screen_t *scr, int x, int y, int w, int h, dgx_it8951_mode_t mode);

/**
 * @brief Tell whether the panel is still changing.
 *
 * Asks the controller over SPI. Wait until this is false before turning the
 * power of the panel off.
 *
 * @param scr Screen created by dgx_it8951_init().
 * @return true while a refresh is under way.
 */
bool dgx_it8951_busy(dgx_screen_t *scr);

/**
 * @brief Clear the panel to white, whatever it shows, in 1.4 s.
 *
 * Call it once after the power of the panel has been off: the controller
 * does not know then what the panel shows. The picture of the screen stays,
 * and the next dgx_it8951_refresh() shows the whole of it.
 *
 * @param scr Screen created by dgx_it8951_init().
 */
void dgx_it8951_clear(dgx_screen_t *scr);

/**
 * @brief Put the controller to sleep once the panel has finished.
 *
 * The panel keeps its picture and the controller its memory. The next
 * refresh wakes the controller by itself, in 20 to 40 ms.
 *
 * @param scr Screen created by dgx_it8951_init().
 */
void dgx_it8951_sleep(dgx_screen_t *scr);

/**
 * @brief Create a screen of an e-paper panel behind an IT8951 on SPI, the M5Paper among them.
 *
 * The controller has no D/C line: the bus is one of dgx_spi_init() with
 * GPIO_NUM_NC for it, or of dgx_spi_init_on_bus() next to an SD card. MISO
 * has to be wired, as the size of the panel and the end of a refresh are
 * read from the controller. It takes writes and reads at 20 MHz.
 *
 * A color is a gray, 0 (black) to 15 (white), in the high nibble:
 * `15 << 4`; dgx_screen_rgb() gives the gray of a color. The picture is a
 * virtual screen of 4 bits a pixel, 260 KB for 960x540, which takes PSRAM.
 * A new screen is white; drawing changes the picture in memory only, and
 * the panel shows it after dgx_it8951_refresh().
 *
 * Turn the power of the panel on before the call. It waits for the
 * controller to start, 0.9 s on an M5Paper: an HRDY line that stays low
 * keeps it waiting, with an error in the log every minute or two. The voltage
 * VCOM of the panel is left as the controller has it.
 *
 * @param bus  Bus backend returned by dgx_spi_init() and its kin; its buffer holds two rows of the panel at least.
 * @param rst  Reset GPIO; GPIO_NUM_NC if the line is not wired, as on the M5Paper.
 * @param hrdy HRDY GPIO, high when the controller takes a command, an input; it has to be wired.
 * @return Newly allocated screen, or NULL on failure. Free with dgx_screen_destroy(), which waits for a refresh
 *         under way to end.
 */
dgx_screen_t *dgx_it8951_init(dgx_bus_protocols_t *bus, gpio_num_t rst, gpio_num_t hrdy);

#ifdef __cplusplus
// @formatter:off
    }
    // @formatter:on
#endif
