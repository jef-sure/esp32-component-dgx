# The script of tcl_flip_clock, on a CYD (ESP32-2432S028R): a flip clock. It draws on the display the program lends it
# as &screen and writes with the fonts it lends as &font_digits and &font_small. The time and the settings come from
# board_setup, the commands of jef-sure/board-setup; clock is a command of jef-sure/dgx-tcl-extra.

const DESIGN_W     320
const DESIGN_H     240
const DESIGN_WIDEN 8

const SLIT         2    ;# must be even
const FALL_MS      520
const BOUNCE_MS    160
const BOUNCE_DEG   9.0
const RUSH_FALL_MS 240
const IN_RUSH      2

const CARD_HOURS   0
const CARD_MINUTES 1

const FLAP_SHADE   0.65
const SHADOW       0.45
const BEHIND_SHADE 0.55

const LEVEL_INK    236
const LEVEL_TOP    78
const LEVEL_MIDDLE 60
const LEVEL_LOW    48
const LEVEL_BOTTOM 30

const CARD_W        148
const CARD_H        124
const CARD_RADIUS   10
const GAP           8
const CARDS_FRAME_Y 22

const DATE_Y        176
const DATE_H        30

const HINGE_W       3
const HINGE_H       10

const PIN_BOOT         0
const SETTINGS_HOLD_MS 2000 ;# BOOT held this long opens the settings page

const M_PI 3.14159265

struct layout {
    {card_w 0}
    {card_h 0}
    {card_y 0}
    {card_widen 0}
    {card_radius 0}
    {cards_frame_y 0}
    {gap 0}
    {date_y 0}
    {date_h 0}
    {hinge_w 0}
    {hinge_h 0}
}

set layout [layout]

struct flap_t {
    {start_time {}}
    {text_face ""}
    {text_back ""}
    {text_shown ""}
    {rush 0}
    {image ""}
}

# x is the place of the card in cards_frame, screen_x that of cards_frame on the screen when it holds this card;
# text_still is the text of the card that stands on the screen, "" while its flaps fall and before it is drawn
struct card_t {
    {x 0}
    {screen_x 0}
    {text_shown "00"}
    {text_still ""}
    {flaps {}}
}

set cards [list [card_t ] [card_t ]]
set cards_frame {} ;# one card with the room its flaps widen into; the cards are drawn in it in turn

proc elapsed_ms {now then} {
    return [uptime diff ms $now $then]
}

# @brief Calculate the angle of a flap based on its start time and the current time.
# @f flap_t structure containing the flap's start time and rush status.
# @now current time as a structure with sec and us fields.
# @return the angle of the flap in degrees: 0 .. 180; -1 if the flap has finished bouncing.
proc flap_angle {f now} {
    set since [elapsed_ms $now $f(start_time)]
    set fall $($f(rush) ? $RUSH_FALL_MS : $FALL_MS);
    if {$since < $fall} {
        set t $($since / $fall)
        return $(180.0 * $t * $t)
    }
    if {$f(rush) || $since >= $fall + $BOUNCE_MS} {
        return -1.0
    }
    expr {180.0 - $BOUNCE_DEG * sin($M_PI * ($since - $fall) / $BOUNCE_MS)}
}
# @return list of coordinates for the flip points of the flap inside frame
proc flap_points {card_index f_index now} {
    global layout cards
    set angle [flap_angle $cards($card_index.flaps.$f_index) $now]
    set rad  $($angle * $M_PI / 180.0)
    set half $($layout(card_h) / 2.0)
    set w $($layout(card_widen) * sin($rad))
    set fy $($layout(card_y) + $half - $half * cos($rad))
    set sy $($layout(card_y) + $half)
    set sl $cards($card_index.x)
    set sr $($cards($card_index.x) + $layout(card_w))
    if {$card_index == $CARD_HOURS} {
        set fl $($sl - $w)
        set fr $sr
    } else {
        set fl $cards($card_index.x)
        set fr $($sr + $w)
    }
    if {$angle < 90} {
        list $fl $fy $fr $fy $sr $sy $sl $sy
    } else {
        list $sl $sy $sr $sy $fr $fy $fl $fy
    }
}

proc rgb {r g b} {
    return $(($r << 16) | ($g << 8) | $b)
}

set background  [rgb 8 12 16]
set slit_color  [rgb 4 4 6]
set hinge_color [rgb 96 98 104]
set date_color  [rgb 170 172 178]

proc gray {level} {
    rgb $level $level $level
}

# @brief The gray of a level in the light, 0.0 .. 1.0, that falls on it.
proc lit_gray {level light} {
    gray $(int($level * $light + 0.5))
}

proc draw_slit {card_index} {
    global layout cards_frame slit_color hinge_color cards
    set x $cards($card_index.x)
    set y $($layout(card_y) + ($layout(card_h) - $SLIT) / 2)
    dgx rect $cards_frame $x $y $layout(card_w) $SLIT $slit_color -fill
    dgx rect $cards_frame $x $($y + ($SLIT - $layout(hinge_h)) / 2) $layout(hinge_w) $layout(hinge_h) $hinge_color -fill
    dgx rect $cards_frame $($x + $layout(card_w) - $layout(hinge_w)) $($y + ($SLIT - $layout(hinge_h)) / 2) $layout(hinge_w) $layout(hinge_h) $hinge_color -fill
}

# @req_text text of the top half; the bottom half shows the text of the card until the flap has fallen.
# @top_light, @bottom_light how bright the halves are, 0.0 .. 1.0: the flaps shade them.
proc draw_still_card {card_index {req_text "default"} {top_light 1.0} {bottom_light 1.0}} {
    global layout cards cards_frame background
    set half $($layout(card_h) / 2)
    set card_l $cards($card_index.x)
    dgx fill $cards_frame $background
    # each half is cut out of a whole rounded card: its corners at the slit are square
    dgx clip $cards_frame $card_l $layout(card_y) $layout(card_w) $half
    dgx rect $cards_frame $card_l $layout(card_y) $layout(card_w) $layout(card_h) [lit_gray $LEVEL_TOP $top_light] -fill -radius $layout(card_radius) \
        -soft -dither -linear [list $card_l $($layout(card_y) - 0.5) $card_l $($layout(card_y) + $half - 0.5) [lit_gray $LEVEL_MIDDLE $top_light]]
    dgx clip $cards_frame $card_l $($layout(card_y) + $half) $layout(card_w) $half
    dgx rect $cards_frame $card_l $layout(card_y) $layout(card_w) $layout(card_h) [lit_gray $LEVEL_LOW $bottom_light] -fill -radius $layout(card_radius) \
        -soft -dither -linear [list $card_l $($layout(card_y) - 0.5 + $half) $card_l $($layout(card_y) + $layout(card_h) - 0.5) [lit_gray $LEVEL_BOTTOM $bottom_light]]
    dgx unclip $cards_frame
    set text_bottom $cards($card_index.text_shown)
    if {$req_text eq "default"} {
        set text $text_bottom
    } else {
        set text $req_text
    }
    lassign [dgx text size $text -font &font_digits] width top height
    if {$text ne $text_bottom} {
        dgx clip $cards_frame $card_l $layout(card_y) $layout(card_w) $half
    }
    dgx text draw $cards_frame $($card_l + ($layout(card_w) - $width) / 2) $($layout(card_y) + ($layout(card_h) - $height) / 2 - $top) \
        $text -font &font_digits -color [lit_gray $LEVEL_INK $top_light]
    if {$text ne $text_bottom} {
        lassign [dgx text size $text_bottom -font &font_digits] bottom_width bottom_top bottom_height
        dgx clip $cards_frame $card_l $($layout(card_y) + $half) $layout(card_w) $half
        dgx text draw $cards_frame $($card_l + ($layout(card_w) - $bottom_width) / 2) \
            $($layout(card_y) + ($layout(card_h) - $bottom_height) / 2 - $bottom_top) $text_bottom -font &font_digits -color [lit_gray $LEVEL_INK $bottom_light]
        dgx unclip $cards_frame
    }
    draw_slit $card_index
}

set card_module [list 24 60]

# @brief Put a flap from face_time to the next number at the end of the queue of the card.
# @return the text on the back of the flap.
proc add_flap {card_index when face_time rush} {
    global cards card_module
    set module [lindex $card_module $card_index]
    set text_face [format "%02d" $face_time]
    set text_back [format "%02d" $(($face_time + 1) % $module)]
    lappend cards($card_index.flaps) [flap_t $when $text_face $text_back "" $rush]
    return $text_back
}

# the colors of the brightness in the image of a flap, filled for each flap anew
set flap_lut [dgx lut new {0 0 255 0xffffff} -rgb888]

# @light how bright the flap is, 0.0 .. 1.0.
proc draw_flying_flap {card_index flap_index now light} {
    global cards cards_frame layout flap_lut
    set flap $cards($card_index.flaps.$flap_index)
    set angle [flap_angle $flap $now]
    set half $($layout(card_h) / 2)
    if {$angle < 90} {
        set text $flap(text_face)
        set fill_color [gray $LEVEL_TOP]
        set gradient [list 0 -0.5 0 $($half - 0.5) [gray $LEVEL_MIDDLE]]
    } else {
        set text $flap(text_back)
        set fill_color [gray $LEVEL_LOW]
        set gradient [list 0 -0.5 0 $($half - 0.5) [gray $LEVEL_BOTTOM]]
    }
    if {$flap(image) eq ""} {
        set cards($card_index.flaps.$flap_index.image) [dgx vscreen new $layout(card_w) $half -bits 8]
    }
    if { $cards($card_index.flaps.$flap_index.text_shown) ne $text } {
        set cards($card_index.flaps.$flap_index.text_shown) $text
        dgx fill $cards($card_index.flaps.$flap_index.image) 0
        lassign [dgx text size $text -font &font_digits] width top height
        set text_base_y $(($layout(card_h) - $height) / 2 - $top - ($angle >= 90) * $half)
        # a whole card, of which the image holds a half: the corners at the slit are square. No -soft: the image has no
        # background to mix the corners with, and they would get a dark edge
        dgx rect $cards($card_index.flaps.$flap_index.image) 0 $($angle < 90 ? 0 : -$half) $layout(card_w) $layout(card_h) $fill_color \
            -fill -radius $layout(card_radius) -linear $gradient
        dgx text draw $cards($card_index.flaps.$flap_index.image) $(($layout(card_w) - $width) / 2) $text_base_y \
                $text -font &font_digits -color [gray $LEVEL_INK]
    }
    set points [flap_points $card_index $flap_index $now]
    dgx lut fill $flap_lut [list 0 0 255 [gray $(int($light * 255 + 0.5))]]
    if {$flap(rush)} {
        dgx quad $cards_frame $points $cards($card_index.flaps.$flap_index.image) \
            0 0 $layout(card_w) $half -lut $flap_lut -transparent -dither -soft
    } else {
        dgx quad $cards_frame $points $cards($card_index.flaps.$flap_index.image) \
            0 0 $layout(card_w) $half -lut $flap_lut -transparent -dither -soft -bilinear
    }
}

proc draw_card {card_index now} {
    global cards
    set card $cards($card_index)
    set flying [list]
    set num_flaps [llength $card(flaps)]
    set req_text "default"
    set top_light 1.0
    set bottom_light 1.0
    for {set f_index 0} {$f_index < $num_flaps} {incr f_index} {
        set et [elapsed_ms $now $card(flaps.$f_index.start_time)]
        if {$et < 0} {
            break
        }
        set angle [flap_angle $card(flaps.$f_index) $now]
        if {$angle < 0} {
            # the flap has fallen: its back is now the bottom half, and its image goes with it
            set cards($card_index.text_shown) $card(flaps.$f_index.text_back)
            set cards($card_index.flaps) [lreplace $cards($card_index.flaps) $f_index $f_index]
            set card(flaps) $cards($card_index.flaps)
            incr f_index -1
            incr num_flaps -1
            continue
        }
        if {[llength $flying] == 0} {
            # the first flap is the nearest to the bottom half, and casts its shadow on it
            set bottom_light $(1.0 - $SHADOW * sin($angle * $M_PI / 180.0))
        }
        # the last flap hides the top half from the light until it stands upright
        set top_light $($angle < 90.0 ? 1.0 - $BEHIND_SHADE * (1.0 - $angle / 90.0) : 1.0)
        set req_text $card(flaps.$f_index.text_back)
        if {$angle < 90} {
            set flying [linsert $flying 0 $f_index]
        } else {
            lappend flying $f_index
        }
    }
    draw_still_card $card_index $req_text $top_light $bottom_light
    for {set f_index 0} {$f_index < [llength $flying]} {incr f_index} {
        set fm_index [lindex $flying $f_index]
        set angle [flap_angle $card(flaps.$fm_index) $now]
        set light $(1.0 - $FLAP_SHADE * ($angle < 90.0 ? $angle / 90.0 : (180.0 - $angle) / 90.0))
        draw_flying_flap $card_index $fm_index $now $light
    }
}

# @brief Queue the flaps the cards need to come to the time, and draw the cards.
# @return 1 while there are flaps, 0 when the cards are at rest.
proc catch_up {} {
    global cards cards_frame layout
    set now [uptime]
    if {[board_setup has_time]} {
        # the time when a flap that starts now has fallen
        set tm [clock tm $(int(([clock milliseconds] + $FALL_MS) / 1000))]
        set req_text [list [format "%02d" $tm(hour)] [format "%02d" $tm(min)]]
    } else {
        set req_text {00 00} ;# no time yet: the cards stand still
    }
    set ret 0
    set rush_period $($RUSH_FALL_MS / $IN_RUSH)
    foreach card_index [list $CARD_HOURS $CARD_MINUTES] {
        set target [lindex $req_text $card_index]
        if {[llength $cards($card_index.flaps)] > 0} {
            set last_flap [lindex $cards($card_index.flaps) end]
            set start_catchup $last_flap(text_back)
        } else {
            set start_catchup $cards($card_index.text_shown)
        }
        if {$start_catchup ne $target} {
            # the new flaps start in the future, and get their times below
            for {set t $start_catchup} {$t ne $target} {} {
                set t [add_flap $card_index [uptime add $now $FALL_MS ms] $t 1]
            }
            set next $now
            set num_flaps [llength $cards($card_index.flaps)]
            for {set t 0} {$t < $num_flaps} {incr t} {
                set start_time $cards($card_index.flaps.$t.start_time)
                if {[elapsed_ms $now $start_time] >= 0} {
                    # already falls: only the next one waits for it
                    set next [uptime max $next [uptime add $start_time $rush_period ms]]
                } else {
                    set cards($card_index.flaps.$t.start_time) $next
                    set cards($card_index.flaps.$t.rush) $($t < $num_flaps - 1)
                    set next [uptime add $next $rush_period ms]
                }
            }
        }
        if {[llength $cards($card_index.flaps)] == 0 && $cards($card_index.text_still) eq $cards($card_index.text_shown)} {
            continue ;# the card stands, and is on the screen already
        }
        draw_card $card_index $now
        dgx vscreen copy $cards_frame &screen $cards($card_index.screen_x) $layout(cards_frame_y)
        if {[llength $cards($card_index.flaps)] > 0} {
            set cards($card_index.text_still) ""
            set ret 1
        } else {
            set cards($card_index.text_still) $cards($card_index.text_shown)
        }
    }
    return $ret
}

set weekdays {Sunday Monday Tuesday Wednesday Thursday Friday Saturday}
set months {January February March April May June July August September October November December}

proc clock_face_date {date} {
    global layout date_color background
    lassign [dgx text size $date -font &font_small] - top height
    lassign [dgx size &screen] width
    set y $($layout(date_y) + ($layout(date_h) - $height) / 2 - $top)
    dgx text draw &screen 0 $y $date -font &font_small -color $date_color -bg $background -field $width -align center
}

proc scale_screen {design k} {
    return $(( $design * $k + 8) / 16)
}

proc make_layout {width height} {
    global layout cards cards_frame
    set k $(( $width * 16 / $DESIGN_W < $height * 16 / $DESIGN_H) ? $width * 16 / $DESIGN_W : $height * 16 / $DESIGN_H);
    set top $(($height - [scale_screen $DESIGN_H $k]) / 2);
    set layout(card_w)  $([scale_screen $CARD_W $k])
    set layout(card_h)  $([scale_screen $CARD_H $k] & ~1) ;# even, for two equal halves
    set layout(card_widen)  $([scale_screen $DESIGN_WIDEN $k])
    set layout(card_radius)  $([scale_screen $CARD_RADIUS $k])
    set layout(cards_frame_y)  $($top + [scale_screen $CARDS_FRAME_Y $k])
    set layout(gap)     $([scale_screen $GAP $k])
    set layout(date_y)  $($top + [scale_screen $DATE_Y $k])
    set layout(date_h)  $([scale_screen $DATE_H $k])
    set layout(hinge_w) $([scale_screen $HINGE_W $k])
    set layout(hinge_h) $([scale_screen $HINGE_H $k])
    # the card of hours widens to the left only, that of minutes to the right only
    set left $(($width - 2 * $layout(card_w) - $layout(gap)) / 2)
    set cards($CARD_HOURS.x) $layout(card_widen)
    set cards($CARD_HOURS.screen_x) $($left - $layout(card_widen))
    set cards($CARD_MINUTES.x) 0
    set cards($CARD_MINUTES.screen_x) $($left + $layout(card_w) + $layout(gap))
    set cards_frame [dgx vscreen new $($layout(card_w) + $layout(card_widen)) $layout(card_h)]
}

proc clock_app {} {
    global weekdays months background
    gpio mode $PIN_BOOT pullup
    clock timezone [dict get [board_setup get] timezone]
    lassign [dgx size &screen] screen_width screen_height
    make_layout $screen_width  $screen_height
    dgx fill &screen $background
    clock_face_date "Waiting for the time"
    set shown_date ""
    set pressed_time ""
    while {1} {
        set now [uptime]
        if {[board_setup has_time]} {
            set tm [clock tm [clock seconds]]
            set date [format "%s, %d %s" [lindex $weekdays $tm(wday)] $tm(mday) [lindex $months $tm(mon)]]
            if {$date ne $shown_date} {
                clock_face_date $date
                set shown_date $date
            }
        }
        if {[gpio get $PIN_BOOT] == 0} {
            if {$pressed_time eq ""} {set pressed_time $now}
            if {[elapsed_ms $now $pressed_time] >= $SETTINGS_HOLD_MS} {
                board_setup settings ;# restarts into the settings page
            }
        } else {
            set pressed_time ""
        }
        if {[catch_up]} {
            after 1
        } else {
            after 100
        }
    }
}

clock_app
