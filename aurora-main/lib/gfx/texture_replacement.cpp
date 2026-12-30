#include "texture_replacement.hpp"

#include "../internal.hpp"
#include "../gx/gx.hpp"
#include "../webgpu/gpu.hpp"
#include "dds_io.hpp"
#include "texture_convert.hpp"

#include <SDL3/SDL_cpuinfo.h>
#include <absl/container/flat_hash_map.h>
#include <absl/container/flat_hash_set.h>
#include <fmt/format.h>
#include <tracy/Tracy.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <string>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <thread>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "png_io.hpp"
#include "../fs_helper.hpp"

using namespace aurora::gx;
using aurora::webgpu::g_device;

namespace aurora::gfx::texture_replacement {
Module Log("aurora::gfx::texture_replacement");

// A texture's (width, height, format): the only part of a pack key known without hashing.
constexpr uint64_t texture_shape(uint32_t width, uint32_t height, uint32_t format) noexcept {
  return (static_cast<uint64_t>(width) << 40) | (static_cast<uint64_t>(height) << 16) | format;
}
// Shapes present in the pack index. Built once at init (before any lookup), read-only afterwards.
absl::flat_hash_set<uint64_t> s_indexShapes;

// Written by the settings UI thread, read by the GX thread on every lookup.
std::atomic<bool> s_enabled{true};
std::atomic<uint32_t> s_revision{0};

struct RuntimeTextureKey {
  uint64_t textureHash = 0;
  uint64_t tlutHash = 0;
  uint32_t width = 0;
  uint32_t height = 0;
  bool hasTlut = false;
  uint32_t format = 0;

  bool operator==(const RuntimeTextureKey& rhs) const = default;

  template <typename H>
  friend H AbslHashValue(H h, const RuntimeTextureKey& key) {
    return H::combine(std::move(h), key.textureHash, key.tlutHash, key.width, key.height, key.hasTlut, key.format);
  }
};

struct TlutMetadata {
  uint32_t size = 0;
  uint32_t format = 0;
  uint16_t entries = 0;
  bool valid = false;
  // Object the palette was registered from. GXLoadTlut consumes the registration, so this is what
  // lets the same object be loaded into more than one hardware slot.
  const GXTlutObj* source = nullptr;
  ByteBuffer data;
};

struct CachedReplacement {
  gfx::TextureHandle handle;
  uint64_t bytes = 0;
  std::list<RuntimeTextureKey>::iterator lruIt;
};

struct ReplacementIndexEntry {
  std::filesystem::path path;
};

absl::flat_hash_map<RuntimeTextureKey, ReplacementIndexEntry> s_replacementIndex;
absl::flat_hash_map<RuntimeTextureKey, CachedReplacement> s_replacementCache;
absl::flat_hash_set<RuntimeTextureKey> s_failedKeys;
absl::flat_hash_set<RuntimeTextureKey> s_reportedMisses;
absl::flat_hash_map<const GXTlutObj*, TlutMetadata> s_pendingTluts;
std::array<TlutMetadata, MaxTluts> s_loadedTluts{};
std::list<RuntimeTextureKey> s_replacementLru;
std::filesystem::path s_replacementRoot;
std::filesystem::path s_dumpRoot;
uint64_t s_replacementCacheBytes = 0;
constexpr uint64_t kMinReplacementCacheBudgetBytes = 256ull * 1024ull * 1024ull;
constexpr uint64_t kDefaultReplacementCacheBudgetBytes = 512ull * 1024ull * 1024ull;
constexpr uint64_t kMaxReplacementCacheBudgetBytes = 1024ull * 1024ull * 1024ull;

uint64_t replacement_cache_budget_bytes() noexcept {
  static const uint64_t budget = []() -> uint64_t {
    if (const char* env = AURORA_ENV("AURORA_TEXTURE_REPLACEMENT_BUDGET_MB"); env != nullptr && env[0] != '\0') {
      const long long mb = std::strtoll(env, nullptr, 10);
      if (mb > 0) {
        const uint64_t clampedMb = static_cast<uint64_t>(std::min<long long>(mb, 65536ll));
        return clampedMb * 1024ull * 1024ull;
      }
    }
    const int systemRamMiB = SDL_GetSystemRAM();
    if (systemRamMiB <= 0) {
      return kDefaultReplacementCacheBudgetBytes;
    }
    // Budget 1/16 of system RAM, clamped to [256 MiB, 1024 MiB], rather than a fixed 4 GiB cap.
    const uint64_t scaled = (static_cast<uint64_t>(systemRamMiB) * 1024ull * 1024ull) / 16ull;
    return std::clamp(scaled, kMinReplacementCacheBudgetBytes, kMaxReplacementCacheBudgetBytes);
  }();
  return budget;
}
constexpr uint64_t kReplacementWildcardTextureHash = 0xFFFFFFFFFFFFFFFFull;
constexpr uint64_t kReplacementWildcardTlutHash = 0xFFFFFFFFFFFFFFFEull;

bool iequals_ascii(std::string_view lhs, std::string_view rhs) noexcept {
  if (lhs.size() != rhs.size()) {
    return false;
  }
  for (size_t i = 0; i < lhs.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(lhs[i])) != std::tolower(static_cast<unsigned char>(rhs[i]))) {
      return false;
    }
  }
  return true;
}

bool is_relative_to(const std::filesystem::path& path, const std::filesystem::path& root) noexcept {
  if (root.empty()) {
    return false;
  }
  auto pathIt = path.begin();
  auto rootIt = root.begin();
  for (; rootIt != root.end(); ++rootIt, ++pathIt) {
    if (pathIt == path.end() || !iequals_ascii(fs_path_to_string(*pathIt), fs_path_to_string(*rootIt))) {
      return false;
    }
  }
  return true;
}

bool is_sidecar_mip(std::string_view stem) noexcept {
  constexpr std::string_view tag = "_mip";
  size_t i = stem.size();
  while (i > 0 && stem[i - 1] >= '0' && stem[i - 1] <= '9') {
    --i;
  }

  if (i == stem.size() || i < tag.size()) {
    return false;
  }

  return stem.substr(i - tag.size(), tag.size()) == tag;
}

std::optional<uint64_t> parse_hex(std::string_view text) noexcept {
  if (text.empty()) {
    return std::nullopt;
  }
  uint64_t value = 0;
  for (const char ch : text) {
    value <<= 4;
    if (ch >= '0' && ch <= '9') {
      value |= static_cast<uint64_t>(ch - '0');
    } else if (ch >= 'a' && ch <= 'f') {
      value |= static_cast<uint64_t>(ch - 'a' + 10);
    } else if (ch >= 'A' && ch <= 'F') {
      value |= static_cast<uint64_t>(ch - 'A' + 10);
    } else {
      return std::nullopt;
    }
  }
  return value;
}

std::optional<uint32_t> parse_u32(std::string_view text, int base = 10) noexcept {
  if (text.empty()) {
    return std::nullopt;
  }

  uint32_t value = 0;
  const auto* begin = text.data();
  const auto* end = begin + text.size();
  const auto [ptr, ec] = std::from_chars(begin, end, value, base);
  if (ec != std::errc{} || ptr != end) {
    return std::nullopt;
  }
  return value;
}

std::optional<std::pair<uint32_t, uint32_t>> parse_dimensions(std::string_view text) noexcept {
  const size_t sep = text.find('x');
  if (sep == std::string_view::npos) {
    return std::nullopt;
  }

  const auto width = parse_u32(text.substr(0, sep));
  const auto height = parse_u32(text.substr(sep + 1));
  if (!width.has_value() || !height.has_value()) {
    return std::nullopt;
  }
  return std::pair{*width, *height};
}

uint32_t texture_base_level_size(const GXTexObj_& obj) noexcept {
  switch (obj.format()) {
  case GX_TF_R8_PC:
    return obj.width() * obj.height();
  case GX_TF_RGBA8_PC:
    return obj.width() * obj.height() * 4;
  default:
    return GXGetTexBufferSize(obj.width(), obj.height(), obj.format(), false, 0);
  }
}

std::optional<uint64_t> compute_referenced_tlut_hash(const GXTexObj_& obj) noexcept {
  if (!is_palette_format(obj.format()) || obj.tlut >= s_loadedTluts.size()) {
    return std::nullopt;
  }

  const auto& tlut = s_loadedTluts[obj.tlut];
  const uint32_t textureSize = texture_base_level_size(obj);
  const auto* textureData = static_cast<const uint8_t*>(obj.data);
  if (!tlut.valid || textureData == nullptr || textureSize == 0) {
    return std::nullopt;
  }

  uint32_t minIndex = 0xffff;
  uint32_t maxIndex = 0;
  switch (obj.format()) {
  case GX_TF_C4:
    for (uint32_t i = 0; i < textureSize; ++i) {
      const uint32_t lowNibble = textureData[i] & 0xf;
      const uint32_t highNibble = textureData[i] >> 4;
      minIndex = std::min({minIndex, lowNibble, highNibble});
      maxIndex = std::max({maxIndex, lowNibble, highNibble});
    }
    break;
  case GX_TF_C8:
    for (uint32_t i = 0; i < textureSize; ++i) {
      const uint32_t index = textureData[i];
      minIndex = std::min(minIndex, index);
      maxIndex = std::max(maxIndex, index);
    }
    break;
  case GX_TF_C14X2:
    for (uint32_t i = 0; i + sizeof(uint16_t) <= textureSize; i += sizeof(uint16_t)) {
      uint16_t value = 0;
      std::memcpy(&value, textureData + i, sizeof(value));
      const uint32_t index = bswap(value) & 0x3fff;
      minIndex = std::min(minIndex, index);
      maxIndex = std::max(maxIndex, index);
    }
    break;
  default:
    return std::nullopt;
  }

  size_t tlutSize = 2 * (static_cast<size_t>(maxIndex) + 1 - minIndex);
  const size_t tlutOffset = 2 * static_cast<size_t>(minIndex);
  if (tlutOffset + tlutSize > tlut.data.size()) {
    return std::nullopt;
  }
  return XXH64(tlut.data.data() + tlutOffset, tlutSize, 0);
}

const TlutMetadata* get_loaded_tlut(const GXTexObj_& obj) noexcept {
  if (!is_palette_format(obj.format()) || obj.tlut >= s_loadedTluts.size()) {
    return nullptr;
  }

  const auto& tlut = s_loadedTluts[obj.tlut];
  return tlut.valid ? &tlut : nullptr;
}

bool ensure_directory(const std::filesystem::path& dir) noexcept {
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  return !ec;
}

RuntimeTextureKey build_runtime_key(const GXTexObj_& obj) noexcept {
  RuntimeTextureKey key{
      .width = obj.width(),
      .height = obj.height(),
      .hasTlut = is_palette_format(obj.format()),
      .format = obj.format(),
  };

  const uint32_t textureSize = texture_base_level_size(obj);
  if (obj.data != nullptr && textureSize != 0) {
    key.textureHash = XXH64(obj.data, textureSize, 0);
  }
  if (key.hasTlut) {
    key.tlutHash = compute_referenced_tlut_hash(obj).value_or(0);
  }
  return key;
}

std::string format_replacement_filename(const RuntimeTextureKey& key) {
  if (key.hasTlut) {
    return fmt::format("tex1_{}x{}_{:016x}_{:016x}_{}.dds", key.width, key.height,
                       key.textureHash, key.tlutHash, key.format);
  }
  return fmt::format("tex1_{}x{}_{:016x}_{}.dds", key.width, key.height, key.textureHash, key.format);
}

std::optional<RuntimeTextureKey> parse_replacement_filename(std::string_view filename) noexcept {
  const size_t dot = filename.rfind('.');
  if (dot == std::string_view::npos) {
    return std::nullopt;
  }

  if (!iequals_ascii(filename.substr(dot), ".dds") && !iequals_ascii(filename.substr(dot), ".png")) {
    return std::nullopt;
  }

  const std::string_view stem = filename.substr(0, dot);
  constexpr std::string_view prefix = "tex1_";
  if (!stem.starts_with(prefix)) {
    return std::nullopt;
  }

  std::array<std::string_view, 6> parts{};
  size_t partCount = 0;
  size_t offset = 0;
  bool consumedAll = false;
  while (offset <= stem.size() && partCount < parts.size()) {
    const size_t next = stem.find('_', offset);
    parts[partCount++] = stem.substr(offset, next == std::string_view::npos ? stem.size() - offset : next - offset);
    if (next == std::string_view::npos) {
      consumedAll = true;
      break;
    }
    offset = next + 1;
  }
  if (!consumedAll || partCount < 4 || partCount > 6 || parts[0] != "tex1") {
    return std::nullopt;
  }

  const auto dimensions = parse_dimensions(parts[1]);
  if (!dimensions.has_value()) {
    return std::nullopt;
  }

  size_t index = 2;
  if (parts[index] == "m") {
    ++index;
  }

  size_t remaining = partCount - index;
  if (remaining != 2 && remaining != 3) {
    return std::nullopt;
  }

  uint64_t textureHash = 0;
  if (parts[index] == "$") {
    textureHash = kReplacementWildcardTextureHash;
  } else {
    const auto parsedTex = parse_hex(parts[index]);
    if (!parsedTex.has_value()) {
      return std::nullopt;
    }
    textureHash = *parsedTex;
  }

  auto formatPart = parts[partCount - 1];
  if (formatPart == "arb") {
    formatPart = parts[partCount - 2];
    remaining -= 1;
  }
  const auto format = parse_u32(formatPart);
  if (!format.has_value()) {
    return std::nullopt;
  }

  uint64_t tlutHash = 0;
  const bool hasTlut = remaining == 3;
  if (hasTlut) {
    const std::string_view tlutPart = parts[index + 1];
    if (tlutPart == "$") {
      tlutHash = kReplacementWildcardTlutHash;
    } else {
      const auto parsedTlutHash = parse_hex(tlutPart);
      if (!parsedTlutHash.has_value()) {
        return std::nullopt;
      }
      tlutHash = *parsedTlutHash;
    }
  }

  return RuntimeTextureKey{
      .textureHash = textureHash,
      .tlutHash = tlutHash,
      .width = dimensions->first,
      .height = dimensions->second,
      .hasTlut = hasTlut,
      .format = *format,
  };
}

static std::optional<ConvertedTexture> load_texture_file(const std::filesystem::path& path) {
  if (path.extension() == ".png") {
    return png::load_png_file(path);
  } else {
    return dds::load_dds_file(path);
  }
}

constexpr bool isUnsupportedTextureFormat(const ConvertedTexture& texture) {
  switch (texture.format) {
  case wgpu::TextureFormat::BC1RGBAUnorm:
  case wgpu::TextureFormat::BC1RGBAUnormSrgb:
  case wgpu::TextureFormat::BC2RGBAUnorm:
  case wgpu::TextureFormat::BC2RGBAUnormSrgb:
  case wgpu::TextureFormat::BC3RGBAUnorm:
  case wgpu::TextureFormat::BC3RGBAUnormSrgb:
  case wgpu::TextureFormat::BC4RUnorm:
  case wgpu::TextureFormat::BC4RSnorm:
  case wgpu::TextureFormat::BC5RGUnorm:
  case wgpu::TextureFormat::BC5RGSnorm:
  case wgpu::TextureFormat::BC6HRGBUfloat:
  case wgpu::TextureFormat::BC6HRGBFloat:
  case wgpu::TextureFormat::BC7RGBAUnorm:
  case wgpu::TextureFormat::BC7RGBAUnormSrgb:
    return !webgpu::g_bcTexturesSupported;
  default:
    return false;
  }
}

std::optional<ConvertedTexture> load_replacement(const ReplacementIndexEntry& entry) noexcept {
  auto base = load_texture_file(entry.path);
  if (!base.has_value()) {
    Log.warn("texture_replacement: failed to load texture {}", fs_path_to_string(entry.path));
    return std::nullopt;
  }
  if (isUnsupportedTextureFormat(base.value())) {
    Log.warn(
      "texture_replacement: failed to load texture {} due to unsupported format: {}",
      fs_path_to_string(entry.path),
      static_cast<uint32_t>(base->format));
    return std::nullopt;
  }

  std::vector<ConvertedTexture> more;
  std::error_code ec;
  for (uint32_t mipLevel = 1;; ++mipLevel) {
    const auto mipPath = entry.path.parent_path() / fmt::format("{}_mip{}{}", fs_path_to_string(entry.path.stem()), mipLevel, fs_path_to_string(entry.path.extension()));
    if (!std::filesystem::is_regular_file(mipPath, ec)) {
      break;
    }

    auto lvl = load_texture_file(mipPath);
    const uint32_t ew = std::max(base->width >> mipLevel, 1u);
    const uint32_t eh = std::max(base->height >> mipLevel, 1u);
    const bool ok = lvl.has_value() && lvl->format == base->format && lvl->width == ew && lvl->height == eh;
    if (!ok) {
      if (!lvl.has_value()) {
        Log.warn("texture_replacement: could not load mip {}", fs_path_to_string(mipPath));
      } else {
        Log.warn("texture_replacement: expected {}x{} for mip {}, got {}x{}", ew, eh, fs_path_to_string(mipPath),
                 lvl->width, lvl->height);
      }

      break;
    }
    more.push_back(std::move(*lvl));
  }

  if (more.empty()) {
    return base;
  }

  const uint32_t mips = 1u + static_cast<uint32_t>(more.size());
  const uint64_t n = calc_texture_size(base->format, base->width, base->height, mips);
  if (n == 0) {
    return std::nullopt;
  }

  ByteBuffer blob{static_cast<size_t>(n)};
  uint8_t* const dst = blob.data();
  uint64_t o = 0;
  const auto append = [&](const ByteBuffer& d) noexcept -> bool {
    if (o + d.size() > n) {
      return false;
    }
    std::memcpy(dst + o, d.data(), d.size());
    o += d.size();
    return true;
  };
  if (!append(base->data)) {
    return std::nullopt;
  }
  for (const auto& mip : more) {
    if (!append(mip.data)) {
      return std::nullopt;
    }
  }
  if (o != n) {
    return std::nullopt;
  }

  return ConvertedTexture{
      .format = base->format,
      .width = base->width,
      .height = base->height,
      .mips = mips,
      .data = std::move(blob),
  };
}

void touch_cached_replacement(decltype(s_replacementCache)::iterator it) noexcept {
  if (it->second.lruIt != s_replacementLru.begin()) {
    s_replacementLru.splice(s_replacementLru.begin(), s_replacementLru, it->second.lruIt);
    it->second.lruIt = s_replacementLru.begin();
  }
}

void evict_replacement_cache_if_needed() noexcept {
  const uint64_t budgetBytes = replacement_cache_budget_bytes();
  while (s_replacementCacheBytes > budgetBytes && !s_replacementLru.empty()) {
    const RuntimeTextureKey key = s_replacementLru.back();
    s_replacementLru.pop_back();

    const auto it = s_replacementCache.find(key);
    if (it == s_replacementCache.end()) {
      continue;
    }

    const uint64_t entryBytes = it->second.bytes;
    s_replacementCache.erase(it);
    s_replacementCacheBytes -= std::min(s_replacementCacheBytes, entryBytes);
  }
}

void start_prefetch() noexcept;
void restart_all_patch_jobs() noexcept;

void build_index() noexcept {
  if (!g_config.allowTextureReplacements) {
    return;
  }
  Log.info("Texture replacement cache budget: {} MiB", replacement_cache_budget_bytes() / (1024ull * 1024ull));

  auto userPath = fs_path_from_string(g_config.userPath);
  auto cachePath = fs_path_from_string(g_config.cachePath);

  s_replacementRoot = userPath / "texture_replacements";
  s_dumpRoot = cachePath / "texture_dumps";

  if (!ensure_directory(s_replacementRoot)) {
    return;
  }
  if (g_config.allowTextureDumps && !ensure_directory(s_dumpRoot)) {
    return;
  }

  std::error_code ec;
  for (std::filesystem::recursive_directory_iterator it(
           s_replacementRoot,
           std::filesystem::directory_options::skip_permission_denied |
               std::filesystem::directory_options::follow_directory_symlink,
           ec);
       it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
    if (ec) {
      break;
    }

    if (!it->is_regular_file()) {
      continue;
    }

    const auto& path = it->path();

    if (is_relative_to(path, s_dumpRoot)) {
      continue;
    }

    if (!iequals_ascii(fs_path_to_string(path.extension()), ".dds") && !iequals_ascii(fs_path_to_string(path.extension()), ".png")) {
      continue;
    }

    if (is_sidecar_mip(fs_path_to_string(path.stem()))) {
      continue;
    }

    const auto parsed = parse_replacement_filename(fs_path_to_string(path.filename()));
    if (!parsed.has_value()) {
      continue;
    }

    // Known-bad pack files, skipped so the game's own texture is used instead.
    // tex1_256x80_5040f01a9e7ecc48_6: NSMBW's World 4 map clouds (W4_Cloud_fix) in the SMN HD pack.
    // Its colour under the transparent sky is blocky, and the map's opaque backdrop (mtCloudB)
    // shows colour regardless of alpha: stepped blue rectangles behind the clouds (2026-11-21).
    static constexpr std::string_view kIgnoredReplacements[] = {"tex1_256x80_5040f01a9e7ecc48_6"};
    const auto stem = fs_path_to_string(path.stem());
    if (std::any_of(std::begin(kIgnoredReplacements), std::end(kIgnoredReplacements),
                    [&](std::string_view bad) { return iequals_ascii(stem, bad); })) {
      Log.info("texture_replacement: ignoring known-bad pack file {}", fs_path_to_string(path));
      continue;
    }

    s_replacementIndex.try_emplace(*parsed, path);
    s_indexShapes.insert(texture_shape(parsed->width, parsed->height, parsed->format));
  }

  Log.info("Indexed {} texture replacements", s_replacementIndex.size());
  // NSMBW hands over its icon patches before this index exists, so their prebuild found no pack
  // file to start from; start it again now that the pack can be looked up.
  restart_all_patch_jobs();
  // NSMBW sets the pack's on/off state before aurora_initialize builds this index, so set_enabled
  // saw an empty index; start the prefetch here when the pack is already on.
  if (s_enabled.load(std::memory_order_relaxed)) {
    start_prefetch();
  }
}

const ReplacementIndexEntry* find_replacement_path(const RuntimeTextureKey& key) noexcept {
  if (const auto it = s_replacementIndex.find(key); it != s_replacementIndex.end()) {
    return &it->second;
  }

  if (key.hasTlut) {
    RuntimeTextureKey tlutWildcardKey = key;
    tlutWildcardKey.tlutHash = kReplacementWildcardTlutHash;
    if (const auto it = s_replacementIndex.find(tlutWildcardKey); it != s_replacementIndex.end()) {
      return &it->second;
    }
  }

  RuntimeTextureKey textureWildcardKey = key;
  textureWildcardKey.textureHash = kReplacementWildcardTextureHash;
  if (const auto it = s_replacementIndex.find(textureWildcardKey); it != s_replacementIndex.end()) {
    return &it->second;
  }

  return nullptr;
}

const gfx::TextureHandle* find_cached_replacement(const RuntimeTextureKey& key) noexcept {
  const auto cached = s_replacementCache.find(key);
  if (cached == s_replacementCache.end()) {
    return nullptr;
  }

  touch_cached_replacement(cached);
  return &cached->second.handle;
}

gfx::TextureHandle upload_converted(const std::string& label, const ConvertedTexture* replacement) noexcept {
  const wgpu::Extent3D size{
      .width = replacement->width,
      .height = replacement->height,
      .depthOrArrayLayers = 1,
  };
  const wgpu::TextureDescriptor textureDescriptor{
      .label = label.c_str(),
      .usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst,
      .dimension = wgpu::TextureDimension::e2D,
      .size = size,
      .format = replacement->format,
      .mipLevelCount = replacement->mips,
      .sampleCount = 1,
  };
  auto texture = g_device.CreateTexture(&textureDescriptor);
  const auto viewLabel = fmt::format("{} view", label);
  const wgpu::TextureViewDescriptor textureViewDescriptor{
      .label = viewLabel.c_str(),
      .format = replacement->format,
      .dimension = wgpu::TextureViewDimension::e2D,
      .mipLevelCount = replacement->mips,
  };
  auto textureView = texture.CreateView(&textureViewDescriptor);
  auto handle = std::make_shared<gfx::TextureRef>(std::move(texture), std::move(textureView), wgpu::TextureView{}, size,
                                                  replacement->format, replacement->mips, gfx::InvalidTextureFormat);
  handle->isReplacement = true;
  gfx::write_texture(*handle, replacement->data);
  return handle;
}

// Host time spent loading pack files on demand (read + parse), for AURORA_LOG_TEXTURE_STATS.
std::atomic<uint64_t> s_loadNanos{0};
std::atomic<uint32_t> s_loadCount{0};

// Reads every indexed pack file once on a background-priority thread and discards the bytes, so
// the on-demand load on the game thread finds them in the OS file cache. Pack files are read
// synchronously when a texture first appears; with a cold OS cache the read was ~3x slower
// (read_binary_file: 123 vs 37 profiler samples in the boot window, 2026-10-16). Warming the OS
// cache instead of holding the bytes ourselves keeps the memory reclaimable by Windows and cannot
// change what is drawn.
std::atomic<bool> s_prefetchStarted{false};

void start_prefetch() noexcept {
  if (s_replacementIndex.empty() || s_prefetchStarted.exchange(true, std::memory_order_acq_rel)) {
    return;
  }
  std::vector<std::filesystem::path> paths;
  paths.reserve(s_replacementIndex.size());
  for (const auto& [key, entry] : s_replacementIndex) {
    paths.push_back(entry.path);
  }
  std::thread([paths = std::move(paths)] {
#if defined(_WIN32)
    // Background mode lowers both CPU and I/O priority, so the game's own reads go first.
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);
#endif
    const auto start = std::chrono::steady_clock::now();
    std::vector<char> buffer(1 << 20);
    uint64_t bytes = 0;
    for (const auto& path : paths) {
#if defined(_WIN32)
      std::FILE* file = _wfopen(path.c_str(), L"rb");
#else
      std::FILE* file = std::fopen(path.c_str(), "rb");
#endif
      if (file != nullptr) {
        size_t n = 0;
        while ((n = std::fread(buffer.data(), 1, buffer.size(), file)) > 0) {
          bytes += n;
        }
        std::fclose(file);
      }
    }
    Log.info("Prefetched {} texture pack files ({:.1f} MB) into the OS file cache in {:.1f} s", paths.size(),
             static_cast<double>(bytes) / (1024.0 * 1024.0),
             std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
  }).detach();
}

gfx::TextureHandle load_replacement_texture(const RuntimeTextureKey& key, const ReplacementIndexEntry& entry) noexcept {
  const auto loadStart = std::chrono::steady_clock::now();
  const auto replacement = load_replacement(entry);
  s_loadNanos.fetch_add(static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                            std::chrono::steady_clock::now() - loadStart).count()),
                        std::memory_order_relaxed);
  s_loadCount.fetch_add(1, std::memory_order_relaxed);
  if (!replacement.has_value()) {
    s_failedKeys.insert(key);
    return {};
  }
  return upload_converted(fmt::format("TextureReplacement {}", format_replacement_filename(key)), &*replacement);
}

void cache_replacement(const RuntimeTextureKey& key, const gfx::TextureHandle& handle) noexcept {
  const uint64_t replacementBytes =
      calc_texture_size(handle->format, handle->size.width, handle->size.height, handle->mipCount);
  s_replacementLru.push_front(key);
  s_replacementCache.emplace(
      key, CachedReplacement{.handle = handle, .bytes = replacementBytes, .lruIt = s_replacementLru.begin()});
  s_replacementCacheBytes += replacementBytes;
  evict_replacement_cache_if_needed();
}

// ---- Per-scene preload (aurora_texture_preload_scene) ----
// Pack files are loaded the first time a texture is drawn. NSMBW's title loads 33 of them (44 MB,
// uncompressed BGRA) as its logo and text appear: ~40 ms of reads and ~20 ms of uploads in the
// frames right after the iris wipe opened, a visible stutter (2026-11-07). The product names each
// scene as it is created, while the screen is still black from the previous scene's fade-out, and
// every pack file the scene then loads on demand is recorded under that name. The next time the
// scene starts, its recorded files are loaded before its first frame instead: the black screen
// lasts a little longer and the scene runs without the loads.
//   Lists: "<scene>\t<pack file name>" per line. A seed ships next to the exe
//   (initial_texture_preload.txt, read-only); what this machine learns is appended to
//   <cache>/texture_preload.txt. Names not in the installed pack are skipped, so a different pack
//   just preloads less. All of this runs on the game (GX) thread.
constexpr const char* kSeedPreloadName = "initial_texture_preload.txt";
constexpr const char* kLearnedPreloadName = "texture_preload.txt";
constexpr size_t kMaxPreloadThreads = 8;

absl::flat_hash_map<std::string, std::vector<std::string>> s_scenePreloads;
absl::flat_hash_set<std::string> s_scenePreloadEntries; // "<scene>\t<file>", to append each once
bool s_scenePreloadsRead = false;
std::string s_currentScene;
std::FILE* s_learnedPreloadFile = nullptr;

void read_preload_list(const std::filesystem::path& path) noexcept {
  std::ifstream in(path);
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    const size_t tab = line.find('\t');
    if (tab == std::string::npos || tab == 0 || tab + 1 == line.size()) {
      continue;
    }
    if (s_scenePreloadEntries.insert(line).second) {
      s_scenePreloads[line.substr(0, tab)].push_back(line.substr(tab + 1));
    }
  }
}

void read_preload_lists() noexcept {
  if (s_scenePreloadsRead) {
    return;
  }
  s_scenePreloadsRead = true;
  std::filesystem::path seed = kSeedPreloadName;
  if (g_config.resourcesPath != nullptr && g_config.resourcesPath[0] != '\0') {
    seed = fs_path_from_string(g_config.resourcesPath) / kSeedPreloadName;
  }
  read_preload_list(seed);
  const size_t seeded = s_scenePreloadEntries.size();
  read_preload_list(fs_path_from_string(g_config.cachePath) / kLearnedPreloadName);
  Log.info("Texture preload lists: {} scenes, {} files ({} from the seed)", s_scenePreloads.size(),
           s_scenePreloadEntries.size(), seeded);
}

// Called once per on-demand pack load (a cache miss), so each scene's list only grows by files
// its preload did not already cover.
void record_scene_load(const std::filesystem::path& file) noexcept {
  if (s_currentScene.empty()) {
    return;
  }
  const std::string name = fs_path_to_string(file.filename());
  std::string entry = s_currentScene + '\t' + name;
  if (!s_scenePreloadEntries.insert(entry).second) {
    return;
  }
  s_scenePreloads[s_currentScene].push_back(name);
  if (s_learnedPreloadFile == nullptr) {
    const auto path = fs_path_from_string(g_config.cachePath) / kLearnedPreloadName;
#if defined(_WIN32)
    s_learnedPreloadFile = _wfopen(path.c_str(), L"ab");
#else
    s_learnedPreloadFile = std::fopen(path.c_str(), "ab");
#endif
    if (s_learnedPreloadFile == nullptr) {
      return;
    }
  }
  entry += '\n';
  std::fwrite(entry.data(), 1, entry.size(), s_learnedPreloadFile);
  std::fflush(s_learnedPreloadFile);
}

void preload_scene(const char* scene) noexcept {
  s_currentScene = scene != nullptr ? scene : "";
  if (s_currentScene.empty() || !enabled() || s_replacementIndex.empty()) {
    return;
  }
  read_preload_lists();
  const auto list = s_scenePreloads.find(s_currentScene);
  if (list == s_scenePreloads.end()) {
    return;
  }

  struct Work {
    RuntimeTextureKey key;
    const ReplacementIndexEntry* entry;
    std::optional<ConvertedTexture> texture;
  };
  std::vector<Work> work;
  for (const auto& name : list->second) {
    const auto key = parse_replacement_filename(name);
    if (!key.has_value() || s_replacementCache.contains(*key) || s_failedKeys.contains(*key)) {
      continue;
    }
    const auto entry = s_replacementIndex.find(*key);
    if (entry != s_replacementIndex.end()) {
      work.push_back(Work{.key = *key, .entry = &entry->second});
    }
  }
  if (work.empty()) {
    return;
  }

  // Reads and DDS parsing in parallel; GPU uploads stay on this thread, as on demand.
  const auto start = std::chrono::steady_clock::now();
  std::atomic<size_t> next{0};
  const auto readSome = [&] {
    for (size_t i = next.fetch_add(1); i < work.size(); i = next.fetch_add(1)) {
      work[i].texture = load_replacement(*work[i].entry);
    }
  };
  const size_t threadCount =
      std::min({kMaxPreloadThreads, work.size(), static_cast<size_t>(std::max(1u, std::thread::hardware_concurrency()))});
  std::vector<std::thread> threads;
  for (size_t i = 1; i < threadCount; ++i) {
    threads.emplace_back(readSome);
  }
  readSome();
  for (auto& thread : threads) {
    thread.join();
  }
  const auto read = std::chrono::steady_clock::now();
  uint64_t bytes = 0;
  size_t loaded = 0;
  for (auto& item : work) {
    if (!item.texture.has_value()) {
      s_failedKeys.insert(item.key);
      continue;
    }
    bytes += item.texture->data.size();
    cache_replacement(item.key, upload_converted(fmt::format("TextureReplacement {}", format_replacement_filename(item.key)),
                                                 &*item.texture));
    item.texture.reset();
    ++loaded;
  }
  const auto done = std::chrono::steady_clock::now();
  Log.info("texture_replacement: preloaded {} pack files ({:.1f} MB) for scene '{}' in {:.1f} ms (read {:.1f} ms on {} "
           "threads, upload {:.1f} ms)",
           loaded, static_cast<double>(bytes) / (1024.0 * 1024.0), s_currentScene,
           std::chrono::duration<double, std::milli>(done - start).count(),
           std::chrono::duration<double, std::milli>(read - start).count(), threadCount,
           std::chrono::duration<double, std::milli>(done - read).count());
}

bool dump_editable_texture_dds(const RuntimeTextureKey& key, const GXTexObj_& obj) noexcept {
  const ArrayRef<uint8_t> texData{static_cast<const uint8_t*>(obj.data), UINT32_MAX};
  const uint32_t texWidth = obj.width();
  const uint32_t texHeight = obj.height();

  ConvertedTexture pixels;
  if (is_palette_format(obj.format())) {
    const TlutMetadata* tlut = get_loaded_tlut(obj);
    if (tlut == nullptr) {
      return false;
    }
    pixels =
        convert_texture_palette(obj.format(), texWidth, texHeight, 1, texData, static_cast<GXTlutFmt>(tlut->format),
                                tlut->entries, {tlut->data.data(), tlut->data.size()});
  } else {
    pixels = convert_texture(obj.format(), texWidth, texHeight, 1, texData);
  }

  const uint64_t rgbaBytes = calc_texture_size(wgpu::TextureFormat::RGBA8Unorm, texWidth, texHeight, 1);

  if (pixels.data.empty() || pixels.format != wgpu::TextureFormat::RGBA8Unorm || pixels.data.size() != rgbaBytes) {
    return false;
  }

  const auto path = s_dumpRoot / format_replacement_filename(key);
  return dds::write_rgba8_dds(path, texWidth, texHeight, pixels.data);
}

bool report_missing_key(const RuntimeTextureKey& key, const GXTexObj_& obj) noexcept {
  if (!s_reportedMisses.insert(key).second) {
    return false;
  }

  if (g_config.allowTextureDumps) {
    dump_editable_texture_dds(key, obj);
  }
  return true;
}

void initialize() noexcept { build_index(); }

void shutdown() noexcept {
  if (s_learnedPreloadFile != nullptr) {
    std::fclose(s_learnedPreloadFile);
    s_learnedPreloadFile = nullptr;
  }
  s_replacementIndex.clear();
  s_indexShapes.clear();
  s_replacementCache.clear();
  s_failedKeys.clear();
  s_reportedMisses.clear();
  s_pendingTluts.clear();
  for (auto& tlut : s_loadedTluts) {
    tlut = {};
  }
  s_replacementLru.clear();
  s_replacementCacheBytes = 0;
  s_replacementRoot.clear();
  s_dumpRoot.clear();
}

// Mirrors of the guest palettes, kept only so find_replacement can hash and the DDS dump decode a
// CI palette. The renderer uploads from the guest pointer, so skip this work when replacement is off.
void register_tlut(const GXTlutObj* obj, const void* data, GXTlutFmt format, uint16_t entries) noexcept {
  if (!g_config.allowTextureReplacements) {
    return;
  }
  if (obj == nullptr || data == nullptr) {
    return;
  }

  // A registration is only consumed by a matching load_tlut, and the map is keyed by a guest address
  // the game may free and reuse, so a table this large means stale entries: drop them wholesale.
  constexpr size_t kMaxPendingTluts = 4096;
  if (s_pendingTluts.size() >= kMaxPendingTluts && !s_pendingTluts.contains(obj)) {
    s_pendingTluts.clear();
  }

  const size_t sz = static_cast<size_t>(entries) * 2;
  ByteBuffer buffer{sz};
  std::memcpy(buffer.data(), static_cast<const uint8_t*>(data), sz);
  s_pendingTluts[obj] = {
      .size = static_cast<uint32_t>(entries) * 2,
      .format = static_cast<uint32_t>(format),
      .entries = entries,
      .valid = true,
      .source = obj,
      .data = std::move(buffer),
  };
}

void load_tlut(const GXTlutObj* obj, uint32_t idx) noexcept {
  if (!g_config.allowTextureReplacements) {
    return;
  }
  if (idx >= s_loadedTluts.size()) {
    return;
  }

  // Consume the pending registration. The map is keyed by a guest object address that can be freed
  // or reused at any time, and entries used to live until shutdown.
  if (const auto it = s_pendingTluts.find(obj); it != s_pendingTluts.end()) {
    s_loadedTluts[idx] = std::move(it->second);
    s_pendingTluts.erase(it);
    return;
  }

  // The same object may legally be loaded into several hardware slots; only the first load finds the
  // pending entry, so recover the palette from whichever slot already holds it.
  for (const auto& loaded : s_loadedTluts) {
    if (!loaded.valid || loaded.source != obj) {
      continue;
    }
    s_loadedTluts[idx] = {
        .size = loaded.size,
        .format = loaded.format,
        .entries = loaded.entries,
        .valid = loaded.valid,
        .source = loaded.source,
        .data = loaded.data.clone(),
    };
    return;
  }

  s_loadedTluts[idx] = {};
}

// ---- Texture patches -------------------------------------------------------------------------
// A product can paint images over rectangles of a game texture (NSMBW: controller glyphs over the
// Wii button icons of its PictureFont sheet). The base is the texture pack's file when the pack is
// on and has one, otherwise the decoded original, so patches work with or without a pack.

struct PatchImage {
  uint32_t width = 0;
  uint32_t height = 0;
  std::vector<uint8_t> rgba; // straight alpha
};

struct TexturePatch {
  uint16_t x, y, width, height; // native texels
  std::shared_ptr<const PatchImage> image;
  // The drawn part of the image, in its pixels. `keepDetail`: AuroraTexturePatch::srcWidth was set.
  float srcX = 0, srcY = 0, srcWidth = 0, srcHeight = 0;
  bool keepDetail = false;
};

struct PatchedTexture {
  uint32_t generation = 0;
  bool fromPack = false;
  TextureHandle handle;
};

// Patch sets are written by the event thread and read by the GX thread.
std::mutex s_patchMutex;
absl::flat_hash_map<RuntimeTextureKey, std::vector<TexturePatch>> s_patches;
absl::flat_hash_set<uint64_t> s_patchShapes; // under s_patchMutex, like s_patches
std::atomic<bool> s_hasPatches{false};
std::atomic<uint32_t> s_patchGeneration{0};
// The generation each texture's patch list was last set at. Per texture: set_patches is called once
// per patched texture, so a global value moved on under the others and their prebuilt results
// never matched (2026-11-07). Under s_patchMutex.
absl::flat_hash_map<RuntimeTextureKey, uint32_t> s_patchKeyGeneration;
// Decoded images keyed by the caller's PNG buffer, which must stay alive (embedded data).
absl::flat_hash_map<const uint8_t*, std::shared_ptr<const PatchImage>> s_patchImages;
// GX thread only.
absl::flat_hash_map<RuntimeTextureKey, PatchedTexture> s_patchedCache;

RuntimeTextureKey make_patch_key(uint64_t hash, uint32_t width, uint32_t height, uint32_t format) noexcept {
  return RuntimeTextureKey{.textureHash = hash, .width = width, .height = height, .format = format};
}

std::shared_ptr<const PatchImage> decode_patch_image(const uint8_t* png, size_t size) noexcept {
  if (const auto it = s_patchImages.find(png); it != s_patchImages.end()) {
    return it->second;
  }
  auto decoded = png::load_png_bytes(png, size);
  if (!decoded.has_value() || decoded->format != wgpu::TextureFormat::RGBA8Unorm) {
    Log.warn("texture_replacement: could not decode a {}-byte patch image", size);
    return {};
  }
  auto image = std::make_shared<PatchImage>();
  image->width = decoded->width;
  image->height = decoded->height;
  image->rgba.assign(decoded->data.data(), decoded->data.data() + decoded->data.size());
  s_patchImages.emplace(png, image);
  return image;
}

void restart_patch_job_locked(const RuntimeTextureKey& patchKey, uint32_t generation) noexcept;

void set_patches(uint64_t hash, uint32_t width, uint32_t height, uint32_t format, const AuroraTexturePatch* patches,
                 size_t count) noexcept {
  std::vector<TexturePatch> list;
  std::lock_guard lock(s_patchMutex);
  for (size_t i = 0; i < count; ++i) {
    const auto& p = patches[i];
    auto image = p.png != nullptr ? decode_patch_image(p.png, p.pngSize) : nullptr;
    TexturePatch patch{p.x, p.y, p.width, p.height, std::move(image)};
    if (patch.image) {
      const float w = static_cast<float>(patch.image->width), h = static_cast<float>(patch.image->height);
      patch.keepDetail = p.srcWidth != 0;
      patch.srcX = patch.keepDetail ? p.srcX * w / 65536.0f : 0.0f;
      patch.srcY = patch.keepDetail ? p.srcY * h / 65536.0f : 0.0f;
      patch.srcWidth = patch.keepDetail ? p.srcWidth * w / 65536.0f : w;
      patch.srcHeight = patch.keepDetail ? p.srcHeight * h / 65536.0f : h;
    }
    list.push_back(std::move(patch));
  }
  const auto key = make_patch_key(hash, width, height, format);
  if (list.empty()) {
    s_patches.erase(key);
  } else {
    s_patches[key] = std::move(list);
  }
  s_patchShapes.clear();
  for (const auto& [k, v] : s_patches) {
    s_patchShapes.insert(texture_shape(k.width, k.height, k.format));
  }
  s_hasPatches.store(!s_patches.empty(), std::memory_order_relaxed);
  const uint32_t generation = s_patchGeneration.fetch_add(1, std::memory_order_relaxed) + 1;
  s_patchKeyGeneration[key] = generation;
  restart_patch_job_locked(key, generation);
  // Same flush as the pack toggle: every texture gx already resolved may now be stale.
  s_revision.fetch_add(1, std::memory_order_release);
}

// Samples the patch's part of its image bilinearly at (u, v) in [0,1]; colour is premultiplied by
// alpha. Clamped to that part, so a neighbouring icon on the same sheet never bleeds in.
std::array<float, 4> sample_premultiplied(const TexturePatch& patch, float u, float v) noexcept {
  const PatchImage& image = *patch.image;
  const float fx = std::clamp(patch.srcX + u * patch.srcWidth - 0.5f, patch.srcX,
                              std::max(patch.srcX, patch.srcX + patch.srcWidth - 1.0f));
  const float fy = std::clamp(patch.srcY + v * patch.srcHeight - 0.5f, patch.srcY,
                              std::max(patch.srcY, patch.srcY + patch.srcHeight - 1.0f));
  const uint32_t x0 = static_cast<uint32_t>(fx), y0 = static_cast<uint32_t>(fy);
  const uint32_t x1 = std::min(x0 + 1, image.width - 1), y1 = std::min(y0 + 1, image.height - 1);
  const float tx = fx - x0, ty = fy - y0;
  std::array<float, 4> out{};
  const auto add = [&](uint32_t x, uint32_t y, float w) {
    const uint8_t* p = &image.rgba[(static_cast<size_t>(y) * image.width + x) * 4];
    const float a = p[3] / 255.0f;
    out[0] += p[0] * a * w;
    out[1] += p[1] * a * w;
    out[2] += p[2] * a * w;
    out[3] += a * w;
  };
  add(x0, y0, (1 - tx) * (1 - ty));
  add(x1, y0, tx * (1 - ty));
  add(x0, y1, (1 - tx) * ty);
  add(x1, y1, tx * ty);
  return out;
}

// Bilinear upscale of an 8-bit RGBA/BGRA base by an integer factor. Without a pack the base is the
// native texture (NSMBW's picture font: 32 px cells), and drawing a 128 px glyph into it threw away
// 15/16 of its pixels; the upscaled texture samples like the original (same UVs, bilinear), but
// gives the patched cells room for the glyph's real resolution.
ConvertedTexture upscale_base(const ConvertedTexture& src, uint32_t factor) noexcept {
  ConvertedTexture out{.format = src.format, .width = src.width * factor, .height = src.height * factor, .mips = 1};
  out.data = ByteBuffer(static_cast<size_t>(out.width) * out.height * 4);
  const uint8_t* in = src.data.data();
  uint8_t* dst = out.data.data();
  for (uint32_t y = 0; y < out.height; ++y) {
    const float fy = std::clamp((y + 0.5f) / factor - 0.5f, 0.0f, static_cast<float>(src.height - 1));
    const uint32_t y0 = static_cast<uint32_t>(fy), y1 = std::min(y0 + 1, src.height - 1);
    const float ty = fy - y0;
    for (uint32_t x = 0; x < out.width; ++x) {
      const float fx = std::clamp((x + 0.5f) / factor - 0.5f, 0.0f, static_cast<float>(src.width - 1));
      const uint32_t x0 = static_cast<uint32_t>(fx), x1 = std::min(x0 + 1, src.width - 1);
      const float tx = fx - x0;
      const uint8_t* p00 = in + (static_cast<size_t>(y0) * src.width + x0) * 4;
      const uint8_t* p10 = in + (static_cast<size_t>(y0) * src.width + x1) * 4;
      const uint8_t* p01 = in + (static_cast<size_t>(y1) * src.width + x0) * 4;
      const uint8_t* p11 = in + (static_cast<size_t>(y1) * src.width + x1) * 4;
      uint8_t* d = dst + (static_cast<size_t>(y) * out.width + x) * 4;
      for (int c = 0; c < 4; ++c) {
        const float v = (p00[c] * (1 - tx) + p10[c] * tx) * (1 - ty) + (p01[c] * (1 - tx) + p11[c] * tx) * ty;
        d[c] = static_cast<uint8_t>(v + 0.5f);
      }
    }
  }
  return out;
}

// Clears each patch rectangle and draws its image into it, aspect-fit and centred. The base may be
// an upscaled pack texture, so rectangles are scaled from native texels to the base's size.
// When the glyph is larger than its rectangle, each texel averages an n x n grid of bilinear
// samples (n = shrink ratio), so thin outlines don't break up into jaggies.
void apply_patches(ConvertedTexture& base, uint32_t nativeWidth, uint32_t nativeHeight,
                   const std::vector<TexturePatch>& patches) noexcept {
  const bool bgra = base.format == wgpu::TextureFormat::BGRA8Unorm;
  const float sx = static_cast<float>(base.width) / nativeWidth;
  const float sy = static_cast<float>(base.height) / nativeHeight;
  uint8_t* pixels = base.data.data();
  for (const auto& patch : patches) {
    const uint32_t rx0 = std::min(static_cast<uint32_t>(patch.x * sx), base.width);
    const uint32_t ry0 = std::min(static_cast<uint32_t>(patch.y * sy), base.height);
    const uint32_t rx1 = std::min(static_cast<uint32_t>((patch.x + patch.width) * sx), base.width);
    const uint32_t ry1 = std::min(static_cast<uint32_t>((patch.y + patch.height) * sy), base.height);
    for (uint32_t y = ry0; y < ry1; ++y) {
      std::memset(pixels + (static_cast<size_t>(y) * base.width + rx0) * 4, 0, (rx1 - rx0) * 4);
    }
    if (!patch.image || patch.image->width == 0 || patch.image->height == 0) {
      continue;
    }
    const float rw = static_cast<float>(rx1 - rx0), rh = static_cast<float>(ry1 - ry0);
    const float fit = std::min(rw / patch.srcWidth, rh / patch.srcHeight);
    const float dw = patch.srcWidth * fit, dh = patch.srcHeight * fit;
    const float ox = rx0 + (rw - dw) * 0.5f, oy = ry0 + (rh - dh) * 0.5f;
    const int n = std::clamp(static_cast<int>(std::ceil(1.0f / fit)), 1, 8);
    for (uint32_t y = ry0; y < ry1; ++y) {
      if ((y + 1.0f - oy) / dh < 0.0f || (y - oy) / dh > 1.0f) {
        continue;
      }
      for (uint32_t x = rx0; x < rx1; ++x) {
        if ((x + 1.0f - ox) / dw < 0.0f || (x - ox) / dw > 1.0f) {
          continue;
        }
        std::array<float, 4> c{};
        for (int sy = 0; sy < n; ++sy) {
          const float v = (y + (sy + 0.5f) / n - oy) / dh;
          for (int sx = 0; sx < n; ++sx) {
            const float u = (x + (sx + 0.5f) / n - ox) / dw;
            if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f) {
              continue; // outside the glyph: transparent
            }
            const auto s = sample_premultiplied(patch, u, v);
            for (int k = 0; k < 4; ++k) {
              c[k] += s[k] / static_cast<float>(n * n);
            }
          }
        }
        uint8_t* d = pixels + (static_cast<size_t>(y) * base.width + x) * 4;
        const float a = c[3];
        const float inv = a > 0.0f ? 1.0f / a : 0.0f;
        const uint8_t r = static_cast<uint8_t>(std::clamp(c[0] * inv, 0.0f, 255.0f));
        const uint8_t g = static_cast<uint8_t>(std::clamp(c[1] * inv, 0.0f, 255.0f));
        const uint8_t b = static_cast<uint8_t>(std::clamp(c[2] * inv, 0.0f, 255.0f));
        d[0] = bgra ? b : r;
        d[1] = g;
        d[2] = bgra ? r : b;
        d[3] = static_cast<uint8_t>(std::clamp(a * 255.0f + 0.5f, 0.0f, 255.0f));
      }
    }
  }
}

// The CPU half of a patched texture: load the base (pack file, else the original guest texture),
// upscale an original base, draw the patches. Pure CPU work, so it can run on a worker thread.
// Building NSMBW's button-icon font (pack base 2048x2048) took 24-31 ms; done on the game thread
// when the title's text first drew, it was a third of an 86 ms frame (2026-11-07).
struct PatchBuildResult {
  std::optional<ConvertedTexture> texture;
  bool baseFromPack = false;
  bool needsOriginal = false; // the pack base can't be patched and no guest bytes were given
};

PatchBuildResult build_patched_texture(const RuntimeTextureKey& key, const std::filesystem::path* packPath,
                                       const uint8_t* original, size_t originalSize,
                                       const std::vector<TexturePatch>& patches) noexcept {
  PatchBuildResult result;
  std::optional<ConvertedTexture> base;
  if (packPath != nullptr) {
    base = load_replacement(ReplacementIndexEntry{*packPath});
    // A block-compressed pack texture can't be written to, so patch the original instead. Found
    // with NSMBW's bubble arrow, whose pack copy is format 62 and whose only patch erases it.
    if (base.has_value() && base->format != wgpu::TextureFormat::RGBA8Unorm &&
        base->format != wgpu::TextureFormat::BGRA8Unorm) {
      base.reset();
    }
  }
  result.baseFromPack = base.has_value();
  if (!base.has_value()) {
    if (original == nullptr) {
      result.needsOriginal = true;
      return result;
    }
    base = convert_texture(key.format, key.width, key.height, 1, {original, originalSize});
  }
  if (base->format != wgpu::TextureFormat::RGBA8Unorm && base->format != wgpu::TextureFormat::BGRA8Unorm) {
    Log.warn("texture_replacement: cannot patch {} (base format {} is not 8-bit RGBA)",
             format_replacement_filename(key), static_cast<uint32_t>(base->format));
    return result;
  }
  if (base->mips != 1) {
    // Patching only the top level would leave the unpatched icons in the smaller mips.
    Log.warn("texture_replacement: cannot patch {} (base has {} mips)", format_replacement_filename(key), base->mips);
    return result;
  }
  if (!result.baseFromPack) {
    // Upscale so the smallest patch rectangle gets >= 128 texels (Kenney's "Double" glyphs are
    // 128 px), capped at 2048 px per side.
    uint32_t minSide = UINT32_MAX;
    for (const auto& p : patches) {
      minSide = std::min<uint32_t>(minSide, std::min(p.width, p.height));
    }
    uint32_t factor = 1;
    const auto losesDetail = [&] {
      return std::any_of(patches.begin(), patches.end(), [&](const TexturePatch& p) {
        return p.keepDetail && p.srcWidth > static_cast<float>(p.width * factor);
      });
    };
    while ((minSide * factor < 128 || losesDetail()) && std::max(base->width, base->height) * factor * 2 <= 2048) {
      factor *= 2;
    }
    if (factor > 1) {
      base = upscale_base(*base, factor);
    }
  }
  apply_patches(*base, key.width, key.height, patches);
  result.texture = std::move(base);
  return result;
}

// A patched texture built ahead of time on a worker thread. set_patches starts one at boot and on
// every icon-set change, long before the texture is next drawn, so find_patched normally only
// uploads the result. Keyed like s_patches, under s_patchMutex.
struct PatchJob {
  uint32_t generation = 0;
  bool fromPack = false;
  std::shared_future<PatchBuildResult> result;
};
absl::flat_hash_map<RuntimeTextureKey, PatchJob> s_patchJobs;
// The original guest bytes of each patched texture, saved at its first build. The key includes
// their hash, so they never change; with them a rebuild that has no pack base (the icons switch
// with the input context) can also run ahead of time. Under s_patchMutex.
absl::flat_hash_map<RuntimeTextureKey, std::vector<uint8_t>> s_patchOriginals;

// Under s_patchMutex.
void start_patch_job_locked(const RuntimeTextureKey& patchKey, const std::vector<TexturePatch>& patches,
                            uint32_t generation) noexcept {
  const bool packOn = g_config.allowTextureReplacements && s_enabled.load(std::memory_order_relaxed);
  const auto* packEntry = packOn ? find_replacement_path(patchKey) : nullptr;
  std::optional<std::filesystem::path> packPath;
  if (packEntry != nullptr) {
    packPath = packEntry->path;
  }
  std::vector<uint8_t> originalBytes;
  if (const auto it = s_patchOriginals.find(patchKey); it != s_patchOriginals.end()) {
    originalBytes = it->second;
  } else if (!packPath.has_value()) {
    return; // nothing to build from until the guest draws the texture once
  }
  std::packaged_task<PatchBuildResult()> task(
      [patchKey, patches, packPath = std::move(packPath), originalBytes = std::move(originalBytes)] {
        return build_patched_texture(patchKey, packPath ? &*packPath : nullptr,
                                     originalBytes.empty() ? nullptr : originalBytes.data(), originalBytes.size(),
                                     patches);
      });
  s_patchJobs[patchKey] =
      PatchJob{.generation = generation, .fromPack = packEntry != nullptr, .result = task.get_future().share()};
  std::thread(std::move(task)).detach();
}

// Under s_patchMutex: drops the job for an older patch set and starts one for the current set.
void restart_patch_job_locked(const RuntimeTextureKey& patchKey, uint32_t generation) noexcept {
  s_patchJobs.erase(patchKey);
  if (const auto it = s_patches.find(patchKey); it != s_patches.end()) {
    start_patch_job_locked(patchKey, it->second, generation);
  }
}

void restart_all_patch_jobs() noexcept {
  std::lock_guard lock(s_patchMutex);
  for (const auto& [patchKey, patches] : s_patches) {
    restart_patch_job_locked(patchKey, s_patchKeyGeneration[patchKey]);
  }
}

std::optional<TextureHandle> find_patched(const RuntimeTextureKey& key, const GXTexObj_& obj, bool packOn) noexcept {
  const RuntimeTextureKey patchKey = make_patch_key(key.textureHash, key.width, key.height, key.format);
  std::vector<TexturePatch> patches;
  uint32_t generation = 0;
  std::optional<PatchJob> job;
  {
    std::lock_guard lock(s_patchMutex);
    const auto it = s_patches.find(patchKey);
    if (it == s_patches.end()) {
      return std::nullopt;
    }
    patches = it->second;
    generation = s_patchKeyGeneration[patchKey];
    if (const auto jt = s_patchJobs.find(patchKey); jt != s_patchJobs.end()) {
      job = jt->second;
    }
  }

  const auto* packEntry = packOn ? find_replacement_path(key) : nullptr;
  const bool fromPack = packEntry != nullptr;
  if (const auto it = s_patchedCache.find(key);
      it != s_patchedCache.end() && it->second.generation == generation && it->second.fromPack == fromPack) {
    return it->second.handle;
  }

  const auto start = std::chrono::steady_clock::now();
  const u32 dataSize =
      GXGetTexBufferSize(static_cast<u16>(obj.width()), static_cast<u16>(obj.height()), obj.format(), false, 0);
  const auto* original = static_cast<const uint8_t*>(obj.data);
  // The job's shared state (kept alive by `job`) owns a prebuilt result; a build here owns `local`.
  PatchBuildResult local;
  const PatchBuildResult* built = nullptr;
  if (job.has_value() && job->generation == generation && job->fromPack == fromPack) {
    const auto& result = job->result.get(); // normally finished long ago; else waits for the rest
    if (!result.needsOriginal) {
      built = &result;
    }
  }
  const bool prebuilt = built != nullptr;
  if (!prebuilt) {
    local = build_patched_texture(key, fromPack ? &packEntry->path : nullptr, original, dataSize, patches);
    built = &local;
  }
  if (!built->baseFromPack && original != nullptr) {
    std::lock_guard lock(s_patchMutex);
    if (!s_patchOriginals.contains(patchKey)) {
      s_patchOriginals.emplace(patchKey, std::vector<uint8_t>(original, original + dataSize));
    }
  }
  if (!built->texture.has_value()) {
    return std::nullopt;
  }
  auto handle = upload_converted(fmt::format("PatchedTexture {}", format_replacement_filename(key)), &*built->texture);
  s_patchedCache[key] = PatchedTexture{.generation = generation, .fromPack = fromPack, .handle = handle};
  Log.info("texture_replacement: patched {} ({} rects, base {} {}x{}, {}) - {:.1f} ms on the game thread",
           format_replacement_filename(key), patches.size(), built->baseFromPack ? "pack" : "original",
           built->texture->width, built->texture->height, prebuilt ? "prebuilt" : "built here",
           std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
  return handle;
}

std::optional<TextureHandle> find_replacement(const GXTexObj_& obj) noexcept {
  ZoneScoped;

  const bool packOn = g_config.allowTextureReplacements && s_enabled.load(std::memory_order_relaxed);
  const bool hasPatches = s_hasPatches.load(std::memory_order_relaxed);
  if (!packOn && !hasPatches) {
    return std::nullopt;
  }

  // Hashing the whole texture (build_runtime_key) is the expensive part, and almost no texture
  // can match: skip it unless the pack or a patch has a key of this shape. Dumping needs every
  // texture's key, so it disables the filter.
  const uint64_t shape = texture_shape(obj.width(), obj.height(), obj.format());
  const bool packCandidate = packOn && (g_config.allowTextureDumps || s_indexShapes.contains(shape));
  bool patchCandidate = false;
  if (hasPatches) {
    std::lock_guard lock(s_patchMutex);
    patchCandidate = s_patchShapes.contains(shape);
  }
  if (!packCandidate && !patchCandidate) {
    return std::nullopt;
  }

  const RuntimeTextureKey key = build_runtime_key(obj);
  // AURORA_LOG_REPLACEMENT_LOOKUPS=1: each pack-shaped lookup's outcome, once per key and outcome.
  static const bool logLookups = std::getenv("AURORA_LOG_REPLACEMENT_LOOKUPS") != nullptr;
  const auto logLookup = [&](const char* outcome, const gfx::TextureHandle* handle) {
    if (!logLookups) {
      return;
    }
    static absl::flat_hash_set<std::string> s_logged;
    const std::string name = format_replacement_filename(key);
    if (!s_logged.insert(name + outcome).second) {
      return;
    }
    std::fprintf(stderr, "[texture_replacement] lookup %s: %s%s\n", name.c_str(), outcome,
                 handle != nullptr && *handle != nullptr
                     ? fmt::format(" -> {}x{}", (*handle)->size.width, (*handle)->size.height).c_str()
                     : "");
  };
  if (patchCandidate) {
    if (auto patched = find_patched(key, obj, packOn); patched.has_value()) {
      return patched;
    }
  }
  if (!packCandidate) {
    return std::nullopt;
  }
  const auto* path = find_replacement_path(key);
  if (path == nullptr) {
    logLookup("no pack entry", nullptr);
    report_missing_key(key, obj);
    return std::nullopt;
  }

  if (const auto* cached = find_cached_replacement(key); cached != nullptr) {
    logLookup("cached", cached);
    if (logLookups) {
      static absl::flat_hash_map<std::string, uint32_t> s_hits;
      const std::string name = format_replacement_filename(key);
      if (const uint32_t n = ++s_hits[name]; (n & (n - 1)) == 0) {
        std::fprintf(stderr, "[texture_replacement] lookup %s: cached hit #%u (frame %u)\n", name.c_str(), n,
                     gfx::current_frame());
      }
    }
    return *cached;
  }

  if (s_failedKeys.contains(key)) {
    logLookup("failed earlier", nullptr);
    return std::nullopt;
  }

  auto handle = load_replacement_texture(key, *path);
  if (!handle) {
    return std::nullopt;
  }

  cache_replacement(key, handle);
  logLookup("loaded now", &handle);
  // Once per load (cache hits return above), so a run shows which pack files actually matched.
  Log.info("texture_replacement: loaded {}", fs_path_to_string(path->path.filename()));
  record_scene_load(path->path);
  return handle;
}

bool replacement_rgba8(const void* gxData, uint32_t width, uint32_t height, uint32_t format,
                       void (*receive)(void* user, uint32_t width, uint32_t height, const void* rgba8),
                       void* user) noexcept {
  if (gxData == nullptr || receive == nullptr || !enabled() || is_palette_format(format)) {
    return false;
  }
  // The same key build_runtime_key makes for a draw of this texture.
  RuntimeTextureKey key{.width = width, .height = height, .hasTlut = false, .format = format};
  const uint32_t size = GXGetTexBufferSize(static_cast<u16>(width), static_cast<u16>(height), format, false, 0);
  key.textureHash = XXH64(gxData, size, 0);
  const auto* entry = find_replacement_path(key);
  if (entry == nullptr) {
    return false;
  }
  const auto image = load_replacement(*entry);
  // The base level comes first in the data; mips (if any) follow it. Uncompressed 32-bit DDS files
  // (every NSMBW pack file checked on 2026-10-26) load as BGRA8, so swap to RGBA for the caller.
  const size_t bytes = image ? static_cast<size_t>(image->width) * image->height * 4 : 0;
  if (!image || image->data.size() < bytes) {
    return false;
  }
  if (image->format == wgpu::TextureFormat::RGBA8Unorm) {
    receive(user, image->width, image->height, image->data.data());
    return true;
  }
  if (image->format != wgpu::TextureFormat::BGRA8Unorm) {
    return false;
  }
  std::vector<uint8_t> rgba(image->data.data(), image->data.data() + bytes);
  for (size_t i = 0; i < bytes; i += 4) {
    std::swap(rgba[i], rgba[i + 2]);
  }
  receive(user, image->width, image->height, rgba.data());
  return true;
}

std::string build_texture_replacement_name(const GXTexObj_& obj) noexcept {
  const RuntimeTextureKey key = build_runtime_key(obj);
  return format_replacement_filename(key);
}

void set_enabled(bool enabled) noexcept {
  if (s_enabled.exchange(enabled, std::memory_order_relaxed) != enabled) {
    s_revision.fetch_add(1, std::memory_order_release);
    restart_all_patch_jobs(); // the patched textures' base switches between pack and original
  }
  if (enabled && g_config.allowTextureReplacements) {
    start_prefetch();
  }
}

uint64_t take_load_nanos(uint32_t& count) noexcept {
  count = s_loadCount.exchange(0, std::memory_order_relaxed);
  return s_loadNanos.exchange(0, std::memory_order_relaxed);
}

bool enabled() noexcept { return g_config.allowTextureReplacements && s_enabled.load(std::memory_order_relaxed); }

uint32_t revision() noexcept { return s_revision.load(std::memory_order_acquire); }
uint64_t cached_bytes() noexcept { return s_replacementCacheBytes; }
size_t cached_count() noexcept { return s_replacementCache.size(); }

} // namespace aurora::gfx::texture_replacement
