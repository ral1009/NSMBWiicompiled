#include "disc_setup.h"
#include "disc_version.h"
#include "runtime_config.h"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <backends/imgui_impl_sdl3.h>
#include <backends/imgui_impl_sdlrenderer3.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <stdexcept>
#include <string>
#include <system_error>

namespace fs = std::filesystem;

namespace {
enum class Pick { Image, Folder, Textures };

struct Selection {
    std::atomic<bool> ready{false};
    fs::path path;
    std::string error;
    Pick kind = Pick::Image;
    bool open = false;

    void show(SDL_Window* window, Pick choice) {
        kind = choice;
        open = true;
        path.clear();
        error.clear();
        auto callback = +[](void* data, const char* const* paths, int) {
            auto& self = *static_cast<Selection*>(data);
            if (!paths) self.error = SDL_GetError();
            else if (*paths) self.path = *paths;
            self.ready.store(true);
        };
        static const SDL_DialogFileFilter formats[] = {
            {"Wii disc images (WBFS, ISO, RVZ)", "wbfs;iso;rvz"},
            {"WBFS images", "wbfs"},
            {"ISO images", "iso"},
            {"All files", "*"},
        };
        if (choice == Pick::Image)
            SDL_ShowOpenFileDialog(callback, this, window, formats, SDL_arraysize(formats), nullptr, false);
        else
            SDL_ShowOpenFolderDialog(callback, this, window, nullptr, false);
    }
};

bool ShiftAtStartup() {
    // Wayland delivers the current modifiers when a mapped surface receives keyboard focus.
    const auto until = SDL_GetTicks() + 350;
    while (SDL_GetTicks() < until) {
        SDL_PumpEvents();
        const bool* keys = SDL_GetKeyboardState(nullptr);
        if ((SDL_GetModState() & SDL_KMOD_SHIFT) || keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT])
            return true;
        SDL_Delay(8);
    }
    return false;
}

// A Config.toml that does not parse used to be silently ignored on every launch on Linux
// (docs/issues.md, 2026-11-26): ParseConfig falls back to defaults, so every setting was
// lost and F10 changes never stuck, with no message. The Windows launcher asks the player
// before anything reads the file; do the same here, so a reset gives both the launcher and
// the game library (each has its own cached copy) the fresh one. Returns false when the
// player chose to quit and fix the file by hand.
bool CheckConfigReadable(bool unattended) {
    const auto error = RuntimeConfigFile::ConfigParseError();
    if (!error) return true;
    const fs::path path = RuntimeConfigFile::ResolveConfigPath();
    fs::path backup = path;
    backup += ".bad";
    std::fprintf(stderr, "[launcher] Config.toml could not be read:\n%s\n", error->c_str());

    // Test hook: drive the Yes/No choice without a window, the same way the Windows updater
    // prompt is driven by NSMBW_UPDATE_PROMPT_TEST. Unattended and self-test runs never wait
    // on a dialog; they log the error and fall back to defaults, leaving the file to be fixed.
    int choice = -1;
    if (const char* forced = std::getenv("NSMBW_CONFIG_ERROR_TEST")) {
        const std::string value(forced);
        if (value == "reset") choice = 1;
        else if (value == "quit") choice = 0;
    } else if (unattended || std::getenv("NSMBW_AUTO_PRESS_SELFTEST")) {
        std::fprintf(stderr, "[launcher] unattended run: starting with default settings; "
                             "fix or delete %s\n", path.c_str());
        return true;
    } else {
        const std::string text =
            "Your settings file could not be read, so none of its settings would be used:\n\n" + *error +
            "\n\nA common cause is a backslash inside \"double quotes\": write C:\\\\Games, "
            "or use 'single quotes'.\n\n"
            "Reset: start with default settings. The broken file is kept as " + backup.filename().string() +
            " next to it.\nQuit: fix " + path.string() + " yourself.";
        const SDL_MessageBoxButtonData buttons[] = {
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit"},
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Reset"},
        };
        SDL_MessageBoxData data{};
        data.flags = SDL_MESSAGEBOX_WARNING;
        data.title = "NSMBWCompiled";
        data.message = text.c_str();
        data.numbuttons = 2;
        data.buttons = buttons;
        if (!SDL_ShowMessageBox(&data, &choice)) {
            std::fprintf(stderr, "[launcher] Could not show the settings warning: %s\n", SDL_GetError());
            return false;
        }
    }
    if (choice != 1) return false;

    std::error_code ec;
    fs::rename(path, backup, ec);
    if (ec) {
        std::fprintf(stderr, "[launcher] Could not rename %s: %s\n", path.c_str(), ec.message().c_str());
        return false;
    }
    std::fprintf(stderr, "[launcher] kept the unreadable Config.toml as %s; starting with defaults\n",
                 backup.c_str());
    RuntimeConfigFile::EnsureConfigFile();
    return true;
}

LinuxGame SetupWindow(LinuxGame game, bool fastCpu, bool force, std::string message) {
    if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
    struct QuitVideo { ~QuitVideo() { SDL_Quit(); } } video;
    auto* window = SDL_CreateWindow("NSMBWCompiled Setup", 570, 360, SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!window) throw std::runtime_error(SDL_GetError());
    auto* renderer = SDL_CreateRenderer(window, nullptr);
    if (!renderer) throw std::runtime_error(SDL_GetError());
    SDL_SetRenderDrawColor(renderer, 30, 32, 36, 255);
    SDL_RenderClear(renderer);
    SDL_RenderPresent(renderer);
    if (!force && !game.disc.empty() && !ShiftAtStartup()) return game;

    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::StyleColorsDark();
    auto& style = ImGui::GetStyle();
    style.WindowPadding = {18, 16};
    style.ItemSpacing = {10, 7};
    style.FramePadding = {10, 5};
    style.FrameRounding = 3;
    for (const char* font : {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                             "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf"}) {
        if (fs::is_regular_file(font)) { io.Fonts->AddFontFromFileTTF(font, 16); break; }
    }
    ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer3_Init(renderer);

    Selection selection;
    std::future<LinuxGame> import;
    std::stop_source cancel;
    bool importingDisc = false;
    std::array<char, 4096> discPath{};
    bool play = false;
    bool close = false;
    bool installed = fs::is_directory(LinuxTexturePack()) && !fs::is_empty(LinuxTexturePack());
    bool useTextures = RuntimeConfigFile::TextureReplacements(false);
    const auto beginImport = [&](fs::path path, Pick kind) {
        const bool pack = kind == Pick::Textures;
        importingDisc = !pack;
        cancel = std::stop_source{};
        message = pack ? "Copying the texture pack..." : "Checking game files...";
        if (kind == Pick::Image) message = "Extracting your disc. This can take a minute...";
        import = std::async(std::launch::async, [path = std::move(path), pack, fastCpu, game, stop = cancel.get_token()] {
            if (!pack) return ImportLinuxDisc(path, fastCpu, stop);
            InstallLinuxTexturePack(path);
            return game;
        });
    };
    while (!(close && !selection.open && !import.valid()) && !play) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL3_ProcessEvent(&event);
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                close = true;
                if (importingDisc) cancel.request_stop();
            }
        }
        if (selection.ready.exchange(false)) {
            selection.open = false;
            message = selection.error;
            if (!selection.path.empty() && !close) {
                beginImport(selection.path, selection.kind);
            }
        }
        if (import.valid() && import.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            importingDisc = false;
            try {
                game = import.get();
                message.clear();
                installed = fs::is_directory(LinuxTexturePack()) && !fs::is_empty(LinuxTexturePack());
                useTextures = RuntimeConfigFile::TextureReplacements(false);
            } catch (const std::exception& error) {
                message = error.what();
            }
        }

        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("Setup", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                        ImGuiWindowFlags_NoSavedSettings);
        ImGui::BeginDisabled(selection.open || import.valid());
        ImGui::SeparatorText("Game files");
        if (game.disc.empty()) ImGui::TextWrapped("Select your Wii disc image or an extracted disc folder.");
        else {
            ImGui::TextUnformatted(NsmbwLinuxDiscLabel(game.version));
            ImGui::TextUnformatted(game.disc.c_str());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", game.disc.c_str());
        }
        if (ImGui::Button("Disc image...")) selection.show(window, Pick::Image);
        ImGui::SameLine();
        if (ImGui::Button("Extracted folder...")) selection.show(window, Pick::Folder);
        ImGui::SetNextItemWidth(410);
        const bool submitted = ImGui::InputTextWithHint("##disc-path", "Disc image or extracted folder path",
                                                       discPath.data(), discPath.size(), ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        ImGui::BeginDisabled(discPath[0] == '\0');
        if (ImGui::Button("Import path") || (submitted && discPath[0] != '\0')) {
            const auto path = RuntimeConfigFile::PathFromUtf8(discPath.data());
            std::error_code ec;
            beginImport(path, fs::is_regular_file(path, ec) ? Pick::Image : Pick::Folder);
        }
        ImGui::EndDisabled();
        ImGui::Spacing();
        ImGui::SeparatorText("HD texture pack (optional)");
        if (ImGui::Button("Install pack...")) selection.show(window, Pick::Textures);
        ImGui::SameLine();
        ImGui::BeginDisabled(!installed);
        if (ImGui::Checkbox("Use HD textures", &useTextures) && !RuntimeConfigFile::SetTextureReplacements(useTextures))
            message = "Could not save the texture setting.";
        ImGui::EndDisabled();
        ImGui::Spacing();
        ImGui::TextWrapped("%s", message.empty() ? "Hold Shift at startup to open setup again." : message.c_str());
        ImGui::Spacing();
        ImGui::BeginDisabled(game.disc.empty());
        if (ImGui::Button("Play", {96, 0})) play = true;
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Quit", {96, 0})) close = true;
        ImGui::EndDisabled();
        if (importingDisc) {
            ImGui::BeginDisabled(cancel.stop_requested());
            if (ImGui::Button("Cancel disc import")) {
                cancel.request_stop();
                message = "Cancelling disc import...";
            }
            ImGui::EndDisabled();
        }
        ImGui::End();
        ImGui::Render();
        SDL_SetRenderScale(renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
        SDL_RenderPresent(renderer);
        SDL_Delay(16);
    }
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    return play ? game : LinuxGame{};
}
} // namespace

LinuxGame PrepareLinuxGame(const fs::path& input, bool showSetup, bool unattended, bool fastCpu) {
    // Before anything reads Config.toml: RuntimeConfigFile::Get() caches the parsed result in a
    // function-local static, so repairing the file after that point would leave this launcher
    // (and the game library, which has its own copy) running on the old defaults all session.
    if (!CheckConfigReadable(unattended)) return LinuxGame{};
    LinuxGame game;
    std::string message;
    if (!input.empty()) game = ImportLinuxDisc(input, fastCpu);
    else {
        const auto saved = RuntimeConfigFile::ResolvedDvdRoot();
        if (!saved.empty()) {
            try { game = CheckLinuxDisc(saved, fastCpu); }
            catch (const std::exception& error) { message = error.what(); }
        }
        if (game.disc.empty()) {
            const auto discs = RuntimeConfigFile::ApplicationDataDirectory() / "discs";
            for (auto version : {"E1", "P1", "E2", "J1", "J2", "P2", "K", "W"}) {
                if (!fs::is_directory(discs / version)) continue;
                try { game = ImportLinuxDisc(discs / version, fastCpu); break; }
                catch (const std::exception& error) { message = error.what(); }
            }
        }
    }
    if (const char* pack = std::getenv("NSMBW_SETUP_TEXTURES"); pack && *pack) {
        InstallLinuxTexturePack(pack);
        unattended = true;
    }
    if (unattended && !showSetup) {
        if (game.disc.empty()) throw std::runtime_error(message.empty() ? "No supported disc configured." : message);
        return game;
    }
    return SetupWindow(game, fastCpu, showSetup, message);
}
