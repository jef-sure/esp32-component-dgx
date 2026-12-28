#pragma once
/*
 * dgx_draw.h
 *
 *  Created on: Apr 2, 2023
 *  Copyright (c) 2021-2026 Anton Petrusevich
 *      Author: Anton Petrusevich
 */

#include "esp_err.h"

#include "dgx_screen.h"

#ifdef __cplusplus
// @formatter:off
extern "C" {
// @formatter:on
#endif

/**
 * @brief Draws a filled rectangle on the screen.
 *
 * A negative width or height takes the rectangle to the left of x or up
 * from y: (x, y, -w, h) is (x - w, y, w, h). Every screen draws it so.
 * x + w and y + h are to fit in an int.
 *
 * @param scr The screen to draw on.
 * @param x The x coordinate of the top-left corner of the rectangle.
 * @param y The y coordinate of the top-left corner of the rectangle.
 * @param w The width of the rectangle, or less than 0 for one to the left of x.
 * @param h The height of the rectangle, or less than 0 for one above y.
 * @param color The color of the rectangle.
*/
void dgx_fill_rectangle(dgx_screen_t *scr, int x, int y, int w, int h, uint32_t color);

/**
 * @brief Draws the outline of a rectangle, a pixel wide.
 *
 * The outline is the border of the rectangle dgx_fill_rectangle() fills
 * with the same arguments, a negative width or height included.
 *
 * @param scr The screen to draw on.
 * @param x The x coordinate of the top-left corner of the rectangle.
 * @param y The y coordinate of the top-left corner of the rectangle.
 * @param w The width of the rectangle, or less than 0 for one to the left of x.
 * @param h The height of the rectangle, or less than 0 for one above y.
 * @param color The color of the outline.
 */
void dgx_draw_rectangle(dgx_screen_t *scr, int x, int y, int w, int h, uint32_t color);

/**
 * @brief Draws the outline of a rectangle with round corners, a pixel wide.
 *
 * Each corner is a quarter of the circle dgx_draw_circle() draws with radius
 * @p r, its centre @p r pixels in from both sides. A square of 2r + 1 pixels
 * is that circle; a radius of 0 gives the outline of dgx_draw_rectangle().
 * A radius larger than the rectangle allows is cut to (the shorter side - 1)
 * / 2, and a negative one is 0.
 *
 * @param scr The screen to draw on.
 * @param x The x coordinate of the top-left corner of the rectangle.
 * @param y The y coordinate of the top-left corner of the rectangle.
 * @param w The width of the rectangle, or less than 0 for one to the left of x.
 * @param h The height of the rectangle, or less than 0 for one above y.
 * @param r The radius of the corners.
 * @param color The color of the outline.
 */
void dgx_draw_round_rectangle(dgx_screen_t *scr, int x, int y, int w, int h, int r, uint32_t color);

/**
 * @brief Draws a filled rectangle with round corners.
 *
 * The rectangle of dgx_draw_round_rectangle() with everything inside its
 * outline: each corner is a quarter of dgx_fill_circle(), a square of
 * 2r + 1 pixels is that circle, and a radius of 0 gives the rectangle of
 * dgx_fill_rectangle().
 *
 * @param scr The screen to draw on.
 * @param x The x coordinate of the top-left corner of the rectangle.
 * @param y The y coordinate of the top-left corner of the rectangle.
 * @param w The width of the rectangle, or less than 0 for one to the left of x.
 * @param h The height of the rectangle, or less than 0 for one above y.
 * @param r The radius of the corners.
 * @param color The color of the rectangle.
 */
void dgx_fill_round_rectangle(dgx_screen_t *scr, int x, int y, int w, int h, int r, uint32_t color);

/**
 * @brief Draws a circle outline on the screen.
 *
 * @param scr The screen to draw on.
 * @param x The x coordinate of the center of the circle.
 * @param y The y coordinate of the center of the circle.
 * @param r The radius of the circle.
 * @param color The color of the circle.
 */
void dgx_draw_circle(dgx_screen_t *scr, int x, int y, int r, uint32_t color);

/**
 * @brief Draws a line on the screen.
 *
 * The line is walked from end to end, off the screen as well: ends millions
 * of pixels away take as many steps.
 *
 * @param scr The screen to draw on.
 * @param x1 The x coordinate of the first point of the line.
 * @param y1 The y coordinate of the first point of the line.
 * @param x2 The x coordinate of the second point of the line.
 * @param y2 The y coordinate of the second point of the line.
 * @param color The color of the line.
 */
void dgx_draw_line(dgx_screen_t *scr, int x1, int y1, int x2, int y2, uint32_t color);

/**
 * @brief Draws a filled circle on the screen.
 *
 * With DGX_PEN_SOFT added to @p r its edge is soft where the screen can
 * have it, a virtual screen of 8 bits a pixel: the edge of the dot of a soft
 * pen of the width 2r + 1, spread half a pixel either way from where the
 * edge of the hard circle lies. The soft circle covers what is under it, as
 * the hard one does: a pixel inside it gets the ink whatever it had, darker
 * or lighter, and a pixel of the edge goes from what it had towards the ink
 * by the share of it the circle covers. Color 0 is then a circle of paper
 * with a soft edge. DGX_PEN_MAX added as well gives the circle the rule of
 * the pen instead. On every other screen, and with a radius over 16383, a
 * circle asked to be soft is the hard one of the same radius.
 *
 * @param scr The screen to draw on.
 * @param x The x coordinate of the center of the circle.
 * @param y The y coordinate of the center of the circle.
 * @param r The radius of the circle, with DGX_PEN_SOFT for a soft edge and
 *          DGX_PEN_MAX for the rule of the pen: `DGX_PEN_SOFT | 10`.
 * @param color The color of the circle.
 */
void dgx_fill_circle(dgx_screen_t *scr, int x, int y, int r, uint32_t color);

/**
 * @brief Draws the outline of an ellipse, a pixel wide.
 *
 * The axes of the ellipse lie along the rows and the columns of the screen.
 * A pixel is taken by the rule of the midpoint algorithm, by which
 * dgx_draw_circle() goes: an ellipse of equal radii is that circle, pixel
 * for pixel. No pixel is further than half a pixel from the curve, along its
 * row or along its column, and a thin ellipse keeps its ends, which the walk
 * of the textbooks spoils. An ellipse with a radius of 0 is a line.
 *
 * The center and the radii are numbers of 16 bits: an ellipse whose center
 * or a radius lies past 32767 either way draws nothing, and so do the arcs
 * and the sectors below.
 *
 * @param scr   The screen to draw on.
 * @param x     The x coordinate of the center.
 * @param y     The y coordinate of the center.
 * @param rx    The radius along x: the ellipse is 2 * rx + 1 pixels wide.
 * @param ry    The radius along y: the ellipse is 2 * ry + 1 pixels high.
 * @param color The color of the outline.
 */
void dgx_draw_ellipse(dgx_screen_t *scr, int x, int y, int rx, int ry, uint32_t color);

/**
 * @brief Draws an arc of an ellipse by a pen of a width; with equal radii, an arc of a circle.
 *
 * An angle is counted in degrees from the ray that goes from the center to
 * the right, against the clock as the screen is seen: 90 is up. It is the
 * angle of a ray on the screen, whatever the radii are. The arc is what of
 * the ellipse lies between the rays of @p from and @p to, which of the two
 * is the larger makes no difference. Angles are not brought into a turn: from
 * 350 to 370 is twenty degrees across the ray that goes right, and 360
 * degrees or more between the two is the whole ellipse. With no angle between
 * them nothing is drawn. A gauge counts the other way: a positive sweep of
 * dgx_gauge_setup() runs clockwise.
 *
 * A hard pen of 1 draws the pixels of the outline of dgx_draw_ellipse() that
 * lie between the rays, a pixel on a ray counted in.
 *
 * Any other pen is the pen of the curves, dgx_draw_bezier4(), led along the
 * arc against the clock: the line is @p width wide with the arc in its
 * middle and has round ends, and with DGX_PEN_SOFT added to @p width its
 * edge is soft where the screen can hold it, see there. What is said there
 * of a pen of an even width and of the ends of a curve, which are whole
 * pixels, holds here. The straight pieces the pen goes by are within half a
 * pixel of the arc for a hard line and within an eighth of a pixel for a
 * soft one.
 *
 * @param scr   The screen to draw on.
 * @param x     The x coordinate of the center.
 * @param y     The y coordinate of the center.
 * @param rx    The radius along x.
 * @param ry    The radius along y.
 * @param from  The angle the arc begins at, degrees.
 * @param to    The angle the arc ends at, degrees.
 * @param width Line thickness in pixels (>= 1), with DGX_PEN_SOFT for a soft
 *              edge.
 * @param color Line color; the amount of ink for a soft pen.
 */
void dgx_draw_arc(dgx_screen_t *scr, int x, int y, int rx, int ry, float from, float to, int width, uint32_t color);

/**
 * @brief Draws a filled sector of an ellipse; with equal radii, of a circle.
 *
 * The sector is what of the ellipse, its outline and all within it, lies
 * between the rays of @p from and @p to; the angles are those of
 * dgx_draw_arc(), counter-clockwise with 90 up, the opposite of the sweep of
 * dgx_gauge_setup(). A pixel on a ray is of the sector, so two sectors with a
 * common ray both have its pixels. 360 degrees or more between the two angles
 * is the whole ellipse filled, the picture of dgx_fill_ellipse(), and with
 * equal radii that of dgx_fill_circle(). With no angle between them nothing
 * is drawn.
 *
 * @param scr   The screen to draw on.
 * @param x     The x coordinate of the center.
 * @param y     The y coordinate of the center.
 * @param rx    The radius along x.
 * @param ry    The radius along y.
 * @param from  The angle the sector begins at, degrees.
 * @param to    The angle the sector ends at, degrees.
 * @param color Fill color.
 */
void dgx_fill_sector(dgx_screen_t *scr, int x, int y, int rx, int ry, float from, float to, uint32_t color);

/**
 * @brief Draws a filled ellipse; with equal radii, a filled circle.
 *
 * The outline of dgx_draw_ellipse() with the same arguments and everything
 * inside it. It is the whole turn of dgx_fill_sector(), pixel for pixel, and
 * with equal radii the hard circle of dgx_fill_circle(). The edge is hard:
 * the radii take no DGX_PEN_SOFT, and a soft circle is dgx_fill_circle().
 * The limits of dgx_draw_ellipse() hold: a center or a radius past 32767
 * draws nothing.
 *
 * @param scr   The screen to draw on.
 * @param x     The x coordinate of the center.
 * @param y     The y coordinate of the center.
 * @param rx    The radius along x: the ellipse is 2 * rx + 1 pixels wide.
 * @param ry    The radius along y: the ellipse is 2 * ry + 1 pixels high.
 * @param color Fill color.
 */
void dgx_fill_ellipse(dgx_screen_t *scr, int x, int y, int rx, int ry, uint32_t color);

/**
 * @brief Set a pixel on the screen.
 *
 * @param scr The screen to draw on.
 * @param x The x coordinate of the pixel.
 * @param y The y coordinate of the pixel.
 * @param color The color of the pixel.
*/
void dgx_set_pixel(dgx_screen_t *scr, int x, int y, uint32_t color);

/**
 * @brief Get a pixel from the screen.
 *
 * @param scr The screen to draw on.
 * @param x The x coordinate of the pixel.
 * @param y The y coordinate of the pixel.
 * @return The color of the pixel.
 * @note Works only where pixels are memory of the chip: on virtual screens,
 *       on physical screens that draw into a virtual back screen first
 *       (ST7920, SSD1306, ST7565R, CO5300, AXS15231B) and on a DSI display. Direct physical
 *       panels (ILI9341, ST7789, ...) do not read back and return 0; see
 *       dgx_screen_is_readable().
*/
uint32_t dgx_get_pixel(dgx_screen_t *scr, int x, int y);

/**
 * @brief Tells whether a screen gives back the pixels drawn on it.
 *
 * True for a screen that keeps its pixels in memory: a virtual screen, a
 * display that is drawn into a virtual screen first (ST7920, SSD1306,
 * ST7565R, CO5300, AXS15231B), a DSI display with its frame buffers. False for a display that
 * has its memory in the panel behind a bus (ILI9341, ST7789, ...):
 * dgx_get_pixel() returns 0 there.
 *
 * @param scr The screen.
 * @return true when dgx_get_pixel() reads what was drawn.
 */
bool dgx_screen_is_readable(const dgx_screen_t *scr);

/**
 * @brief Moves what a rectangle of the screen shows, within the rectangle, any way.
 *
 * The picture in the rectangle goes @p dx pixels to the right and @p dy
 * pixels down; negative ones are to the left and up, and the two together
 * are a move aslant. What leaves the rectangle is lost, what is outside it
 * stays as it is, and the strips the picture has left are filled with
 * @p color. A move as large as the rectangle, or larger, only fills it. The
 * rectangle is cut by the clip of the screen first, as by its edges: only
 * what lies inside the clip moves, and nothing comes in from outside it.
 *
 * The picture is read from the screen, so the screen has to give its pixels
 * back, dgx_screen_is_readable(). A virtual screen of whole bytes a pixel, 8
 * bits and more but for 12, is moved in its memory a row at a time, and so is
 * a DSI display in its frame buffer, by its bus. Any other screen that is
 * read is moved pixel by pixel, each read and written by the screen.
 *
 * A display that keeps its pixels in the panel behind a bus is not read. A
 * panel that scrolls itself moves the picture then, and no pixel of it is
 * sent: an ILI9341 does, along the long side of its panel, which is y of a
 * screen upright and x of one that lies, and an ST77916 along the rows of its
 * memory. It is a move the panel can make
 * when it goes along that side only and the rectangle takes the screen from
 * edge to edge across it; and the panel has one such area at a time, so a
 * rectangle that has been moved has to be filled, by a move as large as it,
 * before another is moved. Everything drawn after is still drawn where it is
 * seen. Any other move on such a display draws nothing and returns
 * ESP_ERR_NOT_SUPPORTED, but for a move that only fills. A virtual screen
 * always works then: draw the text on a virtual screen, scroll that, and send
 * it to the display, in any orientation.
 *
 * On such a panel the strip that leaves is filled with @p color before the
 * move, so that it comes in at the other edge as the color already. That
 * fill is the cost of the move: about 100 us a column of 240 rows on an
 * ILI9341 at 40 MHz, against about 150 us for the commands of the panel. A
 * caller that draws the strip that comes in anyway uses
 * dgx_scroll_no_fill(), and the move is the commands alone.
 *
 * @param scr   The screen.
 * @param x     The x coordinate of the top-left corner of the rectangle.
 * @param y     The y coordinate of the top-left corner of the rectangle.
 * @param w     The width of the rectangle.
 * @param h     The height of the rectangle.
 * @param dx    How far the picture goes to the right; negative: to the left.
 * @param dy    How far the picture goes down; negative: up.
 * @param color The color of what the picture has left.
 * @return ESP_OK when the picture is moved, or when there was nothing to move;
 *         ESP_ERR_NOT_SUPPORTED when the picture had to be moved and the
 *         screen can neither be read nor move it itself. Nothing is drawn
 *         then.
 */
esp_err_t dgx_scroll(dgx_screen_t *scr, int x, int y, int w, int h, int dx, int dy, uint32_t color);

/**
 * @brief dgx_scroll() without the fill: the strips the picture has left are not touched, the caller draws them.
 *
 * The same moves, the same screens and the same return values as
 * dgx_scroll(). On a screen that is read the strips keep the old picture. On
 * a panel that scrolls itself the strip that comes in holds what has just
 * left at the other edge, for the memory of the panel wraps round; the move
 * costs the commands of the panel alone. A move as large as the rectangle
 * draws nothing; on such a panel it still lets the area go, and the
 * rectangle shows the rows of the panel in their own order until it is drawn
 * over.
 *
 * @param scr   The screen.
 * @param x     The x coordinate of the top-left corner of the rectangle.
 * @param y     The y coordinate of the top-left corner of the rectangle.
 * @param w     The width of the rectangle.
 * @param h     The height of the rectangle.
 * @param dx    How far the picture goes to the right; negative: to the left.
 * @param dy    How far the picture goes down; negative: up.
 * @return As dgx_scroll().
 */
esp_err_t dgx_scroll_no_fill(dgx_screen_t *scr, int x, int y, int w, int h, int dx, int dy);

/**
 * @brief Draws a filled triangle on the screen.
 *
 * A row of the triangle runs from the leftmost to the rightmost pixel the
 * lines of its sides have in that row, the lines dgx_draw_line() draws
 * between the corners. So dgx_draw_triangle() with the same corners is the
 * border of the filled triangle, pixel for pixel, and two triangles with a
 * side in common leave no gap along it.
 *
 * The corners lie within a billion pixels of each other along each axis: the
 * steps of a side are counted in 32 bits.
 *
 * @param scr The screen to draw on.
 * @param x0,y0 First vertex.
 * @param x1,y1 Second vertex.
 * @param x2,y2 Third vertex.
 * @param color Fill color.
 */
void dgx_fill_triangle(dgx_screen_t *scr, int x0, int y0, int x1, int y1, int x2, int y2, uint32_t color);

/**
 * @brief Draws the outline of a triangle, a pixel wide.
 *
 * The three lines of dgx_draw_line() between the corners, sent as one update.
 * It is the border of dgx_fill_triangle() with the same corners: every pixel
 * of it is a pixel of the filled triangle, and every row of that one begins
 * and ends with a pixel of the outline.
 *
 * @param scr The screen to draw on.
 * @param x0,y0 First vertex.
 * @param x1,y1 Second vertex.
 * @param x2,y2 Third vertex.
 * @param color The color of the outline.
 */
void dgx_draw_triangle(dgx_screen_t *scr, int x0, int y0, int x1, int y1, int x2, int y2, uint32_t color);

/**
 * @brief Draws a filled simple quadrilateral on the screen.
 *
 * Vertices must be supplied in polygon order, either clockwise or
 * counterclockwise. Convex and concave simple quadrilaterals are supported.
 * Self-intersecting input is not supported.
 *
 * @param scr The screen to draw on.
 * @param x0,y0 First vertex.
 * @param x1,y1 Second vertex.
 * @param x2,y2 Third vertex.
 * @param x3,y3 Fourth vertex.
 * @param color Fill color.
 */
void dgx_fill_polygon4(dgx_screen_t *scr, int x0, int y0, int x1, int y1, int x2, int y2, int x3, int y3, uint32_t color);

/**
 * @brief Draws a thick line on the screen: the rectangle of the given width
 * around the way from (x1, y1) to (x2, y2), cut square at the end points.
 *
 * A pixel is of the line when its centre lies in the rectangle, so the line
 * is as wide at every angle; a line of width 1 is that of dgx_draw_line().
 * An even width has no middle pixel: the spare one goes to the right of the
 * way from (x1, y1) to (x2, y2), so the same line drawn the other way lies a
 * pixel aside. Draw the lines of one figure in one direction. An odd width
 * gives the same pixels either way. The sides are worked out in floats: ends
 * ten million pixels and more away come out a pixel off.
 *
 * @param scr The screen to draw on.
 * @param x1,y1 Line start.
 * @param x2,y2 Line end.
 * @param width Line thickness in pixels (>= 1).
 * @param color Line color.
 */
void dgx_draw_thick_line(dgx_screen_t *scr, int x1, int y1, int x2, int y2, int width, uint32_t color);

/**
 * @brief Added to the width of a pen, it asks for a soft edge: `DGX_PEN_SOFT | 2`.
 *
 * It is for whatever draws by a pen of a width: dgx_draw_thick_segment(),
 * dgx_draw_thick_segment_part(), dgx_draw_polyline(), dgx_draw_bezier3(),
 * dgx_draw_bezier4(), dgx_bezier3_begin(), dgx_bezier4_begin() and what is
 * built on them, an arc of dgx_draw_arc(), a handwritten text, its writing
 * and its morphs. Added to the radius of dgx_fill_circle(), it gives the
 * circle the edge of a soft pen.
 *
 * A soft pen leaves ink by the share of a pixel it covers. The color of the
 * curve is then an amount of ink, that of a pixel the pen covers whole, and a
 * pixel on the edge of the line gets a share of it, half a pixel either way
 * from where a hard edge would be. Where lines meet or cross, a pixel keeps
 * the larger amount: nothing gets darker there, and a line drawn twice is
 * the line drawn once. A soft pen with color 0 takes the ink off every pixel
 * it touches at all, so a line written by it is taken off whole by the same
 * pen going the same way; a hard pen with color 0 takes off the pixels of a
 * hard line and leaves the soft edge of a soft one. Drawn in any number of
 * steps, a curve is byte for byte the curve drawn at once.
 *
 * A soft line also runs where the curve does: the ends of its straight pieces
 * are not brought to whole pixels, only the ends of the curve are whole. A
 * pen of an even width runs half a pixel to the right and down of them,
 * between pixels. Where the line turns little at a joint it has a corner and
 * not a round joint; the difference is under a sixteenth of the ink of a
 * pixel.
 *
 * All this takes a pixel that is an amount of ink: a virtual screen of 8
 * bits a pixel, dgx_vscreen_init(). What an amount looks like on a display is
 * the business of the table such a screen is sent through,
 * dgx_vscreen8_to_screen16(), which has to run from the color of the paper
 * at 0 to the color of the ink. A pixel of colors has nothing to take the
 * larger of, and a display behind a bus cannot be read at all: on every
 * other screen a pen asked to be soft draws as a hard one of the same width.
 *
 * A soft pen is written for widths up to 1436 pixels. The round ends of a
 * wider one are counted coarser and their edge is uneven, and from 1577 a
 * pixel on it may be left with no ink.
 */
#define DGX_PEN_SOFT 0x40000000

/**
 * @brief Added to the width of a pen, it puts a disc as wide as the pen at
 * the start of a segment: `DGX_PEN_START_DISC | DGX_PEN_END_DISC | 3`.
 *
 * It is for dgx_draw_thick_segment() and dgx_draw_thick_segment_part(), and
 * for the first point of dgx_draw_polyline(). A curve and an arc always have
 * round ends and take no notice of it.
 */
#define DGX_PEN_START_DISC 0x20000000

/**
 * @brief Added to the width of a pen, it puts a disc as wide as the pen at
 * the end of a segment or at the last point of a polyline; see
 * DGX_PEN_START_DISC.
 */
#define DGX_PEN_END_DISC 0x10000000

/**
 * @brief Added to the radius of dgx_fill_circle() with DGX_PEN_SOFT, the
 * soft circle keeps the rule of the soft pen: `DGX_PEN_SOFT | DGX_PEN_MAX | 10`.
 *
 * Every pixel keeps the larger of its ink and that of the circle, and color 0
 * takes the ink off every pixel the circle touches. The circle is then the
 * dot of a soft pen of the width 2r + 1 byte for byte, what
 * dgx_draw_thick_segment() from (x, y) to (x, y) with DGX_PEN_START_DISC
 * draws, and it meets the lines of the pen as they meet each other. On a
 * paper with ink of its own the part of the soft edge with less ink than the
 * paper is lost, and the edge looks hard there: over a background a circle
 * is drawn without it. A hard circle and a pen take no notice of it.
 */
#define DGX_PEN_MAX 0x08000000

/**
 * @brief Draws a straight segment by a pen of a width.
 *
 * The line is @p width wide with the way from (x1, y1) to (x2, y2) in its
 * middle. Its ends are cut straight across the way, unless
 * DGX_PEN_START_DISC or DGX_PEN_END_DISC added to @p width puts a disc as
 * wide as the pen there. A straight end is cut sharply even by a soft pen,
 * so another segment can go on from it without a seam: along the same way,
 * or at an angle with a disc at the joint; at an angle without a disc the
 * outer side of the joint is left notched. A segment whose ends are one
 * point is a dot, the disc of the pen, when it asks for a disc at either
 * end, and nothing otherwise.
 *
 * It is the pen of the curves, dgx_draw_bezier3(), on one straight piece.
 * With DGX_PEN_SOFT added to @p width its edge is soft where the screen can
 * hold it, see there, and the ends are taken as they are. A hard pen brings
 * the ends to whole pixels first. A pen of an even width runs half a pixel
 * to the right and down of whole points, between pixels, as on a curve. A
 * hard pen of 1 draws the pixels of the way, both ends among them, with a
 * disc or without. A segment between two whole points with a disc at either
 * end is, pixel for pixel, the curve of one piece between them.
 *
 * The ends are taken within -32767 .. 32767, where the points of a curve
 * lie; a segment with an end outside that, or one that is not a number, is
 * not drawn.
 *
 * @param scr   The screen to draw on.
 * @param x1,y1 The start.
 * @param x2,y2 The end.
 * @param width Line thickness in pixels (>= 1), with DGX_PEN_SOFT for a soft
 *              edge and DGX_PEN_START_DISC, DGX_PEN_END_DISC for round ends.
 * @param color Line color; the amount of ink for a soft pen.
 */
void dgx_draw_thick_segment(dgx_screen_t *scr, float x1, float y1, float x2, float y2, int width, uint32_t color);

/**
 * @brief How far a straight segment is drawn, for dgx_draw_thick_segment_part().
 *
 * Set @c t before every call. The other members are the segment's own: the
 * call reads and writes them, a program does not. A context filled with
 * zeros is a segment not begun, `dgx_segment_part_t part = {0};`, and it is
 * filled so again for the next segment.
 */
typedef struct dgx_segment_part_t {
    float t;     /**< How far the pen has gone along the segment, 0 .. 1 of its length. */
    float drawn; /* the share drawn by the calls before; 1: the segment is finished */
    int   discs; /* the discs drawn: DGX_PEN_START_DISC at the start, DGX_PEN_END_DISC where the pen stands */
} dgx_segment_part_t;

/**
 * @brief Draws a straight segment on, as far as the pen has got along it.
 *
 * It is the segment of dgx_draw_thick_segment() drawn by calls with a growing
 * @c t of @p part: 0 is nothing, 1 the whole segment. Only what is not drawn
 * yet is drawn, the way from where the pen stopped at the call before to where
 * it is now, and it reaches the screen before the call returns. A @c t not
 * greater than the one before moves nothing; a segment is not drawn back.
 *
 * The discs are asked for by every call anew, and a disc is drawn when it is
 * asked for and is not there yet. DGX_PEN_START_DISC puts the disc at the
 * start, once, whenever it is first asked for, before the pen has gone too.
 * DGX_PEN_END_DISC puts a disc where the pen is: on the way it is two pixels
 * smaller than the pen, so that the tip stays within the finished line, and at
 * the end it is the disc of the pen. A call that asks for it and does not move
 * the pen draws it where the pen stands, if none is there. Without it the line
 * ends straight where the pen is. So the discs may be asked for at the ends
 * alone: DGX_PEN_START_DISC in the first call, DGX_PEN_END_DISC in the last,
 * and the tip on the way is straight and costs less.
 *
 * Drawn to 1 in any number of calls that ask for the same discs, a segment is
 * byte for byte the segment drawn at once with them. A disc at the start
 * asked for after the pen has gone may differ from that by 1 of 255 where the
 * bar drawn before it begins.
 *
 * The ends, the width and the color are the same in every call of one
 * segment.
 *
 * @param scr   The screen to draw on.
 * @param x1,y1 The start.
 * @param x2,y2 The end.
 * @param width Line thickness in pixels with the bits of the pen, see
 *              dgx_draw_thick_segment().
 * @param color Line color; the amount of ink for a soft pen.
 * @param part  How far the segment is drawn and which discs it has; @c t says
 *              how far to draw it now.
 * @return true when the pen has reached the end, or the segment cannot be
 *         drawn at all.
 */
bool dgx_draw_thick_segment_part(dgx_screen_t *scr, float x1, float y1, float x2, float y2, int width, uint32_t color, dgx_segment_part_t *part);

/**
 * @brief Draws a line through a list of points by a pen of a width: a graph, an outline.
 *
 * Each pair of neighbors is joined by the segment of
 * dgx_draw_thick_segment(), and every joint between two segments is round:
 * a disc as wide as the pen closes it, whatever the turn is. The two ends of
 * the line are cut straight, unless DGX_PEN_START_DISC added to @p width
 * rounds the first one and DGX_PEN_END_DISC the last one. With DGX_PEN_SOFT
 * the edge is soft where the screen can hold it, and a pixel of a joint keeps
 * the larger amount of ink, so a joint is no darker than the line. The whole
 * line is sent as one update.
 *
 * A pen of 1 that is not asked to be soft draws the lines of dgx_draw_line()
 * between the points, discs or none: a display takes them by rows and
 * columns, which is what a graph wants.
 *
 * A closed outline is a list whose last point repeats the first one: the
 * joint there is round like the others, with the discs or without.
 *
 * A point that repeats the one before it adds nothing. A list of one point,
 * or of one point repeated, is the segment from the point to itself: a hard
 * pen of 1 draws its pixel, a wider pen draws its dot when a disc is asked
 * for at either end. Nothing is drawn for no points or a width below 1.
 *
 * A pen of an even width has no middle pixel: its line runs half a pixel to
 * the right of the points and below them, between pixels, the same for every
 * segment, so the segments meet without a step. A hard segment drawn alone by
 * dgx_draw_thick_segment() has its axis to the right of its own way, and so
 * may lie a pixel aside of the same segment of a line. The points lie within
 * -32767 .. 32766, as the ends of a segment do: a segment to a point beyond
 * is left out, but for the line of a pen of 1.
 *
 * @param scr    The screen to draw on.
 * @param points The points, in the order the pen goes through them.
 * @param count  How many points there are.
 * @param width  Line thickness in pixels (>= 1), with DGX_PEN_SOFT for a soft
 *               edge and DGX_PEN_START_DISC, DGX_PEN_END_DISC for round ends.
 * @param color  Line color; the amount of ink for a soft pen.
 */
void dgx_draw_polyline(dgx_screen_t *scr, const dgx_point_2d_t *points, int count, int width, uint32_t color);

/**
 * @brief Draws a quadratic Bezier curve as a thick line with round ends.
 *
 * The curve is split into straight pieces drawn one after another. A piece
 * has a flat start and a round end, which closes the joint with the next one.
 *
 * The pen is given by @p width and @p color. Its edge is hard: a pixel is
 * the line or is not. With DGX_PEN_SOFT added to @p width the edge is soft,
 * see there.
 *
 * @param scr    The screen to draw on.
 * @param points Start point, control point, end point.
 * @param pieces How many straight pieces to split the curve into, equal in
 *               its parameter. 0: as many as it takes for the polyline to stay
 *               within half a pixel of the curve, found from the points with
 *               a margin. A curve of a handwritten font comes with its own
 *               number, see dgx_hw_font.h.
 * @param width  Line thickness in pixels (>= 1), with DGX_PEN_SOFT for a soft
 *               edge.
 * @param color  Line color; the amount of ink for a soft pen.
 */
void dgx_draw_bezier3(dgx_screen_t *scr, const dgx_point_2d_t points[3], int pieces, int width, uint32_t color);

/**
 * @brief Draws a cubic Bezier curve as a thick line with round ends.
 *
 * @param scr    The screen to draw on.
 * @param points Start point, two control points, end point.
 * @param pieces How many straight pieces to split the curve into, see
 *               dgx_draw_bezier3(); 0 estimates it from the points.
 * @param width  Line thickness in pixels (>= 1), with DGX_PEN_SOFT for a soft
 *               edge.
 * @param color  Line color; the amount of ink for a soft pen.
 */
void dgx_draw_bezier4(dgx_screen_t *scr, const dgx_point_2d_t points[4], int pieces, int width, uint32_t color);

/**
 * @brief A Bezier curve being drawn part by part.
 *
 * Filled by dgx_bezier3_begin() or dgx_bezier4_begin() and drawn on by
 * dgx_bezier_draw_to(). It owns no memory and may be dropped at any moment.
 * Only @c pieces and @c done are of use to the caller, and only for reading.
 */
typedef struct {
    int16_t        pieces;         /**< Straight pieces in the whole curve. */
    int16_t        done;           /**< Pieces drawn whole so far. */
    dgx_screen_t  *scr;
    uint32_t       color;
    int            width;
    float          kx[4], ky[4];   /* a point is ((k[0] * t + k[1]) * t + k[2]) * t + k[3] */
    dgx_point_2d_t end;
    float          length;         /* of all the pieces, pixels; < 0: not counted yet */
    float          drawn;          /* the way the pen has gone */
    float          piece_length;   /* of the piece the pen is on */
    float          piece_drawn;    /* how far along it the pen is */
    bool           in_piece;       /* the piece the pen is on is known */
    bool           started;
    bool           soft;           /* the edge of the line is soft: DGX_PEN_SOFT on a screen of a byte a pixel */
    uint8_t        direct;         /* bytes a pixel of a virtual screen whose memory the pen writes itself; 0: it asks the screen */
    union {
        struct { /* a line with a hard edge: its points are whole pixels */
            int x, y;           /* the start of the piece the pen is on */
            int bx, by;         /* its end */
            int ex, ey;         /* where the axis runs from the points, in half pixels */
            int rx, ry, rw, rh; /* equal rows not sent yet, rh == 0: none */
        };
        struct { /* a line with a soft edge: its points are not brought to whole pixels */
            float fx, fy;          /* the start of the piece the pen is on */
            float fbx, fby;        /* its end */
            float ux, uy;          /* the way the piece goes, a vector of length 1 */
            float nx, ny, next[2]; /* the end of the piece after it and the way that one goes, */
            float next_length;     /* its length; 0: it is not known, or there is none */
            float back, fore;      /* how much longer the piece is made at its start and at its end; fore < 0: the end is round */
            float little;          /* the least cosine of a turn that needs no round joint */
        };
    };
} dgx_bezier_t;

/**
 * @brief Prepares a quadratic Bezier curve for drawing part by part; draws nothing.
 *
 * The parameters are those of dgx_draw_bezier3().
 */
void dgx_bezier3_begin(dgx_bezier_t *b, dgx_screen_t *scr, const dgx_point_2d_t points[3], int pieces, int width, uint32_t color);

/**
 * @brief Prepares a cubic Bezier curve for drawing part by part; draws nothing.
 *
 * The parameters are those of dgx_draw_bezier4().
 */
void dgx_bezier4_begin(dgx_bezier_t *b, dgx_screen_t *scr, const dgx_point_2d_t points[4], int pieces, int width, uint32_t color);

/**
 * @brief The length of a prepared curve as it is drawn, in pixels.
 *
 * It is the length of its straight pieces together, the way the pen goes; a
 * curve of several pieces of the same pace takes the time by it.
 *
 * @param b The curve.
 * @return The length; 0 for a curve that is a dot.
 */
float dgx_bezier_length(dgx_bezier_t *b);

/**
 * @brief Draws a prepared curve on, up to the given share of it.
 *
 * @p t is how complete the curve must be, as in morphing: 0 is nothing, 1 the
 * whole curve, counted by the way of the pen, so a pen led by an even t moves
 * at an even speed however the curve is split into pieces. Only what is not
 * drawn yet is drawn: the pieces the pen has passed whole, and the piece it is
 * on as far as it has got. What a call draws reaches the screen before it
 * returns, and the line ends round where the pen stopped. A @p t not greater
 * than the one before draws nothing; a curve is not drawn back.
 *
 * Drawn to 1 in any number of calls, a curve is the same picture as
 * dgx_draw_bezier3() or dgx_draw_bezier4() give.
 *
 * @param b The curve.
 * @param t How complete it must be, 0 .. 1.
 * @return true when the curve is finished.
 */
bool dgx_bezier_draw_to(dgx_bezier_t *b, float t);

/**
 * @brief Draws a dotted/dashed line using a rotating bit pattern. Each bit of @p mask
 * (taken LSB-first as the first pixel) selects either @p color (1) or @p bg (0)
 * for one pixel along the line. After @p mask_bits pixels the pattern repeats.
 *
 * @param scr        The screen to draw on.
 * @param x1,y1      Line start.
 * @param x2,y2      Line end.
 * @param color      Foreground color (mask bit = 1).
 * @param bg         Background color (mask bit = 0).
 * @param mask       Bit pattern (low @p mask_bits bits used).
 * @param mask_bits  Pattern length in bits (1..32).
 * @return           Mask rotated by the number of pixels drawn, suitable to
 *                   continue the same pattern on a follow-up call.
 */
uint32_t dgx_draw_line_mask(dgx_screen_t *scr, int x1, int y1, int x2, int y2, uint32_t color, uint32_t bg, uint32_t mask,
                            uint8_t mask_bits);

/**
 * @brief Stretches a rectangular region of a texture onto a convex quadrilateral.
 *
 * @p quad lists the screen positions of the region's corners in the order
 * top-left, top-right, bottom-right, bottom-left; the quad may be mirrored or
 * rotated. Texture coordinates are interpolated linearly along the edges and
 * along every scanline (affine mapping, no perspective correction), with
 * nearest-texel sampling. Parts outside the screen are clipped.
 *
 * The texture must be readable with get_pixel (a virtual screen or a panel
 * with a virtual back screen) and have the same color depth as @p scr. A
 * 16-bit virtual screen texture is read directly from its buffer.
 *
 * @param scr     The screen to draw on.
 * @param quad    Four vertices of a convex quadrilateral.
 * @param texture Source screen.
 * @param tx,ty   Top-left corner of the texture region.
 * @param tw,th   Size of the texture region; it must lie inside the texture.
 * @return ESP_OK, also when nothing of it falls on the screen; ESP_ERR_INVALID_ARG for a texture of another depth, a
 *         region outside it, a region or quad too large for 16.16 fixed point, or a quad that is not convex: its
 *         sides cross or it bends inward; ESP_ERR_NOT_SUPPORTED for a screen
 *         without windows, a texture that cannot be read or a depth of no whole bytes; ESP_ERR_NO_MEM when a screen
 *         without a buffer of its bus gets no memory for a row.
 */
esp_err_t dgx_draw_texture_quad(dgx_screen_t *scr, const dgx_point_2d_t quad[4], dgx_screen_t *texture, int tx, int ty, int tw, int th);

/**
 * @brief Scales a rectangular region of a texture into a rectangle on the screen.
 *
 * Same as dgx_draw_texture_quad() with an axis-aligned quad.
 *
 * @param scr     The screen to draw on.
 * @param x,y     Top-left corner of the destination rectangle.
 * @param w,h     Size of the destination rectangle.
 * @param texture Source screen.
 * @param tx,ty   Top-left corner of the texture region.
 * @param tw,th   Size of the texture region.
 * @return As dgx_draw_texture_quad().
 */
esp_err_t dgx_draw_texture_rect(dgx_screen_t *scr, int x, int y, int w, int h, dgx_screen_t *texture, int tx, int ty, int tw, int th);

/** The unit of the corners of dgx_texture_quad_t: a sixteenth of a pixel. A corner at pixel x is `x * DGX_SUBPIXEL`. */
#define DGX_SUBPIXEL 16

/** Each pixel takes the four texels nearest the point it maps to, mixed by distance, instead of the one it falls in. */
#define DGX_TEXTURE_BILINEAR 0x1u
/** The edges of the quad are soft: a pixel the edge crosses takes the texture by the share of it the quad covers. */
#define DGX_TEXTURE_SOFT 0x2u
/** A texel of a 16-bit texture of the color dgx_texture_quad_t::key is not drawn. */
#define DGX_TEXTURE_KEY 0x4u
/**
 * A soft edge and a translucent texel are mixed with dgx_texture_quad_t::paper
 * instead of with what lies on the screen, as the text of DGX_FONT_BG is: for a
 * display behind a bus, which cannot be read.
 */
#define DGX_TEXTURE_PAPER 0x8u
/**
 * The pixels of an 8-bit screen, and of the 8-bit texture put on it, are amounts
 * of ink, 0 to 255, not indices: soft edges, translucent texels and bilinear
 * samples mix them as they are. Without it they are copied.
 */
#define DGX_TEXTURE_INK 0x10u
/**
 * An 8-bit texture with dgx_texture_quad_t::rgb on a 16-bit screen is
 * dithered: the pixels of a color between two steps of RGB565 take the one or
 * the other, and their mean is the color. Which take which goes by their
 * place on the screen, as with DGX_VSCREEN_DITHER of dgx_vscreen.h: a flap
 * that comes to rest meets the card copied there with no jump of the grain.
 * With DGX_TEXTURE_BILINEAR the colors of the four texels are mixed as fine
 * as the table has them, and the mix is dithered. Soft edges and translucent
 * texels mix the dithered pixel with what lies under it.
 */
#define DGX_TEXTURE_DITHER 0x20u

/**
 * @brief A texture put on a quadrilateral, for dgx_draw_texture_quad_with().
 * Zero is the default of every member but the corners and the texture.
 */
typedef struct dgx_texture_quad_t {
    /**
     * The corners the corners of the texture region go to, top-left, top-right,
     * bottom-right and bottom-left, in sixteenths of a pixel: (0, 0) is the top
     * left corner of the pixel (0, 0), and its centre is (8, 8).
     */
    int x[4], y[4];
    /** A virtual screen of 16 bits, RGB565, or of 8 bits, indices into @c lut; its pixels as rows of memory. */
    dgx_screen_t *texture;
    int           tx, ty, tw, th; /**< The region of the texture; it must lie inside it. */
    const uint16_t *lut;           /**< For an 8-bit texture: its 256 colors, RGB565. */
    const uint8_t  *alpha;         /**< For an 8-bit texture: the opacity of each index, 0 to 255; NULL for all opaque. */
    /**
     * The opacity of each texel, 0 to 255: a virtual screen of 8 bits at least as
     * large as the texture, its pixels as rows of memory, a texel's opacity at
     * the texel's place; NULL for none. With @c alpha the two are multiplied.
     */
    dgx_screen_t   *alpha_map;
    /** With DGX_TEXTURE_KEY: the color of a 16-bit texture that is not drawn; on an 8-bit screen the value of an 8-bit one. */
    uint32_t        key;
    uint32_t        paper;         /**< With DGX_TEXTURE_PAPER: what soft edges and translucent texels are mixed with, a pixel of the screen. */
    uint32_t        flags;         /**< DGX_TEXTURE_BILINEAR, DGX_TEXTURE_SOFT, DGX_TEXTURE_KEY, DGX_TEXTURE_PAPER, DGX_TEXTURE_INK, DGX_TEXTURE_DITHER. */
    /* an 8-bit screen, see dgx_draw_texture_quad_with() */
    const uint8_t  *remap;         /**< What each of the 256 values of an 8-bit texture is on the screen; NULL for the same value. */
    const uint16_t *screen_lut;    /**< The 256 colors of the indices of the screen, RGB565; NULL when they are those of @c lut. */
    const uint8_t  *inverse;       /**< The index of the screen for each color of 12 bits, 4096 of them, as dgx_lut_inverse() makes; NULL: no mixing. */
    /**
     * In place of @c lut: the 256 colors as {r, g, b} bytes, RGB888, for
     * DGX_TEXTURE_DITHER; without the flag they are cut down to RGB565 as
     * dgx_lut_from_rgb() does. The call makes a table of its own from them on
     * the heap, 1 KB with the flag and 512 bytes without. When there is no room
     * for it, the pixels are the same: with the flag they take longer, without
     * it the table lies on the stack. With both given @c lut is used without
     * the flag and @c rgb with it.
     */
    const uint8_t (*rgb)[3];
} dgx_texture_quad_t;

/**
 * @brief Puts a region of a texture on a convex quadrilateral whose corners lie
 * between pixels, for motion slower than a pixel a frame.
 *
 * A quad that is a parallelogram (a rectangle moved, turned, scaled or
 * slanted) takes the texture by an affine map, exactly; so does one whose
 * corners are a parallelogram's rounded each to 1/16 px, off one by up to two
 * sixteenths, mapped as the parallelogram between them. Any other convex quad
 * takes it as a plane seen in perspective: every straight line of the texture
 * stays straight, and the quad has no fold along a diagonal. A quad with a
 * corner given twice, or three corners on a line, has no such map and draws
 * nothing, as a quad of no area does. A pixel is
 * sampled at its centre: the texel it falls in, or with DGX_TEXTURE_BILINEAR
 * the four nearest mixed by distance, the region's border texels repeated past
 * its edges. A pixel is in the quad when its centre is; with DGX_TEXTURE_SOFT
 * it takes the texture by the share of its area the quad covers, counted
 * exactly, at the corners too, as the shapes below count it.
 *
 * Translucent texels (the opacities of an 8-bit texture, those of
 * @c alpha_map, the key color of a 16-bit one with DGX_TEXTURE_KEY) and soft
 * edges are mixed, in 32 steps, with
 * what lies on the screen where it can be read: a virtual screen, a display
 * drawn into a virtual screen first, a DSI or RGB display. With
 * DGX_TEXTURE_PAPER they are mixed with @c paper instead. On a display behind
 * a bus without it, a pixel is drawn whole from half on and not at all below.
 * Mixed texels of a bilinear sample are weighted by their opacities, so a
 * transparent texel lends a translucent one no color.
 *
 * The quad moved by whole pixels has the same pixels, moved, so a picture
 * drawn into strips of rows, or under a clip, has no seams.
 *
 * On a screen of 8 bits a pixel is a value, and what a value means is the
 * program's: an index into a table of colors, or an amount of ink.
 *
 * - An 8-bit texture is copied, value by value, through @c remap where it is
 *   given, for a texture whose table is another one than the screen's. Its
 *   edges are hard and its texels the nearest whatever the flags; a texel of an
 *   opacity of 128 or more is drawn whole, one below it not, nor one of the
 *   value @c key with DGX_TEXTURE_KEY. @c lut is not needed.
 * - With DGX_TEXTURE_INK both are amounts of ink, and soft edges, opacities and
 *   bilinear samples mix them.
 * - With @c inverse both are indices, and what is to be mixed is mixed in
 *   colors, those of @c lut and of @c screen_lut, and goes back to an index by
 *   the table. The table of colors should have the colors between its colors,
 *   or an edge jumps from one to another. A texel with nothing to mix is
 *   copied. A 16-bit texture goes on an 8-bit screen this way only.
 *
 * @param scr  The screen to draw on, of 16 or 8 bits a pixel.
 * @param quad The quad, the texture and the choices.
 * @return ESP_OK, also when nothing of it falls on the screen; ESP_ERR_INVALID_ARG for a region outside the texture, an
 *         8-bit texture without @c lut and @c rgb where its colors are needed, DGX_TEXTURE_DITHER with anything but
 *         an 8-bit texture with @c rgb on a 16-bit screen, an @c alpha_map smaller than the texture, a quad wider than 32767 pixels, a
 *         quad that is not convex: its sides cross or it bends inward, or a 16-bit texture whose pixels start at an
 *         odd address: they are read as 16-bit words;
 *         ESP_ERR_NOT_SUPPORTED for a screen of another depth or without windows, a 16-bit texture on an 8-bit screen without
 *         @c inverse, a texture that is not a virtual screen of 16 or 8 bits and an @c alpha_map that is not one of 8 bits; ESP_ERR_NO_MEM when a screen without a buffer of its
 *         bus gets no memory for a row.
 */
esp_err_t dgx_draw_texture_quad_with(dgx_screen_t *scr, const dgx_texture_quad_t *quad);

/** Edges of the shape are soft: a pixel takes the paint by the share of it the shape covers. */
#define DGX_PAINT_SOFT 0x2u
/**
 * Soft edges and translucent paint are mixed with dgx_paint_t::paper instead
 * of with what lies on the screen, as the text of DGX_FONT_BG is: for a
 * display behind a bus, which cannot be read.
 */
#define DGX_PAINT_PAPER 0x8u
/** The paint is translucent, by dgx_paint_t::opacity. */
#define DGX_PAINT_OPACITY 0x10u
/** A gradient along the line from (gx[0], gy[0]), of `color`, to (gx[1], gy[1]), of `color2`. */
#define DGX_PAINT_LINEAR 0x20u
/** A gradient out from the centre (gx[0], gy[0]), of `color`, to the circle through (gx[1], gy[1]), of `color2`. */
#define DGX_PAINT_RADIAL 0x40u
/**
 * The colors of a gradient dithered on a screen of 16 bits: the pixels of a
 * color between two steps of RGB565 take the one or the other, and a slow
 * gradient shows no bands. Which take which goes by their place on the
 * screen, as with DGX_VSCREEN_DITHER of dgx_vscreen.h. The two colors of the
 * paint stay whole. On a screen of another depth and with paint of one color
 * the flag changes nothing.
 */
#define DGX_PAINT_DITHER 0x80u

/**
 * @brief How a shape is painted, for the calls of shapes below: one color or
 * a gradient, opaque or translucent, with hard edges or soft.
 *
 * Zero is the default of every member but the color: opaque, one color, hard
 * edges. A pixel with a hard edge is the shape's when the shape covers half of
 * it or more.
 *
 * A gradient takes, at the centre of a pixel, the color of where the pixel
 * lies along the line from (gx[0], gy[0]) to (gx[1], gy[1]), or how far it
 * lies from (gx[0], gy[0]) for DGX_PAINT_RADIAL: `color` at the start,
 * `color2` at the end and past it, between them the two mixed in 256 steps.
 * The points are on the screen, in sixteenths of a pixel as the shapes are,
 * so a gradient stays where it is while a shape moves over it.
 *
 * Soft edges and translucent paint are mixed, in 32 steps, with what lies on
 * the screen where it can be read: a virtual screen, a display drawn into a
 * virtual screen first, a DSI or RGB display. With DGX_PAINT_PAPER they are
 * mixed with @c paper instead. On a display behind a bus without it, a pixel
 * is drawn whole from half on and not at all below. A pixel of a screen of 8
 * bits is an amount of ink, mixed as a number.
 *
 * A paint with both DGX_PAINT_LINEAR and DGX_PAINT_RADIAL is refused: the
 * calls of shapes return ESP_ERR_INVALID_ARG for it.
 */
typedef struct dgx_paint_t {
    uint32_t color;        /**< The color; of a gradient, its color at (gx[0], gy[0]). */
    uint32_t color2;       /**< Of a gradient: its color at (gx[1], gy[1]) and past it. */
    int      gx[2], gy[2]; /**< Of a gradient: where it starts and ends, in sixteenths of a pixel on the screen. */
    uint32_t paper;        /**< With DGX_PAINT_PAPER: what soft edges and translucent paint are mixed with. */
    uint8_t  opacity;      /**< With DGX_PAINT_OPACITY: 0, nothing, to 255, opaque. */
    uint32_t flags;        /**< DGX_PAINT_SOFT, DGX_PAINT_PAPER, DGX_PAINT_OPACITY, DGX_PAINT_LINEAR or DGX_PAINT_RADIAL, DGX_PAINT_DITHER. */
} dgx_paint_t;

/**
 * @brief A ring, a part of one between two rays, a sector or a disc, for dgx_fill_ring_with().
 * Zero is the default of every member but the radii and the angles.
 */
typedef struct dgx_ring_t {
    int         x, y;             /**< The centre, in sixteenths of a pixel: the centre of the pixel (x, y) is (16 x + 8, 16 y + 8). */
    int         r_inner, r_outer; /**< The radii, in sixteenths of a pixel; r_inner 0 for a sector or a disc. */
    float       from, to;         /**< The angles, degrees, as of dgx_draw_arc(): counter-clockwise, 90 up. */
    bool        round;            /**< The ends of a part of a ring rounded, by half a disc as wide as the ring. */
    dgx_paint_t paint;
} dgx_ring_t;

/**
 * @brief Fills a ring between two radii; the part of it between two rays; with
 * an inner radius of 0, a sector or a disc.
 *
 * The angles are those of dgx_draw_arc(): degrees counter-clockwise from the
 * ray that goes right, 90 up, which of the two is the larger makes no
 * difference, 360 or more between them is the whole ring, and with no angle
 * between them nothing is drawn. A part of a ring has its ends cut along the
 * rays, or with @c round half a disc as wide as the ring past either end, as a
 * pen of that width would leave: an arc of a gauge.
 *
 * The edges are where the radii and the rays are, between pixels: the disc of
 * dgx_fill_circle(x, y, r) is the one of the centre (16 x + 8, 16 y + 8) and
 * the radius 16 r + 8. The shape moved by whole pixels has the same pixels,
 * moved, so a picture drawn into strips of rows, or under a clip, has no
 * seams; so do the other shapes below.
 *
 * @param scr  The screen to draw on, of any depth.
 * @param ring The ring and its paint.
 * @return ESP_OK, also when nothing of it falls on the screen; ESP_ERR_INVALID_ARG for a ring past 32767 pixels;
 *         ESP_ERR_NO_MEM when the outline or a row gets no memory.
 */
esp_err_t dgx_fill_ring_with(dgx_screen_t *scr, const dgx_ring_t *ring);

/**
 * @brief A straight line whose width changes from one end to the other, for dgx_draw_wedge_with().
 * Zero is the default of every member but the ends and the widths.
 */
typedef struct dgx_wedge_t {
    int         x[2], y[2]; /**< The ends, in sixteenths of a pixel. */
    int         width[2];   /**< The width at either end, in sixteenths of a pixel; 0 for a point. */
    bool        round;      /**< Round ends, discs as wide as the line there; otherwise cut straight across. */
    dgx_paint_t paint;
} dgx_wedge_t;

/**
 * @brief Draws a wedge: a straight line from one end to the other whose width
 * changes evenly between the widths at its ends; the needle of a dial.
 *
 * Its ends are cut straight across the line, or with @c round they are discs
 * as wide as the line there, joined by the lines that touch both: a needle
 * with a round hub and a round tip. A wedge of one width is a line of that
 * width, and a round one whose ends are one point is a disc. The ends and the
 * widths are in sixteenths of a pixel, so a slow needle moves by less than a
 * pixel a frame without jumping.
 *
 * @param scr   The screen to draw on, of any depth.
 * @param wedge The wedge and its paint.
 * @return ESP_OK, also when nothing of it falls on the screen; ESP_ERR_INVALID_ARG for a wedge past 32767 pixels;
 *         ESP_ERR_NO_MEM when the outline or a row gets no memory.
 */
esp_err_t dgx_draw_wedge_with(dgx_screen_t *scr, const dgx_wedge_t *wedge);

/**
 * @brief An ellipse whose axes lie along the rows and the columns, for dgx_fill_ellipse_with().
 * Zero is the default of every member but the centre and the radii.
 */
typedef struct dgx_ellipse_t {
    int         x, y;   /**< The centre, in sixteenths of a pixel. */
    int         rx, ry; /**< The radii, in sixteenths of a pixel. */
    dgx_paint_t paint;
} dgx_ellipse_t;

/**
 * @brief Fills an ellipse, or with equal radii a circle, whose centre and radii lie between pixels.
 *
 * A dot of a soft edge that moves by less than a pixel at a time is a small
 * circle of this call.
 *
 * @param scr     The screen to draw on, of any depth.
 * @param ellipse The ellipse and its paint.
 * @return ESP_OK, also when nothing of it falls on the screen; ESP_ERR_INVALID_ARG for an ellipse past 32767 pixels;
 *         ESP_ERR_NO_MEM when the outline or a row gets no memory.
 */
esp_err_t dgx_fill_ellipse_with(dgx_screen_t *scr, const dgx_ellipse_t *ellipse);

/**
 * @brief A rectangle with round corners, for dgx_fill_round_rectangle_with().
 * Zero is the default of every member but the place and the size.
 */
typedef struct dgx_round_rectangle_t {
    int         x, y; /**< The top left corner, in sixteenths of a pixel: (0, 0) is the top left corner of the pixel (0, 0). */
    int         w, h; /**< The size, in sixteenths of a pixel. */
    int         r;    /**< The radius of the corners, in sixteenths of a pixel; 0 for square ones. */
    dgx_paint_t paint;
} dgx_round_rectangle_t;

/**
 * @brief Fills a rectangle with round corners, or with a radius of 0 a
 * rectangle, whose edges lie between pixels.
 *
 * A radius larger than half the shorter side is taken as that half. The
 * rectangle of dgx_fill_rectangle(x, y, w, h) is the one of (16 x, 16 y) and
 * the size (16 w, 16 h): with a gradient, or translucent, it is that
 * rectangle painted so.
 *
 * @param scr  The screen to draw on, of any depth.
 * @param rect The rectangle and its paint.
 * @return ESP_OK, also when nothing of it falls on the screen; ESP_ERR_INVALID_ARG for a rectangle past 32767 pixels;
 *         ESP_ERR_NO_MEM when the outline or a row gets no memory.
 */
esp_err_t dgx_fill_round_rectangle_with(dgx_screen_t *scr, const dgx_round_rectangle_t *rect);

/**
 * @brief A polygon, for dgx_fill_polygon_with().
 * Zero is the default of every member but the points and their count.
 */
typedef struct dgx_polygon_t {
    const dgx_point_2d_t *points; /**< The corners in order, in sixteenths of a pixel, so within 2047 pixels either way. */
    int                   count;  /**< How many corners; the last is joined to the first. */
    dgx_paint_t           paint;
} dgx_polygon_t;

/**
 * @brief Fills a polygon whose corners lie between pixels: convex or not,
 * its sides crossing or not.
 *
 * A point is inside when the sides go round it, whichever way, more times
 * one way than the other: where a polygon crosses itself, as a star of five
 * points drawn in one stroke does, the part gone round twice is filled too.
 *
 * @param scr     The screen to draw on, of any depth.
 * @param polygon The polygon and its paint.
 * @return ESP_OK, also when nothing of it falls on the screen; ESP_ERR_INVALID_ARG for no points;
 *         ESP_ERR_NO_MEM when the outline or a row gets no memory.
 */
esp_err_t dgx_fill_polygon_with(dgx_screen_t *scr, const dgx_polygon_t *polygon);

/** The way of dgx_polyline_t: straight from point to point. */
#define DGX_POLYLINE_STRAIGHT 0
/** The way of dgx_polyline_t: a smooth curve through the points, a centripetal Catmull-Rom spline. */
#define DGX_POLYLINE_SMOOTH 1
/**
 * The way of dgx_polyline_t: a smooth curve through points that go right, the
 * values of a chart: between two points it goes neither above nor below both,
 * so it shows no peak the values do not have.
 */
#define DGX_POLYLINE_MONOTONE 2

/**
 * @brief A line through points, for dgx_draw_polyline_with().
 * Zero is the default of every member but the points, their count and the width.
 */
typedef struct dgx_polyline_t {
    const dgx_point_2d_t *points; /**< The points, in sixteenths of a pixel, so within 2047 pixels either way. */
    int                   count;  /**< How many points. */
    int                   width;  /**< The width of the line, in sixteenths of a pixel. */
    int                   way;    /**< DGX_POLYLINE_STRAIGHT, DGX_POLYLINE_SMOOTH or DGX_POLYLINE_MONOTONE. */
    bool                  closed; /**< The last point joined to the first. */
    dgx_paint_t           paint;
} dgx_polyline_t;

/**
 * @brief Draws a line of a width through points: straight from one to the
 * next, or a smooth curve through them.
 *
 * The line is @c width wide with the way in its middle, with round joints and
 * round ends; it is one shape, so where its pieces meet nothing is painted
 * twice, and a translucent line is as translucent at its joints as along its
 * pieces. Where a line crosses itself it is painted once too, though a pixel
 * on its edge just there may be a little darker. A line of one point is a
 * disc as wide as the line.
 *
 * DGX_POLYLINE_SMOOTH goes through every point by a centripetal Catmull-Rom
 * spline, which makes no loops or cusps where points lie close.
 * DGX_POLYLINE_MONOTONE is for the values of a chart, the x of each point
 * greater than of the one before: between two points the curve goes up or
 * down as they do, and a flat stretch stays flat.
 *
 * @param scr      The screen to draw on, of any depth.
 * @param polyline The line and its paint.
 * @return ESP_OK, also when nothing of it falls on the screen; ESP_ERR_INVALID_ARG for no points, a width under 1, or
 *         for DGX_POLYLINE_MONOTONE points whose x does not grow or a closed line; ESP_ERR_NO_MEM when the outline or a
 *         row gets no memory.
 */
esp_err_t dgx_draw_polyline_with(dgx_screen_t *scr, const dgx_polyline_t *polyline);

#ifdef __cplusplus
// @formatter:off
}
// @formatter:on
#endif

