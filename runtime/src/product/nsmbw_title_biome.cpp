// Title-screen biomes (developer request, 2026-11-29): the title's flat level in the look of another
// world, chosen in F10 > System > Title screen, or a random one each time the title loads.
//
// How the title loads (NSMBW-Decomp, d_s_restart_crsin_static.cpp): dScRestartCrsin_c::startTitle
// (0x801018E0) always sets world 1, stage index 39, which is the disc's /Stage/01-40.arc. That
// course is one area with no sprites and one tile layer: object 0 (the ground's top) and object 1
// (its fill) from tileset slot 1, Pa1_nohara, plus grass tufts and flowers (objects 41-51, which
// only Pa1_nohara has). The logo and the menus are layouts drawn over it.
//
// Every outdoor world's slot-1 tileset has the same object 0 and 1 (by far the most used objects in
// each world's own courses, checked on the PAL disc), so a biome version is the same course with:
//   - tileset slots 0 and 1 taken from that world's first course (02-01, 03-01, ...),
//   - the background file numbers of blocks 4 and 5 (top and bottom background) taken from it,
//   - the grass decorations replaced by the biome's own where it has walk-through ones (other
//     tilesets have other art at 41-51).
//     Which objects: those the world's own courses place standing on its ground, found by scanning
//     every PAL course that uses the tileset (2026-11-29) for small slot-1 objects whose bottom edge
//     meets the top of a wide ground object; the sizes are the ones used most there.
// nsmbw_layout_patch.cpp builds one file per biome from the player's own disc at DVDInit and pads
// them all to one size. The published file table fixes the file's size at boot, so the title's
// path can then be pointed at any variant (RuntimeDvd::RetargetFile) before each title load.
#include "nsmbw_title_biome.h"

#include "nsmbw_va.h"  // NSMBW_VA: guest addresses are PAL rev 1, mapped per version
#include "dvd_generated_files.h"
#include "memory.h"
#include "runtime_config.h"

#include <imgui.h>

#include <algorithm>
#include <chrono>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>

namespace nsmbw_title_biome {
namespace {

struct Biome {
    const char* key;
    const char* label;
    const char* stage;
    int area = 1; // which area of the course: course<area>.bin
};

constexpr std::array<Biome, 10> kBiomes = {{
    {"grass", "Grass", "/Stage/01-01.arc"},
    {"desert", "Desert", "/Stage/02-01.arc"},
    {"snow", "Snow", "/Stage/03-01.arc"},
    {"beach", "Beach", "/Stage/04-01.arc"},
    {"forest", "Forest", "/Stage/05-01.arc"},
    {"mountain", "Mountain", "/Stage/06-01.arc"},
    {"sky", "Sky", "/Stage/07-01.arc"},
    // 8-1's volcano (background 0x0C02). 8-3's redder lavafall cave (0x0D02) was tried for "not
    // enough red"; the developer chose 8-1's volcano, with its embers
    // and World 8's red lighting (2026-11-29).
    {"lava", "Lava", "/Stage/08-01.arc"},
    // Developer request (2026-11-29): 1-2's underground area (Pa0_jyotyu_chika + Pa1_chika,
    // background 0x0302) and 1-4's underwater one (Pa1_suichu, background 0x4D02). Both are area 2.
    {"underground", "Underground", "/Stage/01-02.arc", 2},
    {"underwater", "Underwater", "/Stage/01-04.arc", 2},
}};
using D = Decoration;
// Per biome, in kBiomes order. Grass keeps the disc's own decorations (empty here).
const std::array<std::vector<D>, 10> kDecorations = {{
    {},
    // Desert, beach, mountain and lava: the objects standing on the ground in their courses are
    // solid (sandstone blocks, sand ramps, rock blocks, stone pillars - the title's runners piled up
    // behind them, 2026-11-29 screenshots). Their courses presumably decorate with sprites (not checked),
    // which this course has none of, so their titles have bare ground.
    {},
    {{27, 4, 1}}, // Pa1_setsugen: snow mounds (not 21, a snow-capped brick block)
    {},
    {{41, 1, 1}, {42, 1, 1}, {43, 1, 1}},                                       // Pa1_daishizen: flowers
    {},
    {{31, 1, 1}, {32, 1, 1}, {35, 1, 1}, {36, 1, 1}, {37, 1, 1}, {40, 1, 1}, {33, 1, 1}, {41, 1, 1}, {38, 1, 1}, {39, 1, 1}}, // Pa1_nohara2: grass, flowers
    {},
    {}, // underground: not looked for yet
    {}, // underwater: seaweed is a sprite (kSprites)
}};

// Lava (developer request, 2026-11-29: "a tad bland"): 8-1's sprite 358, OBJ_SPARKS (rising embers),
// with 8-1's parameters (all zero). The title's zone spans x 256..2560, y 272..496.
// Not 293, KAZAN_MGR (8-1's volcano throwing rocks): its rocks hit the runners as they hit players
// in 8-1. Moving where they start was tried (a structural copy of the spawner 0x8081DB60); the
// camera scrolls with the runners, so a rock slides 0.44-0.66 of the screen left while it falls, and
// rocks kept landing on them or too far away. The developer dropped them (2026-11-29).
// Underwater: 1-4 area 2's sprite 138, AC_BG_WATER (the water; 1-4 puts it at its zone's top-left
// with all-zero parameters), at the title zone's top-left, and sprite 453, OBJ_SEAWEED, standing on
// the ground (1-4: 32 below the ground's top edge; parameter byte 5 its size, 0-4). No fish: they
// hurt players.
const std::array<std::vector<Sprite>, 10> kSprites = {{
    {}, {}, {}, {}, {}, {}, {},
    {{358, 512, 416, {}}, {358, 1024, 416, {}}, {358, 1536, 416, {}}, {358, 2048, 416, {}}},
    {},
    {{138, 256, 272, {}},
     {453, 400, 480, {0, 0, 0, 0, 0, 2}}, {453, 470, 480, {}}, {453, 760, 480, {0, 0, 0, 0, 0, 3}},
     {453, 1100, 480, {0, 0, 0, 0, 0, 1}}, {453, 1180, 480, {}}, {453, 1500, 480, {0, 0, 0, 0, 0, 4}},
     {453, 1850, 480, {0, 0, 0, 0, 0, 2}}, {453, 2200, 480, {0, 0, 0, 0, 0, 1}}, {453, 2290, 480, {}}},
}};

constexpr const char* kRandomKey = "random";
constexpr const char* kTitleStage = "/Stage/01-40.arc";

std::vector<std::filesystem::path> g_files; // per biome; empty when not generated
int g_last = -1;                            // the biome served last, so random doesn't repeat it

int ChoiceFromKey(const std::string& key) {
    for (int i = 0; i < int(kBiomes.size()); ++i) {
        if (key == kBiomes[size_t(i)].key) return i;
    }
    return key == kRandomKey ? int(kBiomes.size()) : 0;
}

int g_choice = ChoiceFromKey(RuntimeConfigFile::TitleBiome());
} // namespace

int BiomeCount() noexcept { return int(kBiomes.size()); }
const char* BiomeKey(int biome) noexcept { return kBiomes[size_t(biome)].key; }
const char* BiomeLabel(int biome) noexcept { return kBiomes[size_t(biome)].label; }
const char* BiomeStage(int biome) noexcept { return kBiomes[size_t(biome)].stage; }
int BiomeArea(int biome) noexcept { return kBiomes[size_t(biome)].area; }
std::vector<Decoration> BiomeDecorations(int biome) { return kDecorations[size_t(biome)]; }
std::vector<Sprite> BiomeSprites(int biome) {
    std::vector<Sprite> out = kSprites[size_t(biome)];
    // NSMBW_DEBUG_TITLE_NO_SPRITES=1: none, for A/B screenshots.
    if (std::getenv("NSMBW_DEBUG_TITLE_NO_SPRITES") != nullptr) out.clear();
    return out;
}

void SetVariants(std::vector<std::filesystem::path> files) {
    g_files = files.size() == kBiomes.size() ? std::move(files) : std::vector<std::filesystem::path>{};
    g_last = g_files.empty() ? -1 : 0; // the generator serves the grass variant at boot
}
bool Available() noexcept { return !g_files.empty(); }

int ChoiceCount() noexcept { return int(kBiomes.size()) + 1; }
int ChoiceIndex() noexcept { return g_choice; }
void SetChoiceIndex(int choice) {
    if (choice < 0 || choice >= ChoiceCount()) return;
    g_choice = choice;
    RuntimeConfigFile::SetTitleBiome(choice == int(kBiomes.size()) ? kRandomKey : kBiomes[size_t(choice)].key);
}
const char* ChoiceLabel(int choice) noexcept {
    return choice == int(kBiomes.size()) ? "Random" : kBiomes[size_t(choice)].label;
}

} // namespace nsmbw_title_biome

using namespace nsmbw_title_biome;

extern "C" void NsmbwTitleBiomePick() {
    if (!Available()) return;
    int choice = g_choice;
    // NSMBW_TITLE_BIOME=<key>: a test run's title uses that biome (or "random") whatever is saved.
    if (const char* forced = std::getenv("NSMBW_TITLE_BIOME"); forced != nullptr && *forced != 0) {
        choice = ChoiceFromKey(forced);
    }
    int biome = choice;
    if (choice >= BiomeCount()) {
        static std::mt19937 rng{std::random_device{}()};
        // Never the same random biome twice in a row (a repeat would look like it didn't work). The
        // previous random pick, not g_last: at boot g_last is grass, the file served at DVDInit,
        // which would keep grass from ever being a session's first title now Random is the default.
        static int previous = -1;
        std::uniform_int_distribution<int> pick(0, BiomeCount() - (previous >= 0 ? 2 : 1));
        biome = pick(rng);
        if (previous >= 0 && biome >= previous) ++biome;
        previous = biome;
    }
    if (biome == g_last) return;
    if (RuntimeDvd::RetargetFile(kTitleStage, g_files[size_t(biome)])) {
        g_last = biome;
        std::fprintf(stderr, "[nsmbw][title] biome %s\n", BiomeKey(biome));
    } else {
        std::fprintf(stderr, "[nsmbw][title] biome %s not served\n", BiomeKey(biome));
    }
}

// The underwater title's first frames (developer report, 2026-11-29, both 16:9 and 21:9): for about
// half a second the water effect draws an old, magnified picture (the seafloor tiles, green ground,
// no tint) before it settles. Not the HD pack (same with it off) and not the water appearing late
// (without the water sprite the background is right). The water redraws a capture of the screen,
// and its first frames read that capture before it holds the scene. 1-4 has the same water, but its
// first frames are under the black course-in screen: its entry wipe was correct from its first
// visible frame (40 ms captures). The title's circle wipe starts at once, so they show. As levels
// do, the underwater title stays black until the water has settled (0.75 s from the scene's start,
// the bad frames ended by about 0.5 s), then fades in over 0.2 s.
extern "C" uint32_t g_nsmbwCurrentSceneProfile;
namespace nsmbw_title_biome {
void Draw() noexcept {
    using clock = std::chrono::steady_clock;
    static bool onTitle = false;
    static clock::time_point since{};
    uint32_t mode = 0;
    const bool title = g_nsmbwCurrentSceneProfile == 5 && Memory::TryRead32(NSMBW_VA(0x80315E90u) + 8u, mode) && mode == 2;
    if (title && !onTitle) since = clock::now();
    onTitle = title;
    if (!title || g_last < 0 || std::string(BiomeKey(g_last)) != "underwater") return;
    constexpr double kHold = 0.75, kFade = 0.2;
    const double t = std::chrono::duration<double>(clock::now() - since).count();
    if (t >= kHold + kFade) return;
    const float alpha = t <= kHold ? 1.0f : float(1.0 - (t - kHold) / kFade);
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(0, 0), size, IM_COL32(0, 0, 0, int(std::clamp(alpha, 0.0f, 1.0f) * 255.0f)));
}
} // namespace nsmbw_title_biome
