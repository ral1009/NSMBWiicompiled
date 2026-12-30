#include "pipeline.hpp"

#include "../internal.hpp"
#include "../webgpu/gpu.hpp"
#include "gx_fmt.hpp"
#include "shader_info.hpp"
#include "tracy/Tracy.hpp"

#include <condition_variable>
#include <list>
#include <memory>
#include <mutex>

#include <absl/container/flat_hash_map.h>

namespace aurora::gx {
static Module Log("aurora::gx");

namespace {
// Cap live wgpu::ShaderModule entries retained after pipeline creation. Once a
// wgpu::RenderPipeline is built it no longer needs the wgpu::ShaderModule kept
// alive, and Dawn retains parsed WGSL/Tint IR inside each module.
constexpr size_t kMaxCachedShaderModules = 256;

struct ShaderConfigHash {
  size_t operator()(const ShaderConfig& config) const noexcept { return static_cast<size_t>(xxh3_hash(config)); }
};

struct CachedShaderModule {
  std::condition_variable ready;
  wgpu::ShaderModule module;
  std::list<ShaderConfig>::iterator lruIt;
  bool inLru = false;
  bool compiling = true;
};

std::mutex sShaderModuleCacheMutex;
absl::flat_hash_map<ShaderConfig, std::shared_ptr<CachedShaderModule>, ShaderConfigHash> sShaderModuleCache;
std::list<ShaderConfig> sShaderModuleLru;

void evict_shader_modules_locked() {
  while (sShaderModuleCache.size() > kMaxCachedShaderModules && !sShaderModuleLru.empty()) {
    const ShaderConfig evictKey = sShaderModuleLru.back();
    sShaderModuleLru.pop_back();
    if (const auto it = sShaderModuleCache.find(evictKey); it != sShaderModuleCache.end()) {
      it->second->inLru = false;
      sShaderModuleCache.erase(it);
    }
  }
}

wgpu::ShaderModule cached_shader_module(const ShaderConfig& config) {
  std::shared_ptr<CachedShaderModule> entry;
  {
    std::unique_lock lock{sShaderModuleCacheMutex};
    const auto it = sShaderModuleCache.find(config);
    if (it == sShaderModuleCache.end()) {
      entry = std::make_shared<CachedShaderModule>();
      sShaderModuleCache.emplace(config, entry);
    } else {
      entry = it->second;
      if (entry->inLru && entry->lruIt != sShaderModuleLru.begin()) {
        sShaderModuleLru.splice(sShaderModuleLru.begin(), sShaderModuleLru, entry->lruIt);
        entry->lruIt = sShaderModuleLru.begin();
      }
      entry->ready.wait(lock, [&] { return !entry->compiling; });
      return entry->module;
    }
  }

  auto module = build_shader(config);
  {
    std::lock_guard lock{sShaderModuleCacheMutex};
    entry->module = module;
    entry->compiling = false;
    if (const auto it = sShaderModuleCache.find(config); it != sShaderModuleCache.end() && it->second == entry) {
      sShaderModuleLru.push_front(config);
      entry->lruIt = sShaderModuleLru.begin();
      entry->inLru = true;
      evict_shader_modules_locked();
    }
  }
  entry->ready.notify_all();
  return module;
}
} // namespace

wgpu::RenderPipeline create_pipeline(const PipelineConfig& config) {
  ZoneScoped;
  const auto shader = cached_shader_module(config.shaderConfig);
  return build_pipeline(config, {}, shader, "GX Pipeline");
}

void clear_shader_module_cache() {
  std::lock_guard lock{sShaderModuleCacheMutex};
  for (auto& [_, entry] : sShaderModuleCache) {
    entry->inLru = false;
  }
  sShaderModuleLru.clear();
  sShaderModuleCache.clear();
}

void render(const DrawData& data, const wgpu::RenderPassEncoder& pass, DrawEncodeState& state,
            bool requireReadyPipeline, const gfx::Range* uniformRangeOverride) {
  // TEMPORARY DIAGNOSTIC: NSMBW black-screen isolation. Remove before merging.
  if (nsmbw_diag_enabled()) {
    static std::atomic<uint64_t> attemptCount{0};
    static std::atomic<uint64_t> skipCount{0};
    const uint64_t n = attemptCount.fetch_add(1, std::memory_order_relaxed) + 1;
    const bool ok = gfx::bind_pipeline(data.pipeline, pass, state.currentPipeline, requireReadyPipeline);
    if (!ok) {
      const uint64_t s = skipCount.fetch_add(1, std::memory_order_relaxed) + 1;
      if (s <= 5 || s % 200 == 0) {
        std::fprintf(stderr, "[NSMBW_PIPE] SKIP draw #%llu (skipped %llu total) pipelineRef=0x%llx\n",
                     static_cast<unsigned long long>(n), static_cast<unsigned long long>(s),
                     static_cast<unsigned long long>(data.pipeline));
        std::fflush(stderr);
      }
      return;
    }
    if (n <= 5) {
      std::fprintf(stderr, "[NSMBW_PIPE] OK draw #%llu pipelineRef=0x%llx\n", static_cast<unsigned long long>(n),
                   static_cast<unsigned long long>(data.pipeline));
      std::fflush(stderr);
    }
  } else if (!gfx::bind_pipeline(data.pipeline, pass, state.currentPipeline, requireReadyPipeline)) {
    return;
  }

  // An interpolated presentation slot re-encodes the identical draw with only this range replaced; overriding here avoids copying the whole DrawData per draw per slot.
  const gfx::Range& uniformRange = uniformRangeOverride != nullptr ? *uniformRangeOverride : data.uniformRange;
  const std::array offsets{uniformRange.offset};
  pass.SetBindGroup(1, gfx::g_uniformBindGroup, offsets.size(), offsets.data());
  // Resolved when the draw was recorded; see GXBindGroups.
  if (data.bindGroups.resolvedTextureBindGroup != nullptr &&
      data.bindGroups.resolvedTextureBindGroup != state.boundTextureBindGroup) {
    wgpuRenderPassEncoderSetBindGroup(pass.Get(), 2, data.bindGroups.resolvedTextureBindGroup, 0, nullptr);
    state.boundTextureBindGroup = data.bindGroups.resolvedTextureBindGroup;
  }
  if (data.dstAlpha != UINT32_MAX) {
    const wgpu::Color color{0.f, 0.f, 0.f, data.dstAlpha / 255.f};
    pass.SetBlendConstant(&color);
  }
  if (!state.indexBufferBound) {
    // Bound once for the pass; draws select their range with firstIndex below.
    pass.SetIndexBuffer(gfx::g_indexBuffer, wgpu::IndexFormat::Uint16, 0, wgpu::kWholeSize);
    state.indexBufferBound = true;
  }
  pass.DrawIndexed(data.indexCount, data.instanceCount,
                   static_cast<uint32_t>(data.idxRange.offset / sizeof(uint16_t)));
}
} // namespace aurora::gx
