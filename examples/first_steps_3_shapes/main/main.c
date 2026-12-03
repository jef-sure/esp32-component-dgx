/*
 * First steps, 3: shapes and colors.
 *
 * A picture made of the shapes of DGX: rectangles, circles, triangles, lines, thick lines and an arc. The sky, the sun
 * with its rays, the ground, a tree, a house with a roof, a door and a window, a flag on a pole. Every size and place
 * is counted from the size of the screen, so the picture fills a display of any size.
 */
#include <math.h>

#include "boards.h"
#include "boards_dgx.h"
#include "dgx_colors.h"
#include "dgx_draw.h"

static dgx_screen_t *screen;

/*
 * A color for this screen from red, green and blue. The named colors of dgx_colors.h take it as well:
 * DGX_GOLD(RGB) is the gold of CSS on a display of 16, 18 or 24 bits a pixel alike.
 */
#define RGB(r, g, b) dgx_screen_rgb(screen, r, g, b)

/*
 * Make it yours: the flag of your country, or anything else in its place. This one is the flag of the Soviet Union, by
 * the measures of its statute of 1955: a red cloth twice as long as high, and in the upper corner at the pole a sickle,
 * a hammer across it and a star over them. Every place of the emblem is a part of the height of the flag. A small
 * picture has rules of its own: the emblem is half as large again as the statute has it, from the top of its star,
 * and the sickle larger still, so that on a small display its blade stands apart from the head of the hammer.
 */
static void flag(int x, int y, int w, int h)
{
    const uint32_t red = DGX_RED(RGB), gold = DGX_GOLD(RGB);
    dgx_fill_rectangle(screen, x, y, w, h, red);
    const float grow = 1.5f; /* how much larger than the statute, around the top of the star, 1/3 and 1/16 of the height */
#define X(f) ((int)lroundf((float)x + (1.0f / 3 + ((f) - 1.0f / 3) * grow) * (float)h))
#define Y(f) ((int)lroundf((float)y + (1.0f / 16 + ((f) - 1.0f / 16) * grow) * (float)h))
#define W(f) ((int)lroundf((f) * grow * (float)h) > 0 ? (int)lroundf((f) * grow * (float)h) : 1)
    /* the sickle: its blade an arc from the tip, in the middle of the top of the square, round on the right, down to
       its handle, which goes to the lower left corner of the square */
    const int r = W(0.12f);
    dgx_draw_arc(screen, X(0.308f), Y(0.305f), r, r, -109, 78, W(0.035f), gold);
    dgx_draw_thick_line(screen, X(0.269f), Y(0.418f), X(0.2f), Y(0.47f), W(0.03f), gold);
    /* the hammer: its handle from the lower right corner of the square up to the left, its head short across the end */
    dgx_draw_thick_line(screen, X(0.453f), Y(0.433f), X(0.281f), Y(0.275f), W(0.03f), gold);
    dgx_draw_thick_line(screen, X(0.250f), Y(0.306f), X(0.312f), Y(0.244f), W(0.047f), gold);
    /* the star over them: five lines from point to point of a star of five, of a diameter of an eighth of the height */
    int px[5], py[5];
    for (int k = 0; k < 5; ++k) {
        const float a = -3.14159265f / 2 + (float)k * 2 * 3.14159265f / 5;
        px[k] = X(1.0f / 3 + cosf(a) / 16), py[k] = Y(1.0f / 8 + sinf(a) / 16);
    }
    for (int k = 0; k < 5; ++k) dgx_draw_line(screen, px[k], py[k], px[(k + 2) % 5], py[(k + 2) % 5], gold);
#undef X
#undef Y
#undef W
}

void app_main(void)
{
    board_display_t display = {0};
    if (!board_display_init(&display)) return;
    screen = board_dgx_screen(&display);
    const int w = screen->width, h = screen->height, ground = h * 2 / 3;

    /* the sky and the ground: two rectangles, x, y, width, height from the top left corner */
    dgx_fill_rectangle(screen, 0, 0, w, ground, DGX_SKYBLUE(RGB));
    dgx_fill_rectangle(screen, 0, ground, w, h - ground, DGX_FORESTGREEN(RGB));

    /* the sun at the top right: a filled circle by its middle and radius, and its rays, lines from it outward */
    const int sx = w * 7 / 8, sy = h / 7, r = h / 13;
    for (int k = 0; k < 12; ++k) {
        const float a = (float)k * 3.14159265f / 6;
        dgx_draw_line(screen, sx + (int)(1.4f * r * cosf(a)), sy + (int)(1.4f * r * sinf(a)), sx + (int)(2.0f * r * cosf(a)),
                      sy + (int)(2.0f * r * sinf(a)), DGX_GOLD(RGB));
    }
    dgx_fill_circle(screen, sx, sy, r, DGX_GOLD(RGB));

    /* the tree at the left: a trunk and a crown of three circles */
    const int tx = w / 7, tr = h / 11, crown = ground - h / 5;
    dgx_fill_rectangle(screen, tx - tr / 4, crown, tr / 2, ground - crown, DGX_SIENNA(RGB));
    dgx_fill_circle(screen, tx - tr * 2 / 3, crown - tr / 2, tr, DGX_GREEN(RGB));
    dgx_fill_circle(screen, tx + tr * 2 / 3, crown - tr / 2, tr, DGX_GREEN(RGB));
    dgx_fill_circle(screen, tx, crown - tr * 4 / 3, tr, DGX_LIMEGREEN(RGB));

    /* the house: a wall, a roof of three corners, a door, a window with its frame and cross */
    const int hx = w * 5 / 16, hw = w / 4, hh = h / 4, hy = ground - hh;
    dgx_fill_rectangle(screen, hx, hy, hw, hh, DGX_BURLYWOOD(RGB));
    dgx_fill_triangle(screen, hx - hw / 8, hy, hx + hw + hw / 8, hy, hx + hw / 2, hy - hh * 2 / 3, DGX_FIREBRICK(RGB));
    dgx_fill_rectangle(screen, hx + hw / 8, ground - hh * 3 / 5, hw / 5, hh * 3 / 5, DGX_SADDLEBROWN(RGB));
    const int wx = hx + hw / 2, wy = hy + hh / 5, ws = hw * 2 / 5;
    dgx_fill_rectangle(screen, wx, wy, ws, ws, DGX_LIGHTYELLOW(RGB));
    dgx_draw_rectangle(screen, wx, wy, ws, ws, DGX_WHITE(RGB));
    dgx_draw_line(screen, wx + ws / 2, wy, wx + ws / 2, wy + ws - 1, DGX_WHITE(RGB));
    dgx_draw_line(screen, wx, wy + ws / 2, wx + ws - 1, wy + ws / 2, DGX_WHITE(RGB));

    /* the pole at the right of the house, and the flag from it to the right */
    const int px = w * 5 / 8, fw = w * 7 / 20, fh = fw / 2;
    dgx_fill_rectangle(screen, px - 2, ground - h * 3 / 8, 3, h * 3 / 8, DGX_DIMGRAY(RGB));
    flag(px + 1, ground - h * 3 / 8, fw, fh);
}
