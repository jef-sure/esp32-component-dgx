#pragma once
/*
 * dgx_tcl_draw.h: the commands dgx of the Tcl interpreter, which draw on the screens of DGX.
 *
 *  Copyright (c) 2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 *
 *     dgx fill screen color                        the whole screen
 *     dgx pixel set screen x y color               one pixel
 *     dgx line screen x0 y0 x1 y1 color ?-width w? ?-round? ?paint?
 *     dgx line screen x0 y0 x1 y1 color -dash mask -bits n -bg color
 *                                                  a dashed one, a bit a pixel; gives the mask to go on with
 *     dgx rect screen x y width height color ?-fill? ?-radius r? ?paint?
 *     dgx circle screen x y radius color ?-fill? ?paint?
 *     dgx ellipse screen x y rx ry color ?-fill? ?paint?
 *     dgx arc screen x y rx ry from to color ?-width w?
 *     dgx sector screen x y rx ry from to color
 *     dgx ring screen x y inner outer color ?-from a? ?-to b? ?-round? ?paint?
 *     dgx wedge screen x0 y0 x1 y1 width0 width1 color ?-round? ?paint?
 *     dgx triangle screen x0 y0 x1 y1 x2 y2 color ?-fill?
 *     dgx polygon screen points color ?-fill? ?paint?
 *     dgx polyline screen points color ?-width w? ?-closed? ?-round? ?-smooth? ?-monotone? ?paint?
 *     dgx bezier screen points color ?-width w? ?-pieces n? ?-soft?
 *     dgx text draw screen x y text ?-font font? ?-color color? ?-bg color? ?-paper color? ?-mono? ?-hard? ?-scale n?
 *              ?-field width? ?-align left|center|right?
 *                                                  gives how far the text goes along its line
 *     dgx text size text ?-font font? ?-scale n?   gives {advance top height}
 *     dgx size screen                              gives {width height}
 *     dgx scroll screen x y width height dx dy ?-fill color?
 *     dgx texture screen x y width height texture ?tx ty tw th?
 *     dgx quad screen points texture ?tx ty tw th? ?-lut lut? ?-transparent? ?-soft? ?-bilinear? ?-paper color?
 *              ?-opacity n? ?-opacities list? ?-alpha screen?
 *     dgx clip screen ?x y width height?           without the rectangle gives the clip
 *     dgx unclip screen
 *     dgx batch screen body                        the body drawn as one update
 *     dgx flush screen
 *     dgx snapshot screen name ?x y width height?  to the console, for tools/dgx_snapshot.py
 *
 *   Pictures of .dgxi files, which the program makes by dgx_image_need() and lends:
 *
 *     dgx image draw screen x y picture ?-index n? ?-scale n? ?-turn way? ?-color color? ?-bg color? ?-paper color? ?-soft?
 *              ?-silhouette? ?-lut lut?
 *     dgx image size picture ?-index n?            gives {width height}, of the first unless -index names another
 *     dgx image count picture                      gives how many pictures the file holds
 *     dgx image delay picture index                gives the milliseconds a frame of an animation is shown
 *     dgx image frame picture ms                   gives the frame an animation shows ms after it began
 *
 *   Charts of values, dgx_chart.h: a chart a script makes, its values in the drawing memory, or one the program lends:
 *
 *     dgx chart new x y width height count ?-paper c? ?-grid c? ?-gridx n? ?-min v -max v? ?-rmin v -rmax v? ?-step px?
 *               ?-sweep?                           gives a chart of count places
 *     dgx chart series chart line|curve|bars color ?-width w? ?-area c? ?-right? ?-hidden? ?-soft? ?-opacity n? ?-paper c?
 *                                                  gives the number of the series
 *     dgx chart hide chart series on
 *     dgx chart values chart series list           a value a place, {} for a gap
 *     dgx chart draw screen chart                  the chart whole, and its axes
 *     dgx chart push screen chart value ?value ...?
 *                                                  gives 1 when the chart was drawn whole
 *     dgx chart redraw screen chart from n         gives 1 when the chart was drawn whole
 *     dgx chart axis screen chart left|right|bottom ?-font f? ?-color c? ?-line? ?-paper c? ?-tick n? ?-gap n? ?-decimals n?
 *              ?-unit text? ?-every n? ?-labels list?
 *                                                  remembered and drawn again by the chart
 *     dgx chart axissize chart side ?…?            gives how far the axis reaches out of the field
 *     dgx chart scale chart left|right             gives {min max step}
 *     dgx chart place chart x                      gives the place under column x
 *     dgx chart at chart place ?left|right value?  gives x, or {x y}
 *     dgx chart pie screen x y inner outer values colors ?-turn degrees? ?-gap px? ?-soft? ?-opacity n? ?-paper c?
 *
 *   QR codes, dgx_qr.h:
 *
 *     dgx qr draw screen x y width height text|code
 *                                                  black on white in the middle of the rectangle, as large as it takes
 *     dgx qr new text ?-ecc low|medium|quartile|high?
 *                                                  gives a code, to be drawn many times
 *     dgx qr size code                             gives the modules along its side
 *     dgx qr module code x y                       gives 1 for a dark module, 0 for a light one
 *
 *   where paint is ?-soft? ?-opacity n? ?-paper color? ?-linear {x0 y0 x1 y1 color}? ?-radial {x0 y0 x1 y1 color}?,
 *   and points a list {x0 y0 x1 y1 ...}; the shapes whose edges may lie between pixels take numbers with a fraction,
 *   a whole x being the middle of pixel x.
 *
 *   What a display can be told besides its picture:
 *
 *     dgx display backlight screen on              its backlight on or off
 *     dgx display brightness screen level          how bright it is, 0 to 255
 *     dgx display on screen                        its picture shown, or not, dgx display off
 *     dgx display turn screen degrees              its picture turned clockwise from how the program set it up
 *
 *     dgx display contrast screen level            how strongly the pixels of a liquid crystal are driven, 0 to 255
 *     dgx display refresh screen                   what is drawn put on e-paper
 *     dgx display busy screen                      true while e-paper is changing its picture
 *
 *   With DGX_ENABLE_VSCREEN, screens in memory:
 *
 *     dgx vscreen new ?name? width height ?-bits bits?
 *                                                  gives a new screen, of 16 bits a pixel unless -bits says
 *     dgx vscreen copy source to ?x y? ?-from {x y width height}? ?-scale n? ?-smooth plain|sfx? ?-turn way?
 *         ?-transparent? ?-opacity n? ?-lut lut? ?-mask color? ?-paper color?
 *                                                  puts a screen in memory, or a part of it, on another screen, a
 *                                                  display: larger, turned, translucent, through a table, as a mask
 *     dgx pixel get screen x y                     the color of a pixel of a screen that gives its pixels back
 *     dgx lut new ?name? {place color ?place color …?}
 *                                                  gives a new table of 256 colors for screens of 8 bits, even ramps
 *                                                  between the places
 *     dgx lut get lut place                        the color of one value of a table
 *     dgx lut set lut place color ?place color …?  the colors from the first place to the last, even ramps between them
 *     dgx lut fill lut {place color ?place color …?}
 *                                                  the colors of a table a script made, anew
 *     dgx lut mix lut a b t                        the mix of two tables, or of a table and a color, from a at 0 to b at 1
 *     dgx image lut picture                        the palette of a picture as a new table
 *     dgx lut destroy lut                          a table a script made, before its last reference goes
 *     dgx vscreen pixels screen                    gives the pixels of a screen in memory as a vector of rows, not a copy
 *     dgx vscreen update screen ?{x y width height}?
 *                                                  marks what was written by the vector as changed, all of it unless told
 *     dgx vscreen destroy screen                   a screen a script made, before its last reference goes
 *     dgx overlay new screen layer x y lut ?-opacity n? ?-opacities list?
 *                                                  gives a layer: a screen of 8 bits mixed with what is copied to the screen
 *     dgx overlay move overlay x y
 *     dgx overlay opacity overlay n
 *     dgx overlay dirty overlay                    gives {x y width height} of the screen to be copied again, or {}
 *     dgx overlay destroy overlay                  takes the layer away and gives the same
 *
 *   Handwritten text, of a font of pen strokes:
 *
 *     dgx writing draw screen x y text ?-font font? ?-scale n? ?-width n? ?-color color? ?-soft? ?-joined?
 *                                                  a text written at once from x y, on its base line
 *     dgx writing size text ?-font font? ?-scale n? ?-width n? ?-joined?
 *                                                  gives {left top width height} of what draw paints, from x y
 *     dgx writing new screen x y text ?the options of draw?
 *                                                  gives a writing, a text to be written on step by step
 *     dgx writing step writing t                   writes it on up to t, from 0 to 1; true when it is finished
 *
 *   A line or a curve drawn as a pen goes:
 *
 *     dgx stroke new screen points color ?-width n? ?-pieces n? ?-soft?
 *                                                  gives a line of 2 points, or a curve of 3 or 4, to be drawn on
 *     dgx stroke step stroke t                     draws it on up to t, from 0 to 1; true when it is finished
 *     dgx stroke length stroke                     gives the way of the pen in pixels
 *
 *   With DGX_ENABLE_VSCREEN, JPEG pictures, given by their bytes or by a reference of dgx_tcl_jpeg_type:
 *
 *     dgx jpeg size picture ?-reduce 1|2|4|8?      gives {width height}
 *     dgx jpeg draw screen x y picture ?-reduce 1|2|4|8? ?-scale n? ?-turn way? ?-opacity n?
 *
 *   With DGX_ENABLE_MORPH, one text turning into another:
 *
 *     dgx morph new from to ?-font font? ?-by order|cells|strokes|life? ?-joined? ?-radius n? ?-merge? ?-mergeradius n?
 *                                                  gives a morph of one text into another; {} for no text
 *     dgx morph picture from to ?-by cells|life? ?-radius n? ?-merge? ?-mergeradius n?
 *                                                  gives a morph of the pixels of a screen that are not black into those
 *                                                  of another; {} for no picture
 *     dgx morph size morph ?-scale n? ?-dot n? ?-width n?
 *                                                  gives {left top width height} of what its frames paint, from x y
 *     dgx morph draw screen x y morph t ?-scale n? ?-color color? ?-dot n? ?-width n? ?-stagger n? ?-soft?
 *                                                  its frame at t, from 0 to 1, over what is there;
 *                                                  or into a glow in place of the screen, without -color and -dot
 *     dgx glow new width height cell ?-lut lut? ?-blur n? ?-bits n?
 *                                                  gives a glow: the light of the dots of cell pixels drawn into it adds up
 *     dgx glow show glow screen x y ?t?            puts its frame on a screen; below t 1 the frames before shine through
 *     dgx glow clear glow                          forgets the frames
 *
 * A screen, a font and a picture are references. The program lends the scripts its display, or any screen of its own,
 * the fonts its CMakeLists asks for, which dgx_fonts.h declares as constants, and the files of pictures it asks for by
 * dgx_image_need() and opens by dgx_image_file_open(); with body and title pointing to two fonts and file to an open
 * file:
 *
 *     dgx_tcl_ref_add(&tcl, "&screen", &dgx_tcl_draw_screen_type, display);
 *     dgx_tcl_ref_add(&tcl, "&font", &dgx_tcl_draw_font_type, (void *)body);
 *     dgx_tcl_ref_add(&tcl, "&title", &dgx_tcl_draw_font_type, (void *)title);
 *     dgx_tcl_ref_add(&tcl, "&icon", &dgx_tcl_image_picture_type, &file);
 *
 * dgx text draw takes the font named &font unless -font names another; there is no table of fonts by name, so a font the
 * program does not lend is not in the firmware. A color is an integer 0xRRGGBB, which dgx_screen_rgb() makes a color
 * of the screen it is drawn on.
 *
 * The pixels of the screens the scripts make, the records and values of their charts, their QR codes and what they take
 * from a pack, the pictures and fonts of dgx_tcl_romfs.h, come from the drawing memory the program gives by dgx_tcl_draw_memory(),
 * apart from the memory of the interpreter, with a limit of their own.
 *
 * A font or a picture that romfs made goes with the last value that refers to it, so a command of the program that
 * keeps the object past its call takes the word as a value, keeps it with dgx_tcl_value_keep() until it is done with
 * the object, and reads the object with dgx_tcl_value_ref().
 *
 * In a build that compiles scripts, dgx_tcl_need() of ESP-IDF, dgx_tcl_init() adds the commands when the scripts call
 * one of them, and a firmware whose scripts call none holds nothing of them. A program without needs adds them itself,
 * dgx_tcl_add_commands() of dgx_tcl_draw_commands, dgx_tcl_image_commands, dgx_tcl_charts_commands,
 * dgx_tcl_writings_commands, dgx_tcl_strokes_commands, dgx_tcl_qrs_commands, dgx_tcl_vscreen_commands,
 * dgx_tcl_jpegs_commands and dgx_tcl_morphs_commands, declared in the headers the build makes, dgx_draw_tcl.h,
 * dgx_image_tcl.h, dgx_chart_tcl.h, dgx_writing_tcl.h, dgx_stroke_tcl.h, dgx_qr_tcl.h, dgx_vscreen_tcl.h,
 * dgx_jpeg_tcl.h and dgx_morph_tcl.h.
 */
#include "dgx_font.h"
#include "dgx_image_file.h"
#include "dgx_qr.h"
#include "dgx_screen.h"
#include "dgx_tcl.h"

#ifdef __cplusplus
// @formatter:off
extern "C"
{
// @formatter:on
#endif

/** @brief The references to screens, &screen: for dgx_tcl_ref_add(). */
extern const dgx_tcl_type_t dgx_tcl_draw_screen_type;

/**
 * @brief The references to fonts, &font: for dgx_tcl_ref_add(), with the font cast to void *. A reference holds no
 * memory of the font, unless a command made it, romfs font: a font of the program stays the program's.
 */
extern const dgx_tcl_type_t dgx_tcl_draw_font_type;

/**
 * @brief The references to tables of colors a program lends, 256 colors of RGB565 for screens of 8 bits as dgx_lut.h
 * fills them, for the option -lut of dgx vscreen copy, dgx quad, dgx image draw and dgx glow new:
 *
 *     static uint16_t heat[256];
 *     dgx_tcl_ref_add(&tcl, "&heat", &dgx_tcl_lut_type, heat);
 *
 * The scripts read the table and never change it, so it may be a constant, cast to void *. It lives as long as the
 * scripts may use it.
 *
 * One the scripts may change too is lent as a vector of 256 colors, a DGX_TCL_VECTOR() of dgx_tcl_vector.h.
 */
extern const dgx_tcl_type_t dgx_tcl_lut_type;

/**
 * @brief The type of a JPEG picture the program lends the scripts for dgx jpeg, a dgx_jpeg_t of dgx_jpeg.h that stays in
 * place, as romfs jpeg makes one of a file of a pack:
 *
 *     static const dgx_jpeg_t photo = {.data = photo_start, .size = photo_size};
 *     dgx_tcl_ref_add(&tcl, "&photo", &dgx_tcl_jpeg_type, (void *)&photo);
 */
extern const dgx_tcl_type_t dgx_tcl_jpeg_type;

/** @brief A layer of dgx overlay new, from the common heap; it holds its two screens. */
typedef struct dgx_tcl_overlay_t dgx_tcl_overlay_t;

/**
 * @brief Take a layer of a script away: what the type overlay calls when the last reference to it goes. The program does
 * not call it.
 */
void dgx_tcl_vscreen_overlay_release(dgx_tcl_overlay_t *overlay);

/**
 * @brief The references to pictures, &icon: for dgx_tcl_ref_add(), with a file of pictures of dgx_image_file_open(),
 * which lives as long as the scripts may use it.
 */
extern const dgx_tcl_type_t dgx_tcl_image_picture_type;

/**
 * @brief Let go of a font of the references &font when its last reference goes: the function of their type, which the
 * program does not call. A font romfs font made goes back to the drawing memory, unless a chart draws an axis with it
 * still; any other font is left alone.
 */
void dgx_tcl_draw_font_release(const dgx_font_t *font);

/**
 * @brief The same of the references to pictures, romfs picture being what makes one of its own; a file of the program
 * is left alone. The program does not call it.
 */
void dgx_tcl_image_picture_release(const dgx_image_file_t *file);

/**
 * @brief Give the commands dgx their drawing memory: the common heap, PSRAM or a block, as the memory of the
 * interpreter is given, in a record of its own.
 *
 * dgx vscreen new takes the pixels of a screen from it, dgx chart new the record of a chart and the values of its series, 4 bytes
 * a place, dgx lut new a table of colors, about 520 bytes, and romfs picture and romfs font their records, with the file
 * from a source that is not mapped; the counters of the record count them. What would pass the limit is the error of Tcl
 * "no memory for a screen …", "… a chart …", "… a table of colors …", "… the picture …" or "… the font …", and so is what
 * the allocator refuses. The bytes go back when what they were taken for is let go; what DGX keeps of a screen besides
 * its pixels, about 150 bytes, comes from the common heap. Without this call a script makes no screen, no chart and no
 * table of colors, and takes no picture or font from a pack. The record serves every interpreter of the program, and must
 * live as long as whatever it gave memory to. Interpreters of different tasks may share it: DGX counts under a lock of
 * its own and calls alloc and free outside it, so an allocator the program gives must itself be safe for the tasks that
 * share it.
 *
 *     static dgx_tcl_memory_t drawing = DGX_TCL_MEMORY_HEAP(64 * 1024);
 *     dgx_tcl_draw_memory(&drawing);
 *
 * @param memory The drawing memory, or NULL for none from then on.
 */
void dgx_tcl_draw_memory(dgx_tcl_memory_t *memory);

/**
 * @brief Let go of a screen the scripts held, when its last reference goes: the function of the type of the screens,
 * which the program does not call.
 *
 * A screen of dgx vscreen new is destroyed and its pixels go back to their memory. A screen made by DGX with no user_data,
 * one of dgx_vscreen_init() that a command of the program gave the scripts to hold, is destroyed by
 * dgx_screen_destroy(). The screens the program lends with dgx_tcl_ref_add() are never let go.
 */
void dgx_tcl_draw_screen_release(dgx_screen_t *screen);

/** @brief A chart of the commands dgx: one a script makes by dgx chart new, or one the program lends. */
typedef struct dgx_tcl_chart_t dgx_tcl_chart_t;

/**
 * @brief The references to charts a program lends, its own dgx_chart_t, set up by it with its series and values:
 *
 *     dgx_tcl_ref_add(&tcl, "&weather", &dgx_tcl_chart_type, &chart);
 *
 * The commands push values into it and draw it as a chart of a script; dgx chart series refuses it, and its axes are drawn
 * when a script asks, not again by the chart, and take no drawing memory. dgx chart push takes at most 8 values, so a chart
 * of more series is pushed from C. The chart lives as long as the scripts may use it.
 */
extern const dgx_tcl_type_t dgx_tcl_chart_type;

/**
 * @brief Let a chart a script made go, its record and values back to the drawing memory: what the type chart calls
 * when the last reference to it goes. The program does not call it.
 */
void dgx_tcl_charts_release(dgx_tcl_chart_t *chart);

/** @brief A morph of dgx morph new, from the common heap; it keeps nothing of its font. */
typedef struct dgx_tcl_morph_t dgx_tcl_morph_t;

/**
 * @brief Let a morph a script made go: what the type morph calls when the last reference to it goes. The program does
 * not call it.
 */
void dgx_tcl_morphs_release(dgx_tcl_morph_t *morph);

/** @brief A glow of dgx glow new, from the common heap. */
typedef struct dgx_tcl_glow_t dgx_tcl_glow_t;

/** @brief Let a glow of a script go: what the type glow calls when the last reference to it goes. The program does not call it. */
void dgx_tcl_morphs_glow_release(dgx_tcl_glow_t *glow);

/** @brief A text of dgx writing new, from the common heap: it holds its screen, its font and a copy of the text. */
typedef struct dgx_tcl_writing_t dgx_tcl_writing_t;

/** @brief A line a script draws as a pen goes, of dgx stroke new. */
typedef struct dgx_tcl_stroke_t dgx_tcl_stroke_t;

/**
 * @brief Let a writing of a script go: what the type writing calls when the last reference to it goes. The program does
 * not call it.
 */
void dgx_tcl_writings_release(dgx_tcl_writing_t *writing);

/** @brief Lets a line go that a script drew part by part, when its last reference goes: the interpreter calls it. */
void dgx_tcl_strokes_release(dgx_tcl_stroke_t *stroke);

/** @brief Lets a QR code of dgx qr new go when its last reference goes: the interpreter calls it. A code the program lends stays. */
void dgx_tcl_qrs_release(dgx_qr_t *qr);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif
