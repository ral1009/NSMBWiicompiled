#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

// The title screen's level in another world's look (developer request, 2026-11-29). See
// nsmbw_title_biome.cpp.
namespace nsmbw_title_biome {
// The biomes, in menu order. Index 0 is the game's own grass title.
int BiomeCount() noexcept;
const char* BiomeKey(int biome) noexcept;   // Config.toml spelling: "grass", "desert", ...
const char* BiomeLabel(int biome) noexcept; // English menu text, translated by nsmbw_menu_text::T
const char* BiomeStage(int biome) noexcept; // the disc's course the look is taken from: "/Stage/02-01.arc"
int BiomeArea(int biome) noexcept;          // and its area (1-4)

// Objects from the biome's tileset (slot 1) that the world's own courses stand on the ground: the
// biome's replacement for the grass title's tufts and flowers.
struct Decoration {
    uint16_t object;
    uint8_t width, height; // in tiles
};
std::vector<Decoration> BiomeDecorations(int biome);

// Sprites (map actors) added to the title course for a biome: the sprite number of the course
// format (dActorData_c::l_actor_data_tbl at 0x8030A340 maps it to an actor), its position in course
// units and its six parameter bytes.
struct Sprite {
    uint16_t type;
    uint16_t x, y;
    uint8_t params[6];
};
std::vector<Sprite> BiomeSprites(int biome);

// Called from the DVD generated-files hook (nsmbw_layout_patch.cpp) with one file per biome, all the
// same size, or an empty list when the title could not be rebuilt.
void SetVariants(std::vector<std::filesystem::path> files);
bool Available() noexcept;

// F10 > System > Title screen: 0..BiomeCount()-1 a biome, BiomeCount() random.
int ChoiceCount() noexcept;
int ChoiceIndex() noexcept;
void SetChoiceIndex(int choice);
const char* ChoiceLabel(int choice) noexcept;

// Each ImGui frame (from the options menu's Draw): covers the underwater title's first frames.
void Draw() noexcept;
} // namespace nsmbw_title_biome

// startTitle's structural copy (projects/nsmbw/native/nsmbw_title_start.cpp) calls this right
// before it sets up the title stage, so the stage's file is the chosen biome when it is read.
extern "C" void NsmbwTitleBiomePick();
