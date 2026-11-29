#pragma once

#include <cstdint>
#include <string>

// The text our own menus show (F10 options, the cutscene-skip and title-quit prompts), in the
// language the game is running in (RuntimeConfigFile::RunningLanguage, the [game] language setting).
// English is the key: T("Display mode") returns the running language's text, or the English it was
// given when there is no entry. Translations in nsmbw_menu_text.cpp (drafted 2026-11-29, see there).
namespace nsmbw_menu_text {
const char* T(const char* english) noexcept;
// printf-style with a translated format: Fmt(T("Player %d"), 2).
std::string Fmt(const char* format, ...);
// The disc's folder prefix for a language code (1 "Eng", 2 "Ger", 3 "Fra", 4 "Spa", 5 "Ita").
const char* LanguageFolderPrefix(uint8_t language) noexcept;
} // namespace nsmbw_menu_text
