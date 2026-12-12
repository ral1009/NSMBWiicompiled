// The launcher's setup screen (2026-11-14): game files, HD texture pack, and Riivolution mods (the
// Mods window, nsmbw_launcher_mods.cpp, since 2026-11-30). Moved here from the game's own
// first-launch dialogs (the old nsmbw_disc_setup.cpp, release builds only) because the launcher has to know which disc it has before it can choose a game DLL:
// the disc ID in sys\boot.bin picks NSMBWCompiled-<version>.dll.
//
// When it shows: the configured disc is missing or not a supported version, or Shift is held while
// the launcher starts (NSMBW_SETUP_SHOW=1 does the same). Otherwise the game starts directly.
//
// Settings go to the same Config.toml the game reads, through the same header
// (runtime_config.h), before the DLL is loaded: [paths] dvd_root and [video] texture_replacements.
//
// Script hooks, so a test can run every path without clicking:
//   NSMBW_SETUP_IMAGE=<disc image>   extract it with DolphinTool.exe (as the "Disc image..." button)
//   NSMBW_SETUP_FOLDER=<folder>      use an extracted disc folder ("Extracted folder...")
//   NSMBW_SETUP_TEXTURES=<folder>    install that HD pack ("Install pack...")
//   NSMBW_SETUP_MOD=<folder>         install and enable that Riivolution mod ("Mods..." > "Add mod...")
// With any of them set, no window is shown unless Shift / NSMBW_SETUP_SHOW asks for it.
#include "nsmbw_launcher_setup.h"
#include "nsmbw_launcher_mods.h"

#include "nsmbw_disc_revision.h"
#include "nsmbw_disc_import.h"
#include "runtime_config.h"

#include <windows.h>
#include <shobjidl.h>

#include <cstdio>
#include <cstdlib>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

namespace nsmbw_launcher {
namespace {

// ---- Game versions -------------------------------------------------------------------------------

const wchar_t* RegionName(char regionLetter) {
    switch (regionLetter) {
    case 'P': return L"Europe (PAL)";
    case 'E': return L"USA";
    case 'J': return L"Japan";
    case 'K': return L"Korea";
    case 'W': return L"Asia (Taiwan)";
    case 'C': return L"China";
    default: return L"unknown region";
    }
}

std::wstring Widen(std::string_view s) { return std::wstring(s.begin(), s.end()); }

bool IsExtractedDisc(const fs::path& p) {
    std::error_code ec;
    return !p.empty() && fs::is_directory(p / "files", ec) && fs::is_regular_file(p / "sys" / "fst.bin", ec);
}

struct DiscStatus {
    const NsmbwDiscRevision* version = nullptr;
    std::wstring text;                     // shown in the window
};

DiscStatus CheckDisc(const fs::path& root) {
    if (root.empty()) return {nullptr, L"Not set yet. Pick your disc image, or a folder you extracted with Dolphin."};
    if (!IsExtractedDisc(root)) return {nullptr, L"No extracted disc at " + root.wstring() + L" (no sys and files folders)."};
    std::ifstream in(root / "sys" / "boot.bin", std::ios::binary);
    char header[8]{};
    if (!in.read(header, sizeof(header))) return {nullptr, L"The disc header (sys\\boot.bin) could not be read."};
    const std::string id(header, 6);
    const int revision = static_cast<unsigned char>(header[7]);
    if (id.compare(0, 3, "SMN") != 0) {
        return {nullptr, L"This is not New Super Mario Bros. Wii (game ID " + Widen(id) + L")."};
    }
    if (const auto* version = FindNsmbwDiscRevision(header)) return {version, Widen(version->label)};
    std::wstring supported;
    for (const auto& version : kNsmbwDiscRevisions) {
        supported += (supported.empty() ? L"" : L", ") + Widen(version.id) + L" revision " +
                     std::to_wstring(version.revision);
    }
    return {nullptr, L"This disc (" + Widen(id) + L" revision " + std::to_wstring(revision) + L", " + RegionName(id[3]) +
                         L") is not supported yet. Supported: " + supported + L"."};
}

// ---- Files and Config.toml -----------------------------------------------------------------------

fs::path ExeDir() { return RuntimeConfigFile::ExecutableDirectory().value_or(fs::current_path()); }

// The game's NsmbwDataDir() (nsmbw_product.cpp): nsmbw_data next to the exe.
fs::path TexturePackDir() { return ExeDir() / "nsmbw_data" / "texture_replacements" / "SMN"; }

bool TexturePackInstalled() {
    std::error_code ec;
    return fs::is_directory(TexturePackDir(), ec) && !fs::is_empty(TexturePackDir(), ec);
}

bool SaveDvdRoot(const fs::path& root) {
    const std::string value = RuntimeConfigFile::PathToUtf8(fs::absolute(root));
    if (!RuntimeConfigFile::WriteSetting("paths", "dvd_root", RuntimeConfigFile::FormatString(value))) return false;
    RuntimeConfigFile::Mutable().dvdRoot = value;
    return true;
}

const char* Env(const char* name) {
    const char* v = std::getenv(name);
    return (v != nullptr && *v != '\0') ? v : nullptr;
}

// ---- Small Win32 helpers -------------------------------------------------------------------------

HWND g_window = nullptr;
bool g_unattendedDisc = false;

void Tell(const std::wstring& text, UINT icon) {
    std::fwprintf(stderr, L"[launcher] %ls\n", text.c_str());
    if (!g_unattendedDisc)
        MessageBoxW(g_window, text.c_str(), L"NSMBWCompiled setup", MB_OK | icon | MB_SETFOREGROUND);
}

std::wstring WidenUtf8(const std::string& text) {
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<size_t>(size > 0 ? size : 0), L'\0');
    if (size > 0) MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
    return wide;
}

// A Config.toml that does not parse (RuntimeConfigFile::ConfigParseError) used to be ignored: the
// game ran on defaults every launch with no message (docs/issues.md, 2026-11-26). Runs before
// anything reads the file, so a reset here gives both the launcher and the game DLL the fresh one.
// Returns false when the player chose to quit and fix it by hand.
bool CheckConfigReadable() {
    const auto error = RuntimeConfigFile::ConfigParseError();
    if (!error) return true;
    const fs::path path = RuntimeConfigFile::ResolveConfigPath();
    fs::path backup = path;
    backup += L".bad";
    std::fwprintf(stderr, L"[launcher] Config.toml could not be read:\n%ls\n", WidenUtf8(*error).c_str());
    if (Env("NSMBW_AUTO_PRESS_SELFTEST")) {
        // Test runs never wait on a dialog; the game falls back to defaults as before.
        return true;
    }
    const std::wstring text =
        L"Your settings file could not be read, so none of its settings would be used:\n\n" + WidenUtf8(*error) +
        L"\n\nA common cause is a backslash inside \"double quotes\": write C:\\\\Games, or use 'single quotes'."
        L"\n\nYes: start with default settings. The broken file is kept as " + backup.filename().wstring() +
        L" next to it.\nNo: quit, so you can fix " + path.wstring() + L" yourself.";
    const int choice = MessageBoxW(nullptr, text.c_str(), L"NSMBWCompiled", MB_YESNO | MB_ICONWARNING | MB_SETFOREGROUND);
    if (choice != IDYES) return false;
    std::error_code ec;
    fs::rename(path, backup, ec);
    if (ec) {
        Tell(L"Could not rename " + path.wstring() + L": " + WidenUtf8(ec.message()), MB_ICONERROR);
        return false;
    }
    std::fwprintf(stderr, L"[launcher] kept the unreadable Config.toml as %ls; starting with defaults\n",
                  backup.wstring().c_str());
    RuntimeConfigFile::EnsureConfigFile();
    return true;
}

fs::path PickPath(bool folder, const wchar_t* title) {
    fs::path result;
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return result;
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | (folder ? FOS_PICKFOLDERS : 0));
    dlg->SetTitle(title);
    if (!folder) {
        const COMDLG_FILTERSPEC filters[] = {{L"Wii disc images (WBFS, ISO, RVZ and others)", L"*.rvz;*.iso;*.wbfs;*.gcz;*.wia;*.ciso"},
                                             {L"WBFS images", L"*.wbfs"},
                                             {L"ISO images", L"*.iso"},
                                             {L"All files", L"*.*"}};
        dlg->SetFileTypes(4, filters);
    }
    IShellItem* item = nullptr;
    if (SUCCEEDED(dlg->Show(g_window)) && SUCCEEDED(dlg->GetResult(&item))) {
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

LRESULT CALLBACK ImportWaitWindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(wparam) == IDCANCEL)) {
        const auto process = reinterpret_cast<HANDLE>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (process && TerminateProcess(process, ERROR_CANCELLED)) {
            EnableWindow(GetDlgItem(hwnd, IDCANCEL), FALSE);
        }
        return 0;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

}  // namespace

// Runs a command line hidden, with a small "please wait" window, and returns its exit code (-1 if
// it can't start). The setup window is disabled meanwhile so it can't start a second job.
// Outside the anonymous namespace because the update install (nsmbw_launcher_update_install.cpp)
// uses it too, to unpack the downloaded zip.
int RunWithWaitWindow(std::wstring cmd, const wchar_t* text, bool cancellable) {
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return -1;
    }
    if (g_window) EnableWindow(g_window, FALSE);
    HWND wait = nullptr;
    if (!g_unattendedDisc) {
        const int x = (GetSystemMetrics(SM_CXSCREEN) - 460) / 2;
        const int y = (GetSystemMetrics(SM_CYSCREEN) - 110) / 2;
        if (cancellable) {
            const HINSTANCE instance = GetModuleHandleW(nullptr);
            WNDCLASSW windowClass{};
            windowClass.lpfnWndProc = ImportWaitWindowProc;
            windowClass.hInstance = instance;
            windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
            windowClass.lpszClassName = L"NSMBWDiscImport";
            RegisterClassW(&windowClass);
            wait = CreateWindowExW(WS_EX_TOPMOST, windowClass.lpszClassName, L"Importing disc",
                                   WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                   x, y, 460, 125, g_window, nullptr, instance, pi.hProcess);
            if (wait) {
                CreateWindowW(L"STATIC", text, WS_CHILD | WS_VISIBLE, 12, 2, 425, 45, wait, nullptr, instance, nullptr);
                CreateWindowW(L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                              350, 52, 82, 28, wait, reinterpret_cast<HMENU>(IDCANCEL), instance, nullptr);
            }
        } else {
            wait = CreateWindowExW(WS_EX_TOPMOST, L"STATIC", text, WS_POPUP | WS_BORDER | WS_VISIBLE,
                                   x, y, 460, 80, g_window, nullptr, nullptr, nullptr);
        }
    }
    while (MsgWaitForMultipleObjects(1, &pi.hProcess, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
    if (wait) DestroyWindow(wait);
    if (g_window) {
        EnableWindow(g_window, TRUE);
        SetForegroundWindow(g_window);
    }
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return static_cast<int>(code);
}

namespace {

// ---- The three actions (shared by the buttons and the script hooks) -----------------------------

// Uses an already-extracted folder. Returns true when it is a supported disc and was saved.
bool UseExtractedFolder(const fs::path& picked) {
    const fs::path root = FindNsmbwDiscRoot(picked);
    if (root.empty()) {
        Tell(L"That folder has no sys and files folders inside. Pick the folder Dolphin extracted the "
             L"Data Partition into.", MB_ICONWARNING);
        return false;
    }
    const DiscStatus status = CheckDisc(root);
    if (status.version == nullptr) {
        Tell(status.text, MB_ICONWARNING);
        return false;
    }
    if (!SaveDvdRoot(root)) {
        Tell(L"Could not save the disc location to Config.toml.", MB_ICONERROR);
        return false;
    }
    return true;
}

bool ExtractDiscImage(const fs::path& image) {
    try {
        NsmbwImageImport import(RuntimeConfigFile::ApplicationDataDirectory() / "discs" / "images", image);
        const auto cached = import.CachedDisc();
        if (!cached.empty()) return UseExtractedFolder(cached);

        const auto exeDir = ExeDir();
        const auto nod = exeDir / "nodtool.exe";
        const auto dolphin = exeDir / "DolphinTool.exe";
        auto extension = image.extension().wstring();
        for (auto& c : extension) c = static_cast<wchar_t>(std::towlower(c));
        const bool useNod = (extension == L".iso" || extension == L".wbfs" || extension == L".rvz") && fs::is_regular_file(nod);
        if (!useNod && !fs::is_regular_file(dolphin)) {
            Tell(L"The disc extractor is missing. Re-extract the application package or choose an extracted disc folder.",
                 MB_ICONERROR);
            return false;
        }
        const auto output = import.Stage();
        const auto quoted = [](const fs::path& path) { return L"\"" + path.wstring() + L"\""; };
        const auto source = quoted(fs::absolute(image));
        const auto target = quoted(output);
        const int code = RunWithWaitWindow(
            useNod ? quoted(nod) + L" extract -q " + source + L" " + target
                   : quoted(dolphin) + L" extract -i " + source + L" -o " + target + L" -g -q",
            L"\r\n  Extracting your disc. This can take a minute.", true);
        if (code == ERROR_CANCELLED) {
            std::fwprintf(stderr, L"[launcher] Disc import cancelled.\n");
            return false;
        }
        const auto root = FindNsmbwDiscRoot(output);
        if (code != 0 || root.empty()) {
            Tell(L"The disc image could not be extracted. Check the image and available disk space.", MB_ICONERROR);
            return false;
        }
        const DiscStatus status = CheckDisc(root);
        if (status.version == nullptr) {
            Tell(status.text, MB_ICONWARNING);
            return false;
        }
        return UseExtractedFolder(import.Publish(root));
    } catch (const std::exception& error) {
        Tell(L"Could not import the disc. " + WidenUtf8(error.what()), MB_ICONERROR);
        return false;
    }
}

// Dolphin HD texture pack: the renderer reads nsmbw_data\texture_replacements\SMN next to the exe
// (aurora texture_replacement.cpp), so the pack's SMN folder is copied there with robocopy (exit
// codes below 8 mean success) and texture_replacements is switched on.
bool InstallTexturePack(const fs::path& picked) {
    std::error_code ec;
    fs::path smn;
    if (picked.filename() == "SMN") smn = picked;
    else if (fs::is_directory(picked / "SMN", ec)) smn = picked / "SMN";
    else if (fs::is_directory(picked / "Load" / "Textures" / "SMN", ec)) smn = picked / "Load" / "Textures" / "SMN";
    if (smn.empty()) {
        Tell(L"No SMN folder found there. Pick the pack's folder (the one containing \"SMN\"), or SMN itself.",
             MB_ICONWARNING);
        return false;
    }
    const int code = RunWithWaitWindow(L"robocopy \"" + smn.wstring() + L"\" \"" + TexturePackDir().wstring() +
                                           L"\" /E /NFL /NDL /NJH /NJS /NP",
                                       L"\r\n  Copying the texture pack - this can take a minute.");
    if (code < 0 || code >= 8) {
        Tell(L"The texture pack could not be copied (is the drive full?).", MB_ICONWARNING);
        return false;
    }
    RuntimeConfigFile::SetTextureReplacements(true);
    return true;
}

// ---- The window ----------------------------------------------------------------------------------

enum ControlId : int {
    kPlay = IDOK,
    kQuit = IDCANCEL,
    kDiscImage = 100,
    kDiscFolder,
    kDiscStatus,
    kDiscPath,
    kPackInstall,
    kPackStatus,
    kPackUse,
    kModsOpen,
    kModsStatus,
};

struct WindowState {
    float scale = 1.0f;
    HFONT font = nullptr;
    bool done = false;
    bool play = false;
} g_state;

int S(int v) { return static_cast<int>(v * g_state.scale + 0.5f); }

HWND AddControl(HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id) {
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, S(x), S(y), S(w), S(h), parent,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
    SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(g_state.font), TRUE);
    return c;
}

void Refresh(HWND hwnd) {
    const fs::path root = RuntimeConfigFile::ResolvedDvdRoot();
    const DiscStatus disc = CheckDisc(root);
    SetDlgItemTextW(hwnd, kDiscStatus, disc.text.c_str());
    // The path gets its own one-line label, shortened in the middle when too long (SS_PATHELLIPSIS);
    // shown only for a good disc, whose status text is one line.
    SetDlgItemTextW(hwnd, kDiscPath, disc.version != nullptr ? root.wstring().c_str() : L"");
    ShowWindow(GetDlgItem(hwnd, kDiscPath), disc.version != nullptr ? SW_SHOW : SW_HIDE);
    EnableWindow(GetDlgItem(hwnd, kPlay), disc.version != nullptr);
    const bool installed = TexturePackInstalled();
    SetDlgItemTextW(hwnd, kPackStatus, installed ? L"Installed." : L"Not installed. The game uses its original textures.");
    EnableWindow(GetDlgItem(hwnd, kPackUse), installed);
    CheckDlgButton(hwnd, kPackUse, installed && RuntimeConfigFile::TextureReplacements(false) ? BST_CHECKED : BST_UNCHECKED);
    SetDlgItemTextW(hwnd, kModsStatus, ModsSummary().c_str());
}

void BuildControls(HWND hwnd) {
    // Layout in 96-DPI units; S() scales to the monitor. Client area 520 x 400.
    AddControl(hwnd, L"BUTTON", L"Game files", BS_GROUPBOX, 12, 8, 496, 112, -1);
    AddControl(hwnd, L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 24, 30, 472, 44, kDiscStatus);
    AddControl(hwnd, L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_PATHELLIPSIS, 24, 52, 472, 20, kDiscPath);
    AddControl(hwnd, L"BUTTON", L"Disc image...", WS_TABSTOP | BS_PUSHBUTTON, 24, 80, 150, 28, kDiscImage);
    AddControl(hwnd, L"BUTTON", L"Extracted folder...", WS_TABSTOP | BS_PUSHBUTTON, 182, 80, 150, 28, kDiscFolder);

    AddControl(hwnd, L"BUTTON", L"HD texture pack (optional)", BS_GROUPBOX, 12, 128, 496, 92, -1);
    AddControl(hwnd, L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 24, 150, 472, 20, kPackStatus);
    AddControl(hwnd, L"BUTTON", L"Install pack...", WS_TABSTOP | BS_PUSHBUTTON, 24, 178, 150, 28, kPackInstall);
    AddControl(hwnd, L"BUTTON", L"Use HD textures", WS_TABSTOP | BS_AUTOCHECKBOX, 190, 182, 200, 22, kPackUse);

    AddControl(hwnd, L"BUTTON", L"Riivolution mods", BS_GROUPBOX, 12, 228, 496, 76, -1);
    AddControl(hwnd, L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 24, 248, 314, 50, kModsStatus);
    AddControl(hwnd, L"BUTTON", L"Mods...", WS_TABSTOP | BS_PUSHBUTTON, 346, 256, 150, 28, kModsOpen);

    AddControl(hwnd, L"STATIC",
               L"Hold Shift while starting NSMBWCompiled to come back here. In the game, F10 opens the settings.",
               SS_LEFT, 12, 314, 496, 34, -1);
    AddControl(hwnd, L"BUTTON", L"Play", WS_TABSTOP | BS_DEFPUSHBUTTON, 308, 358, 96, 30, kPlay);
    AddControl(hwnd, L"BUTTON", L"Quit", WS_TABSTOP | BS_PUSHBUTTON, 412, 358, 96, 30, kQuit);
    Refresh(hwnd);
}

LRESULT CALLBACK SetupWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case kDiscImage: {
            const fs::path image = PickPath(false, L"Pick your New Super Mario Bros. Wii disc image");
            if (!image.empty()) ExtractDiscImage(image);
            Refresh(hwnd);
            return 0;
        }
        case kDiscFolder: {
            const fs::path folder = PickPath(true, L"Pick the extracted disc folder (it contains sys and files)");
            if (!folder.empty()) UseExtractedFolder(folder);
            Refresh(hwnd);
            return 0;
        }
        case kPackInstall: {
            const fs::path folder = PickPath(true, L"Pick the texture pack folder (the one containing SMN)");
            if (!folder.empty()) InstallTexturePack(folder);
            Refresh(hwnd);
            return 0;
        }
        case kModsOpen:
            RunModsWindow(hwnd, g_state.scale, g_state.font);
            Refresh(hwnd);
            return 0;
        case kPlay:
            if (!IsWindowEnabled(GetDlgItem(hwnd, kPlay))) return 0;  // Enter with no disc set
            if (TexturePackInstalled()) {
                const bool use = IsDlgButtonChecked(hwnd, kPackUse) == BST_CHECKED;
                if (use != RuntimeConfigFile::TextureReplacements(false)) RuntimeConfigFile::SetTextureReplacements(use);
            }
            g_state.play = true;
            g_state.done = true;
            return 0;
        case kQuit:
            g_state.done = true;
            return 0;
        }
        break;
    case WM_CLOSE:
        g_state.done = true;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// Per-monitor DPI awareness, so the window is sharp instead of bitmap-stretched. Only called when
// the window is shown. Loaded by name because older SDK headers lack the declarations.
float EnableDpiAwarenessAndGetScale() {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    using SetCtx = BOOL(WINAPI*)(HANDLE);
    using GetDpi = UINT(WINAPI*)();
    if (auto set = reinterpret_cast<SetCtx>(GetProcAddress(user32, "SetProcessDpiAwarenessContext"))) {
        set(reinterpret_cast<HANDLE>(-4));  // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    }
    if (auto get = reinterpret_cast<GetDpi>(GetProcAddress(user32, "GetDpiForSystem"))) {
        return static_cast<float>(get()) / 96.0f;
    }
    return 1.0f;
}

// Returns true when the player pressed Play.
bool RunSetupWindow() {
    g_state.scale = EnableDpiAwarenessAndGetScale();
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    g_state.font = CreateFontIndirectW(&ncm.lfMessageFont);

    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = SetupWndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));  // IDC_ARROW (its macro is the ANSI form here)
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"NSMBWCompiledSetup";
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));  // the exe icon, when branding/nsmbw.ico was embedded
    RegisterClassExW(&wc);

    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r{0, 0, S(520), S(400)};
    AdjustWindowRectEx(&r, style, FALSE, 0);
    const int w = r.right - r.left, h = r.bottom - r.top;
    g_window = CreateWindowExW(0, wc.lpszClassName, L"NSMBWCompiled setup", style,
                               (GetSystemMetrics(SM_CXSCREEN) - w) / 2, (GetSystemMetrics(SM_CYSCREEN) - h) / 2, w, h,
                               nullptr, nullptr, instance, nullptr);
    if (g_window == nullptr) return false;
    BuildControls(g_window);
    ShowWindow(g_window, SW_SHOWNORMAL);
    SetForegroundWindow(g_window);

    MSG msg;
    while (!g_state.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(g_window, &msg)) {  // Tab between controls, Enter = Play, Esc = Quit
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    DestroyWindow(g_window);
    g_window = nullptr;
    DeleteObject(g_state.font);
    return g_state.play;
}

}  // namespace

std::wstring EnsureSetup(bool showWindow, const fs::path& input) {
    RuntimeConfigFile::EnsureConfigFile();
    if (!CheckConfigReadable()) return {};
    if (Env("NSMBW_SETUP_SHOW")) showWindow = true;

    // CoInitialize only for the file dialogs; undone before the game DLL loads, so the game starts
    // with COM as it did before the launcher existed.
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    const bool scripted = !input.empty() || Env("NSMBW_SETUP_IMAGE") || Env("NSMBW_SETUP_FOLDER") ||
                          Env("NSMBW_SETUP_TEXTURES") || Env("NSMBW_SETUP_MOD");
    if (const char* image = Env("NSMBW_SETUP_IMAGE")) ExtractDiscImage(RuntimeConfigFile::PathFromUtf8(image));
    if (const char* folder = Env("NSMBW_SETUP_FOLDER")) UseExtractedFolder(RuntimeConfigFile::PathFromUtf8(folder));
    if (!input.empty()) {
        std::error_code ec;
        g_unattendedDisc = !showWindow;
        bool imported = false;
        if (fs::is_directory(input, ec)) imported = UseExtractedFolder(input);
        else if (fs::is_regular_file(input, ec)) imported = ExtractDiscImage(input);
        else Tell(L"Cannot read the disc image or folder: " + input.wstring(), MB_ICONERROR);
        g_unattendedDisc = false;
        if (!imported) {
            if (SUCCEEDED(com)) CoUninitialize();
            return {};
        }
    }
    if (const char* pack = Env("NSMBW_SETUP_TEXTURES")) InstallTexturePack(RuntimeConfigFile::PathFromUtf8(pack));
    if (const char* mod = Env("NSMBW_SETUP_MOD")) AddModScripted(RuntimeConfigFile::PathFromUtf8(mod));

    DiscStatus disc = CheckDisc(RuntimeConfigFile::ResolvedDvdRoot());
    // A disc extracted on an earlier launch whose Config.toml entry was lost: just re-point at it.
    if (disc.version == nullptr) {
        const fs::path extracted = ExeDir() / "disc";
        if (CheckDisc(extracted).version != nullptr && SaveDvdRoot(extracted)) disc = CheckDisc(extracted);
    }

    bool play = disc.version != nullptr;
    if (showWindow || (!play && !scripted)) {
        if (Env("NSMBW_AUTO_PRESS_SELFTEST") && !showWindow) {
            // A test run must never sit behind a window nobody will click.
            std::fwprintf(stderr, L"[launcher] no playable disc for a self-test run: %ls\n", disc.text.c_str());
            play = false;
        } else {
            play = RunSetupWindow();
            disc = CheckDisc(RuntimeConfigFile::ResolvedDvdRoot());
            play = play && disc.version != nullptr;
        }
    } else if (!play) {
        std::fwprintf(stderr, L"[launcher] scripted setup left no playable disc: %ls\n", disc.text.c_str());
    }

    if (SUCCEEDED(com)) CoUninitialize();
    if (!play) return {};
    std::fwprintf(stderr, L"[launcher] disc: %ls\n", disc.text.c_str());
    return Widen(disc.version->tag);
}

}  // namespace nsmbw_launcher
