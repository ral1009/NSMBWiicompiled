// The launcher's Riivolution mod menu (2026-11-30). Opened from the setup window ("Mods..."), which
// itself opens when Shift is held at start.
//
// How a mod reaches the game: the game DLL's DVDInit applies every folder listed in Config.toml's
// [paths] overlay_roots as a Riivolution "SD card root" (runtime/src/hle/storage/riivolution.cpp):
// it reads <root>\riivolution\*.xml and the player's option choices from
// <root>\riivolution\config\<first 4 letters of the game ID>.xml, Riivolution's own file for them.
// This menu only edits those two things; it never changes how the game loads a mod.
//
// - Installing copies the mod into <user data>\mods\<folder name> and stores it relative to
//   Config.toml ("mods/<name>"), so a portable copy keeps working when moved, and deleting the
//   download does not break the mod.
// - Order: the list is the priority order; where two enabled mods replace the same file, the higher
//   one wins (riivolution.cpp applies the roots in reverse, last registration wins).
// - A new mod starts with each option on its XML default, or its first choice when the XML has none:
//   both packs tested on 2026-11-30 (Wario & Waluigi, Primm Level Pack) give no defaults, so they
//   would otherwise install and change nothing.
// - Mods that patch game code (<memory> patches, or replacement .rel/.dol files) are installed but
//   flagged: the code was translated ahead of time, so those parts cannot work (docs/futureplans.md
//   6a). The game skips such files (dvd.cpp, RegisterFileEntry).
#include "nsmbw_launcher_mods.h"

#include "nsmbw_launcher_setup.h"
#include "runtime_config.h"
#include "nsmbw_mod_config.h"

#include <shobjidl.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace nsmbw_launcher {
namespace {

// ---- Model (shared with the in-game Mods menu: nsmbw_mod_config.cpp) ---------------------------

using nsmbw_mod_config::Comparable;
using nsmbw_mod_config::ConfigXmlPath;
using nsmbw_mod_config::GameId;
using nsmbw_mod_config::HasRiivolutionXml;
using nsmbw_mod_config::Inspect;
using nsmbw_mod_config::LoadMods;
using nsmbw_mod_config::Mod;
using nsmbw_mod_config::ModOption;
using nsmbw_mod_config::ModsDir;
using nsmbw_mod_config::SaveChoices;
using nsmbw_mod_config::SaveEnabled;

std::wstring WidenUtf8(const std::string& text) {
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<size_t>(size > 0 ? size : 0), L'\0');
    if (size > 0) MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
    return wide;
}

std::optional<std::string> ReadText(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

// The folder to install: the one holding riivolution\*.xml, found from what the player picked (that
// folder, its riivolution folder, or the zip's top folder up to three levels above it).
fs::path FindModRoot(const fs::path& picked) {
    std::error_code ec;
    if (HasRiivolutionXml(picked)) return picked;
    if (picked.filename() == "riivolution" && HasRiivolutionXml(picked.parent_path())) return picked.parent_path();
    std::vector<fs::path> level{picked};
    for (int depth = 0; depth < 3; ++depth) {
        std::vector<fs::path> next;
        for (const fs::path& dir : level) {
            for (const auto& e : fs::directory_iterator(dir, ec)) {
                if (!e.is_directory(ec)) continue;
                if (HasRiivolutionXml(e.path())) return e.path();
                next.push_back(e.path());
            }
        }
        level = std::move(next);
    }
    return {};
}

// ---- Actions -------------------------------------------------------------------------------------

HWND g_modsWindow = nullptr;

void Say(const std::wstring& text, UINT icon) {
    std::fwprintf(stderr, L"[launcher][mods] %ls\n", text.c_str());
    if (g_modsWindow != nullptr) MessageBoxW(g_modsWindow, text.c_str(), L"Mods", MB_OK | icon | MB_SETFOREGROUND);
}

// Returns the installed mod's root, or empty on failure / when the player said no.
fs::path InstallMod(const fs::path& picked, bool interactive) {
    const fs::path source = FindModRoot(picked);
    if (source.empty()) {
        Say(L"No Riivolution mod found there: pick the folder that contains the \"riivolution\" folder "
            L"(with the mod's .xml file inside).", MB_ICONWARNING);
        return {};
    }
    Mod probe;
    probe.root = source;
    Inspect(probe);
    if (probe.xmlCount == 0) {
        Say(L"The mod's .xml file could not be read as a Riivolution patch.", MB_ICONWARNING);
        return {};
    }
    if (!probe.forThisGame) {
        Say(L"This mod is not for your copy of New Super Mario Bros. Wii (game ID " + WidenUtf8(GameId()) +
                L"). It may be for another game or another region.", MB_ICONWARNING);
        return {};
    }
    const fs::path dest = ModsDir() / source.filename();
    std::error_code ec;
    const bool alreadyHere = Comparable(source) == Comparable(dest);
    std::optional<std::string> keptChoices;
    if (!alreadyHere && fs::exists(dest, ec)) {
        if (interactive &&
            MessageBoxW(g_modsWindow, (L"A mod named \"" + dest.filename().wstring() + L"\" is already installed. "
                                       L"Replace it with this one? Your option choices are kept.").c_str(),
                        L"Mods", MB_YESNO | MB_ICONQUESTION) != IDYES) {
            return {};
        }
        keptChoices = ReadText(ConfigXmlPath(dest));
        fs::remove_all(dest, ec);
        if (ec) {
            Say(L"Could not remove the old copy in " + dest.wstring() + L".", MB_ICONERROR);
            return {};
        }
    }
    if (!alreadyHere) {
        fs::create_directories(dest, ec);
        const int code = RunWithWaitWindow(L"robocopy \"" + source.wstring() + L"\" \"" + dest.wstring() +
                                               L"\" /E /NFL /NDL /NJH /NJS /NP",
                                           L"\r\n  Copying the mod...");
        if (code < 0 || code >= 8) {  // robocopy: below 8 is success
            Say(L"The mod could not be copied to " + dest.wstring() + L" (is the drive full?).", MB_ICONERROR);
            return {};
        }
    }
    if (keptChoices) {
        std::ofstream(ConfigXmlPath(dest), std::ios::binary | std::ios::trunc) << *keptChoices;
    } else if (!fs::exists(ConfigXmlPath(dest), ec)) {
        Mod mod;
        mod.root = dest;
        Inspect(mod);
        for (ModOption& o : mod.options) {
            if (o.choice == 0 && !o.choices.empty()) o.choice = 1;
        }
        SaveChoices(mod);
    }
    return dest;
}

// Puts the newly installed mod first (highest priority) and enabled.
void EnableFirst(const fs::path& root) {
    std::vector<Mod> mods = LoadMods();
    const std::string key = Comparable(root);
    auto it = std::find_if(mods.begin(), mods.end(), [&](const Mod& m) { return Comparable(m.root) == key; });
    if (it == mods.end()) return;
    Mod m = std::move(*it);
    mods.erase(it);
    m.enabled = true;
    mods.insert(mods.begin(), std::move(m));
    SaveEnabled(mods);
}

// ---- The window ----------------------------------------------------------------------------------

enum : int {
    kModList = 200,
    kModEnabled,
    kModAdd,
    kModRemove,
    kModUp,
    kModDown,
    kOptList,
    kChoice,
    kModNote,
    kModPath,
    kClose = IDCANCEL,
};

struct ModsUi {
    float scale = 1.0f;
    HFONT font = nullptr;
    std::vector<Mod> mods;
    bool done = false;
} g_ui;

int S(int v) { return static_cast<int>(v * g_ui.scale + 0.5f); }

HWND Add(HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id) {
    HWND c = CreateWindowExW(cls == std::wstring(L"LISTBOX") ? WS_EX_CLIENTEDGE : 0, cls, text,
                             WS_CHILD | WS_VISIBLE | style, S(x), S(y), S(w), S(h), parent,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
    SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(g_ui.font), TRUE);
    return c;
}

int SelectedMod(HWND hwnd) {
    const LRESULT i = SendDlgItemMessageW(hwnd, kModList, LB_GETCURSEL, 0, 0);
    return (i == LB_ERR || i >= static_cast<LRESULT>(g_ui.mods.size())) ? -1 : static_cast<int>(i);
}

int SelectedOption(HWND hwnd, const Mod& mod) {
    const LRESULT i = SendDlgItemMessageW(hwnd, kOptList, LB_GETCURSEL, 0, 0);
    return (i == LB_ERR || i >= static_cast<LRESULT>(mod.options.size())) ? -1 : static_cast<int>(i);
}

std::wstring ChoiceText(const ModOption& o) {
    return o.choice == 0 ? std::wstring(L"Off") : WidenUtf8(o.choices[o.choice - 1]);
}

void FillChoice(HWND hwnd) {
    HWND combo = GetDlgItem(hwnd, kChoice);
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    const int m = SelectedMod(hwnd);
    const int o = m < 0 ? -1 : SelectedOption(hwnd, g_ui.mods[size_t(m)]);
    EnableWindow(combo, o >= 0);
    if (o < 0) return;
    const ModOption& opt = g_ui.mods[size_t(m)].options[size_t(o)];
    SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Off"));
    for (const auto& c : opt.choices) SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(WidenUtf8(c).c_str()));
    SendMessageW(combo, CB_SETCURSEL, opt.choice, 0);
}

void FillOptions(HWND hwnd, int keepOption = -1) {
    HWND list = GetDlgItem(hwnd, kOptList);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    const int m = SelectedMod(hwnd);
    std::wstring note, path;
    if (m >= 0) {
        const Mod& mod = g_ui.mods[size_t(m)];
        for (const ModOption& o : mod.options) {
            const std::wstring line = WidenUtf8(o.label) + L"  =  " + ChoiceText(o);
            SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(line.c_str()));
        }
        if (keepOption < 0 && !mod.options.empty()) keepOption = 0;
        if (keepOption >= 0) SendMessageW(list, LB_SETCURSEL, keepOption, 0);
        CheckDlgButton(hwnd, kModEnabled, mod.enabled ? BST_CHECKED : BST_UNCHECKED);
        path = mod.root.wstring();
        if (mod.missing) {
            note += L"This folder no longer exists. Remove the mod, or put the folder back.\r\n";
        } else if (!mod.forThisGame) {
            note += L"Not for this disc (game ID " + WidenUtf8(GameId()) + L"): the game will ignore it.\r\n";
        } else if (mod.options.empty()) {
            note += L"This mod has no options.\r\n";
        }
        // Memory patches that change data are applied by the game; only those that change code are
        // left out, and which is which is only known once the game reads its DOL, so they are
        // described as "may". Code files (.rel/.dol) are always left out.
        if (mod.codeFiles > 0) {
            note += L"Warning: this mod replaces game code files (" + std::to_wstring(mod.codeFiles) +
                    L"). This port cannot run changed code, so those files are left out and the mod may not work "
                    L"as intended.\r\n";
        }
        if (mod.memoryPatches > 0) {
            note += L"This mod also patches the game's memory (" + std::to_wstring(mod.memoryPatches) +
                    L" place(s)). Patches to data work; patches to code are left out (F10 > System says so).";
        }
    }
    SetDlgItemTextW(hwnd, kModPath, path.c_str());
    SetDlgItemTextW(hwnd, kModNote, note.c_str());
    EnableWindow(GetDlgItem(hwnd, kModEnabled), m >= 0);
    EnableWindow(GetDlgItem(hwnd, kModRemove), m >= 0);
    EnableWindow(GetDlgItem(hwnd, kModUp), m > 0);
    EnableWindow(GetDlgItem(hwnd, kModDown), m >= 0 && m + 1 < static_cast<int>(g_ui.mods.size()));
    FillChoice(hwnd);
}

void FillMods(HWND hwnd, int select) {
    HWND list = GetDlgItem(hwnd, kModList);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    for (const Mod& m : g_ui.mods) {
        const std::wstring line = std::wstring(m.enabled ? L"[on]   " : L"[off]   ") + WidenUtf8(m.name);
        SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(line.c_str()));
    }
    if (!g_ui.mods.empty()) {
        select = std::clamp(select, 0, static_cast<int>(g_ui.mods.size()) - 1);
        SendMessageW(list, LB_SETCURSEL, select, 0);
    }
    FillOptions(hwnd);
}

void Reload(HWND hwnd, const fs::path& select) {
    g_ui.mods = LoadMods();
    int index = 0;
    if (!select.empty()) {
        const std::string key = Comparable(select);
        for (size_t i = 0; i < g_ui.mods.size(); ++i) {
            if (Comparable(g_ui.mods[i].root) == key) index = static_cast<int>(i);
        }
    }
    FillMods(hwnd, index);
}

fs::path PickFolder(HWND owner) {
    fs::path result;
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return result;
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_PICKFOLDERS);
    dlg->SetTitle(L"Pick the mod's folder (the one containing \"riivolution\"), or the folder you unzipped it to");
    IShellItem* item = nullptr;
    if (SUCCEEDED(dlg->Show(owner)) && SUCCEEDED(dlg->GetResult(&item))) {
        PWSTR name = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &name))) {
            result = name;
            CoTaskMemFree(name);
        }
        item->Release();
    }
    dlg->Release();
    return result;
}

void OnCommand(HWND hwnd, int id, int code) {
    const int m = SelectedMod(hwnd);
    switch (id) {
    case kModList:
        if (code == LBN_SELCHANGE) FillOptions(hwnd);
        return;
    case kOptList:
        if (code == LBN_SELCHANGE) FillChoice(hwnd);
        return;
    case kChoice:
        if (code == CBN_SELCHANGE && m >= 0) {
            Mod& mod = g_ui.mods[size_t(m)];
            const int o = SelectedOption(hwnd, mod);
            if (o < 0) return;
            mod.options[size_t(o)].choice = static_cast<uint32_t>(SendDlgItemMessageW(hwnd, kChoice, CB_GETCURSEL, 0, 0));
            if (!SaveChoices(mod)) Say(L"Could not save the choice in " + ConfigXmlPath(mod.root).wstring() + L".", MB_ICONERROR);
            FillOptions(hwnd, o);
        }
        return;
    case kModEnabled:
        if (m >= 0) {
            g_ui.mods[size_t(m)].enabled = IsDlgButtonChecked(hwnd, kModEnabled) == BST_CHECKED;
            if (!SaveEnabled(g_ui.mods)) Say(L"Could not save Config.toml.", MB_ICONERROR);
            FillMods(hwnd, m);
        }
        return;
    case kModUp:
    case kModDown: {
        const int other = id == kModUp ? m - 1 : m + 1;
        if (m < 0 || other < 0 || other >= static_cast<int>(g_ui.mods.size())) return;
        std::swap(g_ui.mods[size_t(m)], g_ui.mods[size_t(other)]);
        SaveEnabled(g_ui.mods);
        FillMods(hwnd, other);
        return;
    }
    case kModAdd: {
        const fs::path picked = PickFolder(hwnd);
        if (picked.empty()) return;
        const fs::path root = InstallMod(picked, true);
        // RunWithWaitWindow (the copy) re-enables and fronts the setup window; this one is still modal.
        EnableWindow(GetWindow(hwnd, GW_OWNER), FALSE);
        SetForegroundWindow(hwnd);
        if (root.empty()) return;
        EnableFirst(root);
        Reload(hwnd, root);
        return;
    }
    case kModRemove: {
        if (m < 0) return;
        const Mod mod = g_ui.mods[size_t(m)];
        const std::wstring text =
            mod.managed ? L"Remove \"" + WidenUtf8(mod.name) + L"\"? Its copy in " + mod.root.wstring() +
                              L" is deleted (the download you installed it from is not touched)."
                        : L"Stop using \"" + WidenUtf8(mod.name) + L"\"? Its folder " + mod.root.wstring() + L" is not deleted.";
        if (MessageBoxW(hwnd, text.c_str(), L"Mods", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
        g_ui.mods.erase(g_ui.mods.begin() + m);
        SaveEnabled(g_ui.mods);
        if (mod.managed) {
            std::error_code ec;
            fs::remove_all(mod.root, ec);
            if (ec) Say(L"Could not delete " + mod.root.wstring() + L": " + WidenUtf8(ec.message()), MB_ICONWARNING);
        }
        Reload(hwnd, {});
        return;
    }
    case kClose:
    case IDOK:  // Enter (IsDialogMessage sends IDOK in a plain window)
        g_ui.done = true;
        return;
    }
}

LRESULT CALLBACK ModsWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_COMMAND:
        OnCommand(hwnd, LOWORD(wParam), HIWORD(wParam));
        return 0;
    case WM_CLOSE:
        g_ui.done = true;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void BuildControls(HWND hwnd) {
    // 96-DPI units, client area 600 x 420.
    Add(hwnd, L"STATIC",
        L"Riivolution mods for this game. Mods higher in the list win where two change the same file. "
        L"Changes are saved at once and apply the next time the game starts.",
        SS_LEFT, 12, 8, 576, 34, -1);
    Add(hwnd, L"LISTBOX", L"", WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, 12, 46, 260, 246, kModList);
    Add(hwnd, L"BUTTON", L"Enabled", WS_TABSTOP | BS_AUTOCHECKBOX, 12, 298, 120, 22, kModEnabled);
    Add(hwnd, L"BUTTON", L"Add mod...", WS_TABSTOP | BS_PUSHBUTTON, 12, 326, 96, 28, kModAdd);
    Add(hwnd, L"BUTTON", L"Remove", WS_TABSTOP | BS_PUSHBUTTON, 114, 326, 72, 28, kModRemove);
    Add(hwnd, L"BUTTON", L"Up", WS_TABSTOP | BS_PUSHBUTTON, 192, 326, 38, 28, kModUp);
    Add(hwnd, L"BUTTON", L"Down", WS_TABSTOP | BS_PUSHBUTTON, 234, 326, 38, 28, kModDown);

    Add(hwnd, L"BUTTON", L"Options", BS_GROUPBOX, 284, 40, 304, 182, -1);
    Add(hwnd, L"LISTBOX", L"", WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, 296, 62, 280, 114, kOptList);
    Add(hwnd, L"STATIC", L"Choice:", SS_LEFT, 296, 188, 50, 20, -1);
    Add(hwnd, L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, 350, 184, 226, 200, kChoice);
    Add(hwnd, L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_PATHELLIPSIS, 284, 230, 304, 20, kModPath);
    Add(hwnd, L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 284, 254, 304, 100, kModNote);

    Add(hwnd, L"BUTTON", L"Close", WS_TABSTOP | BS_DEFPUSHBUTTON, 492, 380, 96, 30, kClose);
}

}  // namespace

std::wstring ModsSummary() {
    const std::vector<Mod> mods = LoadMods();
    if (mods.empty()) return L"No mods installed. Riivolution mods that replace levels, graphics or text work; mods "
                             L"that change the game's code (such as Newer) do not.";
    std::wstring on;
    size_t count = 0;
    for (const Mod& m : mods) {
        if (!m.enabled) continue;
        on += (count++ ? L", " : L"") + WidenUtf8(m.name);
    }
    return std::to_wstring(mods.size()) + (mods.size() == 1 ? L" mod installed, " : L" mods installed, ") +
           (count == 0 ? L"none on." : std::to_wstring(count) + L" on: " + on);
}

bool AddModScripted(const fs::path& picked) {
    const fs::path root = InstallMod(picked, false);
    if (root.empty()) return false;
    EnableFirst(root);
    std::fwprintf(stderr, L"[launcher][mods] installed and enabled %ls\n", root.wstring().c_str());
    return true;
}

void RunModsWindow(HWND owner, float scale, HFONT font) {
    g_ui = ModsUi{};
    g_ui.scale = scale;
    g_ui.font = font;
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = ModsWndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"NSMBWCompiledMods";
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    RegisterClassExW(&wc);

    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    RECT r{0, 0, S(600), S(420)};
    AdjustWindowRectEx(&r, style, FALSE, 0);
    const int w = r.right - r.left, h = r.bottom - r.top;
    RECT o{};
    GetWindowRect(owner, &o);
    g_modsWindow = CreateWindowExW(0, wc.lpszClassName, L"Mods", style, o.left + ((o.right - o.left) - w) / 2,
                                   o.top + ((o.bottom - o.top) - h) / 2, w, h, owner, nullptr, instance, nullptr);
    if (g_modsWindow == nullptr) return;
    BuildControls(g_modsWindow);
    Reload(g_modsWindow, {});
    EnableWindow(owner, FALSE);
    ShowWindow(g_modsWindow, SW_SHOWNORMAL);
    SetForegroundWindow(g_modsWindow);

    MSG msg;
    while (!g_ui.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(g_modsWindow, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(owner, TRUE);
    DestroyWindow(g_modsWindow);
    g_modsWindow = nullptr;
    SetForegroundWindow(owner);
}

}  // namespace nsmbw_launcher
