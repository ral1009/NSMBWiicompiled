#pragma once

#include <aurora/aurora.h>
#include <aurora/event.h>

namespace settings_overlay {
// Apply persistent controller settings once Aurora has discovered host devices.
void InitializeRuntimeSettings() noexcept;
// Draw the F10 settings bar before each Aurora present.
void HandleEvents(const AuroraEvent* events) noexcept;
// Product hook run with every event batch before the overlay handles it (NSMBW: button glyphs).
void SetProductEventHook(void (*hook)(const AuroraEvent* events) noexcept) noexcept;
// Product hook drawn in the "Controller settings" menu in place of the GameCube presets and
// button mapping (NSMBW: action bindings and button icon choice).
void SetProductControllerMenuHook(void (*hook)() noexcept) noexcept;
void Draw() noexcept;
// True while the F10 bar or a product menu is open; game input is held back then (PADBlockInput
// for PAD reads, nsmbw_controls for NSMBW's own reads).
bool InputBlocked() noexcept;

// A product's own full-screen menu (NSMBW: the options menu drawn with the game's art). When one
// is registered, F10 opens it and the F10 bar moves to Shift+F10.
struct ProductMenu {
    // True while the menu is drawn, and also while the key or button that closed it is still
    // held, so that press doesn't reach the game.
    bool (*isOpen)() noexcept;
    void (*setOpen)(bool open) noexcept;
    // Every event batch, open or not (it tracks key releases after closing).
    void (*handleEvents)(const AuroraEvent* events) noexcept;
    // Once per frame inside the ImGui frame, after the F10 bar.
    void (*draw)() noexcept;
    // True while the pointer has no use (playing a course), so it is hidden at once.
    bool (*pointerUnused)() noexcept;
};
void SetProductMenu(const ProductMenu& menu) noexcept;

// Settings shared by the F10 bar and a product menu. Each setter applies the change and saves it
// to Config.toml, the same way the F10 bar always has.
namespace settings {
enum class Volume { Master, Music, SoundEffects, Ui, Voices };
int GetVolume(Volume volume) noexcept; // percent, 0..100
void SetVolume(Volume volume, int percent) noexcept;
bool Muted() noexcept;
void SetMuted(bool muted) noexcept;bool MuteMusicForMedia() noexcept;
void SetMuteMusicForMedia(bool enabled) noexcept;
bool AudioMixWorker() noexcept;
void SetAudioMixWorker(bool enabled) noexcept;
int DisplayMode() noexcept; // AuroraDisplayMode
void SetDisplayMode(int mode) noexcept;
int FrameInterpolation() noexcept; // 0 off, 1 = 120 fps, 2 = 180 fps
void SetFrameInterpolation(int mode) noexcept;
int ResolutionCount() noexcept;
const char* ResolutionLabel(int index) noexcept;
// 6x and 8x are refused while frame interpolation is on (the F10 bar greys them out).
bool ResolutionAllowed(int index) noexcept;
int ResolutionIndex() noexcept; // -1 when the saved scale is not in the list
void SetResolutionIndex(int index) noexcept;
// NSMBW: freeze the level while a player changes size (the game's behaviour; default on). Off
// takes the game's own no-freeze path from the next power change (nsmbw_power_up_freeze.cpp).
bool PowerUpFreeze() noexcept;
void SetPowerUpFreeze(bool enabled) noexcept;
// NSMBW: a death takes no life (nsmbw_infinite_lives.cpp; default off).
bool InfiniteLives() noexcept;
void SetInfiniteLives(bool enabled) noexcept;
// NSMBW: "Deaths N" in a course (nsmbw_death_counter.cpp; default off).
bool DeathCounter() noexcept;
void SetDeathCounter(bool enabled) noexcept;
// What it counts: false = deaths on the current course (resets on entering another), true = every
// death since the game started (2026-12-20; not saved between sessions).
bool DeathCounterAllLevels() noexcept;
void SetDeathCounterAllLevels(bool allLevels) noexcept;
// NSMBW: rows under the world map's lives box for the course under the player: its deaths and best
// time, per save file (nsmbw_course_records.cpp; both default off).
bool MapCourseDeaths() noexcept;
void SetMapCourseDeaths(bool enabled) noexcept;
bool MapBestTime() noexcept;
void SetMapBestTime(bool enabled) noexcept;
// NSMBW: co-op players collide with each other (the game's behaviour; default on). Off: they pass
// through (nsmbw_player_collision.cpp).
bool PlayerCollision() noexcept;
void SetPlayerCollision(bool enabled) noexcept;
// NSMBW: a game-frame timer in a course (nsmbw_level_timer.cpp; default off).
bool LevelTimer() noexcept;
void SetLevelTimer(bool enabled) noexcept;
// NSMBW: the course clock stays at its start value (nsmbw_unlimited_time.cpp; default off). Also
// removes the clock from the course HUD at once (nsmbw_hud_live.cpp).
bool UnlimitedTime() noexcept;
void SetUnlimitedTime(bool enabled) noexcept;
// NSMBW: parts of the course HUD shown (default all; nsmbw_hud_live.cpp, at once).
bool HudCoins() noexcept;
void SetHudCoins(bool shown) noexcept;
bool HudStarCoins() noexcept;
void SetHudStarCoins(bool shown) noexcept;
bool HudScore() noexcept;
void SetHudScore(bool shown) noexcept;
// NSMBW: how the game's own textures are drawn: 0 original, 1 smooth, 2 upscaled. Live.
int TextureFilter() noexcept;
void SetTextureFilter(int mode) noexcept;
// NSMBW: 4x MSAA. Applied at the next start (the render targets and every pipeline depend on it).
bool AntiAliasing() noexcept;
void SetAntiAliasing(bool on) noexcept;
bool ShowFps() noexcept;
void SetShowFps(bool show) noexcept;
// NSMBW aspect ratio presets (16:9, 21:9, 4:3 letterboxed). Saved as [video] aspect_ratio; applies
// after a restart. AspectIndex() is -1 for a saved ratio that is not a preset (a custom "w:h").
int AspectCount() noexcept;
const char* AspectLabel(int index) noexcept;
int AspectIndex() noexcept;
void SetAspectIndex(int index) noexcept;
bool AspectNeedsRestart() noexcept; // saved choice differs from the one this run started with
// NSMBW language choices: the languages the disc has (found from its language folders, English
// first), then "Auto" (the system's) when there is more than one. Saved as [game] language; applies
// after a restart. LanguageCount() is 1 for a disc with a single language (the menu hides the row);
// LanguageIndex() is the entry for the saved choice (0 when it is none of them).
int LanguageCount() noexcept;
const char* LanguageLabel(int index) noexcept;
int LanguageIndex() noexcept;
void SetLanguageIndex(int index) noexcept;
bool HdTextures() noexcept;
void SetHdTextures(bool enabled) noexcept;
bool HdTexturesNeedRestart() noexcept; // no pack was loaded at startup
bool CopyFilterDisabled() noexcept;
void SetCopyFilterDisabled(bool disabled) noexcept;
bool SkipUnreadyPipelines() noexcept;
void SetSkipUnreadyPipelines(bool skip) noexcept;
} // namespace settings
bool StartupScreenVisible() noexcept;
void NotifyStrapInputAccepted() noexcept;
// Opt out of the black "WiiCompiled" title-card overlay entirely. For products (NSMBW) whose
// own guest boot sequence draws real content (the Wii Remote strap warning) as its first frame,
// this card only covers that content and then disappears over it - MKW still wants the card, so
// this is an explicit per-product opt-out rather than a default behavior change.
void DisableStartupScreen() noexcept;
void AdvancePresentedFrame() noexcept;
} // namespace settings_overlay
