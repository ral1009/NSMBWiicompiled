// Per-course records: deaths and best time for each course, per save file, kept between sessions
// (developer request 2026-12-20), shown on the world map under the lives box for the course the
// player stands on (F10 > Gameplay > "Map: level deaths" / "Map: best time").
//
// What is recorded (game thread):
//   - a death: NsmbwDeathCounterRecord (nsmbw_death_counter.cpp, reached from the decRest override in
//     nsmbw_infinite_lives.cpp) calls NsmbwCourseRecordDeath with the course being played, in normal
//     play only (mGameMode 0);
//   - a best time: the level timer's goal-pole frame count (nsmbw_practice.cpp,
//     initializeState_DemoGoal) calls NsmbwCourseRecordGoal. A run that began at a checkpoint flag
//     is not a full run and is not recorded (nsmbw_practice.cpp checks dInfo_c::mCyuukan at the start).
//     Castle / tower / airship ends have no goal pole, so those courses get no best time yet.
// The course is dInfo_c::m_startGameInfo's mWorld1 / mLevel1 (0-based, the stage file numbering, the
// same numbers the map uses for star coins). The save file is dSaveMng_c's current slot (s8 at
// m_instance + 38, as dSaveMng_c::getSaveGame computes it; 0..2 = the three files).
//
// Stored in the user-data folder as course_records-<region>.txt, one line per course with a record:
// "<file> <world> <course> <deaths> <best frames>" (all 0-based, best 0 = none). One file per region
// because the save itself is per region (the NAND title differs; both PAL revisions share one save).
// Erasing or copying a file in the game's file select does not touch these records.
#include "nsmbw_va.h"  // NSMBW_VA: guest addresses are PAL rev 1, mapped per version
#include "nsmbw_course_records.h"

#include "nsmbw_death_counter.h"

#include "nsmbw_hud_slots.h"
#include "nsmbw_menu_art.h"
#include "nsmbw_menu_draw.h"
#include "nsmbw_menu_text.h"
#include "runtime_config.h"
#include "settings_overlay.h"

#include "memory.h"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <tuple>

extern "C" uint32_t g_nsmbwCurrentSceneProfile;

namespace nsmbw_course_records {
namespace {
namespace draw = nsmbw_menu_draw;
namespace art = nsmbw_menu_art;

constexpr uint32_t kSaveMngInstance = NSMBW_VA(0x8042A320u); // dSaveMng_c::m_instance
constexpr uint32_t kCourseAddr = NSMBW_VA(0x80315E90u) + 12u;  // m_startGameInfo mWorld1, mLevel1
constexpr uint32_t kGuideInstance = NSMBW_VA(0x80429EDCu);     // dCourseSelectGuide_c::m_instance
constexpr uint32_t kProfileWorldMap = 3;
// dCourseSelectGuide_c members (offsets from the translated WorldCourseNumberWrite, 0x800125C0,
// which compares the new course with lwz [r3 + 1036]): mWorldNo +1032, mCourseNo +1036 (-2 on a
// path, -10 before the first point). The root pane pointer is found by name (see FindGuideRoot).
constexpr uint32_t kGuideWorld = 1032, kGuideCourse = 1036, kGuideCourseType = 1040;

struct Record {
    uint32_t deaths = 0;
    uint32_t bestFrames = 0; // 0 = none
};
using Key = std::tuple<int, int, int>; // file, world, course

std::mutex g_lock;
std::map<Key, Record> g_records;
bool g_loaded = false;

const char* RegionTag() {
    return NSMBW_BY_K(NSMBW_BY_W(NSMBW_BY_J2(NSMBW_BY_J1(NSMBW_BY_VERSION("P", "E"), "J"), "J"), "W"), "K");
}

std::filesystem::path FilePath() {
    return RuntimeConfigFile::ApplicationDataDirectory() / (std::string("course_records-") + RegionTag() + ".txt");
}

bool Log() {
    static const bool log = std::getenv("NSMBW_LOG_COURSE_RECORDS") != nullptr;
    return log;
}

void LoadLocked() {
    if (g_loaded) return;
    g_loaded = true;
    std::ifstream in(FilePath());
    std::string line;
    int n = 0;
    while (std::getline(in, line)) {
        int file = 0, world = 0, course = 0;
        unsigned deaths = 0, best = 0;
        if (line.empty() || line[0] == '#') continue;
        if (std::sscanf(line.c_str(), "%d %d %d %u %u", &file, &world, &course, &deaths, &best) != 5) continue;
        g_records[{file, world, course}] = Record{deaths, best};
        ++n;
    }
    if (Log()) std::fprintf(stderr, "[nsmbw][records] loaded %d course records from %s\n", n, FilePath().string().c_str());
}

void SaveLocked() {
    const auto path = FilePath();
    const auto tmp = path.string() + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        if (!out) return;
        out << "# NSMBWCompiled course records: file world course deaths best_frames (0-based; 60 frames = 1 s)\n";
        for (const auto& [k, r] : g_records)
            out << std::get<0>(k) << ' ' << std::get<1>(k) << ' ' << std::get<2>(k) << ' ' << r.deaths << ' ' << r.bestFrames << '\n';
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec); // replaces: a crash mid-write leaves the old file
}

int CurrentFile() {
    uint32_t mng = 0;
    if (!Memory::TryRead32(kSaveMngInstance, mng) || mng == 0) return -1;
    const int slot = static_cast<int8_t>(Memory::Read8(mng + 38));
    return slot >= 0 && slot < 3 ? slot : -1;
}

bool CurrentCourse(int& world, int& course) {
    uint32_t w = 0;
    if (!Memory::TryRead32(kCourseAddr, w)) return false;
    world = int(w >> 24);
    course = int((w >> 16) & 0xFF);
    return world < 10 && course < 64;
}

// ---- World map (game thread finds, overlay draws) ----
std::atomic<int> g_mapWorld{-1}, g_mapCourse{-1}, g_mapFile{-1};
std::atomic<bool> g_mapShown{false};
std::atomic<int> g_boxAlpha{0};

bool InGuestRam(uint32_t a) { return a >= 0x80000000u && a < 0x81800000u; } // nsmbw-va: not an address
} // namespace

// Called on the game thread.
void RecordDeath() {
    int file = CurrentFile(), world = 0, course = 0;
    if (file < 0 || !CurrentCourse(world, course)) return;
    std::lock_guard lock(g_lock);
    LoadLocked();
    Record& r = g_records[{file, world, course}];
    ++r.deaths;
    SaveLocked();
    if (Log()) std::fprintf(stderr, "[nsmbw][records] file %d course %d-%d: deaths %u\n", file + 1, world + 1, course + 1, r.deaths);
}

void RecordGoal(uint32_t frames) {
    int file = CurrentFile(), world = 0, course = 0;
    if (file < 0 || frames == 0 || !CurrentCourse(world, course)) return;
    std::lock_guard lock(g_lock);
    LoadLocked();
    Record& r = g_records[{file, world, course}];
    const bool best = r.bestFrames == 0 || frames < r.bestFrames;
    if (best) {
        r.bestFrames = frames;
        SaveLocked();
    }
    if (Log())
        std::fprintf(stderr, "[nsmbw][records] file %d course %d-%d: goal %u frames%s (best %u)\n", file + 1, world + 1,
                     course + 1, frames, best ? ", new best" : "", r.bestFrames);
}
} // namespace nsmbw_course_records

extern "C" void NsmbwCourseRecordDeath() { nsmbw_course_records::RecordDeath(); }
extern "C" void NsmbwCourseRecordGoal(uint32_t frames) { nsmbw_course_records::RecordGoal(frames); }

namespace nsmbw_course_records {
namespace {
constexpr uint32_t kPaneParent = 0x0C, kPaneChildNode = 0x14, kPaneLink = 0x04;
constexpr uint32_t kPaneX = 0x2C, kPaneY = 0x30, kPaneW = 0x4C, kPaneH = 0x50, kPaneFlag = 0xBB, kPaneName = 0xBC;
constexpr uint32_t kPaneGlb = 0x84; // mGlbMtx, MTX34: [0] a, [3] tx, [5] d, [7] ty

bool NameIs(uint32_t addr, const char* want) {
    for (uint32_t i = 0;; ++i) {
        const char c = char(Memory::Read8(addr + i));
        if (c != want[i]) return false;
        if (c == 0) return true;
        if (i >= 16) return false;
    }
}

template <typename F>
void ForEachPane(uint32_t pane, int depth, int& budget, F&& f) {
    if (!InGuestRam(pane) || --budget < 0) return;
    f(pane, depth);
    const uint32_t head = pane + kPaneChildNode;
    uint32_t node = Memory::Read32(head);
    for (int n = 0; n < 256 && node != head && InGuestRam(node) && budget > 0; ++n) {
        ForEachPane(node - kPaneLink, depth + 1, budget, f);
        node = Memory::Read32(node);
    }
}

uint32_t g_guide = 0, g_guideRoot = 0;

uint32_t FindGuideRoot(uint32_t guide) {
    if (guide == g_guide && g_guideRoot != 0) return g_guideRoot;
    g_guide = guide;
    g_guideRoot = 0;
    for (uint32_t off = 8; off + 4 <= kGuideWorld; off += 4) {
        const uint32_t r = Memory::Read32(guide + off);
        if (InGuestRam(r) && Memory::Read32(r + kPaneParent) == 0 && NameIs(r + kPaneName, "RootPane")) {
            g_guideRoot = r;
            break;
        }
    }
    return g_guideRoot;
}

void DumpGuide(uint32_t root) {
    int budget = 400;
    ForEachPane(root, 0, budget, [](uint32_t p, int depth) {
        char name[17] = {};
        for (int i = 0; i < 16; ++i) name[i] = char(Memory::Read8(p + kPaneName + uint32_t(i)));
        std::fprintf(stderr, "[nsmbw][records] pane %*s%-16s vis %u local %.1f,%.1f size %.1fx%.1f global %.1f,%.1f scale %.3f,%.3f\n",
                     depth * 2, "", name, Memory::Read8(p + kPaneFlag) & 1u, Memory::ReadFloat32(p + kPaneX),
                     Memory::ReadFloat32(p + kPaneY), Memory::ReadFloat32(p + kPaneW), Memory::ReadFloat32(p + kPaneH),
                     Memory::ReadFloat32(p + kPaneGlb + 12), Memory::ReadFloat32(p + kPaneGlb + 28),
                     Memory::ReadFloat32(p + kPaneGlb), Memory::ReadFloat32(p + kPaneGlb + 20));
    });
}

// dWmLib::CourseType_e (d_wm_lib.hpp): rows only on courses that can be played and cleared, not on
// Toad houses, junctions, cannons, the start node or Peach's castle.
bool PlayableCourseType(int type) {
    return type == 0 /*NORMAL*/ || type == 1 /*GHOST*/ || type == 2 /*TOWER*/ || type == 3 /*CASTLE*/ ||
           type == 7 /*STAGE_37*/ || type == 8 /*KOOPA_SHIP*/;
}

// The lives box (pane dump 2026-12-20, NSMBW_DUMP_MAP_GUIDE=1, 16:9): N_zanki_00 holds
// N_IconPos1P_00 .. 4P_00, the one for the player count shown. Each has a picture P_zankiBase<n>P_00
// (the box's fill) and a window W_zankiBase<n>P_00 (its frame), centred together: 1P centre y 94.0,
// 49.6 tall; 2P 76.8 / 84.6; 3P 58.8 / 120; 4P 42.0 / 157, where the window is a child of the
// picture. Player rows are 34 layout units apart (faces at y 94, 60, 24, -10), and the last row's
// centre is ~25 units above the box's bottom.
//
// The rows go in that same box (developer, 2026-12-20: "same box, just extend the box"): every frame
// both panes are set to their own layout size plus `extra` rows of 34 units tall, moved down by half
// of that so the top stays, and widened to the right when the best time needs it. With no rows the
// layout's values are written back. Values are the layout's own, read when the guide's root is found.
constexpr float kRowStep = 34.0f, kLastRowAboveBottom = 25.0f, kRowNudge = 6.0f;

struct BoxPane {
    uint32_t addr = 0, parent = 0;
    float x0 = 0, y0 = 0, w0 = 0, h0 = 0;
    int players = 0; // 1..4
};
std::array<BoxPane, 8> g_boxPanes{};
uint32_t g_boxRoot = 0;
uint32_t g_worldBox = 0; // W_world_00, the "World 1-1" box above

void ReadBoxPanes(uint32_t root) {
    g_boxRoot = root;
    g_boxPanes = {};
    g_worldBox = 0;
    int n = 0, budget = 400;
    ForEachPane(root, 0, budget, [&](uint32_t p, int) {
        char name[18] = {};
        for (int i = 0; i < 16; ++i) name[i] = char(Memory::Read8(p + kPaneName + uint32_t(i)));
        const std::string_view s(name);
        if (s == "W_world_00") g_worldBox = p;
        if (n >= 8 || s.size() != 16 || (s.substr(0, 11) != "P_zankiBase" && s.substr(0, 11) != "W_zankiBase")) return;
        BoxPane& b = g_boxPanes[size_t(n++)];
        b.addr = p;
        b.parent = Memory::Read32(p + kPaneParent);
        b.x0 = Memory::ReadFloat32(p + kPaneX);
        b.y0 = Memory::ReadFloat32(p + kPaneY);
        b.w0 = Memory::ReadFloat32(p + kPaneW);
        b.h0 = Memory::ReadFloat32(p + kPaneH);
        b.players = s[11] - '0';
    });
}

bool IsBoxPane(uint32_t addr) {
    for (const BoxPane& b : g_boxPanes)
        if (b.addr != 0 && b.addr == addr) return true;
    return false;
}

std::atomic<int> g_rows{0};          // rows the overlay asked for (from the settings and the course)
std::atomic<int> g_players{0};       // players in the shown box
std::atomic<float> g_rowX{0}, g_firstRowY{0}; // our first row's centre; icon x = the faces' x
std::atomic<float> g_boxRight0{0}, g_boxScaleX{1}; // the box's right edge, its global x scale

int PlayersInGame() {
    int n = 0;
    for (uint32_t i = 0; i < 4; ++i) n += Memory::Read32(NSMBW_VA(0x80355150u) + 4 * i) != 0; // daPyMng_c::mPlayerEntry
    return std::clamp(n, 1, 4);
}
} // namespace

void MapTick() {
    const auto restore = [] {
        for (const BoxPane& b : g_boxPanes) {
            if (b.addr == 0) continue;
            Memory::WriteFloat32(b.addr + kPaneX, b.x0);
            Memory::WriteFloat32(b.addr + kPaneY, b.y0);
            Memory::WriteFloat32(b.addr + kPaneW, b.w0);
            Memory::WriteFloat32(b.addr + kPaneH, b.h0);
        }
    };
    uint32_t guide = 0;
    if (g_nsmbwCurrentSceneProfile != kProfileWorldMap || !Memory::TryRead32(kGuideInstance, guide) || !InGuestRam(guide)) {
        g_mapShown = false;
        g_boxRoot = 0; // the layout is gone with the scene: nothing to write back
        return;
    }
    const uint32_t root = FindGuideRoot(guide);
    if (root == 0) {
        g_mapShown = false;
        return;
    }
    if (root != g_boxRoot) ReadBoxPanes(root);
    const int type = int32_t(Memory::Read32(guide + kGuideCourseType));
    g_mapWorld = int32_t(Memory::Read32(guide + kGuideWorld));
    g_mapCourse = PlayableCourseType(type) ? int32_t(Memory::Read32(guide + kGuideCourse)) : -1;
    g_mapFile = CurrentFile();
    static const bool dump = std::getenv("NSMBW_DUMP_MAP_GUIDE") != nullptr;
    static int frames = 0;
    if (dump && ++frames % 300 == 0) {
        std::fprintf(stderr, "[nsmbw][records] guide %08X root %08X world %d course %d type %d file %d\n", guide, root,
                     g_mapWorld.load(), int32_t(Memory::Read32(guide + kGuideCourse)), type, g_mapFile.load());
        DumpGuide(root);
    }

    const int players = PlayersInGame();
    // No taller box while the scene fader hides the map, so box and rows come in together. Through a
    // fade-out the box stays tall until the picture is black: the rows fade a little before the wipe
    // reaches them, and a box shrinking back then showed for ~2 frames (shots\trout_sheet.png).
    const bool inView = nsmbw_hud_slots::FaderVisibility() > 0.0f || nsmbw_hud_slots::FaderFadingOut();
    const int rows = g_mapCourse >= 0 && g_mapFile >= 0 && inView ? g_rows.load() : 0;
    restore();
    if (rows == 0) {
        g_mapShown = false;
        return;
    }
    // Width: the "World 1-1" box's (developer, 2026-12-20: "make it match width with the 1-1 pane"),
    // whose left edge is the lives box's within a unit (-280.6 / -279.6 at 16:9), so the box grows to
    // the right. Both panes have the same global x scale, so their own widths compare directly.
    float extraW = 0;
    for (const BoxPane& b : g_boxPanes)
        if (b.addr != 0 && b.players == players && g_worldBox != 0)
            extraW = std::max(0.0f, Memory::ReadFloat32(g_worldBox + kPaneW) - b.w0);
    const float extraH = rows * kRowStep + kRowNudge;
    for (const BoxPane& b : g_boxPanes) {
        if (b.addr == 0 || b.players != players) continue;
        Memory::WriteFloat32(b.addr + kPaneH, b.h0 + extraH);
        Memory::WriteFloat32(b.addr + kPaneW, b.w0 + extraW);
        if (!IsBoxPane(b.parent)) { // 4P's window is inside its picture and moves with it
            Memory::WriteFloat32(b.addr + kPaneY, b.y0 - extraH / 2);
            Memory::WriteFloat32(b.addr + kPaneX, b.x0 + extraW / 2);
        }
    }
    // Where our rows go: under the last player row. The box's (unchanged) top, from the game's
    // matrix, which follows the HUD's slide animations; the faces' x is the IconPos pane's.
    for (const BoxPane& b : g_boxPanes) {
        if (b.addr == 0 || b.players != players || IsBoxPane(b.parent)) continue;
        const float gy = Memory::ReadFloat32(b.addr + kPaneGlb + 28); // last frame's centre (moved)
        const float bottom0 = gy + extraH / 2 - b.h0 / 2;             // the layout box's bottom
        const float a = Memory::ReadFloat32(b.addr + kPaneGlb);      // x scale (0.731 at 16:9, less wider)
        g_boxScaleX = a;
        g_boxRight0 = Memory::ReadFloat32(b.addr + kPaneGlb + 12) + (b.w0 + extraW) / 2 * a; // extended right edge
        // The face art sits ~4 units below its pane's centre, so rows centred one step under the pane
        // looked closer to it than to each other (first screenshot: 26.6 vs 34 apart): shift ours
        // down by kRowNudge and grow the box by the same.
        g_firstRowY = bottom0 + kLastRowAboveBottom - kRowStep - kRowNudge;
        g_rowX = Memory::ReadFloat32(b.parent + kPaneGlb + 12); // N_IconPos<n>P_00: the faces' x
        g_boxAlpha = Memory::Read8(b.addr + 0xB9);              // mGlbAlpha
        g_players = players;
        g_mapShown = (Memory::Read8(b.addr + kPaneFlag) & 1u) && (Memory::Read8(b.parent + kPaneFlag) & 1u);
        return;
    }
    g_mapShown = false;
}

void DrawMap() noexcept {
    namespace st = settings_overlay::settings;
    const bool deaths = st::MapCourseDeaths(), best = st::MapBestTime();
    const int world = g_mapWorld, course = g_mapCourse, file = g_mapFile;
    const bool onMap = g_nsmbwCurrentSceneProfile == kProfileWorldMap && world >= 0 && course >= 0 && file >= 0;
    g_rows = onMap ? int(deaths) + int(best) : 0;
    if (!onMap || g_rows == 0 || !g_mapShown || !art::Load()) return;
    Record rec;
    {
        std::lock_guard lock(g_lock);
        LoadLocked();
        if (auto it = g_records.find({file, world, course}); it != g_records.end()) rec = it->second;
    }
    // The box's own alpha (the HUD's in / out animations) and the scene fader's.
    const float alpha = std::clamp(g_boxAlpha.load() / 255.0f, 0.0f, 1.0f);
    const float fade = nsmbw_hud_slots::FaderVisibility();
    if (fade <= 0.0f) return;
    const nsmbw_hud_slots::AlphaScope fadeScope(fade);

    // Layout units -> canvas units: the layout is 608 x 456 across the picture (see
    // nsmbw_hud_live.cpp's StoreCoinIconX), the canvas 342 tall and HalfWidthUnits * 2 wide. The
    // game's 4:3 mode is not mapped (its canvas is the 16:9 area), as for the course HUD.
    const draw::Canvas c = nsmbw_hud_slots::HudCanvas();
    const float sx = c.HalfWidthUnits() / 304.0f, sy = 342.0f / 456.0f;
    const art::Font& font = art::MarioFont();
    // Sizes matched to the lives row by screenshot (16:9, 2026-12-20; picture 360 px tall): the "99"
    // digits stand ~13 px; size 27 gave ~14 px (maprows2_zoom.png), size 20 ~9 px (maprows3_zoom.png).
    // Mario's face is ~20 px tall, as a 21-unit icon is.
    const float size = 25.0f, icon = 21.0f;
    char timeText[32] = "--:--.--";
    if (rec.bestFrames != 0) {
        const uint32_t cs = rec.bestFrames * 100u / 60u;
        std::snprintf(timeText, sizeof(timeText), "%u:%02u.%02u", cs / 6000u, cs / 100u % 60u, cs % 100u);
    }
    const std::string deathText = std::to_string(rec.deaths);
    const float iconX = g_rowX * sx, textX = iconX + icon / 2 + 3.0f;
    // The box is the World box's width; text that would run past its right edge is drawn smaller.
    const float room = g_boxRight0 * sx - 5.0f - textX;
    const auto fit = [&](const std::string& t) {
        const float w = c.Measure(t, size, &font);
        return w > room && w > 0 ? size * room / w : size;
    };

    const draw::TextStyle style{.font = &font, .white = draw::Rgb(255, 255, 255, uint8_t(255 * alpha)), .align = draw::Align::Left};
    float y = g_firstRowY;
    const auto row = [&](auto drawIcon, const std::string& text) {
        const float cy = y * sy;
        if (alpha > 0.5f) drawIcon(cy);
        c.Text(text, textX, cy, fit(text), style);
        y -= kRowStep;
    };
    if (deaths) row([&](float cy) { nsmbw_death_counter::DrawSkull(c, iconX, cy, icon); }, deathText);
    if (best)
        row([&](float cy) {
            if (const art::Image& clock = art::Get(art::Art::HudClock); clock.width != 0)
                c.Image(art::Tinted(clock, 0x00000000u, 0xFFFFFFFFu), iconX, cy, icon);
        }, std::string(timeText));
}
} // namespace nsmbw_course_records

extern "C" void NsmbwCourseRecordsMapTick() { nsmbw_course_records::MapTick(); }
