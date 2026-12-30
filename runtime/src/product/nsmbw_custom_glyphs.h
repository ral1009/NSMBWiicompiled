#pragma once

#include <SDL3/SDL_gamepad.h>

#include <cstdint>
#include <string>
#include <vector>

// Button-icon packs the player adds: <user data>\glyphs\<folder>\<control>.png plus an optional
// glyphs.ini. nsmbw_button_glyphs offers each pack as a "Button prompts" style. See
// docs/futureplans.md 7g for the design.
namespace nsmbw_custom_glyphs {

struct File {
    std::string control;        // the file name without ".png", lower case ("south", "space")
    std::vector<uint8_t> png;   // never freed or moved after loading: aurora and the ImGui cache
                                // key decoded images by this buffer's address
};

// A Dolphin texture-pack file, tex1_<width>x<height>_<hash>_<format>.png: a picture for one of the
// game's own textures, fixed (it does not follow the player's bindings).
struct Texture {
    uint64_t hash = 0;
    uint16_t width = 0, height = 0;
    uint32_t format = 0;
    std::vector<uint8_t> png;   // never freed or moved, as in File
};

struct Pack {
    std::string folder;                     // the config id is "custom:<folder>"
    std::string name;                       // shown in the menus
    std::string base = "xbox";              // built-in set that fills in missing files
    std::vector<SDL_GamepadType> forTypes;  // pads this pack is used for under "Auto"
    std::vector<std::string> forNames;      // ... or pads whose SDL name contains one of these (lower case)
    bool forKeyboard = false;               // ... or the keyboard
    std::vector<File> files;
    std::vector<Texture> textures; // not empty: the game's icons come from these, not from `files`
};

// Every valid pack, sorted by folder name. Read from disk on the first call, never again.
const std::vector<Pack>& Packs();

} // namespace nsmbw_custom_glyphs
