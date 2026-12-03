# Handwritten Fonts in DGX: the Converter and the Tables

[Русская версия](hw-font-ru.md)

A handwritten font defines each symbol not by pixels but by the path of a pen:
Bezier curves in the order a hand writes the letter. Such a font is drawn in
the [hw-fonts][gh-hw-fonts] editor and saved as a JSON file of the `hw-font`
format. `font2c` turns that file into C tables, and that is how the font gets
into DGX.

The file format is documented where it is maintained, in the repository of the
editor: [font-format-ru.md][hw-format] (in Russian). It covers the fields of a
font and of a symbol, the measures, how symbols are placed in a line, joined
writing with its joint curve, and the rules for drawing connections. A copy of
that text used to live here and fell behind the original. What remains here is
specific to DGX: how to convert a file and how its data are laid out in the
tables, for version 1 of the format. Writing with such a font and morphing one
text into another are covered in [handwriting-en.md](handwriting-en.md).

The examples use `font0-ss.json` from the same repository.

[gh-hw-fonts]: https://github.com/jef-sure/hw-fonts
[hw-format]: https://github.com/jef-sure/hw-fonts/blob/main/font-format-ru.md
[hw-format-placing]: https://github.com/jef-sure/hw-fonts/blob/main/font-format-ru.md#расстановка-символов-в-строке

## The converter

`font2c` recognizes an editor font by its `.json` extension. No size is
given: the font is vector, and the size is chosen when it is drawn. Symbols
are selected the same way as for bitmap fonts: by ranges of code points, by a
file of the characters needed (`-f`), or by both. Without either, the whole
font is converted.

```sh
./font2c font0-ss.json
./font2c font0-ss.json 0x30 0x39 0x410 0x44f
./font2c -f charset.txt font0-ss.json
```

Before converting, `font2c` checks the `format` and `formatVersion` fields. A
file of another format, of another version, or without these fields is
rejected. To convert an old font, load it into the current editor and save it
again.

The output is a `.c` and `.h` pair named after the `name` field (`font0-ss`
gives `font0ss.c` and the constant `font0ss`), as for the other DGX fonts. The
`.c` file goes into `src/fonts/` and the `.h` file into `include/fonts/`.
`font0-ss` itself is already there and is included as `fonts/font0ss.h`.

### Checking for crowded pairs

Before converting, `font2c` lists the pairs of symbols that stand too close in
a line. It places every symbol after every other one, exactly as a line does,
and measures the shortest distance between their lines: the main strokes and
the postponed ones, which a symbol writes apart from its neighbors. The
distance is in cells, between the center lines the middle of the pen follows.
The pen takes its own thickness out of it, so a pair whose gap is less than
the pen thickness merges on the screen.

```
$ ./font2c font0-ss.json
font0ss: 8 symbols with parts of their own closer than 16 cells:
  Т 4.5   Б 8.7   Г 9.7   П 12.6   « 12.7   » 12.7   " 13.7   й 15.5
  a part is moved in the editor; strokes within 3 cells of one another are one part
font0ss: 175 pairs of symbols closer than 16 cells between the lines of the pen, the closest 20:
  7ъ 5.5   7ь 6.1   7v 6.2   7n 6.3   7r 6.3   7п 6.3   7p 6.5   7р 6.5
  ...
  to move them 16 cells apart, in the file of the font:
    7 ("55"): spaceAfter 16 -> 41, 43 pairs
    Ч ("1063"): spaceBefore 8 -> 16, 30 pairs
    7 ("55"): spaceBefore 0 -> 5, 28 pairs
    F ("70"): spaceAfter 16 -> 33, 25 pairs
    Ф ("1060"): spaceAfter 24 -> 33, 17 pairs
    ...
    and 7 more
  -g 16 -x changes the file so, -i asks about each space; -t cells moves the pairs further apart;
  closer than 8 cells: 21 pairs, 12 cells: 66 pairs; -g cells lists the pairs closer than that, -g 0 turns the check off
```

The same distance is checked within a single symbol, between its parts that
do not touch. The dot over «i» is a separate part, and a pen thicker than the
gap between the dot and the letter merges them into one line.

```
font0ss: 8 symbols with parts of their own closer than 16 cells:
  Т 4.5   Б 8.7   Г 9.7   П 12.6   « 12.7   » 12.7   " 13.7   й 15.5
  a part is moved in the editor; strokes within 3 cells of one another are one part
```

Before the font was corrected, dots were on this list too: the dot over «i»
was 8.2 cells from the letter, the dots of «Ö» 3.2, and the two dots of «ö»
12 cells from each other. Now the dots of lowercase letters all sit at one
height, 22 cells above the lowercase band, the dots of capitals at the top of
the cell, and the two dots of one letter 24 cells apart. The first try put
them 18 cells apart: at a scale of 0.19 that is 3.1 to 3.4 pixels between
centers, which left a 2-pixel pen a gap of one pixel.

Strokes whose lines come within three cells of each other count as one part:
that is how places are drawn where one stroke must touch another. The
converter does not fix parts that are too close; move the part in the editor,
and the measures of the symbol change with it. The check does not see
crowding inside one part. The three stems of «m», «т», «ш» and «щ» stood 18 to
21 cells apart, those of «w» 23, against 30 to 34 for the two stems of «n» and
«и». A pen of 9 cells left gaps no wider than itself, and at small sizes the
letter filled in; only the screen shows this. These letters are now stretched
along the line, the first four by 1.4 and «w» by 1.2: the stems are 25 to 29
cells apart, and the widths are 73, 73, 81, 96 and 80 cells instead of 53, 53,
58, 69 and 67.

Along with the pairs, `font2c` suggests what to change in the font file so
that none remain: a pair is moved apart by the `spaceAfter` of its first
symbol or the `spaceBefore` of its second. The space that separates the most
pairs comes first, as large as the worst of them requires; then the same is
repeated for the pairs that are left. The number in parentheses is the code
point of the symbol, its key in `codePoints`.

Without options this is only a report: the font file stays as it is and the
tables are written as usual. The options:

| Option | What it does | Default |
| --- | --- | --- |
| `-g cells` | A pair closer than this counts as crowded; all such pairs and all suggestions are listed, as with `-x` and `-i`. `-g 0` turns the check off | the font's `symbolSpace`; the 20 closest pairs and the first eight suggestions |
| `-t cells` | How far apart the suggestions move a crowded pair, if further than `-g` | the same as `-g` |
| `-x` | Write the suggested spaces into the font file and convert the font with them | the file is not changed |
| `-i` | The same, but ask about each space: `[Y/n/q]` for yes, no, stop | |

```sh
./font2c -g 20 font0-ss.json          # all pairs closer than 20 cells, with suggestions
./font2c -i font0-ss.json             # ask about each space
./font2c -g 10 -t 16 -x font0-ss.json # move pairs closer than 10 cells to 16
```

`font2c` itself hints at values for these options. The default threshold
comes from the font, and the last line gives the number of pairs at
thresholds of one half and three quarters of `symbolSpace`: the pairs a pen
that thick would close up. For `font0-ss` with a 9-cell pen, `-g 10` is the
one to look at.

Only numbers change in the font file: the `spaceBefore` or `spaceAfter` of a
symbol and its `advance` (`spaceBefore + lineWidth + spaceAfter`). A field the
symbol did not have is added after its last one. The rest of the file stays
byte for byte the same. No backup copy is made.

The suggestions are computed over all pairs at once, with no knowledge of
which ones occur in real text: «7ъ» tops the list, yet nobody writes it. If
the worst pair of a symbol is not needed, a smaller space serves the pairs
that are. A space also pushes every neighbor away from the symbol and, in
joined writing, stretches the joint. So `-i` or editing by hand is often
better than `-x`. The check sees only distance, not how a pair reads: the
period next to the foot of «1» stood at the same 16 to 17 cells as letters
stand from each other, yet read as one line with it. Such cases are found by
eye or with a larger `-g`.

## Tables

A handwritten font is an ordinary `dgx_font_t` of type `DGX_FONT_HW`. A symbol
is looked up like the glyph of any font, with `dgx_font_glyph()`. Everything
the common glyph lacks is in the records of `dgx_hw_font.h`. They mirror the
file: the same data under the same names, in cells of the grid.

| In the file | In DGX |
| --- | --- |
| font fields except `codePoints` and `auxilarySegments` | `dgx_hw_font_t`, pointed to by `hw` in `dgx_font_t` |
| code points of the symbols | `glyph_ranges`, as in every font |
| measures of a symbol, `spaceBefore`, `spaceAfter` | `dgx_hw_symbol_t` in the font's `symbols` table, at the same index as the glyph; `dgx_hw_glyph_symbol()` returns it |
| number of elements in each of the four segments | the same record; the glyph's `count` is their total |
| elements: `type`, `points`, `length`, `pieces`, `pixels` | an array of `dgx_hw_element_t`; the elements of a symbol start at the glyph's `offset` from the font's `data`, and `dgx_hw_glyph_elements()` returns them |

Where the tables differ from the file:

- The elements of a symbol follow each other in writing order:
  `beginConnection`, `mainSegments`, `endConnection`, `postSegments`.
- `length` is stored in hundredths of a cell.
- Where the file has `null` (`upLeft` and `upRight` of a symbol with nothing
  above the lowercase band), the tables have `DGX_HW_NONE`.
- A symbol's own spaces are filled in at conversion: `space_before` is 0 when
  the file has no such field, and `space_after` is the font's `symbolSpace`.
  Only the file still tells a symbol's own space from the common one.
- The guide lines in `auxilarySegments` are not converted.

The common glyph fields are filled from the same measures, in cells of the
grid:

| Glyph field | Value |
| --- | --- |
| `width` | `width` |
| `height` | `bottom − top + 1` |
| `x_advance` | `advance` |
| `x_offset` | `spaceBefore + left − lineLeft` |
| `y_offset` | `top` |

In other words, the cursor of a line is on the base line, and a symbol puts
the start of its lowercase band `spaceBefore` cells to the right of the
cursor.

## Placing

A handwritten font is always proportional: each symbol takes its own width,
and there is no fixed width. `font2c` ignores the `widthType` field of older
files.

`dgx_hw_line_begin()` and `dgx_hw_line_place()` place the symbols of a line.
For each next code point, `dgx_hw_line_place()` returns the glyph and the
shift to add to the X of its points. Everything is in cells of the grid, and
the line starts at zero. These are the rules of the section
[“Placing symbols in a line”][hw-format-placing] of the format description
(in Russian), expressed in glyph fields.

`x_offset` and `x_advance` are enough for placing:

- the left edge of the symbol's drawing goes `x_offset` past the point the
  line has reached, and then the line advances by `x_advance`;
- the first symbol of a line is drawn right from the start of the line,
  without `x_offset`, and the line then advances by `x_advance − x_offset`.
  That equals `lineLeft − left + lineWidth + spaceAfter` of the format
  description.

`space_before` and `space_after` are needed only by the rule of the upper
band:

- the left edge of the symbol's upper part is the left edge of its drawing
  plus `upLeft − left`. It must not be left of `upX + spaceBefore`; otherwise
  the symbol moves right by the difference;
- the rule applies only when `upX` is set and the symbol has an upper part;
- after the symbol, `upX` becomes the right edge of its upper part plus 1 and
  `spaceAfter`, but never less than its previous value;
- a space, or a symbol missing from the font, clears `upX`.

Checked on `font0-ss` (commit af3e424 of hw-fonts):

| Line | Result |
| --- | --- |
| «Го» | «о» tucks under the bar of «Г»: the upper band rule does not apply |
| «ГЧ» | by the lowercase band «Ч» would stand at 17 and run into the bar; the rule moves it to 104 |
| «WWW» | the gap between the flourish and the next «W» stays `spaceAfter + spaceBefore` = 24 |

The whole of `font0-ss` takes about 17 KB.

## Drawing, writing and morphing

A handwritten font is drawn by its own functions from `dgx_hw_font.h`, not by
`dgx_font_draw()`: the letters join one another, and the size and the pen
thickness are chosen at drawing time. The common font functions draw nothing
with such a font, and the dot morph does not accept it.

```c
#include "dgx_hw_font.h"
#include "fonts/font0ss.h"

/* 0.3 pixels per cell gives a line 60 pixels high; a 3-pixel pen; joined */
dgx_hw_context_t hw = {.scr = scr, .font = &font0ss, .scale_x = 0.3f, .width = 3, .color = color, .joined = true};
/* the line starts on the base line */
dgx_hw_draw(&hw, 10, 80, "Привет, мир!");
```

How to choose the size, how to write text at the pace of a pen, how the
effort of writing is counted, and how to morph one text into another: see
[handwriting-en.md](handwriting-en.md).
