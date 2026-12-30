// Controller button glyphs for NSMBW's in-text button icons.
// (Generated from projects/nsmbw/tools/nsmbw_button_glyphs.cpp.in by gen_button_glyphs.py -
// edit the template, not this file.)
//
// NSMBW draws button prompts ("Press (2) to Start", the (1)/(2) in menus and course messages) as
// characters of its picture font, mj2d00_PictureFont_32_RGBA8.brfnt (byte-identical in every EU
// language folder). Parsing its TGLP/CMAP blocks: two 256x256 GX_TF_RGB5A3 sheets, 7x7 cells of
// 32x32 texels at a 33-texel pitch (32 + 1 spacing, measured from the decoded sheet), glyph index
// = character - 0x20. Sheet 0 holds the Wii Remote icons:
//   '!' d-pad   '"' A   '#' B   '$' HOME   '%' +   '&' -   '\'' 1   '(' 2
//   ')' Nunchuk stick   '*' C   '+' Z   ',' '-' Remote (sideways / upright)
// Its Dolphin texture-pack name is tex1_256x256_7b53229a3b86fede_5, so aurora can identify it by
// that hash with or without a pack installed. Two layout textures carry standalone Wii icons too
// (the "2" on the "Hold the Wii Remote sideways" screen, and a d-pad); those are repainted whole.
// The speech bubble over the player that asks for a shake is repainted the same way: its remote
// frames (Im_remoconUpDown_03..07, fukidashiInfo.arc) become the Spin control's glyph and its hand
// frames (Im_remoconUpDownHand_03..07) are cleared, because the player presses a button and does
// not shake anything. The tilt frames (Im_remoconKatamuki*) stay: tilting is still its own input.
// Other screens may use more such textures - a Wii icon that stays unchanged under a controller
// set is one of those, found with texture dumps.
//
// Each Wii icon is repainted with the glyph of the physical control that currently produces that
// Wii button, in the current context (nsmbw_controls.cpp: in a course, 2 is "Jump"; in menus it is
// "Confirm", possibly on a different button):
//   Wii button <- action in the current context <- first bound pad control / key
//              -> <set>/<control>.png, embedded below.
// The set follows the last-used device (keyboard, or SDL_GetGamepadType of the pad), unless the
// F10 "Button icons" choice pins one ([controller] button_icons in Config.toml). Cells whose
// control has no glyph keep the game's own Wii icon; HOME, Nunchuk and Remote cells are left alone.
//
// Art: projects/nsmbw/assets/button_glyphs/, built from Kenney's CC0 "Input Prompts" by
// projects/nsmbw/tools/import_kenney_glyphs.py. The player's own packs (<user data>\glyphs\<folder>\,
// loaded by nsmbw_custom_glyphs.cpp) are styles after the built-in ones ("custom:<folder>"); a
// control a pack has no file for is drawn from the pack's base set.

#include "nsmbw_button_glyphs.h"
#include "nsmbw_controls.h"
#include "nsmbw_custom_glyphs.h"

#include "runtime_config.h"

#include <aurora/gfx.h>
#include <aurora/imgui.h>
#include <dolphin/pad.h>
#include <imgui.h>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_keyboard.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

namespace nsmbw_button_glyphs {
namespace {

enum class GlyphSet { Wii, Xbox, PlayStation, Switch, Keyboard };

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
constexpr unsigned char kXbox_back[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/xbox/back.png"
};
constexpr unsigned char kXbox_dpad[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/xbox/dpad.png"
};
constexpr unsigned char kXbox_east[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/xbox/east.png"
};
constexpr unsigned char kXbox_guide[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/xbox/guide.png"
};
constexpr unsigned char kXbox_left_shoulder[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/xbox/left_shoulder.png"
};
constexpr unsigned char kXbox_left_stick[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/xbox/left_stick.png"
};
constexpr unsigned char kXbox_left_trigger[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/xbox/left_trigger.png"
};
constexpr unsigned char kXbox_lstick[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/xbox/lstick.png"
};
constexpr unsigned char kXbox_north[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/xbox/north.png"
};
constexpr unsigned char kXbox_right_shoulder[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/xbox/right_shoulder.png"
};
constexpr unsigned char kXbox_right_stick[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/xbox/right_stick.png"
};
constexpr unsigned char kXbox_right_trigger[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/xbox/right_trigger.png"
};
constexpr unsigned char kXbox_rstick[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/xbox/rstick.png"
};
constexpr unsigned char kXbox_south[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/xbox/south.png"
};
constexpr unsigned char kXbox_start[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/xbox/start.png"
};
constexpr unsigned char kXbox_west[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/xbox/west.png"
};
constexpr unsigned char kPlayStation_back[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/playstation/back.png"
};
constexpr unsigned char kPlayStation_dpad[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/playstation/dpad.png"
};
constexpr unsigned char kPlayStation_east[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/playstation/east.png"
};
constexpr unsigned char kPlayStation_left_shoulder[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/playstation/left_shoulder.png"
};
constexpr unsigned char kPlayStation_left_stick[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/playstation/left_stick.png"
};
constexpr unsigned char kPlayStation_left_trigger[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/playstation/left_trigger.png"
};
constexpr unsigned char kPlayStation_lstick[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/playstation/lstick.png"
};
constexpr unsigned char kPlayStation_north[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/playstation/north.png"
};
constexpr unsigned char kPlayStation_right_shoulder[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/playstation/right_shoulder.png"
};
constexpr unsigned char kPlayStation_right_stick[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/playstation/right_stick.png"
};
constexpr unsigned char kPlayStation_right_trigger[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/playstation/right_trigger.png"
};
constexpr unsigned char kPlayStation_rstick[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/playstation/rstick.png"
};
constexpr unsigned char kPlayStation_south[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/playstation/south.png"
};
constexpr unsigned char kPlayStation_start[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/playstation/start.png"
};
constexpr unsigned char kPlayStation_west[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/playstation/west.png"
};
constexpr unsigned char kSwitch_back[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/switch/back.png"
};
constexpr unsigned char kSwitch_dpad[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/switch/dpad.png"
};
constexpr unsigned char kSwitch_east[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/switch/east.png"
};
constexpr unsigned char kSwitch_guide[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/switch/guide.png"
};
constexpr unsigned char kSwitch_left_shoulder[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/switch/left_shoulder.png"
};
constexpr unsigned char kSwitch_left_stick[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/switch/left_stick.png"
};
constexpr unsigned char kSwitch_left_trigger[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/switch/left_trigger.png"
};
constexpr unsigned char kSwitch_lstick[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/switch/lstick.png"
};
constexpr unsigned char kSwitch_north[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/switch/north.png"
};
constexpr unsigned char kSwitch_right_shoulder[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/switch/right_shoulder.png"
};
constexpr unsigned char kSwitch_right_stick[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/switch/right_stick.png"
};
constexpr unsigned char kSwitch_right_trigger[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/switch/right_trigger.png"
};
constexpr unsigned char kSwitch_rstick[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/switch/rstick.png"
};
constexpr unsigned char kSwitch_south[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/switch/south.png"
};
constexpr unsigned char kSwitch_start[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/switch/start.png"
};
constexpr unsigned char kSwitch_west[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/switch/west.png"
};
constexpr unsigned char kKeyboard_0[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/0.png"
};
constexpr unsigned char kKeyboard_1[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/1.png"
};
constexpr unsigned char kKeyboard_2[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/2.png"
};
constexpr unsigned char kKeyboard_3[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/3.png"
};
constexpr unsigned char kKeyboard_4[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/4.png"
};
constexpr unsigned char kKeyboard_5[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/5.png"
};
constexpr unsigned char kKeyboard_6[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/6.png"
};
constexpr unsigned char kKeyboard_7[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/7.png"
};
constexpr unsigned char kKeyboard_8[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/8.png"
};
constexpr unsigned char kKeyboard_9[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/9.png"
};
constexpr unsigned char kKeyboard_a[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/a.png"
};
constexpr unsigned char kKeyboard_alt[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/alt.png"
};
constexpr unsigned char kKeyboard_apostrophe[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/apostrophe.png"
};
constexpr unsigned char kKeyboard_arrows[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/arrows.png"
};
constexpr unsigned char kKeyboard_b[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/b.png"
};
constexpr unsigned char kKeyboard_backslash[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/backslash.png"
};
constexpr unsigned char kKeyboard_backspace[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/backspace.png"
};
constexpr unsigned char kKeyboard_c[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/c.png"
};
constexpr unsigned char kKeyboard_comma[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/comma.png"
};
constexpr unsigned char kKeyboard_ctrl[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/ctrl.png"
};
constexpr unsigned char kKeyboard_d[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/d.png"
};
constexpr unsigned char kKeyboard_delete[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/delete.png"
};
constexpr unsigned char kKeyboard_down[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/down.png"
};
constexpr unsigned char kKeyboard_e[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/e.png"
};
constexpr unsigned char kKeyboard_end[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/end.png"
};
constexpr unsigned char kKeyboard_enter[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/enter.png"
};
constexpr unsigned char kKeyboard_equals[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/equals.png"
};
constexpr unsigned char kKeyboard_escape[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/escape.png"
};
constexpr unsigned char kKeyboard_f[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/f.png"
};
constexpr unsigned char kKeyboard_g[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/g.png"
};
constexpr unsigned char kKeyboard_grave[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/grave.png"
};
constexpr unsigned char kKeyboard_h[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/h.png"
};
constexpr unsigned char kKeyboard_home[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/home.png"
};
constexpr unsigned char kKeyboard_i[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/i.png"
};
constexpr unsigned char kKeyboard_insert[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/insert.png"
};
constexpr unsigned char kKeyboard_j[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/j.png"
};
constexpr unsigned char kKeyboard_k[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/k.png"
};
constexpr unsigned char kKeyboard_l[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/l.png"
};
constexpr unsigned char kKeyboard_left[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/left.png"
};
constexpr unsigned char kKeyboard_left_bracket[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/left_bracket.png"
};
constexpr unsigned char kKeyboard_m[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/m.png"
};
constexpr unsigned char kKeyboard_minus[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/minus.png"
};
constexpr unsigned char kKeyboard_n[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/n.png"
};
constexpr unsigned char kKeyboard_o[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/o.png"
};
constexpr unsigned char kKeyboard_p[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/p.png"
};
constexpr unsigned char kKeyboard_page_down[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/page_down.png"
};
constexpr unsigned char kKeyboard_page_up[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/page_up.png"
};
constexpr unsigned char kKeyboard_period[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/period.png"
};
constexpr unsigned char kKeyboard_q[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/q.png"
};
constexpr unsigned char kKeyboard_r[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/r.png"
};
constexpr unsigned char kKeyboard_right[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/right.png"
};
constexpr unsigned char kKeyboard_right_bracket[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/right_bracket.png"
};
constexpr unsigned char kKeyboard_s[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/s.png"
};
constexpr unsigned char kKeyboard_semicolon[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/semicolon.png"
};
constexpr unsigned char kKeyboard_shift[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/shift.png"
};
constexpr unsigned char kKeyboard_slash[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/slash.png"
};
constexpr unsigned char kKeyboard_space[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/space.png"
};
constexpr unsigned char kKeyboard_t[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/t.png"
};
constexpr unsigned char kKeyboard_tab[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/tab.png"
};
constexpr unsigned char kKeyboard_u[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/u.png"
};
constexpr unsigned char kKeyboard_up[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/up.png"
};
constexpr unsigned char kKeyboard_v[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/v.png"
};
constexpr unsigned char kKeyboard_w[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/w.png"
};
constexpr unsigned char kKeyboard_x[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/x.png"
};
constexpr unsigned char kKeyboard_y[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/y.png"
};
constexpr unsigned char kKeyboard_z[] = {
#embed "../../../projects/nsmbw/assets/button_glyphs/keyboard/z.png"
};
#pragma clang diagnostic pop

struct Glyph {
    GlyphSet set;
    const char* control;
    const unsigned char* png;
    size_t size;
};

constexpr Glyph kGlyphs[] = {
    {GlyphSet::Xbox, "back", kXbox_back, sizeof(kXbox_back)},
    {GlyphSet::Xbox, "dpad", kXbox_dpad, sizeof(kXbox_dpad)},
    {GlyphSet::Xbox, "east", kXbox_east, sizeof(kXbox_east)},
    {GlyphSet::Xbox, "guide", kXbox_guide, sizeof(kXbox_guide)},
    {GlyphSet::Xbox, "left_shoulder", kXbox_left_shoulder, sizeof(kXbox_left_shoulder)},
    {GlyphSet::Xbox, "left_stick", kXbox_left_stick, sizeof(kXbox_left_stick)},
    {GlyphSet::Xbox, "left_trigger", kXbox_left_trigger, sizeof(kXbox_left_trigger)},
    {GlyphSet::Xbox, "lstick", kXbox_lstick, sizeof(kXbox_lstick)},
    {GlyphSet::Xbox, "north", kXbox_north, sizeof(kXbox_north)},
    {GlyphSet::Xbox, "right_shoulder", kXbox_right_shoulder, sizeof(kXbox_right_shoulder)},
    {GlyphSet::Xbox, "right_stick", kXbox_right_stick, sizeof(kXbox_right_stick)},
    {GlyphSet::Xbox, "right_trigger", kXbox_right_trigger, sizeof(kXbox_right_trigger)},
    {GlyphSet::Xbox, "rstick", kXbox_rstick, sizeof(kXbox_rstick)},
    {GlyphSet::Xbox, "south", kXbox_south, sizeof(kXbox_south)},
    {GlyphSet::Xbox, "start", kXbox_start, sizeof(kXbox_start)},
    {GlyphSet::Xbox, "west", kXbox_west, sizeof(kXbox_west)},
    {GlyphSet::PlayStation, "back", kPlayStation_back, sizeof(kPlayStation_back)},
    {GlyphSet::PlayStation, "dpad", kPlayStation_dpad, sizeof(kPlayStation_dpad)},
    {GlyphSet::PlayStation, "east", kPlayStation_east, sizeof(kPlayStation_east)},
    {GlyphSet::PlayStation, "left_shoulder", kPlayStation_left_shoulder, sizeof(kPlayStation_left_shoulder)},
    {GlyphSet::PlayStation, "left_stick", kPlayStation_left_stick, sizeof(kPlayStation_left_stick)},
    {GlyphSet::PlayStation, "left_trigger", kPlayStation_left_trigger, sizeof(kPlayStation_left_trigger)},
    {GlyphSet::PlayStation, "lstick", kPlayStation_lstick, sizeof(kPlayStation_lstick)},
    {GlyphSet::PlayStation, "north", kPlayStation_north, sizeof(kPlayStation_north)},
    {GlyphSet::PlayStation, "right_shoulder", kPlayStation_right_shoulder, sizeof(kPlayStation_right_shoulder)},
    {GlyphSet::PlayStation, "right_stick", kPlayStation_right_stick, sizeof(kPlayStation_right_stick)},
    {GlyphSet::PlayStation, "right_trigger", kPlayStation_right_trigger, sizeof(kPlayStation_right_trigger)},
    {GlyphSet::PlayStation, "rstick", kPlayStation_rstick, sizeof(kPlayStation_rstick)},
    {GlyphSet::PlayStation, "south", kPlayStation_south, sizeof(kPlayStation_south)},
    {GlyphSet::PlayStation, "start", kPlayStation_start, sizeof(kPlayStation_start)},
    {GlyphSet::PlayStation, "west", kPlayStation_west, sizeof(kPlayStation_west)},
    {GlyphSet::Switch, "back", kSwitch_back, sizeof(kSwitch_back)},
    {GlyphSet::Switch, "dpad", kSwitch_dpad, sizeof(kSwitch_dpad)},
    {GlyphSet::Switch, "east", kSwitch_east, sizeof(kSwitch_east)},
    {GlyphSet::Switch, "guide", kSwitch_guide, sizeof(kSwitch_guide)},
    {GlyphSet::Switch, "left_shoulder", kSwitch_left_shoulder, sizeof(kSwitch_left_shoulder)},
    {GlyphSet::Switch, "left_stick", kSwitch_left_stick, sizeof(kSwitch_left_stick)},
    {GlyphSet::Switch, "left_trigger", kSwitch_left_trigger, sizeof(kSwitch_left_trigger)},
    {GlyphSet::Switch, "lstick", kSwitch_lstick, sizeof(kSwitch_lstick)},
    {GlyphSet::Switch, "north", kSwitch_north, sizeof(kSwitch_north)},
    {GlyphSet::Switch, "right_shoulder", kSwitch_right_shoulder, sizeof(kSwitch_right_shoulder)},
    {GlyphSet::Switch, "right_stick", kSwitch_right_stick, sizeof(kSwitch_right_stick)},
    {GlyphSet::Switch, "right_trigger", kSwitch_right_trigger, sizeof(kSwitch_right_trigger)},
    {GlyphSet::Switch, "rstick", kSwitch_rstick, sizeof(kSwitch_rstick)},
    {GlyphSet::Switch, "south", kSwitch_south, sizeof(kSwitch_south)},
    {GlyphSet::Switch, "start", kSwitch_start, sizeof(kSwitch_start)},
    {GlyphSet::Switch, "west", kSwitch_west, sizeof(kSwitch_west)},
    {GlyphSet::Keyboard, "0", kKeyboard_0, sizeof(kKeyboard_0)},
    {GlyphSet::Keyboard, "1", kKeyboard_1, sizeof(kKeyboard_1)},
    {GlyphSet::Keyboard, "2", kKeyboard_2, sizeof(kKeyboard_2)},
    {GlyphSet::Keyboard, "3", kKeyboard_3, sizeof(kKeyboard_3)},
    {GlyphSet::Keyboard, "4", kKeyboard_4, sizeof(kKeyboard_4)},
    {GlyphSet::Keyboard, "5", kKeyboard_5, sizeof(kKeyboard_5)},
    {GlyphSet::Keyboard, "6", kKeyboard_6, sizeof(kKeyboard_6)},
    {GlyphSet::Keyboard, "7", kKeyboard_7, sizeof(kKeyboard_7)},
    {GlyphSet::Keyboard, "8", kKeyboard_8, sizeof(kKeyboard_8)},
    {GlyphSet::Keyboard, "9", kKeyboard_9, sizeof(kKeyboard_9)},
    {GlyphSet::Keyboard, "a", kKeyboard_a, sizeof(kKeyboard_a)},
    {GlyphSet::Keyboard, "alt", kKeyboard_alt, sizeof(kKeyboard_alt)},
    {GlyphSet::Keyboard, "apostrophe", kKeyboard_apostrophe, sizeof(kKeyboard_apostrophe)},
    {GlyphSet::Keyboard, "arrows", kKeyboard_arrows, sizeof(kKeyboard_arrows)},
    {GlyphSet::Keyboard, "b", kKeyboard_b, sizeof(kKeyboard_b)},
    {GlyphSet::Keyboard, "backslash", kKeyboard_backslash, sizeof(kKeyboard_backslash)},
    {GlyphSet::Keyboard, "backspace", kKeyboard_backspace, sizeof(kKeyboard_backspace)},
    {GlyphSet::Keyboard, "c", kKeyboard_c, sizeof(kKeyboard_c)},
    {GlyphSet::Keyboard, "comma", kKeyboard_comma, sizeof(kKeyboard_comma)},
    {GlyphSet::Keyboard, "ctrl", kKeyboard_ctrl, sizeof(kKeyboard_ctrl)},
    {GlyphSet::Keyboard, "d", kKeyboard_d, sizeof(kKeyboard_d)},
    {GlyphSet::Keyboard, "delete", kKeyboard_delete, sizeof(kKeyboard_delete)},
    {GlyphSet::Keyboard, "down", kKeyboard_down, sizeof(kKeyboard_down)},
    {GlyphSet::Keyboard, "e", kKeyboard_e, sizeof(kKeyboard_e)},
    {GlyphSet::Keyboard, "end", kKeyboard_end, sizeof(kKeyboard_end)},
    {GlyphSet::Keyboard, "enter", kKeyboard_enter, sizeof(kKeyboard_enter)},
    {GlyphSet::Keyboard, "equals", kKeyboard_equals, sizeof(kKeyboard_equals)},
    {GlyphSet::Keyboard, "escape", kKeyboard_escape, sizeof(kKeyboard_escape)},
    {GlyphSet::Keyboard, "f", kKeyboard_f, sizeof(kKeyboard_f)},
    {GlyphSet::Keyboard, "g", kKeyboard_g, sizeof(kKeyboard_g)},
    {GlyphSet::Keyboard, "grave", kKeyboard_grave, sizeof(kKeyboard_grave)},
    {GlyphSet::Keyboard, "h", kKeyboard_h, sizeof(kKeyboard_h)},
    {GlyphSet::Keyboard, "home", kKeyboard_home, sizeof(kKeyboard_home)},
    {GlyphSet::Keyboard, "i", kKeyboard_i, sizeof(kKeyboard_i)},
    {GlyphSet::Keyboard, "insert", kKeyboard_insert, sizeof(kKeyboard_insert)},
    {GlyphSet::Keyboard, "j", kKeyboard_j, sizeof(kKeyboard_j)},
    {GlyphSet::Keyboard, "k", kKeyboard_k, sizeof(kKeyboard_k)},
    {GlyphSet::Keyboard, "l", kKeyboard_l, sizeof(kKeyboard_l)},
    {GlyphSet::Keyboard, "left", kKeyboard_left, sizeof(kKeyboard_left)},
    {GlyphSet::Keyboard, "left_bracket", kKeyboard_left_bracket, sizeof(kKeyboard_left_bracket)},
    {GlyphSet::Keyboard, "m", kKeyboard_m, sizeof(kKeyboard_m)},
    {GlyphSet::Keyboard, "minus", kKeyboard_minus, sizeof(kKeyboard_minus)},
    {GlyphSet::Keyboard, "n", kKeyboard_n, sizeof(kKeyboard_n)},
    {GlyphSet::Keyboard, "o", kKeyboard_o, sizeof(kKeyboard_o)},
    {GlyphSet::Keyboard, "p", kKeyboard_p, sizeof(kKeyboard_p)},
    {GlyphSet::Keyboard, "page_down", kKeyboard_page_down, sizeof(kKeyboard_page_down)},
    {GlyphSet::Keyboard, "page_up", kKeyboard_page_up, sizeof(kKeyboard_page_up)},
    {GlyphSet::Keyboard, "period", kKeyboard_period, sizeof(kKeyboard_period)},
    {GlyphSet::Keyboard, "q", kKeyboard_q, sizeof(kKeyboard_q)},
    {GlyphSet::Keyboard, "r", kKeyboard_r, sizeof(kKeyboard_r)},
    {GlyphSet::Keyboard, "right", kKeyboard_right, sizeof(kKeyboard_right)},
    {GlyphSet::Keyboard, "right_bracket", kKeyboard_right_bracket, sizeof(kKeyboard_right_bracket)},
    {GlyphSet::Keyboard, "s", kKeyboard_s, sizeof(kKeyboard_s)},
    {GlyphSet::Keyboard, "semicolon", kKeyboard_semicolon, sizeof(kKeyboard_semicolon)},
    {GlyphSet::Keyboard, "shift", kKeyboard_shift, sizeof(kKeyboard_shift)},
    {GlyphSet::Keyboard, "slash", kKeyboard_slash, sizeof(kKeyboard_slash)},
    {GlyphSet::Keyboard, "space", kKeyboard_space, sizeof(kKeyboard_space)},
    {GlyphSet::Keyboard, "t", kKeyboard_t, sizeof(kKeyboard_t)},
    {GlyphSet::Keyboard, "tab", kKeyboard_tab, sizeof(kKeyboard_tab)},
    {GlyphSet::Keyboard, "u", kKeyboard_u, sizeof(kKeyboard_u)},
    {GlyphSet::Keyboard, "up", kKeyboard_up, sizeof(kKeyboard_up)},
    {GlyphSet::Keyboard, "v", kKeyboard_v, sizeof(kKeyboard_v)},
    {GlyphSet::Keyboard, "w", kKeyboard_w, sizeof(kKeyboard_w)},
    {GlyphSet::Keyboard, "x", kKeyboard_x, sizeof(kKeyboard_x)},
    {GlyphSet::Keyboard, "y", kKeyboard_y, sizeof(kKeyboard_y)},
    {GlyphSet::Keyboard, "z", kKeyboard_z, sizeof(kKeyboard_z)},
};

// Textures carrying Wii button art, by their Dolphin texture-pack identity.
constexpr uint32_t kFormatIA4 = 2, kFormatIA8 = 3, kFormatRGB5A3 = 5;
struct IconTexture {
    uint64_t hash;
    uint16_t width, height;
    uint32_t format = kFormatRGB5A3;
};
constexpr IconTexture kPictureFont{0x7b53229a3b86fedeULL, 256, 256};
// Identified from the HD pack's SMN/Buttons (Wii art) and its ~PSX Buttons variant, which replaces
// exactly these two with a cross and a d-pad.
constexpr IconTexture kLayoutTwo{0x332ba0ec293b70b9ULL, 40, 40};
constexpr IconTexture kLayoutDpad{0x6de12cfa944308b1ULL, 48, 48};
// Hashes computed from the disc's TPLs (XXH64 of the image data); the same computation reproduces
// kLayoutTwo above. Each hash occurs only in fukidashiInfo.arc, so no other screen changes.
constexpr IconTexture kShakeRemote[] = {
    {0x3edb18d2f47757e9ULL, 80, 76, kFormatRGB5A3}, {0x883aed9090f43f18ULL, 80, 76, kFormatIA8},
    {0xf98657f11e1c5d9aULL, 80, 76, kFormatIA8},    {0xedd473bf0fe2bbecULL, 80, 76, kFormatRGB5A3},
    {0x6e7470051066322bULL, 80, 76, kFormatIA8},
};
constexpr IconTexture kShakeHand[] = {
    {0xb25c08e508f71250ULL, 80, 76, kFormatIA8}, {0xf41dcd9ad2c86c52ULL, 80, 76, kFormatIA8},
    {0x690096098e5962abULL, 80, 76, kFormatIA8}, {0xd6d0f76df3e4b69dULL, 80, 76, kFormatIA8},
    {0x1d29e20fe76536a2ULL, 80, 76, kFormatIA8},
};
// The bubble's little triangle (im_arrow_01). Cleared: the layout's animation hops the icon up and
// down, and at the glyph's size that overlapped it. The tilt bubbles share this texture, so they
// lose it too while a glyph set is active. Hashed over 3072 bytes: IA4 tiles are 8x4, so 60x45 is
// stored padded to 64x48.
constexpr IconTexture kBubbleArrow{0x40610bebbdfa20d9ULL, 60, 45, kFormatIA4};
constexpr const IconTexture* kIconTextures[] = {
    &kBubbleArrow,    &kPictureFont,    &kLayoutTwo,      &kLayoutDpad,   &kShakeRemote[0], &kShakeRemote[1],
    &kShakeRemote[2], &kShakeRemote[3], &kShakeRemote[4], &kShakeHand[0],  &kShakeHand[1],
    &kShakeHand[2],   &kShakeHand[3],   &kShakeHand[4],
};

// WPAD bits (NSMBW-Decomp WPAD.h). The d-pad icon follows screen-up, which is WPAD RIGHT on the
// sideways remote.
constexpr uint32_t kWpadRight = 1u << 1, kWpadPlus = 1u << 4, kWpad2 = 1u << 8, kWpad1 = 1u << 9;
constexpr uint32_t kWpadB = 1u << 10, kWpadA = 1u << 11, kWpadMinus = 1u << 12;
// Not a Wii button: the "spin" action's bit in nsmbw_controls.cpp (kHostShake).
constexpr uint32_t kSpin = 1u << 31;

struct IconCell {
    const IconTexture* texture;
    uint16_t x, y, width, height;
    uint32_t wpad; // the Wii button this icon shows
    bool clearOnly = false; // erase the art instead of drawing the glyph
};

// A picture-font character's cell: 32x32 at a 33-texel pitch, 7 per row, index = ch - 0x20.
constexpr IconCell FontCell(char ch, uint32_t wpad) {
    const int index = ch - 0x20;
    return {&kPictureFont, static_cast<uint16_t>(index % 7 * 33), static_cast<uint16_t>(index / 7 * 33), 32, 32, wpad};
}

constexpr IconCell kCells[] = {
    FontCell('!', kWpadRight),
    FontCell('"', kWpadA),
    FontCell('#', kWpadB),
    FontCell('%', kWpadPlus),
    FontCell('&', kWpadMinus),
    FontCell('\'', kWpad1),
    FontCell('(', kWpad2),
    {&kLayoutTwo, 0, 0, 40, 40, kWpad2},
    {&kLayoutDpad, 0, 0, 48, 48, kWpadRight},
    {&kBubbleArrow, 0, 0, 60, 45, kSpin, true},
    // Clear the whole frame, then draw at 36x36: at the full 76 px the glyph was much bigger than
    // the remote it replaces (developer, 2026-11-05). Bottom-aligned, closest to the player now that the arrow is gone.
    {&kShakeRemote[0], 0, 0, 80, 76, kSpin, true},
    {&kShakeRemote[0], 22, 40, 36, 36, kSpin},
    {&kShakeRemote[1], 0, 0, 80, 76, kSpin, true},
    {&kShakeRemote[1], 22, 40, 36, 36, kSpin},
    {&kShakeRemote[2], 0, 0, 80, 76, kSpin, true},
    {&kShakeRemote[2], 22, 40, 36, 36, kSpin},
    {&kShakeRemote[3], 0, 0, 80, 76, kSpin, true},
    {&kShakeRemote[3], 22, 40, 36, 36, kSpin},
    {&kShakeRemote[4], 0, 0, 80, 76, kSpin, true},
    {&kShakeRemote[4], 22, 40, 36, 36, kSpin},
    {&kShakeHand[0], 0, 0, 80, 76, kSpin, true},
    {&kShakeHand[1], 0, 0, 80, 76, kSpin, true},
    {&kShakeHand[2], 0, 0, 80, 76, kSpin, true},
    {&kShakeHand[3], 0, 0, 80, 76, kSpin, true},
    {&kShakeHand[4], 0, 0, 80, 76, kSpin, true},
};

// A style the icons can be drawn in: the Wii art (index 0), the four built-in sets (1-4, the
// enum's order), then each player pack from nsmbw_custom_glyphs, in folder order.
struct Style {
    std::string config; // [controller] button_icons: "xbox", "custom:<folder>"
    std::string label;
    GlyphSet base;      // the built-in set; for a pack, the one that fills in its missing files
    const nsmbw_custom_glyphs::Pack* pack = nullptr;
    std::vector<Glyph> glyphs; // a pack's own icons; never resized after setup (TextureFor keys by address)
};
constexpr int kStyleWii = 0, kStyleXbox = 1, kStyleKeyboard = 4;
std::vector<Style> g_styles;

int g_lastDevice = kStyleWii; // what "Auto" shows
int g_pinned = -1;            // NSMBW_GLYPH_TEST
bool g_initialized = false;
std::string g_appliedSignature;
bool g_log = false;
int g_choice = 0; // 0 = Auto, else style g_choice - 1

const char* BuiltinName(GlyphSet set) {
    switch (set) {
    case GlyphSet::Xbox: return "xbox";
    case GlyphSet::PlayStation: return "playstation";
    case GlyphSet::Switch: return "switch";
    case GlyphSet::Keyboard: return "keyboard";
    default: return "wii";
    }
}

bool IsWii(int style) { return g_styles[style].base == GlyphSet::Wii; }
bool IsKeyboard(int style) { return g_styles[style].base == GlyphSet::Keyboard; }
bool IsPad(int style) { return !IsWii(style) && !IsKeyboard(style); }

// Every control name a built-in set has, plus the mouse buttons (the options menu asks for those).
bool KnownControl(const std::string& control) {
    if (control.rfind("mouse_", 0) == 0) return true;
    for (const auto& glyph : kGlyphs) {
        if (control == glyph.control) return true;
    }
    return false;
}

void BuildStyles() {
    static constexpr std::pair<GlyphSet, const char*> kBuiltins[] = {
        {GlyphSet::Wii, "Wii Remote (original)"}, {GlyphSet::Xbox, "Xbox"},
        {GlyphSet::PlayStation, "PlayStation"},   {GlyphSet::Switch, "Nintendo Switch"},
        {GlyphSet::Keyboard, "Keyboard"},
    };
    for (const auto& [set, label] : kBuiltins) g_styles.push_back(Style{BuiltinName(set), label, set});
    for (const auto& pack : nsmbw_custom_glyphs::Packs()) {
        Style style{"custom:" + pack.folder, pack.name, GlyphSet::Xbox, &pack};
        for (GlyphSet set : {GlyphSet::Xbox, GlyphSet::PlayStation, GlyphSet::Switch, GlyphSet::Keyboard}) {
            if (pack.base == BuiltinName(set)) style.base = set;
        }
        style.glyphs.reserve(pack.files.size());
        for (const auto& file : pack.files) {
            style.glyphs.push_back(Glyph{style.base, file.control.c_str(), file.png.data(), file.png.size()});
            if (!KnownControl(file.control)) {
                std::fprintf(stderr, "[glyphs] %s/%s.png: not a control name the game asks for, unused\n",
                             pack.folder.c_str(), file.control.c_str());
            }
        }
        g_styles.push_back(std::move(style)); // moving the vector keeps its elements' addresses
    }
}

int StyleFromConfig(const std::string& config) {
    for (int i = 0; i < static_cast<int>(g_styles.size()); ++i) {
        if (g_styles[i].config == config) return i;
    }
    return -1;
}

bool ContainsNoCase(const char* haystack, const std::string& lowerNeedle) {
    if (haystack == nullptr) return false;
    std::string lower(haystack);
    for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return lower.find(lowerNeedle) != std::string::npos;
}

// The style "Auto" uses for a pad: the first pack that names its type or part of its name, else
// the built-in set for its type.
int StyleForGamepad(SDL_GamepadType type, const char* name) {
    for (int i = kStyleKeyboard + 1; i < static_cast<int>(g_styles.size()); ++i) {
        const auto* pack = g_styles[i].pack;
        if (!IsPad(i)) continue;
        for (SDL_GamepadType t : pack->forTypes) {
            if (t == type) return i;
        }
        for (const auto& part : pack->forNames) {
            if (ContainsNoCase(name, part)) return i;
        }
    }
    switch (type) {
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5:
        return static_cast<int>(GlyphSet::PlayStation);
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        return static_cast<int>(GlyphSet::Switch);
    case SDL_GAMEPAD_TYPE_GAMECUBE:
        return kStyleWii; // no built-in GameCube set; a pack with "for = gamecube" covers it
    default:
        return kStyleXbox; // Xbox, and generic "standard" pads, which use Xbox labels
    }
}

int StyleForGamepadId(SDL_JoystickID id) { return StyleForGamepad(SDL_GetGamepadTypeForID(id), SDL_GetGamepadNameForID(id)); }

// The keyboard's style under "Auto": a pack with "for = keyboard", else the built-in one.
int KeyboardStyle() {
    for (int i = kStyleKeyboard + 1; i < static_cast<int>(g_styles.size()); ++i) {
        if (IsKeyboard(i) && g_styles[i].pack->forKeyboard) return i;
    }
    return kStyleKeyboard;
}

// The style's own icon for the control, else its base set's. A pack can hold one file.
const Glyph* FindGlyph(int style, const std::string& control) {
    if (control.empty() || style < 0) return nullptr;
    const Style& s = g_styles[style];
    for (const auto& glyph : s.glyphs) {
        if (control == glyph.control) return &glyph;
    }
    for (const auto& glyph : kGlyphs) {
        if (glyph.set == s.base && control == glyph.control) return &glyph;
    }
    return nullptr;
}

// Before any input: the pad on port 0 if there is one, else the keyboard.
int DefaultDevice() {
    const s32 index = PADGetIndexForPort(0);
    if (index < 0) return KeyboardStyle();
    SDL_Gamepad* gamepad = PADGetSDLGamepadForIndex(static_cast<u32>(index));
    return gamepad != nullptr ? StyleForGamepad(SDL_GetGamepadType(gamepad), SDL_GetGamepadName(gamepad)) : KeyboardStyle();
}

void NoteSdlEvent(const SDL_Event& event) {
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
        // F-keys drive the overlay (F10), not the game; don't let opening it flip the icons.
        if (!event.key.repeat && !(event.key.scancode >= SDL_SCANCODE_F1 && event.key.scancode <= SDL_SCANCODE_F12)) {
            g_lastDevice = KeyboardStyle();
        }
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        g_lastDevice = StyleForGamepadId(event.gbutton.which);
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        // Past resting drift only: about half tilt / half pull.
        if (event.gaxis.value > 16000 || event.gaxis.value < -16000) {
            g_lastDevice = StyleForGamepadId(event.gaxis.which);
        }
        break;
    default:
        break;
    }
}

int ActiveStyle() {
    if (g_pinned >= 0) return g_pinned;
    if (g_choice == 0) return g_lastDevice;
    return g_choice - 1;
}

// Textures of the active Dolphin pack that are not in kIconTextures (nsmbw_custom_glyphs.h): what to
// take back when the style changes.
std::vector<const nsmbw_custom_glyphs::Texture*> g_appliedPackTextures;

bool SameTexture(const IconTexture& icon, const nsmbw_custom_glyphs::Texture& texture) {
    return icon.hash == texture.hash && icon.width == texture.width && icon.height == texture.height &&
           icon.format == texture.format;
}

// A Dolphin pack's pictures replace whole textures. Except the picture font: that sheet also holds
// the map icons (castle, mushroom house, ...), and taking all of it would undo an HD pack's
// versions of those, so only its button characters are copied ('$' is HOME).
std::vector<AuroraTexturePatch> PackTexturePatches(const nsmbw_custom_glyphs::Texture& texture) {
    constexpr uint32_t kWhole = 65536;
    const auto patch = [&](uint16_t x, uint16_t y, uint16_t width, uint16_t height) {
        return AuroraTexturePatch{
            .x = x, .y = y, .width = width, .height = height, .png = texture.png.data(), .pngSize = texture.png.size(),
            .srcX = x * kWhole / texture.width, .srcY = y * kWhole / texture.height,
            .srcWidth = width * kWhole / texture.width, .srcHeight = height * kWhole / texture.height,
        };
    };
    if (!SameTexture(kPictureFont, texture)) return {patch(0, 0, texture.width, texture.height)};
    std::vector<AuroraTexturePatch> cells;
    for (char ch = '!'; ch <= '('; ++ch) {
        const IconCell cell = FontCell(ch, 0);
        cells.push_back(patch(cell.x, cell.y, cell.width, cell.height));
    }
    return cells;
}

// Rebuilds the patch list and hands it to aurora only when the resulting icons would change;
// each hand-off flushes every resolved texture, so it must not happen per frame.
void ApplyIfChanged() {
    const int style = ActiveStyle();
    std::vector<AuroraTexturePatch> patches[std::size(kIconTextures)];
    std::string signature = g_styles[style].config;
    size_t total = 0;
    const auto* pack = g_styles[style].pack;
    const bool dolphinPack = pack != nullptr && !pack->textures.empty();
    if (!IsWii(style) && !dolphinPack) {
        signature += '@';
        signature += nsmbw_controls::ContextName(nsmbw_controls::CurrentContext());
        for (const auto& cell : kCells) {
            const std::string control = IsKeyboard(style) ? nsmbw_controls::KeyGlyphFor(cell.wpad)
                                                          : nsmbw_controls::GamepadGlyphFor(cell.wpad);
            const Glyph* glyph = FindGlyph(style, control);
            signature += ':';
            signature += glyph != nullptr ? control : "-";
            if (glyph == nullptr) continue; // keep the game's Wii icon
            for (size_t t = 0; t < std::size(kIconTextures); ++t) {
                if (kIconTextures[t] != cell.texture) continue;
                patches[t].push_back(AuroraTexturePatch{
                    .x = cell.x,
                    .y = cell.y,
                    .width = cell.width,
                    .height = cell.height,
                    .png = cell.clearOnly ? nullptr : glyph->png,
                    .pngSize = cell.clearOnly ? 0 : glyph->size,
                });
                ++total;
            }
        }
    }
    if (signature == g_appliedSignature) return;
    g_appliedSignature = signature;
    for (const auto* texture : g_appliedPackTextures) {
        aurora_set_texture_patches(texture->hash, texture->width, texture->height, texture->format, nullptr, 0);
    }
    g_appliedPackTextures.clear();
    if (dolphinPack) {
        for (const auto& texture : pack->textures) {
            auto list = PackTexturePatches(texture);
            total += list.size();
            size_t t = 0;
            while (t < std::size(kIconTextures) && !SameTexture(*kIconTextures[t], texture)) ++t;
            if (t < std::size(kIconTextures)) {
                patches[t] = std::move(list); // handed over below
                continue;
            }
            aurora_set_texture_patches(texture.hash, texture.width, texture.height, texture.format, list.data(), list.size());
            g_appliedPackTextures.push_back(&texture);
        }
    }
    for (size_t t = 0; t < std::size(kIconTextures); ++t) {
        const IconTexture& tex = *kIconTextures[t];
        aurora_set_texture_patches(tex.hash, tex.width, tex.height, tex.format, patches[t].data(), patches[t].size());
    }
    if (g_log) std::fprintf(stderr, "[nsmbw] button glyphs -> %s (%zu cells)\n", signature.c_str(), total);
}

void EnsureInitialized() {
    if (g_initialized) return;
    g_initialized = true;
    g_log = std::getenv("NSMBW_LOG_GLYPHS") != nullptr;
    BuildStyles();
    g_lastDevice = DefaultDevice();
    const std::string configured = RuntimeConfigFile::ButtonIcons("auto");
    if (const int style = StyleFromConfig(configured); style >= 0) {
        g_choice = style + 1;
    } else if (configured != "auto") {
        // A removed or renamed pack: show Auto, but leave the setting for when it comes back.
        std::fprintf(stderr, "[glyphs] button_icons = \"%s\" not found, using Auto\n", configured.c_str());
    }
    // NSMBW_GLYPH_TEST=xbox|playstation|switch|keyboard|custom:<folder> pins a style, to check the
    // art without that device.
    if (const char* test = std::getenv("NSMBW_GLYPH_TEST")) {
        g_pinned = StyleFromConfig(test);
        if (g_pinned == kStyleWii) g_pinned = -1;
    }
}

} // namespace

void HandleEvents(const AuroraEvent* events) noexcept {
    EnsureInitialized();
    for (const AuroraEvent* ev = events; ev != nullptr && ev->type != AURORA_NONE; ++ev) {
        if (ev->type == AURORA_SDL_EVENT) {
            NoteSdlEvent(ev->sdl);
        } else if (ev->type == AURORA_CONTROLLER_REMOVED) {
            g_lastDevice = DefaultDevice();
        }
    }
    // Every batch, not only on events: the context (course / map / menu) and rebinds change
    // without an input event, and the check is a few table lookups.
    ApplyIfChanged();
}

namespace {
// True when a connected gamepad would be drawn in this style by "Auto".
bool GamepadConnectedForChoice(int choice) {
    if (choice == 0) return false;
    const int wanted = choice - 1;
    if (!IsPad(wanted)) return false;
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    bool found = false;
    for (int i = 0; ids != nullptr && i < count && !found; ++i) {
        found = StyleForGamepadId(ids[i]) == wanted;
    }
    SDL_free(ids);
    return found;
}

std::string ChoiceConfig(int index) { return index == 0 ? "auto" : g_styles[index - 1].config; }
const char* ChoiceText(int index) { return index == 0 ? "Auto (last used device)" : g_styles[index - 1].label.c_str(); }
} // namespace

// The in-game options menu's "Button prompts" row. Every style can be chosen whether or not such a
// controller is plugged in; a style that matches a connected pad just says so in its label.
int ChoiceCount() noexcept {
    EnsureInitialized();
    return static_cast<int>(g_styles.size()) + 1;
}
std::string ChoiceLabel(int index) noexcept {
    if (index < 0 || index >= ChoiceCount()) return "";
    std::string label = ChoiceText(index);
    if (GamepadConnectedForChoice(index)) label += " (connected)";
    return label;
}
int ChoiceIndex() noexcept {
    EnsureInitialized();
    return g_choice;
}
void SetChoice(int index) noexcept {
    if (index < 0 || index >= ChoiceCount()) return;
    g_choice = index;
    RuntimeConfigFile::SetButtonIcons(ChoiceConfig(index));
}

void DrawSettingsMenu() noexcept {
    EnsureInitialized();
    ImGui::SetNextItemWidth(220.0f);
    if (ImGui::BeginCombo("Button icons", ChoiceText(g_choice))) {
        for (int i = 0; i < ChoiceCount(); ++i) {
            if (ImGui::Selectable(ChoiceText(i), i == g_choice)) SetChoice(i);
        }
        ImGui::EndCombo();
    }
}

namespace {
// Decoded once per glyph and kept for the run (a menu shows a few dozen at most).
ImTextureID TextureFor(const Glyph* glyph) {
    if (glyph == nullptr) return ImTextureID{};
    static std::vector<std::pair<const Glyph*, ImTextureID>> cache;
    for (const auto& [cached, texture] : cache) {
        if (cached == glyph) return texture;
    }
    const ImTextureID texture = aurora_imgui_add_texture_png(glyph->png, glyph->size, nullptr, nullptr);
    cache.emplace_back(glyph, texture);
    return texture;
}

// The pad style to draw pad buttons in: the one in use, else player 1's pad, else Xbox. The
// options menu is a PC menu, so the Wii set never applies to it.
int PadStyle() {
    const int active = ActiveStyle();
    if (IsPad(active)) return active;
    const int first = DefaultDevice();
    return IsPad(first) ? first : kStyleXbox;
}

// The keyboard style: the one in use if it is a keyboard style, else Auto's.
int KeyStyle() {
    const int active = ActiveStyle();
    return IsKeyboard(active) ? active : KeyboardStyle();
}
} // namespace

ImTextureID PromptTexture(const char* padControl, const char* keyControl) noexcept {
    EnsureInitialized();
    const bool keyboard = IsKeyboard(ActiveStyle());
    const char* control = keyboard ? keyControl : padControl;
    return TextureFor(FindGlyph(keyboard ? KeyStyle() : PadStyle(), control != nullptr ? control : ""));
}

ImTextureID ControlTexture(const char* control, bool key) noexcept {
    EnsureInitialized();
    return TextureFor(FindGlyph(key ? KeyStyle() : PadStyle(), control != nullptr ? control : ""));
}

} // namespace nsmbw_button_glyphs
