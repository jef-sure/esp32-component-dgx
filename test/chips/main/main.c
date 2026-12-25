#include <stdio.h>
#include <stdlib.h>
#include "all.h"
#include "dgx_fonts.h"
#include "esp_random.h"

/* made at the configure step by chips.py: every call of DGX this build compiles */
extern void *const     chips_calls[];
extern const unsigned  chips_calls_count;

extern void cxx_check(dgx_screen_t *scr);

void app_main(void)
{
    dgx_screen_t *scr = dgx_vscreen_init(32, 16, 16, DgxScreenRGB);
    /* an index the compiler cannot know keeps the whole array, and every call in it is linked */
    printf("%u calls, %p\n", chips_calls_count, chips_calls[esp_random() % chips_calls_count]);
    printf("%d\n", dgx_screen_orientation(scr, DgxScreenRightLeft, DgxScreenTopBottom, true));
    printf("%d\n", dgx_screen_backlight(scr, true));
    printf("%d\n", dgx_screen_display(scr, false));
    printf("%d\n", dgx_screen_brightness(scr, 10));
    dgx_screen_batch_begin(scr);
    dgx_fill_rectangle(scr, 0, 0, 4, 4, dgx_screen_rgb(scr, 255, 0, 0));
    dgx_screen_batch_end(scr);
    dgx_screen_wait(scr);
    /* the quad of corners between pixels, from an 8-bit texture with opacities, and the soft gauge */
    dgx_screen_t      *ink = dgx_vscreen_init(4, 4, 8, DgxScreenRGB);
    static uint16_t    lut[256];
    static uint8_t     alpha[256];
    dgx_texture_quad_t q = {.x = {3, 200, 190, 9}, .y = {5, 17, 230, 211}, .texture = ink, .tw = 4, .th = 4, .lut = lut, .alpha = alpha,
                            .flags = DGX_TEXTURE_BILINEAR | DGX_TEXTURE_SOFT};
    printf("%d\n", dgx_draw_texture_quad_with(scr, &q));
    dgx_gauge_t gauge;
    const dgx_gauge_options_t dial = {.center_x = 16, .center_y = 8, .inner_radius = 3, .width = 3, .start_angle = 225.0f, .sweep_degrees = 270,
                                      .max_value = 100, .soft = true, .around_color = 0xffff};
    printf("%d\n", dgx_gauge_setup(&gauge, scr, &dial));
    dgx_gauge_set_value(&gauge, 50);
    /* the shapes between pixels, and the quad with an opacity for each texel */
    q.alpha_map = ink;
    printf("%d\n", dgx_draw_texture_quad_with(scr, &q));
    const dgx_paint_t paint = {.color = 0xffff, .color2 = 0x1f, .gx = {0, 256}, .gy = {0, 0}, .paper = 0, .opacity = 128,
                               .flags = DGX_PAINT_SOFT | DGX_PAINT_LINEAR | DGX_PAINT_OPACITY | DGX_PAINT_PAPER};
    dgx_ring_t ring = {.x = 136, .y = 136, .r_inner = 40, .r_outer = 100, .from = -45, .to = 225, .round = true, .paint = paint};
    printf("%d\n", dgx_fill_ring_with(scr, &ring));
    dgx_wedge_t wedge = {.x = {8, 200}, .y = {8, 100}, .width = {40, 0}, .round = true, .paint = paint};
    printf("%d\n", dgx_draw_wedge_with(scr, &wedge));
    dgx_ellipse_t ellipse = {.x = 136, .y = 136, .rx = 90, .ry = 50, .paint = paint};
    printf("%d\n", dgx_fill_ellipse_with(scr, &ellipse));
    dgx_round_rectangle_t rect = {.x = 3, .y = 5, .w = 300, .h = 120, .r = 30, .paint = paint};
    printf("%d\n", dgx_fill_round_rectangle_with(scr, &rect));
    static const dgx_point_2d_t star[] = {{256, 20}, {380, 230}, {40, 100}, {470, 100}, {130, 230}};
    dgx_polygon_t polygon = {.points = star, .count = 5, .paint = paint};
    printf("%d\n", dgx_fill_polygon_with(scr, &polygon));
    dgx_polyline_t line = {.points = star, .count = 5, .width = 24, .way = DGX_POLYLINE_SMOOTH, .closed = true, .paint = paint};
    printf("%d\n", dgx_draw_polyline_with(scr, &line));
    dgx_screen_destroy(&ink);
    size_t idx = 0;
    printf("%u %u\n", (unsigned)dgx_utf8_next("a", &idx), (unsigned)dgx_utf8_length("abc"));
    printf("%f\n", (double)dgx_ease(DGX_EASE_SMOOTHSTEP, dgx_ease_progress(0, 1, 2)));
    dgx_bit_matrix_t *m = dgx_matrix_create(4, 4);
    dgx_matrix_destroy(&m);
    dgx_bus_protocols_t *bus = NULL;
    dgx_bus_dispose(&bus);
    /* the figures of 0.11.1 */
    static const dgx_point_2d_t graph[] = {{0, 0}, {5, 9}, {10, 2}, {15, 12}};
    dgx_draw_polyline(scr, graph, 4, DGX_PEN_SOFT | 3, 0xffff);
    dgx_fill_ellipse(scr, 8, 8, 6, 4, 0xffff);
    dgx_draw_triangle(scr, 1, 1, 9, 2, 4, 9, 0xffff);
    dgx_fill_circle(scr, 8, 8, 3, 0);
    dgx_draw_thick_line(scr, 0, 0, 9, 9, 3, 0xffff);
    dgx_hw_context_t hw = {.scr = scr, .font = &font0ss, .scale_x = 0.1f, .width = DGX_PEN_SOFT | 2, .color = 0xffff, .joined = true};
    int              l, t, w, h;
    if (dgx_hw_bounds(&hw, "ab", &l, &t, &w, &h)) dgx_hw_draw(&hw, -l, -t, "ab");
    hw.pace = dgx_hw_pace(hw.font, 6);
    dgx_hw_writing_t writing;
    dgx_hw_writing_begin_with(&writing, &hw, 0, 12, "ab");
    dgx_hw_writing_draw_to(&writing, 100);
    dgx_hw_morph_t *hm = dgx_hw_morph_create(&font0ss, "a", "b", true);
    dgx_hw_morph_draw_with(&hw, 0, 12, hm, dgx_ease(DGX_EASE_SMOOTHSTEP, 0.5f));
    printf("%d\n", dgx_hw_morph_bounds(&hw, hm, &l, &t, &w, &h));
    dgx_hw_morph_destroy(&hm);
    static const uint8_t     bits[2] = {0xA5, 0x5A};
    static const dgx_image_t icon    = {.width = 8, .height = 2, .format = DGX_IMAGE_1BPP, .data = bits};
    printf("%d\n", dgx_image_blit(scr, 1, 1, &icon, &(dgx_image_blit_t){.color = dgx_screen_rgb(scr, 255, 200, 0)}));
    /* 0.12.3: a picture at a scale, opaque, and the colors of CSS */
    printf("%d\n", dgx_image_blit(scr, 1, 1, &icon, &(dgx_image_blit_t){.flags = DGX_IMAGE_OPAQUE, .color = DGX_CORNFLOWERBLUE(dgx_rgb_to_16),
                                                                       .bg = DGX_MIDNIGHTBLUE(dgx_rgb_to_16), .scale = 3}));
    static const uint8_t logo[4 * 2 * 2] = {0xF8, 0x00, 0x07, 0xE0, 0x00, 0x1F, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0};
    dgx_screen_t        *picture         = dgx_vscreen_from_array((void *)logo, 4, 2, 16, DgxScreenRGB);
    dgx_vscreen_to_screen(scr, 0, 0, picture, 0);
    dgx_screen_destroy(&picture);
    const dgx_font_context_t text = {.scr = scr, .font = &TerminusTTFMedium12, .color = 0xffff};
    printf("%p\n", (const void *)dgx_font_glyph(&TerminusTTFMedium12, 'a', NULL));
    dgx_font_draw(&text, 0, 12, "ab");
    /* 0.12.1: a font of the bytes of its file, embedded; a glyph's data by its offset */
    extern const uint8_t file_start[] asm("_binary_TerminusTTFMedium12_dgxf_start");
    extern const uint8_t file_end[] asm("_binary_TerminusTTFMedium12_dgxf_end");
    size_t               need = 0;
    if (dgx_font_file_memory(file_start, (size_t)(file_end - file_start), &need) == ESP_OK) {
        void             *memory = malloc(need);
        const dgx_font_t *of_file = NULL;
        if (memory && dgx_font_file_load(file_start, (size_t)(file_end - file_start), memory, need, &of_file) == ESP_OK) {
            const dgx_font_context_t bytes = {.scr = scr, .font = of_file, .color = 0xffff};
            dgx_font_draw(&bytes, 0, 12, "ab");
            const dgx_glyph_t *g = dgx_font_glyph(of_file, 'a', NULL);
            printf("%p\n", g ? dgx_font_glyph_data(of_file, g) : NULL);
        }
        free(memory);
    }
    printf("%p\n", (const void *)&dgx_font_digits);
    cxx_check(scr);
    dgx_screen_destroy(&scr);
}
