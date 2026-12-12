#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>

inline std::filesystem::path FindNsmbwDiscRoot(const std::filesystem::path& input) {
    namespace fs = std::filesystem;
    const auto hasData = [](const fs::path& root) {
        std::error_code ec;
        return !root.empty() && fs::is_directory(root / "files", ec) &&
               fs::is_regular_file(root / "sys" / "fst.bin", ec);
    };
    if (hasData(input)) return input;
    if (input.empty()) return {};
    if (hasData(input / "DATA")) return input / "DATA";
    std::error_code ec;
    for (fs::directory_iterator it(input, ec), end; !ec && it != end; it.increment(ec)) {
        if (hasData(it->path())) return it->path();
    }
    return {};
}

// Image imports have independent destinations. A failed import or a second
// image of the same revision cannot replace a previously selected disc.
class NsmbwImageImport {
public:
    NsmbwImageImport(const std::filesystem::path& directory, const std::filesystem::path& image)
        : image_(std::filesystem::canonical(image)), stamp_(SourceStamp()) {
        // The hash is only a directory index. The complete receipt is compared
        // before reuse, including the original path, size, and modification time.
        std::uint64_t key = 14695981039346656037ull;
        for (unsigned char byte : stamp_) {
            key = (key ^ byte) * 1099511628211ull;
        }
        group_ = directory / std::to_string(key);
    }

    NsmbwImageImport(const NsmbwImageImport&) = delete;
    NsmbwImageImport& operator=(const NsmbwImageImport&) = delete;
    ~NsmbwImageImport() {
        std::error_code ec;
        if (!staging_.empty()) std::filesystem::remove_all(staging_, ec);
    }

    std::filesystem::path CachedDisc() const {
        namespace fs = std::filesystem;
        std::error_code ec;
        for (fs::directory_iterator it(group_, ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->path().filename().string().starts_with("data-")) continue;
            std::ifstream receipt(it->path() / "source", std::ios::binary);
            std::string previous(stamp_.size(), '\0');
            if (!receipt.read(previous.data(), previous.size()) ||
                previous != stamp_ || receipt.peek() != std::char_traits<char>::eof()) continue;
            if (const auto disc = FindNsmbwDiscRoot(it->path() / "disc"); !disc.empty()) return disc;
        }
        return {};
    }

    std::filesystem::path Stage() {
        namespace fs = std::filesystem;
        fs::create_directories(group_);
        std::random_device random;
        for (unsigned attempt = 0; attempt < 8; ++attempt) {
            const auto id = std::to_string(random()) + "-" + std::to_string(random());
            destination_ = group_ / ("data-" + id);
            if (fs::exists(destination_)) continue;
            const auto staging = group_ / (".import-" + id);
            if (fs::create_directory(staging)) {
                staging_ = staging;
                return staging_ / "disc";
            }
        }
        throw std::runtime_error("Could not create a staging folder for the disc.");
    }

    std::filesystem::path Publish(const std::filesystem::path& validatedDisc) {
        if (SourceStamp() != stamp_) throw std::runtime_error("The disc image changed during extraction.");
        const auto relative = validatedDisc.lexically_relative(staging_);
        std::ofstream receipt(staging_ / "source", std::ios::binary);
        receipt << stamp_;
        receipt.close();
        if (!receipt) throw std::runtime_error("Could not save the disc import receipt.");
        std::filesystem::rename(staging_, destination_);
        staging_.clear();
        return destination_ / relative;
    }

private:
    std::string SourceStamp() const {
        const auto path = image_.generic_u8string();
        const auto writeTime = std::filesystem::last_write_time(image_).time_since_epoch();
        const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(writeTime);
        const auto nanoseconds = std::chrono::duration_cast<std::chrono::nanoseconds>(writeTime - seconds);
        return std::to_string(std::filesystem::file_size(image_)) + "\n" +
               std::to_string(seconds.count()) + ":" + std::to_string(nanoseconds.count()) + "\n" +
               std::string(path.begin(), path.end());
    }

    std::filesystem::path image_;
    std::string stamp_;
    std::filesystem::path group_;
    std::filesystem::path staging_;
    std::filesystem::path destination_;
};
