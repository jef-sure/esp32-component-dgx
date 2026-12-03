/*
 * First steps, 5: a photo and an icon.
 *
 * A JPEG photo, made as many times smaller as the screen needs and put in its middle, and over its bottom a band: an icon of
 * a PNG with soft edges, in a color of the program's choice, and a few words. The photo is embedded as it is and
 * decoded on the board; the icon is made at build time from its PNG.
 */
#include <stdio.h>

#include "boards.h"
#include "boards_dgx.h"
#include "dgx_assets.h" /* the pictures main/CMakeLists.txt asks for: dgx_asset_icon */
#include "dgx_draw.h"
#include "dgx_font.h"
#include "dgx_image.h"
#include "dgx_image_file.h"
#include "dgx_jpeg.h"
#include "fonts/LiberationSansRegular12.h"

/* the photo, embedded by main/CMakeLists.txt */
extern const uint8_t photo[] asm("_binary_photo_jpg_start"), photo_end[] asm("_binary_photo_jpg_end");

/* Make it yours: your photo as main/photo.jpg, your icon as main/icon.png, your words and colors. */
static const char *const WORDS      = "A lake in the mountains";
static const int         PAPER[3]   = {20, 20, 24};
static const int         ICON[3]    = {230, 40, 70};
static const int         LETTERS[3] = {230, 230, 230};

void app_main(void)
{
    board_display_t display = {0};
    if (!board_display_init(&display)) return;
    dgx_screen_t  *screen = board_dgx_screen(&display);
    const uint32_t paper  = dgx_screen_rgb(screen, PAPER[0], PAPER[1], PAPER[2]);
    printf("on %s\n", board_info()->title);
    dgx_fill_rectangle(screen, 0, 0, screen->width, screen->height, paper);

    /*
     * The photo: its size from its header, then made 1, 2, 4 or 8 times smaller as it is decoded, the least that
     * fits the screen, and drawn in its middle. It goes to the display piece by piece, never whole in memory.
     */
    dgx_jpeg_t jpeg = {.data = photo, .size = (size_t)(photo_end - photo), .reduce = 1};
    int        w = 0, h = 0;
    if (dgx_jpeg_size(&jpeg, &w, &h) == ESP_OK) {
        while (jpeg.reduce < 8 && (w / jpeg.reduce > screen->width || h / jpeg.reduce > screen->height)) jpeg.reduce *= 2;
        const esp_err_t rc = dgx_jpeg_draw(screen, (screen->width - w / jpeg.reduce) / 2, (screen->height - h / jpeg.reduce) / 2, &jpeg, 0);
        printf("the photo: %d x %d, drawn %d times smaller: %s\n", w, h, jpeg.reduce, esp_err_to_name(rc));
    }

    /* a band over the bottom of the photo for the icon and the words */
    const int band = 40, band_y = screen->height - band;
    dgx_fill_rectangle(screen, 0, band_y, screen->width, band, paper);

    /*
     * The icon: a mask, how much of each pixel it covers, drawn in one color. Its soft edges are mixed with the
     * paper, which the program names, as a display cannot tell what lies under the icon.
     */
    dgx_image_file_t file;
    dgx_image_t      icon = {0};
    if (dgx_image_file_open(dgx_asset_icon, dgx_asset_icon_size, &file) == ESP_OK && dgx_image_file_image(&file, 0, &icon) == ESP_OK) {
        const dgx_image_blit_t how = {.flags = DGX_IMAGE_SILHOUETTE | DGX_IMAGE_SOFT | DGX_IMAGE_OPAQUE,
                                      .color = dgx_screen_rgb(screen, ICON[0], ICON[1], ICON[2]),
                                      .bg    = paper};
        dgx_image_blit(screen, 6, band_y + (band - icon.height) / 2, &icon, &how);
    }

    /* the words beside the icon */
    const dgx_font_context_t text = {.scr = screen, .font = &LiberationSansRegular12, .color = dgx_screen_rgb(screen, LETTERS[0], LETTERS[1], LETTERS[2])};
    dgx_font_draw(&text, 6 + icon.width + 8, band_y + band / 2 + 5, WORDS);
}
