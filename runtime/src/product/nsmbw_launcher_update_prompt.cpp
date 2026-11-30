// The "a new version is available" prompt (docs/futureplans.md section 7e, step (c)).
//
// Shown by the launcher after setup and before the game DLL loads, when the update check
// (nsmbw_launcher_update.cpp) found a release newer than this build and the player has not skipped
// that version. It is a Windows task dialog (TaskDialogIndirect, comctl32 v6, which the launcher's
// manifest already selects for the setup window): big command-link buttons with a line of
// explanation each, and the release notes in a section that can be folded away.
//
// Until the download and install steps exist, "Download" opens the release page in the browser and
// closes the launcher, because the player has to replace the files while the game is not running.
// That stays the fallback later for a folder the launcher cannot write to.
//
// "Skip this version" writes the version to <user data>/update_skipped_version; the prompt then
// stays quiet until a release newer than that one appears.
#include "nsmbw_launcher_update.h"

#include "runtime_config.h"

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace nsmbw_launcher {
namespace {

namespace fs = std::filesystem;

constexpr int kDownload = 100;
constexpr int kNotNow = 101;
constexpr int kSkip = 102;

// The task dialog grows to fit its text, so very long notes would make it taller than the screen.
constexpr size_t kMaxNotesChars = 1800;

const char* Env(const char* name) {
    const char* v = std::getenv(name);
    return (v != nullptr && *v != '\0') ? v : nullptr;
}

std::wstring Widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

fs::path SkipFile() { return RuntimeConfigFile::ApplicationDataDirectory() / "update_skipped_version"; }

std::string ReadSkippedVersion() {
    std::ifstream in(SkipFile().c_str());
    std::string v;
    std::getline(in, v);
    return v;
}

void WriteSkippedVersion(const std::string& version) {
    std::error_code ec;
    fs::create_directories(SkipFile().parent_path(), ec);
    std::ofstream(SkipFile().c_str(), std::ios::trunc) << version << "\n";
}

// GitHub release notes are Markdown. The dialog shows plain text, so drop the marks that would
// show up as clutter (**bold**, `code`, # headings) and turn "- item" into a bullet. Links stay as
// written; the full, formatted notes are one click away on the release page.
std::wstring PlainNotes(const std::string& markdown) {
    std::wstring in = Widen(markdown);
    std::wstring out;
    size_t lineStart = 0;
    while (lineStart <= in.size()) {
        size_t end = in.find(L'\n', lineStart);
        if (end == std::wstring::npos) end = in.size();
        std::wstring line = in.substr(lineStart, end - lineStart);
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        size_t i = 0;
        while (i < line.size() && line[i] == L'#') ++i;
        if (i > 0 && i < line.size() && line[i] == L' ') line.erase(0, i + 1);
        const size_t indent = line.find_first_not_of(L' ');
        if (indent != std::wstring::npos && line.size() > indent + 1 &&
            (line[indent] == L'-' || line[indent] == L'*') && line[indent + 1] == L' ')
            line.replace(indent, 1, L"•");
        for (const wchar_t* mark : {L"**", L"__", L"`"}) {
            for (size_t p; (p = line.find(mark)) != std::wstring::npos;) line.erase(p, wcslen(mark));
        }
        out += line;
        out += L"\r\n";
        lineStart = end + 1;
    }
    while (!out.empty() && (out.back() == L'\n' || out.back() == L'\r')) out.pop_back();
    if (out.size() > kMaxNotesChars) {
        out.resize(kMaxNotesChars);
        out += L"…\r\n\r\n(The rest is on the release page.)";
    }
    return out;
}

struct PromptState {
    int autoButton = 0;  // NSMBW_UPDATE_PROMPT_TEST: the button to press by itself
    DWORD shownAt = 0;
    bool testRun = false;
};

void OpenInBrowser(const std::wstring& url, bool testRun) {
    if (testRun) {
        std::fwprintf(stderr, L"[updater] test run: would open %ls\n", url.c_str());
        return;
    }
    ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

HRESULT CALLBACK DialogCallback(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, LONG_PTR ref) {
    auto* state = reinterpret_cast<PromptState*>(ref);
    switch (msg) {
        case TDN_CREATED:
            state->shownAt = GetTickCount();
            SetForegroundWindow(hwnd);
            break;
        case TDN_HYPERLINK_CLICKED:
            OpenInBrowser(reinterpret_cast<const wchar_t*>(lParam), state->testRun);
            break;
        case TDN_TIMER:
            // Test runs: leave the dialog up for 3 s (long enough for a screenshot), then click.
            if (state->autoButton != 0 && GetTickCount() - state->shownAt >= 3000) {
                const int button = state->autoButton;
                state->autoButton = 0;
                SendMessageW(hwnd, TDM_CLICK_BUTTON, static_cast<WPARAM>(button), 0);
            }
            break;
        default:
            break;
    }
    (void)wParam;
    return S_OK;
}

}  // namespace

UpdateChoice OfferUpdate(const UpdateInfo& info) {
    if (!info.checked || !info.newer) return UpdateChoice::StartGame;

    const std::string skipped = ReadSkippedVersion();
    if (!skipped.empty() && CompareVersions(info.latestVersion, skipped) <= 0) {
        std::fprintf(stderr, "[updater] %s was skipped by the player; not asking\n", info.latestVersion.c_str());
        return UpdateChoice::StartGame;
    }

    // Self-test runs must never wait on a dialog. NSMBW_UPDATE_PROMPT_TEST=<download|later|skip>
    // shows it anyway and presses that button after 3 s (a browser is never opened in that mode).
    PromptState state;
    if (const char* test = Env("NSMBW_UPDATE_PROMPT_TEST")) {
        const std::string t = test;
        state.autoButton = t == "download" ? kDownload : t == "skip" ? kSkip : kNotNow;
        state.testRun = true;
    } else if (Env("NSMBW_AUTO_PRESS_SELFTEST")) {
        std::fprintf(stderr, "[updater] self-test run: not showing the prompt\n");
        return UpdateChoice::StartGame;
    }

    const std::wstring latest = Widen(info.latestVersion);
    const std::wstring running = Widen(NSMBW_VERSION);
    const std::wstring url = Widen(info.releaseUrl);
    wchar_t size[32] = L"";
    if (info.zipSize > 0) swprintf(size, 32, L" The download is %.0f MB.", static_cast<double>(info.zipSize) / (1024.0 * 1024.0));

    const std::wstring title = L"Version " + latest + L" is available";
    const std::wstring content = L"You have version " + running + L"." + size +
                                 L"\n\n<a href=\"" + url + L"\">Open the release page</a>";
    const std::wstring download =
        L"Download version " + latest + L"\nOpens the release page in your browser and closes this window. "
        L"Extract the new zip over this folder; your saves and settings are kept.";
    const std::wstring notNow = L"Not now\nStart the game. You will be asked again next time.";
    const std::wstring skip = L"Skip this version\nStart the game, and don't ask again until a version newer than " +
                              latest + L" comes out.";
    const std::wstring notes = PlainNotes(info.notes);

    const TASKDIALOG_BUTTON buttons[] = {
        {kDownload, download.c_str()},
        {kNotNow, notNow.c_str()},
        {kSkip, skip.c_str()},
    };
    TASKDIALOGCONFIG config{};
    config.cbSize = sizeof(config);
    config.dwFlags = TDF_USE_COMMAND_LINKS | TDF_ENABLE_HYPERLINKS | TDF_ALLOW_DIALOG_CANCELLATION |
                     TDF_POSITION_RELATIVE_TO_WINDOW | TDF_CALLBACK_TIMER |
                     (notes.empty() ? 0 : TDF_EXPANDED_BY_DEFAULT);
    config.pszWindowTitle = L"NSMBWCompiled";
    config.pszMainIcon = TD_INFORMATION_ICON;
    config.pszMainInstruction = title.c_str();
    config.pszContent = content.c_str();
    config.pButtons = buttons;
    config.cButtons = static_cast<UINT>(std::size(buttons));
    config.nDefaultButton = kNotNow;  // Enter starts the game, as it would without the prompt
    if (!notes.empty()) {
        config.pszExpandedInformation = notes.c_str();
        config.pszExpandedControlText = L"Hide what's new";
        config.pszCollapsedControlText = L"What's new";
    }
    config.pfCallback = DialogCallback;
    config.lpCallbackData = reinterpret_cast<LONG_PTR>(&state);

    int pressed = 0;
    const HRESULT hr = TaskDialogIndirect(&config, &pressed, nullptr, nullptr);
    if (FAILED(hr)) {
        // Only if comctl32 v6 is missing; never worth blocking the game over.
        std::fprintf(stderr, "[updater] could not show the prompt (0x%08lx)\n", static_cast<unsigned long>(hr));
        return UpdateChoice::StartGame;
    }

    switch (pressed) {
        case kDownload:
            std::fprintf(stderr, "[updater] player chose: download %s\n", info.latestVersion.c_str());
            OpenInBrowser(url, state.testRun);
            return UpdateChoice::Quit;
        case kSkip:
            std::fprintf(stderr, "[updater] player chose: skip %s\n", info.latestVersion.c_str());
            WriteSkippedVersion(info.latestVersion);
            return UpdateChoice::StartGame;
        default:  // "Not now", Escape or the close box
            std::fprintf(stderr, "[updater] player chose: not now\n");
            return UpdateChoice::StartGame;
    }
}

}  // namespace nsmbw_launcher
