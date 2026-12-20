// Mouse in the game's own menus (docs/futureplans.md 7f). The input driver (step (c), below) is on
// by default; NSMBW_MENU_MOUSE=0 turns it off. NSMBW_DEBUG_MENU_CURSOR=1 outlines the button each game
// menu has selected (step (a)) and the menu's other buttons (step (b)), shows which one the mouse is
// over, and logs each change and each press the driver sends.
//
// Step (a), the selected button. Every game menu marks its selection with the shared yellow cursor,
// dSelectCursor_c (d_SelectCursor.hpp, instance pointer m_instance at 0x8042A5A8).
// dSelectCursor_c::SetPane (0x8010C900) copies the button pane's name, size and global matrix into
// one of 5 cursor slots. Slot layout, read from SetPane's translated body
// (build/nsmbw/functions/func_8010C900.cpp): slots are 612 bytes apart; from the instance + slot * 612:
//   +772 mIsActive (u8)          +773 mPaneName (char[100])
//   +876 mPaneSize w, h (f32)    +884 mPaneOffset (zeroed by SetPane)
//   +892 global matrix scale x (_00), y (_11)    +900 global matrix translation x (_03), y (_13)
//   +924 base position H (u8: 0 left, 1 centre, 2 right)  +925 base position V (0 top, 1 centre, 2 bottom)
// Menus use different slots (file select 1, yes / no windows 0, the world-map menu 4), and a slot is
// off while its menu plays a button-change animation (seen 2026-12-02).
//
// Step (b), the other buttons. The slot keeps only a copy of the pane, so a structural copy of SetPane
// (projects/nsmbw/native/nsmbw_select_cursor_pane.cpp) records the pane itself. From it we walk up
// the parent pointers to the layout's root pane and search the tree for the menu's other buttons,
// reading each one's live rectangle. nw4r::lyt::Pane (NSMBW-Decomp lyt_pane.h): parent +0xC, child
// list +0x10 (u32 count, then the list node: next +0x14, prev +0x18; each child's own node is at
// child + 4), size +0x4C, global matrix +0x84 (3x4 floats, row-major: _00 +0x84, _03 +0x90, _11
// +0x98, _13 +0xA0), base position +0xBA (H + 3 * V), flags +0xBB (bit 0 visible), name +0xBC.
// Which panes are a menu's buttons is, for now, the selected pane's name with its digits varied
// (P_SBBase_01 -> P_SBBase_00 .. 05) plus a small table of pairs whose names differ (yes / no);
// step (d) replaces that with a table per menu.
//
// Layout space: origin at the centre, y up, 608 x 456 units, stretched over the whole game picture
// (nsmbw_product.cpp ApplyAspectSetting: d2d::Multi_c::draw cancels the canvas width, so the 2D
// projection is 608 wide at any aspect ratio). "Location adjust" panes are squeezed by DrawInfo
// while the matrix is computed, so the matrix already includes it (checked at 21:9 and 4:3).
#include "nsmbw_menu_mouse.h"

#include "nsmbw_va.h"  // NSMBW_VA: guest addresses are PAL rev 1, mapped per version
#include "runtime_config.h"

#include "memory.h"

#include <SDL3/SDL_events.h>
#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>

// projects/nsmbw/native/nsmbw_select_cursor_pane.cpp
extern "C" uint32_t NsmbwSelectCursorSlotPane(uint32_t slot);
extern "C" uint32_t g_nsmbwCurrentSceneProfile;
extern "C" bool NsmbwControlsMouseButtonBound(int button); // nsmbw_controls.cpp

namespace nsmbw_menu_mouse {
namespace {

constexpr uint32_t kCursorInstance = NSMBW_VA(0x8042A5A8u); // dSelectCursor_c::m_instance
constexpr uint32_t kSlotStride = 612;
constexpr int kSlotCount = 5;
constexpr uint32_t kIsActive = 772;
constexpr uint32_t kSlotPaneName = 773;
constexpr uint32_t kSlotPaneSize = 876;
constexpr uint32_t kSlotMtxScale = 892;
constexpr uint32_t kSlotMtxTrans = 900;
constexpr uint32_t kSlotBasePosH = 924;
constexpr uint32_t kSlotBasePosV = 925;

// nw4r::lyt::Pane
constexpr uint32_t kPaneParent = 0x0C;
constexpr uint32_t kPaneChildNode = 0x14; // the child list's own node (its next pointer)
constexpr uint32_t kPaneLink = 0x04;      // this pane's node in its parent's child list
constexpr uint32_t kPaneSize = 0x4C;
constexpr uint32_t kPaneGlbMtx = 0x84;
constexpr uint32_t kPaneBasePos = 0xBA;
constexpr uint32_t kPaneGlbAlpha = 0xB9; // the alpha after its parents' (nw4r::lyt::Pane mGlbAlpha)
constexpr uint32_t kPaneFlag = 0xBB;
constexpr uint32_t kPaneName = 0xBC;

// Step (d): each menu's button panes, found by logging every shown pane of each menu's layout
// (NSMBW_DUMP_MENU_PANES=1) and the pane the cursor goes to on each button (2026-12-12). A menu is
// recognised by the selected pane's name. Only shown panes count, so one entry covers menus that
// share pane names (the world-map menu and the pause window both use P_SBBase_xx). A menu not listed
// gets no mouse driving and logs its pane name once (NSMBW_LOG_MENU_MOUSE / NSMBW_DEBUG_MENU_CURSOR).
bool LogDriver(); // below, with the driver

struct MenuDef {
    const char* name;
    std::vector<const char*> buttons;
    // The buttons are in sibling layouts: one layout per button, each with the same pane names (file
    // select's three files). They are found through the game objects that own those layouts.
    bool siblingLayouts = false;
    // How the menu numbers its buttons, for jumping straight to one (projects/nsmbw/native: the
    // menus' selection code takes NsmbwMenuMouseTakeJump): None (one step at a time), ByName (the
    // index is the button's place in `jumpOrder`), ByX (left to right on screen).
    enum class Jump { None, ByName, ByX } jump = Jump::None;
    std::vector<const char*> jumpOrder = {};
    // Game-object profiles whose layouts also hold this menu's buttons, when they are not all in the
    // selected button's layout: file select's three files are one layout each (profile 724) and its
    // Free Mode / Coin Battle buttons are in the manager's layout (profile 725).
    std::vector<uint16_t> layoutProfiles = {};
};
// Jump ids, shared with the native side: 1 world-map menu (nsmbw_map_options.cpp), 2 pause
// (nsmbw_pause_options.cpp), 3 file select, 4 player count, 5 Items, 6 course list, 7 hint movie list
// (nsmbw_mouse_*.cpp).
enum JumpMenu : uint32_t { kJumpNone = 0, kJumpMapMenu = 1, kJumpPause = 2, kJumpFileSelect = 3, kJumpPlayerCount = 4, kJumpItems = 5, kJumpCourseList = 6, kJumpHintList = 7 };
const std::vector<MenuDef>& Menus() {
    static const std::vector<MenuDef> menus = {
        // World-map menu (Star Coins / Add-Drop / Save / Options / Title Screen: 01, 02, 03, 05, 04;
        // 00 hidden) and the pause window (Continue 00, Exit 02, our Options 03 and Restart 04).
        {"world-map menu / pause", {"P_SBBase_00", "P_SBBase_01", "P_SBBase_02", "P_SBBase_03", "P_SBBase_04", "P_SBBase_05"},
         false, MenuDef::Jump::ByName},
        // dYesNoWindow_c (d_yes_no_window.cpp mpPictures), also inside the player-count window.
        {"yes / no", {"P_yesBase_00", "P_noBase_00"}},
        // Title > player count: the cursor uses P_1_00 for one player but the _01 copies for 2-4
        // (each _00 / _01 pair has the same rectangle).
        {"player count", {"P_1_00", "P_2_01", "P_3_01", "P_4_01"}, false, MenuDef::Jump::ByName,
         {"P_1_00", "P_2_01", "P_3_01", "P_4_01"}},
        // World map > Items (stock items): seven items in a row; left to right 00, 01, 02, 06, 04, 05, 03.
        {"stock items", {"P_buttonBase_00", "P_buttonBase_01", "P_buttonBase_02", "P_buttonBase_03", "P_buttonBase_04", "P_buttonBase_05", "P_buttonBase_06"},
         false, MenuDef::Jump::ByX},
        // File select: three files, each its own layout (centre, right, left), and below them Free Mode
        // (W_multiButton_00) and Coin Battle (W_multiCoin_00) in the manager's layout. Its index: files
        // 0 left, 1 centre, 2 right; 3 Free Mode, 4 Coin Battle (0x80783C10).
        {"file select", {"N_dateFile_00", "W_multiButton_00", "W_multiCoin_00"}, false, MenuDef::Jump::ByX, {}, {724, 725}},
        // Free Mode / Coin Battle > number of players (2-4), the same layout as the one-player count.
        // (Steps only: its selection isn't 0x807AC7A0, whose jump it didn't take, 2026-12-17.)
        {"player count (multiplayer)", {"P_2_02", "P_3_02", "P_4_02"}},
        // Free Mode / Coin Battle course list: a 5 x 2 grid of course cards, each its own layout (the
        // next page's ten are laid out off-screen to the right). Index 0-4 top row, 5-9 bottom
        // (dMultiCourseSelect_c +0x4F4); jumps since 2026-12-19 (nsmbw_mouse_course_list*.cpp).
        {"course list", {"N_courseInfo_00"}, true, MenuDef::Jump::ByX},
        // Hint movie list (the hint block in World 1's small course; MODEL_PLAY_*, 2026-12-19): five
        // entries a page stacked vertically, each its own layout (MODEL_PLAY_DATE, profile 731), the
        // cursor on P_model1_00 in each; the other page's five sit off to the left. Index 0-4 from the
        // top (dModelPlayManager_c +2704; jumps, nsmbw_mouse_hint_list*.cpp). It confirms with A, not
        // 2: nsmbw_controls.cpp swaps the two while it is open, the mouse's presses included.
        {"hint movie list", {"P_model1_00"}, true, MenuDef::Jump::ByX},
    };
    return menus;
}
const MenuDef* MenuFor(const std::string& selected) {
    for (const MenuDef& m : Menus()) {
        for (const char* b : m.buttons) {
            if (selected == b) return &m;
        }
    }
    return nullptr;
}
// Which menu (jump id) and which of its buttons (its own index) the mouse's target is; kJumpNone
// when the menu has no jump. The world-map menu and the pause window share pane names and are told
// apart by the cursor slot (the map menu's cursor is slot 4, the pause window's slot 0).
struct JumpTarget {
    uint32_t menu = kJumpNone;
    int32_t index = -1;
};
// The course list's card index from the card's centre: five columns centred on x = 0 (82.6 layout
// units apart at 16:9, 2026-12-17 pane dump; the spacing is measured from the cards, as the game's
// 4:3 mode scales its layouts), top row 0-4, bottom row 5-9. -1 for the next page's cards, laid out
// off-screen to the right, and while a page scrolls.
int32_t CourseCardIndex(float cx, float cy, const std::vector<ImVec2>& all) {
    float pitch = 0, yMin = cy, yMax = cy;
    for (const ImVec2& a : all) {
        yMin = std::min(yMin, a.y);
        yMax = std::max(yMax, a.y);
        for (const ImVec2& b : all) {
            const float dx = std::fabs(a.x - b.x);
            if (std::fabs(a.y - b.y) < 1.0f && dx > 1.0f && (pitch == 0 || dx < pitch)) pitch = dx;
        }
    }
    if (pitch <= 0 || yMax - yMin < 1.0f) return -1;
    const float col = std::round(cx / pitch) + 2.0f;
    if (col < 0.0f || col > 4.0f || std::fabs(cx - (col - 2.0f) * pitch) > pitch * 0.1f) return -1;
    return int32_t(col) + (cy > (yMin + yMax) * 0.5f ? 0 : 5);
}

JumpTarget JumpFor(const MenuDef& m, int slot, const std::string& name, float cx, float cy, const std::vector<ImVec2>& all) {
    JumpTarget t;
    if (m.jump == MenuDef::Jump::None) return t;
    if (std::strcmp(m.name, "world-map menu / pause") == 0) {
        // mNext numbering. Map menu: 0 Star Coins (01), 1 Add/Drop (02), 2 Save (03), 3 Title
        // Screen (04), 4 Options (05, ours). Pause: 0 Continue (00), 1 Exit (02), 2 Options (03),
        // 3 Restart (04) (nsmbw_pause_options.cpp kOptionsButton / kRestartButton).
        static const char* const map[] = {"P_SBBase_01", "P_SBBase_02", "P_SBBase_03", "P_SBBase_04", "P_SBBase_05"};
        static const char* const pause[] = {"P_SBBase_00", "P_SBBase_02", "P_SBBase_03", "P_SBBase_04"};
        const bool isMap = slot == 4;
        const char* const* order = isMap ? map : pause;
        const int n = isMap ? 5 : 4;
        for (int i = 0; i < n; ++i) {
            if (name == order[i]) t = {isMap ? kJumpMapMenu : kJumpPause, i};
        }
        return t;
    }
    const uint32_t id = std::strcmp(m.name, "player count") == 0 ? kJumpPlayerCount
                        : std::strcmp(m.name, "stock items") == 0 ? kJumpItems
                        : std::strcmp(m.name, "file select") == 0 ? kJumpFileSelect
                        : std::strcmp(m.name, "course list") == 0 ? kJumpCourseList
                        : std::strcmp(m.name, "hint movie list") == 0 ? kJumpHintList
                                                                   : kJumpNone;
    if (id == kJumpNone) return t;
    if (id == kJumpCourseList) return {id, CourseCardIndex(cx, cy, all)};
    if (id == kJumpHintList) {
        // The page shown is the column centred on x = 0 inside the list's clip area
        // (N_scissorArea_00, y -198..198); its entries counted from the top. The other page's
        // entries are parked outside it, still shown but clipped. -1 for those and while a page
        // slides past.
        auto onPage = [](const ImVec2& c) { return std::fabs(c.x) <= 20.0f && std::fabs(c.y) <= 198.0f; };
        if (!onPage(ImVec2(cx, cy))) return {id, -1};
        std::vector<float> rows; // distinct rows above this one
        for (const ImVec2& c : all) {
            if (!onPage(c) || c.y <= cy + 1.0f) continue;
            if (std::none_of(rows.begin(), rows.end(), [&](float y) { return std::fabs(y - c.y) < 1.0f; })) rows.push_back(c.y);
        }
        const int32_t above = int32_t(rows.size());
        return {id, above <= 4 ? above : -1};
    }
    if (m.jump == MenuDef::Jump::ByName) {
        for (size_t i = 0; i < m.jumpOrder.size(); ++i) {
            if (name == m.jumpOrder[i]) t = {id, int32_t(i)};
        }
    } else if (id == kJumpFileSelect && name != "N_dateFile_00") {
        t = {id, name == "W_multiButton_00" ? 3 : name == "W_multiCoin_00" ? 4 : -1};
    } else { // ByX: how many buttons of the same kind are left of this one
        int32_t rank = 0;
        for (const ImVec2& c : all) rank += c.x < cx - 1.0f ? 1 : 0;
        t = {id, rank};
    }
    return t;
}

bool InMenu(const MenuDef& m, const std::string& name) {
    for (const char* b : m.buttons) {
        if (name == b) return true;
    }
    return false;
}

bool EnvOn(const char* name) {
    const char* v = std::getenv(name);
    return v && *v && std::strcmp(v, "0") != 0;
}

bool InGuestRam(uint32_t addr) { return addr >= 0x80000000u && addr < 0x81800000u; } // nsmbw-va: not an address

std::string ReadName(uint32_t addr) {
    std::string s;
    for (uint32_t i = 0; i < 17; ++i) { // pane names are at most 16 bytes
        const char ch = static_cast<char>(Memory::Read8(addr + i));
        if (ch == 0) break;
        if (!std::isprint(static_cast<unsigned char>(ch))) return {};
        s.push_back(ch);
    }
    return s;
}

// The game picture inside the window: the running aspect ratio, letter- or pillarboxed.
void PictureRect(ImVec2& origin, ImVec2& size) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const auto& aspect = RuntimeConfigFile::RunningAspect();
    const float want = aspect.fourThree ? 4.0f / 3.0f
                       : aspect.den != 0 ? float(aspect.num) / float(aspect.den)
                                         : 16.0f / 9.0f;
    size = display;
    if (display.y > 0 && display.x / display.y > want) size.x = display.y * want;
    else if (display.x > 0) size.y = display.x / want;
    origin = ImVec2((display.x - size.x) * 0.5f, (display.y - size.y) * 0.5f);
}

// A rectangle from a pane's size, matrix scale and translation and base position, as
// dSelectCursor_c::PosSet places the cursor (base point -> centre).
bool MakeRect(float w, float h, float sx, float sy, float tx, float ty, uint8_t baseH, uint8_t baseV,
              std::string name, Rect& out) {
    if (!std::isfinite(w + h + sx + sy + tx + ty)) return false;
    if (baseH == 0) tx += w * 0.5f * sx;
    else if (baseH == 2) tx -= w * 0.5f * sx;
    if (baseV == 0) ty -= h * 0.5f * sy;
    else if (baseV == 2) ty += h * 0.5f * sy;
    const float hw = std::fabs(w * 0.5f * sx), hh = std::fabs(h * 0.5f * sy);
    out = {tx - hw, ty - hh, tx + hw, ty + hh, std::move(name)};
    return true;
}

bool LivePaneRect(uint32_t pane, Rect& out) {
    const uint32_t m = pane + kPaneGlbMtx;
    const uint8_t base = Memory::Read8(pane + kPaneBasePos);
    return MakeRect(Memory::ReadFloat32(pane + kPaneSize), Memory::ReadFloat32(pane + kPaneSize + 4),
                    Memory::ReadFloat32(m + 0x00), Memory::ReadFloat32(m + 0x14), Memory::ReadFloat32(m + 0x0C),
                    Memory::ReadFloat32(m + 0x1C), base % 3, base / 3, ReadName(pane + kPaneName), out);
}

// The pane and all its parents are visible.
bool ShownInTree(uint32_t pane) {
    for (int depth = 0; depth < 32 && InGuestRam(pane); ++depth) {
        if ((Memory::Read8(pane + kPaneFlag) & 1) == 0) return false;
        pane = Memory::Read32(pane + kPaneParent);
    }
    return true;
}

// Whether any direct child of the pane is visible (a hidden menu keeps its root visible and hides
// its top-level panes, or the other way round).
bool HasShownChild(uint32_t pane) {
    const uint32_t head = pane + kPaneChildNode;
    uint32_t node = Memory::Read32(head);
    for (int n = 0; n < 256 && node != head && InGuestRam(node); ++n) {
        if (Memory::Read8(node - kPaneLink + kPaneFlag) & 1) return true;
        node = Memory::Read32(node);
    }
    return false;
}

uint32_t RootOf(uint32_t pane) {
    for (int depth = 0; depth < 32; ++depth) {
        const uint32_t parent = Memory::Read32(pane + kPaneParent);
        if (!InGuestRam(parent)) return pane;
        pane = parent;
    }
    return 0; // a loop: not a pane tree
}

// Depth-first over the tree, at most `budget` panes (a bad pointer can't loop forever).
template <typename F>
void ForEachPane(uint32_t pane, int& budget, F&& f) {
    if (!InGuestRam(pane) || --budget < 0) return;
    f(pane);
    const uint32_t head = pane + kPaneChildNode;
    uint32_t node = Memory::Read32(head);
    for (int n = 0; n < 256 && node != head && InGuestRam(node) && budget > 0; ++n) {
        ForEachPane(node - kPaneLink, budget, f);
        node = Memory::Read32(node);
    }
}

// Sibling layouts. Every live game object is on fManager_c's execute list (a cLineMg_c at
// 0x80377D34, {first, last}; nodes are {prev, next, owner, order}; the owner's profile is the u16 at
// +8; same walk as nsmbw_controls.cpp FindProfile). The object that owns a layout holds a pointer to
// its root pane somewhere in its body: find that word once, then read the same offset in every
// other object of the same profile to get their roots.
constexpr uint32_t kExecuteListAddr = NSMBW_VA(0x80377D34u);
constexpr uint32_t kOwnerScanBytes = 0x1000; // how far into an object to look for the root pointer

template <typename F>
void ForEachObject(F&& f) {
    uint32_t node = Memory::Read32(kExecuteListAddr);
    for (uint32_t n = 0; InGuestRam(node) && n < 4096; ++n) {
        const uint32_t owner = Memory::Read32(node + 8u);
        if (InGuestRam(owner) && !f(owner, uint16_t(Memory::Read32(owner + 8u) >> 16))) return;
        node = Memory::Read32(node + 4u);
    }
}

// Root panes held by game objects of these profiles: words pointing at a pane named "RootPane" with
// no parent. Each object is read up to kOwnerScanBytes (a neighbour's roots may be found too; a
// menu's button names keep those out).
std::vector<uint32_t> RootsOwnedBy(const std::vector<uint16_t>& profiles, std::vector<uint32_t>* owners = nullptr) {
    // Each object is read up to the next object's start (at most kOwnerScanBytes), so a neighbour's
    // layouts are not counted as its own.
    std::vector<std::pair<uint32_t, uint16_t>> objs;
    ForEachObject([&](uint32_t owner, uint16_t profile) {
        objs.push_back({owner, profile});
        return true;
    });
    std::sort(objs.begin(), objs.end());
    std::vector<uint32_t> roots;
    for (size_t k = 0; k < objs.size(); ++k) {
        const auto [owner, profile] = objs[k];
        if (std::find(profiles.begin(), profiles.end(), profile) == profiles.end()) continue;
        const uint32_t size = k + 1 < objs.size() ? std::min<uint32_t>(objs[k + 1].first - owner, kOwnerScanBytes) : kOwnerScanBytes;
        for (uint32_t off = 0; off + 4 <= size; off += 4) {
            const uint32_t r = Memory::Read32(owner + off);
            if (!InGuestRam(r) || Memory::Read32(r + kPaneParent) != 0) continue;
            if (ReadName(r + kPaneName) != "RootPane") continue;
            if (std::find(roots.begin(), roots.end(), r) == roots.end()) {
                roots.push_back(r);
                if (owners) owners->push_back(owner);
            }
        }
    }
    return roots;
}

std::vector<uint32_t> SiblingRoots(uint32_t root) {
    // Cached per root: the owner's profile and the offset of the root pointer in it.
    static uint32_t cachedRoot = 0, cachedOffset = 0;
    static uint16_t cachedProfile = 0;
    if (root != cachedRoot && cachedOffset != 0) {
        // Moving between buttons of the same menu: the new root is owned by a sibling at the same
        // offset, so no scan is needed.
        bool known = false;
        ForEachObject([&](uint32_t owner, uint16_t profile) {
            known = profile == cachedProfile && Memory::Read32(owner + cachedOffset) == root;
            return !known;
        });
        if (known) cachedRoot = root;
    }
    if (root != cachedRoot) {
        cachedRoot = root;
        cachedOffset = 0;
        ForEachObject([&](uint32_t owner, uint16_t profile) {
            for (uint32_t off = 0; off < kOwnerScanBytes; off += 4) {
                if (Memory::Read32(owner + off) == root) {
                    cachedOffset = off;
                    cachedProfile = profile;
                    if (LogDriver()) std::printf("[menu-mouse] layout root %08X owned by profile %u at +0x%X\n", root, profile, off);
                    return false;
                }
            }
            return true;
        });
    }
    std::vector<uint32_t> roots;
    if (cachedOffset == 0) return {root};
    const std::string rootName = ReadName(root + kPaneName);
    ForEachObject([&](uint32_t owner, uint16_t profile) {
        if (profile != cachedProfile) return true;
        const uint32_t r = Memory::Read32(owner + cachedOffset);
        if (InGuestRam(r) && ReadName(r + kPaneName) == rootName) roots.push_back(r);
        return true;
    });
    if (roots.empty()) roots.push_back(root);
    return roots;
}

ImVec2 ScreenToLayout(ImVec2 p) {
    ImVec2 origin, size;
    PictureRect(origin, size);
    if (size.x <= 0 || size.y <= 0) return ImVec2(0, 0);
    return ImVec2(((p.x - origin.x) / size.x - 0.5f) * 608.0f, (0.5f - (p.y - origin.y) / size.y) * 456.0f);
}

} // namespace

bool SlotRect(int slot, Rect& out) noexcept {
    if (slot < 0 || slot >= kSlotCount) return false;
    const uint32_t inst = Memory::Read32(kCursorInstance);
    if (!InGuestRam(inst)) return false;
    const uint32_t s = inst + uint32_t(slot) * kSlotStride;
    if (Memory::Read8(s + kIsActive) == 0) return false;
    return MakeRect(Memory::ReadFloat32(s + kSlotPaneSize), Memory::ReadFloat32(s + kSlotPaneSize + 4),
                    Memory::ReadFloat32(s + kSlotMtxScale), Memory::ReadFloat32(s + kSlotMtxScale + 4),
                    Memory::ReadFloat32(s + kSlotMtxTrans), Memory::ReadFloat32(s + kSlotMtxTrans + 4),
                    Memory::Read8(s + kSlotBasePosH), Memory::Read8(s + kSlotBasePosV), ReadName(s + kSlotPaneName),
                    out);
}

uint32_t SlotPane(int slot) noexcept {
    if (slot < 0 || slot >= kSlotCount) return 0;
    const uint32_t pane = NsmbwSelectCursorSlotPane(uint32_t(slot));
    const uint32_t inst = Memory::Read32(kCursorInstance);
    if (!InGuestRam(pane) || !InGuestRam(inst)) return 0;
    // The menu may have been deleted since: the pane must still carry the name the slot copied.
    // dSelectCursor_c::Cancel empties that copy while a menu plays its button-change animation
    // (d_SelectCursor.cpp), so the last name seen is trusted for a short while after the slot goes
    // off: long enough for that animation, short enough that a closed menu's freed panes (whose
    // memory still holds their old names) are soon dropped.
    static std::string lastName[kSlotCount];
    static double lastSeen[kSlotCount] = {};
    const double now = ImGui::GetTime();
    std::string copied = ReadName(inst + uint32_t(slot) * kSlotStride + kSlotPaneName);
    if (!copied.empty()) {
        lastName[slot] = copied;
        lastSeen[slot] = now;
    } else if (now - lastSeen[slot] < 0.75) {
        copied = lastName[slot];
    }
    if (copied.empty() || ReadName(pane + kPaneName) != copied) return 0;
    return pane;
}

uint32_t FindPane(uint32_t root, const char* name) noexcept {
    uint32_t found = 0;
    int budget = 2048;
    ForEachPane(root, budget, [&](uint32_t pane) {
        if (found == 0 && ReadName(pane + kPaneName) == name) found = pane;
    });
    return found;
}

std::vector<Button> MenuButtons(int slot) noexcept {
    std::vector<Button> out;
    const uint32_t selected = SlotPane(slot);
    if (selected == 0) return out;
    const uint32_t root = RootOf(selected);
    if (root == 0) return out;
    const std::string selectedName = ReadName(selected + kPaneName);
    const MenuDef* menu = MenuFor(selectedName);
    if (menu == nullptr) {
        static std::string lastUnknown;
        if (LogDriver() && selectedName != lastUnknown) {
            std::printf("[menu-mouse] no menu table entry for %s\n", selectedName.c_str());
        }
        lastUnknown = selectedName;
        return out;
    }
    std::vector<uint32_t> roots = menu->siblingLayouts ? SiblingRoots(root) : std::vector<uint32_t>{root};
    if (!menu->layoutProfiles.empty()) {
        for (const uint32_t r : RootsOwnedBy(menu->layoutProfiles)) {
            if (std::find(roots.begin(), roots.end(), r) == roots.end()) roots.push_back(r);
        }
    }
    for (const uint32_t r : roots) {
        int budget = 2048;
        ForEachPane(r, budget, [&](uint32_t pane) {
            const std::string name = ReadName(pane + kPaneName);
            if (name.empty() || !InMenu(*menu, name) || !ShownInTree(pane)) return;
            // Fully transparent: the hint list parks its other page's entries exactly on top of the
            // shown ones, faded out (2026-12-19).
            if (Memory::Read8(pane + kPaneGlbAlpha) == 0) return;
            Button b;
            b.pane = pane;
            b.selected = pane == selected;
            if (LivePaneRect(pane, b.rect)) out.push_back(std::move(b));
        });
    }
    return out;
}

ImVec2 LayoutToScreen(float x, float y) noexcept {
    ImVec2 origin, size;
    PictureRect(origin, size);
    return ImVec2(origin.x + (x / 608.0f + 0.5f) * size.x, origin.y + (0.5f - y / 456.0f) * size.y);
}

namespace {
// NSMBW_DEBUG_MENU_CURSOR=1: outlines, hover fill and change log (steps (a) and (b)).
// NSMBW_DUMP_MENU_PANES=1: the first time a cursor slot is in a new layout, log that layout's shown
// panes (name, depth, rectangle), to find each menu's button panes for the table (step (d)).
void DumpMenuPanes() {
    static uint32_t lastRoot[kSlotCount] = {};
    for (int slot = 0; slot < kSlotCount; ++slot) {
        const uint32_t selected = SlotPane(slot);
        if (selected == 0) continue;
        const uint32_t root = RootOf(selected);
        if (root == 0 || root == lastRoot[slot]) continue;
        lastRoot[slot] = root;
        std::printf("[menu-mouse] dump slot %d, selected %s, root %08X:\n", slot, ReadName(selected + kPaneName).c_str(), root);
        // Depth-first with depths, shown panes only (a hidden parent hides its subtree).
        struct Item { uint32_t pane; int depth; };
        std::vector<Item> stack{{root, 0}};
        int budget = 2048;
        while (!stack.empty() && --budget > 0) {
            const Item it = stack.back();
            stack.pop_back();
            if ((Memory::Read8(it.pane + kPaneFlag) & 1) == 0) continue;
            Rect r;
            if (LivePaneRect(it.pane, r)) {
                std::printf("[menu-mouse]   %*s%s (%.0f,%.0f)-(%.0f,%.0f)\n", it.depth * 2, "", r.name.c_str(), r.x0, r.y0, r.x1, r.y1);
            }
            std::vector<uint32_t> children;
            const uint32_t head = it.pane + kPaneChildNode;
            uint32_t node = Memory::Read32(head);
            for (int n = 0; n < 256 && node != head && InGuestRam(node); ++n) {
                children.push_back(node - kPaneLink);
                node = Memory::Read32(node);
            }
            for (auto c = children.rbegin(); c != children.rend(); ++c) stack.push_back({*c, it.depth + 1});
        }
    }
}

// NSMBW_DUMP_MENU_INDEX=1: finds a menu's selection field. Each time a cursor slot moves to another
// pane, logs the words that changed, among small integers (0..31), in every menu-type game object
// (profiles 690..760, f_profile_name.hpp's 2D menus and windows; nsmbw_controls.cpp logs the same
// range). Each object is read only up to the next object's start, so a neighbour's fields don't
// show up as its own. The menu's index is the one that follows the button order.
void DumpMenuIndex() {
    static uint32_t lastPane[kSlotCount] = {};
    static std::map<uint32_t, std::vector<uint32_t>> snapshots; // object start -> words
    bool moved = false;
    std::string now;
    for (int slot = 0; slot < kSlotCount; ++slot) {
        const uint32_t pane = SlotPane(slot);
        if (pane == 0 || pane == lastPane[slot]) continue;
        lastPane[slot] = pane;
        moved = true;
        char item[48];
        std::snprintf(item, sizeof item, " slot %d %s (%08X)", slot, ReadName(pane + kPaneName).c_str(), pane);
        now += item;
    }
    if (!moved) return;
    struct Obj { uint32_t start; uint16_t profile; };
    std::vector<Obj> objs;
    ForEachObject([&](uint32_t owner, uint16_t profile) {
        objs.push_back({owner, profile});
        return true;
    });
    std::sort(objs.begin(), objs.end(), [](const Obj& a, const Obj& b) { return a.start < b.start; });
    std::printf("[menu-mouse] index watch: cursor now%s\n", now.c_str());
    std::map<uint32_t, std::vector<uint32_t>> next;
    for (size_t k = 0; k < objs.size(); ++k) {
        const Obj& o = objs[k];
        if (o.profile < 690 || o.profile > 760) continue;
        const uint32_t end = k + 1 < objs.size() ? objs[k + 1].start : o.start + 0x2000;
        const uint32_t words = std::min<uint32_t>((end - o.start) / 4, 0x2000 / 4);
        std::vector<uint32_t> w(words);
        for (uint32_t n = 0; n < words; ++n) w[n] = Memory::Read32(o.start + n * 4);
        auto it = snapshots.find(o.start);
        if (it != snapshots.end()) {
            std::string changed;
            for (uint32_t n = 0; n < words && n < it->second.size(); ++n) {
                if (w[n] != it->second[n] && w[n] < 32 && it->second[n] < 32) {
                    char item[40];
                    std::snprintf(item, sizeof item, " +0x%X:%u->%u", n * 4, it->second[n], w[n]);
                    changed += item;
                }
            }
            if (!changed.empty()) {
                std::printf("[menu-mouse]   object %08X (profile %u, %u bytes):%s\n", o.start, o.profile, words * 4, changed.c_str());
            }
        }
        next[o.start] = std::move(w);
    }
    snapshots = std::move(next);
}

// NSMBW_DUMP_PROFILE_LAYOUTS=<profile>[,<profile>...]: logs each layout owned by objects of those
// profiles (f_profile_name order: COURSE_SELECT_MENU 693 ... ) whenever its root pane turns
// visible, with its shown panes - for menus without the shared cursor, whose objects exist from the
// scene's start and are only shown when opened.
void DumpProfileLayouts() {
    static const std::vector<uint16_t> profiles = [] {
        std::vector<uint16_t> v;
        const char* s = std::getenv("NSMBW_DUMP_PROFILE_LAYOUTS");
        while (s && *s) {
            char* end = nullptr;
            v.push_back(uint16_t(std::strtoul(s, &end, 10)));
            if (end == s) break;
            s = *end == ',' ? end + 1 : end;
        }
        return v;
    }();
    if (profiles.empty()) return;
    static double next = 0;
    const double now = ImGui::GetTime();
    if (now < next) return;
    next = now + 0.25;
    static std::map<uint32_t, bool> shown;
    std::vector<uint32_t> owners;
    const std::vector<uint32_t> roots = RootsOwnedBy(profiles, &owners);
    for (size_t i = 0; i < roots.size(); ++i) {
        const uint32_t root = roots[i];
        const bool visible = ShownInTree(root) && HasShownChild(root);
        bool& was = shown[root];
        if (visible == was) continue;
        was = visible;
        std::printf("[menu-mouse] profile layout %08X (object %08X, profile %u) %s\n", root, owners[i],
                    uint16_t(Memory::Read32(owners[i] + 8u) >> 16), visible ? "shown:" : "hidden");
        if (!visible) continue;
        struct Item { uint32_t pane; int depth; };
        std::vector<Item> stack{{root, 0}};
        int budget = 600;
        while (!stack.empty() && --budget > 0) {
            const Item it = stack.back();
            stack.pop_back();
            if ((Memory::Read8(it.pane + kPaneFlag) & 1) == 0) continue;
            Rect r;
            if (LivePaneRect(it.pane, r) && r.x1 - r.x0 > 1 && r.y1 - r.y0 > 1) {
                std::printf("[menu-mouse]   %*s%s (%.0f,%.0f)-(%.0f,%.0f)\n", it.depth * 2, "", r.name.c_str(), r.x0, r.y0, r.x1, r.y1);
            }
            std::vector<uint32_t> children;
            const uint32_t head = it.pane + kPaneChildNode;
            uint32_t node = Memory::Read32(head);
            for (int n = 0; n < 256 && node != head && InGuestRam(node); ++n) {
                children.push_back(node - kPaneLink);
                node = Memory::Read32(node);
            }
            for (auto c = children.rbegin(); c != children.rend(); ++c) stack.push_back({*c, it.depth + 1});
        }
    }
}

void DebugDraw(ImVec2 mouseWindow) {
    DumpProfileLayouts();
    static const bool dump = EnvOn("NSMBW_DUMP_MENU_PANES");
    if (dump) DumpMenuPanes();
    static const bool dumpIndex = EnvOn("NSMBW_DUMP_MENU_INDEX");
    if (dumpIndex) DumpMenuIndex();
    static std::string lastSlot[kSlotCount], lastButtons[kSlotCount], lastHover;
    ImDrawList* list = ImGui::GetForegroundDrawList();
    const ImVec2 mouse = ScreenToLayout(mouseWindow);
    std::string hover;
    for (int slot = 0; slot < kSlotCount; ++slot) {
        Rect r;
        const bool active = SlotRect(slot, r);
        char line[160];
        if (active) {
            std::snprintf(line, sizeof line, "%s (%.1f,%.1f)-(%.1f,%.1f)", r.name.c_str(), r.x0, r.y0, r.x1, r.y1);
        } else {
            line[0] = 0;
        }
        if (lastSlot[slot] != line) {
            lastSlot[slot] = line;
            const ImVec2 a = LayoutToScreen(r.x0, r.y1), b = LayoutToScreen(r.x1, r.y0);
            if (active) {
                std::printf("[menu-mouse] cursor slot %d on %s layout (%.1f,%.1f)-(%.1f,%.1f) screen (%.0f,%.0f)-(%.0f,%.0f)\n",
                            slot, r.name.c_str(), r.x0, r.y0, r.x1, r.y1, a.x, a.y, b.x, b.y);
            } else {
                std::printf("[menu-mouse] cursor slot %d off\n", slot);
            }
        }
        // The menu's buttons, live (also while the slot is off for a button-change animation).
        const std::vector<Button> buttons = MenuButtons(slot);
        std::string summary;
        for (const Button& b : buttons) {
            char item[96];
            std::snprintf(item, sizeof item, "%s%s (%.0f,%.0f)-(%.0f,%.0f) ", b.selected ? "*" : "", b.rect.name.c_str(),
                          b.rect.x0, b.rect.y0, b.rect.x1, b.rect.y1);
            summary += item;
            const ImVec2 a = LayoutToScreen(b.rect.x0, b.rect.y1), c = LayoutToScreen(b.rect.x1, b.rect.y0);
            const bool over = mouse.x >= b.rect.x0 && mouse.x <= b.rect.x1 && mouse.y >= b.rect.y0 && mouse.y <= b.rect.y1;
            if (over) {
                hover = b.rect.name;
                list->AddRectFilled(a, c, IM_COL32(255, 255, 0, 70));
            }
            list->AddRect(a, c, IM_COL32(255, 255, 0, 255), 0.0f, 0, 1.5f);
            list->AddText(ImVec2(a.x + 3, a.y + 2), IM_COL32(255, 255, 0, 255), b.rect.name.c_str());
        }
        if (summary != lastButtons[slot]) {
            lastButtons[slot] = summary;
            if (!summary.empty()) std::printf("[menu-mouse] slot %d buttons: %s\n", slot, summary.c_str());
        }
        if (!active) continue;
        // Layout y is up, screen y is down: the rectangle's top-left is (x0, y1).
        const ImVec2 a = LayoutToScreen(r.x0, r.y1), b = LayoutToScreen(r.x1, r.y0);
        const ImU32 color = slot == 0 ? IM_COL32(255, 0, 255, 255) : IM_COL32(0, 255, 255, 255);
        list->AddRect(a, b, color, 0.0f, 0, 3.0f);
        list->AddText(ImVec2(a.x, b.y + 2), color, r.name.c_str());
    }
    if (hover != lastHover) {
        lastHover = hover;
        std::printf("[menu-mouse] mouse over %s\n", hover.empty() ? "nothing" : hover.c_str());
    }
}
} // namespace

// ---- Step (c): the input driver ---------------------------------------------------------------
//
// The mouse never sets a menu's selection itself: it presses what a player would, through player 1's
// action bits (NsmbwControlsReadWpad adds NsmbwMenuMouseBits, next to NSMBW_TEST_INPUT), so each
// menu's sounds, animations, greyed-out buttons and save logic stay the game's.
//
// Two threads. The render thread (Draw, OnSdlEvent) sees the mouse and turns it into events: the
// mouse moved onto a button, clicked one, right-clicked, turned the wheel. The game thread
// (NsmbwMenuMouseBits, once per game frame) owns the presses: towards a target button it sends one
// d-pad step (2 frames), then waits for the cursor to land on a button again (it is off during the
// button-change animation, step (a)); once the target is the selected button and has stayed so for a
// few frames, a click presses 2. The target is set only by moving or clicking the mouse and is
// dropped once reached, so a mouse resting on a button never pulls the cursor back after the player
// moves it with keys or a controller.
//
// Directions are the remote held sideways, as NSMBW_TEST_INPUT's bits: 0x4 screen right, 0x8 left,
// 0x2 up, 0x1 down; 2 (confirm) is 0x100, 1 (back) 0x200. Seen working on the map menu (0x1 moves
// down) and the yes / no window (0x4 / 0x8) on 2026-12-02.
namespace {

constexpr uint32_t kRight = 0x4, kLeft = 0x8, kUp = 0x2, kDown = 0x1, kConfirm = 0x100, kBack = 0x200;

// Press: one press of `wheel`'s bits (Select World). PageArrow: the course list's left / right arrow
// was clicked (`wheel` = kLeft or kRight).
enum class EventKind { Hover, Click, Back, Wheel, Press, PageArrow };
struct Event {
    EventKind kind;
    int slot = -1;
    std::string target;   // for logs; buttons are told apart by their pane (file select's three
    uint32_t pane = 0;    // files share one name)
    float cx = 0, cy = 0; // the target's centre, layout units
    int wheel = 0;
    uint32_t jumpMenu = 0; // JumpFor: the menu's jump id and the target's index in it
    int32_t jumpIndex = -1;
};
std::mutex g_eventMutex;
std::vector<Event> g_events;

// SDL events (main thread) gathered between frames.
struct SdlMouse {
    bool moved = false, click = false, back = false;
    float wheel = 0;
};
SdlMouse g_sdl;

bool LogDriver() {
    static const bool on = EnvOn("NSMBW_DEBUG_MENU_CURSOR") || EnvOn("NSMBW_LOG_MENU_MOUSE");
    return on;
}

// On by default since 2026-12-12 (developer's decision; menus not in the table are left alone).
// NSMBW_MENU_MOUSE=0 turns it off. Self-test runs leave it off unless NSMBW_MENU_MOUSE=1 or a fake
// mouse script asks for it, so a real mouse over the test window can't change a test's presses.
bool DriverEnabled() {
    static const bool on = [] {
        if (std::getenv("NSMBW_DEBUG_MENU_MOUSE") != nullptr) return true;
        if (const char* v = std::getenv("NSMBW_MENU_MOUSE")) return std::strcmp(v, "0") != 0 && *v != 0;
        return std::getenv("NSMBW_AUTO_PRESS_SELFTEST") == nullptr;
    }();
    return on;
}

// NSMBW_DEBUG_MENU_MOUSE=<x>,<y>[@<seconds>][!|?][;...]: a scripted fake mouse in window pixels.
// Each entry moves the mouse there that many seconds after the first world map, or the scene named
// by NSMBW_DEBUG_MENU_MOUSE_SCENE (from the start
// without '@'); '!' also left-clicks, '?' right-clicks, 'u' / 'd' turn the wheel up / down.
struct FakeStep {
    float x = 0, y = 0, at = 0;
    bool timed = false;
    char button = 0;
};
const std::vector<FakeStep>& FakeScript() {
    static const std::vector<FakeStep> steps = [] {
        std::vector<FakeStep> v;
        const char* s = std::getenv("NSMBW_DEBUG_MENU_MOUSE");
        while (s && *s) {
            FakeStep f;
            int used = 0;
            if (std::sscanf(s, "%f,%f%n", &f.x, &f.y, &used) < 2) break;
            s += used;
            if (*s == '@') {
                if (std::sscanf(s, "@%f%n", &f.at, &used) < 1) break;
                f.timed = true;
                s += used;
            }
            if (*s == '!' || *s == '?' || *s == 'u' || *s == 'd') f.button = *s++;
            v.push_back(f);
            if (*s == ';') ++s;
        }
        return v;
    }();
    return steps;
}

// Applies the script's due entries: the fake position (as a move) and any click.
bool FakeMouse(ImVec2& pos, SdlMouse& m) {
    const auto& script = FakeScript();
    if (script.empty()) return false;
    static double mapSince = -1;
    static size_t next = 0;
    static ImVec2 current(-1, -1);
    const double now = ImGui::GetTime();
    // NSMBW_DEBUG_MENU_MOUSE_SCENE=<profile>: time the script from that scene instead (10 = file select).
    static const uint32_t anchorScene = [] {
        const char* v = std::getenv("NSMBW_DEBUG_MENU_MOUSE_SCENE");
        return v ? uint32_t(std::strtoul(v, nullptr, 10)) : 3u;
    }();
    if (mapSince < 0 && g_nsmbwCurrentSceneProfile == anchorScene) mapSince = now;
    while (next < script.size()) {
        const FakeStep& f = script[next];
        if (f.timed && (mapSince < 0 || now - mapSince < f.at)) break;
        current = ImVec2(f.x, f.y);
        m.moved = true;
        if (f.button == '!') m.click = true;
        if (f.button == '?') m.back = true;
        if (f.button == 'u') m.wheel += 1;
        if (f.button == 'd') m.wheel -= 1;
        if (LogDriver()) std::printf("[menu-mouse] fake mouse (%.0f,%.0f)%s\n", f.x, f.y, f.button == '!' ? " click" : f.button == '?' ? " right click" : "");
        ++next;
    }
    pos = current;
    return current.x >= 0;
}

void Push(Event e) {
    std::lock_guard lock(g_eventMutex);
    if (g_events.size() > 64) g_events.erase(g_events.begin());
    g_events.push_back(std::move(e));
}

// Select World (2026-12-17): the worlds are a 3D ring of islands with the chosen one in front, so
// there are no buttons to point at; its 2D layer (WORLD_SELECT_GUIDE, profile 690) has only the
// title, prompts and world number. The mouse uses the screen's own controls: a click on the front
// island presses 2 (picks it), a click left or right of it presses left / right (turns the ring), a
// click on the Back prompt or a right click presses 1, and the wheel turns the ring. The front
// island's area, (-100,-190)-(100,20) in layout units, is measured from a 16:9 screenshot.
constexpr uint16_t kProfileWorldSelectGuide = 690;

bool FeedSelectWorld(ImVec2 p, const SdlMouse& m) {
    uint32_t guide = 0;
    for (const uint32_t root : RootsOwnedBy({kProfileWorldSelectGuide})) {
        if (ShownInTree(root) && HasShownChild(root)) guide = root;
    }
    if (guide == 0) return false;
    if (!(m.click || m.back || m.wheel != 0)) return true;
    Rect back;
    const uint32_t backPane = FindPane(guide, "P_backBase");
    const bool onBack = backPane != 0 && ShownInTree(backPane) && LivePaneRect(backPane, back) && p.x >= back.x0 &&
                        p.x <= back.x1 && p.y >= back.y0 && p.y <= back.y1;
    uint32_t bits = 0;
    if (m.back || (m.click && onBack)) bits = kBack;
    else if (m.wheel != 0) bits = m.wheel > 0 ? kLeft : kRight;
    else if (p.x >= -100 && p.x <= 100 && p.y >= -190 && p.y <= 20) bits = kConfirm;
    else if (p.y >= -190 && p.y <= 120) bits = p.x < 0 ? kLeft : kRight;
    if (bits == 0) return true;
    if (LogDriver()) std::printf("[menu-mouse] select world: press 0x%X\n", bits);
    Event e{EventKind::Press};
    e.wheel = int(bits);
    Push(std::move(e));
    return true;
}

// The Free Mode / Coin Battle course list's page arrows (2026-12-19), in the MULTI_COURSE_SELECT
// layout (profile 701; pane names from the d_basesNP string table). Both are shown only when there
// is a page that way. With keys a page turns when the cursor is on a row's last card and the player
// presses on (dMultiCourseSelect_c::StateID_NextPageScroll), so a click on an arrow does the same:
// the game thread jumps to the row's edge card first (DriverBits, PageArrow).
constexpr uint16_t kProfileMultiCourseSelect = 701;
constexpr uint32_t kCourseListIndex = 0x4F4; // dMultiCourseSelect_c: the card index on the page, 0-9
constexpr uint32_t kCourseListCards = 732;   // its ten card objects (dMultiCourseSelectContents_c*)

uint32_t CourseListObject() {
    uint32_t found = 0;
    ForEachObject([&](uint32_t owner, uint16_t profile) {
        if (profile == kProfileMultiCourseSelect) found = owner;
        return found == 0;
    });
    return found;
}

// Whether the game would put its cursor on card `index` of the page: 0x807994A0's own test, one of
// the card's panes at +584 / +588 shown. A page with fewer courses keeps the missing cards'
// N_courseInfo_00 shown (World 3's bottom row, 2026-12-19), so the pane alone doesn't tell.
bool CourseCardSelectable(uint32_t list, int32_t index) {
    if (list == 0 || index < 0 || index > 9) return false;
    const uint32_t card = Memory::Read32(list + kCourseListCards + 4u * uint32_t(index));
    if (!InGuestRam(card)) return false;
    const uint32_t a = Memory::Read32(card + 584), b = Memory::Read32(card + 588);
    return (InGuestRam(a) && (Memory::Read8(a + kPaneFlag) & 1)) || (InGuestRam(b) && (Memory::Read8(b + kPaneFlag) & 1));
}

// The hint movie list's page arrows are in MODEL_PLAY_ARROW's layout (profile 732), with the same
// pane names; there left / right turn the page from any entry (dModelPlayManager_c KeyWait ->
// LeftRightMoveEndWait, 2026-12-19), so a click only presses that way.
constexpr uint16_t kProfileModelPlayArrow = 732;

// Which page arrow (kLeft / kRight) of the layouts owned by `profile` is shown at p, or 0.
uint32_t PageArrowAt(uint16_t profile, ImVec2 p) {
    static const char* const left[] = {"P_arrowCL_00", "P_arrowL_00"};
    static const char* const right[] = {"P_arrowCR_00", "P_arrowR_00"};
    for (const uint32_t root : RootsOwnedBy({profile})) {
        if (!ShownInTree(root)) continue;
        for (int side = 0; side < 2; ++side) {
            for (const char* name : side == 0 ? left : right) {
                const uint32_t pane = FindPane(root, name);
                Rect r;
                if (pane == 0 || !ShownInTree(pane) || !LivePaneRect(pane, r)) continue;
                constexpr float kPad = 12.0f; // the arrows are small: a little slack around them
                if (p.x >= r.x0 - kPad && p.x <= r.x1 + kPad && p.y >= r.y0 - kPad && p.y <= r.y1 + kPad) {
                    return side == 0 ? kLeft : kRight;
                }
            }
        }
    }
    return 0;
}

// Render thread: turn this frame's mouse into events for the game thread.
void FeedDriver(ImVec2 mouseWindow, const SdlMouse& m) {
    if (!(m.moved || m.click || m.back || m.wheel != 0)) return;
    const ImVec2 p = ScreenToLayout(mouseWindow);
    int hoverSlot = -1, menuSlot = -1;
    Button hover;
    for (int slot = 0; slot < kSlotCount && hoverSlot < 0; ++slot) {
        const std::vector<Button> buttons = MenuButtons(slot);
        if (buttons.empty()) continue;
        if (menuSlot < 0) menuSlot = slot;
        for (const Button& b : buttons) {
            if (p.x >= b.rect.x0 && p.x <= b.rect.x1 && p.y >= b.rect.y0 && p.y <= b.rect.y1) {
                hoverSlot = slot;
                hover = b;
                break;
            }
        }
    }
    if (hoverSlot >= 0 && (m.moved || m.click)) {
        Event e{m.click ? EventKind::Click : EventKind::Hover, hoverSlot, hover.rect.name, hover.pane,
                (hover.rect.x0 + hover.rect.x1) * 0.5f, (hover.rect.y0 + hover.rect.y1) * 0.5f};
        const uint32_t selected = SlotPane(hoverSlot);
        if (const MenuDef* menu = selected != 0 ? MenuFor(ReadName(selected + kPaneName)) : nullptr) {
            std::vector<ImVec2> all; // the centres of the menu's buttons with the hovered one's name
            for (const Button& b : MenuButtons(hoverSlot)) {
                if (b.rect.name == hover.rect.name) all.push_back(ImVec2((b.rect.x0 + b.rect.x1) * 0.5f, (b.rect.y0 + b.rect.y1) * 0.5f));
            }
            const JumpTarget j = JumpFor(*menu, hoverSlot, hover.rect.name, e.cx, e.cy, all);
            e.jumpMenu = j.menu;
            e.jumpIndex = j.index;
            // A course card off this page (the next page's, or one scrolling past) or one without a
            // course is no target.
            if (j.menu == kJumpCourseList && !CourseCardSelectable(CourseListObject(), j.index)) e.pane = 0;
            if (j.menu == kJumpHintList && j.index < 0) e.pane = 0;
        }
        if (e.pane != 0) Push(std::move(e));
    }
    if (m.click && menuSlot >= 0 && hoverSlot < 0) {
        const uint32_t selected = SlotPane(menuSlot);
        const std::string name = selected != 0 ? ReadName(selected + kPaneName) : std::string();
        if (name == "N_courseInfo_00") {
            if (const uint32_t dir = PageArrowAt(kProfileMultiCourseSelect, p)) {
                if (LogDriver()) std::printf("[menu-mouse] course list: %s arrow clicked\n", dir == kLeft ? "left" : "right");
                Event e{EventKind::PageArrow, menuSlot};
                e.wheel = int(dir);
                Push(std::move(e));
                return;
            }
        } else if (name == "P_model1_00") {
            if (const uint32_t dir = PageArrowAt(kProfileModelPlayArrow, p)) {
                if (LogDriver()) std::printf("[menu-mouse] hint list: %s arrow clicked\n", dir == kLeft ? "left" : "right");
                Event e{EventKind::Press, menuSlot};
                e.wheel = int(dir);
                Push(std::move(e));
                return;
            }
        }
    }
    if (menuSlot < 0) { // no shared cursor: Select World, if it shows
        FeedSelectWorld(p, m);
        return; // otherwise right click and wheel only while a game menu shows its cursor
    }
    if (m.back) Push({EventKind::Back, menuSlot});
    if (m.wheel != 0) Push({EventKind::Wheel, menuSlot, {}, 0, 0, 0, m.wheel > 0 ? 1 : -1});
}

// Game thread state.
// The jump the driver asked for with its last press; the menu's selection code takes it once
// (NsmbwMenuMouseTakeJump). Game thread only: set and cleared in DriverBits at the input read,
// taken by the menu's own update later in the same frame.
uint32_t g_jumpMenu = 0;
int32_t g_jumpIndex = -1;
int g_jumpAge = 0;

struct Drive {
    int slot = -1;
    uint32_t jumpMenu = 0;
    int32_t jumpIndex = -1;
    std::string target;
    uint32_t pane = 0;
    float cx = 0, cy = 0;
    bool press = false;
    int holdFrames = 0;
    uint32_t holdBits = 0;
    int waitFrames = 0;       // after a press: frames left before the next decision
    uint32_t waitFrom = 0;    // the selected pane when the last step was sent
    int steps = 0;            // steps sent towards this target
    int releaseFrames = 0;    // frames with nothing pressed before the next press
    bool stepping = false;    // the last press was a d-pad step towards the target
    uint32_t frame = 0;       // game frames, for the log
    struct Queued {
        uint32_t bits = 0;
        uint32_t jumpMenu = 0; // a step whose press also asks the menu for a jump
        int32_t jumpIndex = -1;
        bool pageTurn = false; // the course list's page-turn press: resent until the page changes
    };
    std::vector<Queued> queued; // one-shot presses (back, wheel, page arrows)
    // A page-turn press in flight (course list): its direction, the page and card it was sent from,
    // and how many more times it may be sent.
    uint32_t turnDir = 0, turnPage = 0;
    int32_t turnCard = -1;
    int turnTries = 0;
};
Drive g_drive;

// Fast-forwarding the menu's animations (2026-12-12, developer: "remove all delay"). Each step makes
// a menu play its button-change animation and ignore input until the layout says it is over
// (dYesNoWindow_c::executeState_ButtonChangeAnimeEndWait waits for !mLayout.isAnime(-1)). isAnime is
// a leaf the translator inlined into 42 callers, so it can't be overridden; instead the running
// one-shot animations of the layouts involved are moved to one frame before their last, and the
// game's own LytBase_c::AnimePlay then plays the last frame (applying the final pose) and ends them
// on the next update, as if they had run out. Looping animations are left alone.
// d2d LytBase_c (d_lytbase.hpp; offsets from the translated getRootPane 0x80007220, AnimePlay
// 0x800C9650 and isAnime 0x800C9700): root pane +32, AnmGroup_c array +388 (40 bytes each, its
// FrameCtrl_c pointer first), enabled flags (bool array) +392, group count +400. m2d::FrameCtrl_c
// (frame_ctrl.hpp, isStop 0x80163930): end frame +4, current frame +8, rate +16, flags +20 (1 one-shot,
// 2 reverse).
constexpr uint32_t kLytRootPane = 32, kLytGroups = 388, kLytEnabled = 392, kLytGroupCount = 400, kGroupStride = 40;
constexpr uint32_t kFrameEnd = 4, kFrameCurr = 8, kFrameRate = 16, kFrameFlags = 20;

// The LytBase_c whose root pane is `root`: found once per root by looking for the root pointer in
// the live game objects (game thread only; its own cache, not SiblingRoots', which the render thread uses).
// Cached per root (the course list steps across up to three card layouts a frame, 2026-12-19); an
// entry is trusted only while that LytBase_c still points at the root, so a freed menu's slot is
// looked up again.
uint32_t LytBaseFor(uint32_t root) {
    static std::map<uint32_t, uint32_t> cache;
    if (auto it = cache.find(root); it != cache.end()) {
        if (it->second == 0 || Memory::Read32(it->second + kLytRootPane) == root) return it->second;
        cache.erase(it);
    }
    if (cache.size() > 64) cache.clear();
    uint32_t& cachedLyt = cache[root];
    cachedLyt = 0;
    ForEachObject([&](uint32_t owner, uint16_t) {
        for (uint32_t off = kLytRootPane; off < kOwnerScanBytes; off += 4) {
            if (Memory::Read32(owner + off) != root) continue;
            const uint32_t lyt = owner + off - kLytRootPane;
            const uint32_t count = Memory::Read32(lyt + kLytGroupCount);
            if (count == 0 || count > 256 || !InGuestRam(Memory::Read32(lyt + kLytGroups)) ||
                !InGuestRam(Memory::Read32(lyt + kLytEnabled))) {
                continue;
            }
            cachedLyt = lyt;
            return false;
        }
        return true;
    });
    return cachedLyt;
}

void FastForwardAnims(uint32_t pane) {
    static const bool off = EnvOn("NSMBW_MENU_MOUSE_NO_SKIP"); // A/B: the menu's own animation speed
    if (off || !InGuestRam(pane)) return;
    const uint32_t root = RootOf(pane);
    const uint32_t lyt = root != 0 ? LytBaseFor(root) : 0;
    if (lyt == 0) return;
    const uint32_t count = Memory::Read32(lyt + kLytGroupCount);
    const uint32_t groups = Memory::Read32(lyt + kLytGroups), enabled = Memory::Read32(lyt + kLytEnabled);
    for (uint32_t i = 0; i < count; ++i) {
        if (Memory::Read8(enabled + i) == 0) continue;
        const uint32_t fc = Memory::Read32(groups + i * kGroupStride);
        if (!InGuestRam(fc)) continue;
        const uint8_t flags = Memory::Read8(fc + kFrameFlags);
        const float end = Memory::ReadFloat32(fc + kFrameEnd), rate = Memory::ReadFloat32(fc + kFrameRate);
        const float curr = Memory::ReadFloat32(fc + kFrameCurr);
        if (flags == 1) { // one-shot, forwards: its last frame is end - 1
            const float target = std::max(0.0f, end - 1.0f - rate);
            if (curr < target) Memory::WriteFloat32(fc + kFrameCurr, target);
        } else if (flags == 3) { // one-shot, backwards: ends at 0
            if (curr > rate) Memory::WriteFloat32(fc + kFrameCurr, rate);
        }
    }
}

// Presses `bits` for `frames` frames (counting this one), then releases for at least one frame.
void Hold(uint32_t bits, int frames, int waitAfter, uint32_t from) {
    g_drive.holdBits = bits;
    g_drive.holdFrames = frames - 1;
    g_drive.releaseFrames = 1;
    g_drive.waitFrames = waitAfter;
    g_drive.waitFrom = from;
}

void Drop(const char* why) {
    if (LogDriver() && !g_drive.target.empty()) std::printf("[menu-mouse] drop target %s: %s\n", g_drive.target.c_str(), why);
    g_drive.target.clear();
    g_drive.pane = 0;
    g_drive.press = false;
    g_drive.steps = 0;
}

uint32_t DriverBits() {
    Drive& d = g_drive;
    {
        std::lock_guard lock(g_eventMutex);
        for (Event& e : g_events) {
            switch (e.kind) {
            case EventKind::Hover:
            case EventKind::Click:
                if (e.pane != d.pane || e.slot != d.slot) {
                    d.steps = 0;
                    d.press = false;
                }
                d.slot = e.slot;
                d.target = std::move(e.target);
                d.pane = e.pane;
                d.jumpMenu = e.jumpMenu;
                d.jumpIndex = e.jumpIndex;
                d.cx = e.cx;
                d.cy = e.cy;
                if (e.kind == EventKind::Click) d.press = true;
                break;
            case EventKind::Back: d.queued.push_back({kBack}); break;
            case EventKind::Wheel: d.queued.push_back({e.wheel > 0 ? kUp : kDown}); break;
            case EventKind::Press: d.queued.push_back({uint32_t(e.wheel)}); break;
            case EventKind::PageArrow: {
                // Move to the edge card of the cursor's row (a jump), then press on: the page turns.
                // Left turns the page from a row's first card; right from its last card with a course
                // (0x807994A0: the next card missing counts as the row's end).
                const uint32_t dir = uint32_t(e.wheel);
                const uint32_t list = CourseListObject();
                const int32_t index = list != 0 ? int32_t(Memory::Read32(list + kCourseListIndex)) : -1;
                if (index < 0 || index > 9) break;
                int32_t edge = (index / 5) * 5;
                if (dir == kRight) {
                    while (edge < (index / 5) * 5 + 4 && CourseCardSelectable(list, edge + 1)) ++edge;
                }
                if (LogDriver()) {
                    std::printf("[menu-mouse] page arrow: card %d, page %u, row end %d\n", index, Memory::Read32(list + 1280), edge);
                }
                if (edge != index) d.queued.push_back({dir, kJumpCourseList, edge});
                d.queued.push_back({dir, 0, edge, true});
                Drop("page arrow");
                break;
            }
            }
        }
        g_events.clear();
    }
    ++d.frame;
    // A jump not taken by the frame after its press is dropped, so it can never move a later press
    // made with keys or a controller.
    if (g_jumpMenu != 0 && ++g_jumpAge > 1) {
        g_jumpMenu = 0;
        g_jumpIndex = -1;
    }
    if (d.holdFrames > 0) {
        --d.holdFrames;
        return d.holdBits;
    }
    if (d.releaseFrames > 0) { // a press must be released before the next one counts as new
        --d.releaseFrames;
        if (d.stepping) {
            FastForwardAnims(d.waitFrom);
            FastForwardAnims(d.pane);
        }
        return 0;
    }
    Rect sel;
    const bool active = d.slot >= 0 && SlotRect(d.slot, sel);
    // The pane SetPane last put the slot on (nsmbw_select_cursor_pane.cpp): current while it is active.
    const uint32_t current = d.slot >= 0 ? NsmbwSelectCursorSlotPane(uint32_t(d.slot)) : 0;
    if (d.waitFrames > 0) {
        --d.waitFrames;
        if (d.stepping) { // skip the button-change animations of the buttons involved
            FastForwardAnims(d.waitFrom);
            FastForwardAnims(current);
            FastForwardAnims(d.pane);
        }
        // Still on the button we stepped from, or between buttons: keep waiting. Otherwise decide
        // now, in this same frame.
        if (!active || (d.stepping && current == d.waitFrom)) return 0;
        if (!d.stepping) return 0; // after a confirm / back / wheel press: the full wait
        d.waitFrames = 0;
    }
    d.stepping = false;
    if (!d.queued.empty()) {
        const Drive::Queued q = d.queued.front();
        d.queued.erase(d.queued.begin());
        if (LogDriver()) std::printf("[menu-mouse] press 0x%X (%s) at frame %u\n", q.bits, q.bits == kBack ? "back" : q.bits == kConfirm ? "confirm" : q.jumpMenu != 0 ? "jump" : "step", d.frame);
        if (q.jumpMenu != 0) { // a step with a jump: waits for the cursor to land, as a step towards a target does
            g_jumpMenu = q.jumpMenu;
            g_jumpIndex = q.jumpIndex;
            g_jumpAge = 0;
            d.stepping = true;
            Hold(q.bits, 1, 12, active ? current : 0);
            return d.holdBits;
        }
        if (q.pageTurn) {
            // After the jump the menu is in its key-repeat state for a few frames, which drops a new
            // press (2026-12-19: every first page-turn press after a jump was lost); so the press is
            // sent again while the page hasn't changed and the cursor is still on the row's end card.
            const uint32_t list = CourseListObject();
            d.turnDir = q.bits;
            d.turnPage = list != 0 ? Memory::Read32(list + 1280) : 0;
            d.turnCard = q.jumpIndex;
            d.turnTries = 4;
        }
        Hold(q.bits, 2, 12, active ? current : 0);
        return d.holdBits;
    }
    if (d.turnTries > 0) {
        const uint32_t list = CourseListObject();
        if (list != 0 && Memory::Read32(list + 1280) == d.turnPage && int32_t(Memory::Read32(list + kCourseListIndex)) == d.turnCard) {
            --d.turnTries;
            if (LogDriver()) std::printf("[menu-mouse] page not turned yet: press 0x%X again at frame %u\n", d.turnDir, d.frame);
            Hold(d.turnDir, 2, 12, active ? current : 0);
            return d.holdBits;
        }
        d.turnTries = 0;
    }
    if (d.pane == 0 || !active) return 0; // nothing to do, or the cursor is between buttons
    if (current == d.pane) {
        if (!d.press) {
            if (LogDriver()) std::printf("[menu-mouse] reached %s at frame %u\n", d.target.c_str(), d.frame);
            Drop("reached");
            return 0;
        }
        if (LogDriver()) std::printf("[menu-mouse] press 2 on %s at frame %u\n", d.target.c_str(), d.frame);
        Hold(kConfirm, 2, 20, current);
        Drop("pressed");
        return d.holdBits;
    }
    if (++d.steps > 12) {
        Drop("no progress after 12 steps");
        return 0;
    }
    const float scx = (sel.x0 + sel.x1) * 0.5f, scy = (sel.y0 + sel.y1) * 0.5f;
    const float dx = d.cx - scx, dy = d.cy - scy;
    const uint32_t dir = std::fabs(dx) > std::fabs(dy) ? (dx > 0 ? kRight : kLeft) : (dy > 0 ? kUp : kDown);
    if (LogDriver()) {
        std::printf("[menu-mouse] step 0x%X from %s towards %s (%d) at frame %u\n", dir, sel.name.c_str(), d.target.c_str(),
                    d.steps, d.frame);
    }
    // One frame down, then wait (up to 12 frames) for the cursor to land on another button; a step
    // the menu dropped is sent again at the next decision.
    d.stepping = true;
    if (d.jumpMenu != 0) { // the menu's selection code turns this press into a jump to the target
        g_jumpMenu = d.jumpMenu;
        g_jumpIndex = d.jumpIndex;
        g_jumpAge = 0;
        if (LogDriver()) std::printf("[menu-mouse] jump request: menu %u index %d\n", d.jumpMenu, d.jumpIndex);
    }
    Hold(dir, 1, 12, current);
    return d.holdBits;
}

} // namespace

void OnSdlEvent(const SDL_Event& e) noexcept {
    // A mouse button the player has bound to an action (Options > Controls) does that action
    // instead (nsmbw_controls.cpp).
    if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && NsmbwControlsMouseButtonBound(e.button.button)) return;
    switch (e.type) {
    case SDL_EVENT_MOUSE_MOTION: g_sdl.moved = true; break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (e.button.button == SDL_BUTTON_LEFT) g_sdl.click = true;
        else if (e.button.button == SDL_BUTTON_RIGHT) g_sdl.back = true;
        break;
    case SDL_EVENT_MOUSE_WHEEL: g_sdl.wheel += e.wheel.y; break;
    default: break;
    }
}

void Draw() noexcept {
    static bool reported = false;
    if (!reported) {
        reported = true;
        std::printf("[menu-mouse] mouse in the game's menus: %s\n",
                    DriverEnabled() ? "on" : "off (NSMBW_MENU_MOUSE=0, or a self-test run)");
    }
    SdlMouse m = g_sdl;
    g_sdl = {};
    ImVec2 pos = ImGui::GetIO().MousePos;
    FakeMouse(pos, m);
    if (DriverEnabled()) FeedDriver(pos, m);
    static const bool debug = EnvOn("NSMBW_DEBUG_MENU_CURSOR");
    if (debug) DebugDraw(pos);
}

} // namespace nsmbw_menu_mouse

// The jump for `menu` (JumpMenu ids), taken once, or -1. Called by the menus' selection code on the
// game thread (projects/nsmbw/native: nsmbw_map_options.cpp, nsmbw_pause_options.cpp,
// nsmbw_mouse_*.cpp).
extern "C" int32_t NsmbwMenuMouseTakeJump(uint32_t menu) {
    using namespace nsmbw_menu_mouse;
    if (g_jumpMenu == 0 || g_jumpMenu != menu) return -1;
    const int32_t index = g_jumpIndex;
    g_jumpMenu = 0;
    g_jumpIndex = -1;
    if (LogDriver()) std::printf("[menu-mouse] jump taken: menu %u index %d\n", menu, index);
    return index;
}

// Player 1's presses from the mouse, added to the bound controls' bits (nsmbw_controls.cpp
// NsmbwControlsReadWpad, game thread, once per channel per frame).
extern "C" uint32_t NsmbwMenuMouseBits(uint32_t chan) {
    if (chan != 0 || !nsmbw_menu_mouse::DriverEnabled()) return 0;
    return nsmbw_menu_mouse::DriverBits();
}
