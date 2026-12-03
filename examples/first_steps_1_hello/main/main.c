/*
 * First steps, 1: a screen and a greeting.
 *
 * The board gives its display, set up by its own pins and driver: the program never names them, so the same code runs
 * on the CYD, on any other board of jef-sure/boards, and on the computer in a window. On the screen DGX paints the
 * background, writes a greeting in the middle and the name of the board at the bottom.
 */
#include <stdio.h>

#include "boards.h"
#include "boards_dgx.h"
#include "dgx_draw.h"
#include "dgx_font.h"
#include "fonts/DejaVuSansBook32.h"
#include "fonts/TerminusTTFMedium12.h"

/* the fonts main/CMakeLists.txt asks for, made while the program is built; there is no such file while it asks for none */
#if __has_include("dgx_fonts.h")
#include "dgx_fonts.h"
#endif
#if defined(DGX_FONT_GREETING_MADE)
#define GREETING_FONT dgx_font_greeting /* soft edges, the letters main/CMakeLists.txt gives it */
#else
#define GREETING_FONT DejaVuSansBook32 /* comes with DGX: the letters of English, hard edges */
#endif

/*
 * Make it yours: your name and the colors, red, green and blue from 0 to 255. A name in letters other than English
 * needs the font of main/CMakeLists.txt.
 */
static const char *const NAME       = "World";
static const int         PAPER[3]   = {25, 25, 112};
static const int         INK[3]     = {255, 215, 0};

/* a line of text with its middle at x: the font measures it first */
static void centered(const dgx_font_context_t *ctx, int x, int y, const char *text)
{
    int       top, height;
    const int width = dgx_font_bounds(ctx, text, &top, &height);
    dgx_font_draw(ctx, x - width / 2, y, text);
}

void app_main(void)
{
    const board_info_t *board   = board_info();
    board_display_t     display = {0};
    if (!board_display_init(&display)) {
        printf("%s has no display\n", board->title);
        return;
    }
    dgx_screen_t *screen = board_dgx_screen(&display);
    printf("%s: a display of %d x %d pixels, %d bits a pixel\n", board->title, screen->width, screen->height, screen->color_bits);

    /* a color is made for the screen it goes on: a display may take 16 bits a pixel, 18 or 24 */
    const uint32_t paper   = dgx_screen_rgb(screen, PAPER[0], PAPER[1], PAPER[2]);
    const uint32_t letters = dgx_screen_rgb(screen, INK[0], INK[1], INK[2]);
    const uint32_t gray    = dgx_screen_rgb(screen, 160, 160, 170);

    /* the whole screen in the color of the paper */
    dgx_fill_rectangle(screen, 0, 0, screen->width, screen->height, paper);

    /*
     * two lines in the middle: y is the base line, the line the letters stand on. Soft edges are mixed with the paper:
     * a display cannot tell what lies under a letter, so the program names it, bg with DGX_FONT_BG.
     */
    const dgx_font_context_t big = {.scr = screen, .font = &GREETING_FONT, .color = letters, .bg = paper, .flags = DGX_FONT_BG};
    centered(&big, screen->width / 2, screen->height / 2 - 4, "Hello,");
    char line[64];
    snprintf(line, sizeof line, "%s!", NAME);
    centered(&big, screen->width / 2, screen->height / 2 + 36, line);

    /* small at the bottom: the board the program runs on */
    const dgx_font_context_t small = {.scr = screen, .font = &TerminusTTFMedium12, .color = gray};
    centered(&small, screen->width / 2, screen->height - 8, board->title);
}
