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

struct Pack {
    std::string folder;                     // the config id is "custom:<folder>"
    std::string name;                       // shown in the menus
    std::string base = "xbox";              // built-in set that fills in missing files
    std::vector<SDL_GamepadType> forTypes;  // pads this pack is used for under "Auto"
    std::vector<std::string> forNames;      // ... or pads whose SDL name contains one of these (lower case)
    bool forKeyboard = false;               // ... or the keyboard
    std::vector<File> files;
};

// Every valid pack, sorted by folder name. Read from disk on the first call, never again.
const std::vector<Pack>& Packs();

} // namespace nsmbw_custom_glyphs
