// Quitting from the title screen with + (GitHub discussion 12, 2026-11-29: there was no way to quit
// without the window's close button or Alt+F4). Same shape as the cutscene skip
// (nsmbw_movie_skip.cpp), as the developer asked: the first + press shows "Press (+) to quit" in the
// bottom-right corner for kPromptSeconds, and a second press while it shows exits.
//
// When it applies, read from guest memory every frame:
//   - scene profile 5 (STAGE) with dInfo_c::m_startGameInfo.mGameMode (0x80315E98) 2, TITLE
//     (d_info.hpp; nsmbw_controls.cpp reads the same word for its Menu context). Not 3, TITLE_REPLAY:
//     the idle demo, where a press returns to the title first.
//   - the game-stop word 0x8042A228 is 0: nothing paused, no warning, and the F10 menu closed (it sets
//     HOME_MENU / OTASUKE_PAUSE there).
// + is taken away from the game while those hold, so a press can't also reach a title menu.
//
// Exit: ExitForAuroraWindowClose (aurora_events.h), the path the window's close button takes. It
// saves the window placement, drains the pipeline-cache writer and clears the crash marker, then
// ends the process without running guest-fibre teardown.
#include "nsmbw_va.h"  // NSMBW_VA: guest addresses are PAL rev 1, mapped per version
#include "nsmbw_title_quit.h"

#include "aurora_events.h"
#include "nsmbw_button_glyphs.h"
#include "nsmbw_controls.h"
#include "nsmbw_menu_art.h"
#include "nsmbw_menu_draw.h"
#include "nsmbw_menu_text.h"

#include "memory.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

extern "C" uint32_t g_nsmbwCurrentSceneProfile;

namespace nsmbw_title_quit {
namespace {
namespace draw = nsmbw_menu_draw;

constexpr uint32_t kWpadPlus = 1u << 4;
constexpr uint32_t kGameStopAddr = NSMBW_VA(0x8042A228u);
constexpr uint32_t kGameModeAddr = NSMBW_VA(0x80315E90u) + 8u;
constexpr uint32_t kProfileStage = 5, kGameModeTitle = 2;
constexpr double kPromptSeconds = 4.0;

bool OnTitle() {
    if (g_nsmbwCurrentSceneProfile != kProfileStage) return false;
    uint32_t stop = 0, mode = 0;
    if (!Memory::TryRead32(kGameStopAddr, stop) || stop != 0) return false;
    return Memory::TryRead32(kGameModeAddr, mode) && mode == kGameModeTitle;
}

double Seconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

void Log(const char* what) {
    static const bool log = std::getenv("NSMBW_LOG_TITLE_QUIT") != nullptr;
    if (log) std::fprintf(stderr, "[nsmbw][quit] %s\n", what);
}

std::atomic<double> g_promptUntil{0.0};
bool g_onTitle = false;
int g_titleFrames = 0;
std::array<bool, 4> g_plusHeld{};
} // namespace

void Draw() noexcept {
    const double left = g_promptUntil.load() - Seconds();
    if (left <= 0) return;
    if (!nsmbw_menu_art::Load()) return;
    const float alpha = float(std::clamp(left / 0.4, 0.0, 1.0)); // fades out over the last 0.4 s
    const draw::Canvas c;
    const std::string pad = nsmbw_controls::GamepadGlyphFor(kWpadPlus);
    const std::string key = nsmbw_controls::KeyGlyphFor(kWpadPlus);
    const ImTextureID glyph = nsmbw_button_glyphs::PromptTexture(pad.c_str(), key.c_str());
    // Same place and look as the cutscene skip prompt (nsmbw_movie_skip.cpp).
    constexpr float kSize = 17, kGlyph = 24, kY = -150;
    const draw::TextStyle style{.align = draw::Align::Right, .alpha = alpha, .outline = true};
    using nsmbw_menu_text::T;
    const char* tail = T("to quit");
    const float wTail = c.Measure(tail, kSize), wPress = c.Measure(T("Press"), kSize);
    const float right = 280;
    const float width = wPress + 6 + kGlyph + 6 + wTail;
    c.Rect(right - width / 2, kY, width + 20, 30, draw::Rgb(0, 0, 0, uint8_t(110 * alpha)),
           draw::Rgb(0, 0, 0, uint8_t(110 * alpha)));
    float x = right;
    x -= c.Text(tail, x, kY, kSize, style) + 6;
    if (glyph != ImTextureID{}) c.Image(glyph, x - kGlyph / 2, kY, kGlyph);
    else c.Text("+", x - kGlyph / 2, kY, kSize, {.alpha = alpha, .outline = true});
    x -= kGlyph + 6;
    c.Text(T("Press"), x, kY, kSize, style);
}

} // namespace nsmbw_title_quit

using namespace nsmbw_title_quit;

extern "C" uint32_t NsmbwTitleQuitFilterInput(uint32_t chan, uint32_t hold) {
    if (chan == 0) { // the KPAD override walks the channels from 0 once per VI frame
        const bool was = g_onTitle;
        g_onTitle = OnTitle();
        if (!g_onTitle) {
            g_promptUntil = 0.0; // leaving the title (or pausing it) drops a showing prompt
            g_titleFrames = 0;
        } else {
            if (!was) g_plusHeld.fill(true); // a + still held from before the title doesn't count
            ++g_titleFrames;
            // NSMBW_AUTO_QUIT_TEST=<frames>: test runs press + for 12 frames that many title frames
            // in, and again 90 frames later (prompt, then quit), as with NSMBW_AUTO_SKIP_TEST.
            static const int testAt = [] {
                const char* v = std::getenv("NSMBW_AUTO_QUIT_TEST");
                return v ? std::atoi(v) : 0;
            }();
            if (testAt > 0 && ((g_titleFrames >= testAt && g_titleFrames < testAt + 12) ||
                               (g_titleFrames >= testAt + 90 && g_titleFrames < testAt + 102))) {
                hold |= kWpadPlus;
            }
        }
    }
    if (chan >= g_plusHeld.size()) return hold;
    const bool down = (hold & kWpadPlus) != 0;
    const bool pressed = down && !g_plusHeld[chan];
    g_plusHeld[chan] = down;
    if (!g_onTitle) return hold;
    if (pressed) {
        if (g_promptUntil.load() > Seconds()) {
            Log("quit");
            ExitForAuroraWindowClose();
        }
        g_promptUntil = Seconds() + kPromptSeconds;
        Log("prompt");
    }
    return hold & ~kWpadPlus;
}
