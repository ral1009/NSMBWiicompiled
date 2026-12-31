// Enlarging the game's own textures as they load (GitHub issue 45, 2026-12-30).
//
// The Wii's textures were made for a 480-line picture; at 4x each texel covers many screen pixels and
// the GPU's bilinear filter blurs them. This filter looks at which way an edge runs around each output
// pixel, averages along the edge instead of across it, and narrows the ramp between its two sides. It
// cannot add detail that isn't in the texture. It runs once per texture, on the GPU: a 1024x1024
// texture at 4x is 16 million pixels, far too slow for the game thread.
#include "texture_upscale.hpp"

#include "../internal.hpp"
#include "../webgpu/gpu.hpp"
#include "tracy/Tracy.hpp"

#include <absl/container/flat_hash_map.h>
#include <algorithm>
#include <array>
#include <atomic>

namespace aurora::gfx {
using webgpu::g_device;
using webgpu::g_queue;

static constexpr std::string_view FullscreenVertex = R"(
@vertex fn vs_main(@builtin(vertex_index) vi: u32) -> @builtin(position) vec4f {
    let xy = vec2f(f32((vi << 1u) & 2u), f32(vi & 2u));
    return vec4f(xy * 2.0 - 1.0, 0.0, 1.0);
}
)"sv;

static wgpu::ShaderModule compile(std::string_view fragment, const char* label) {
  const std::string code = std::string(FullscreenVertex) + std::string(fragment);
  wgpu::ShaderSourceWGSL source{};
  source.code = code.c_str();
  const wgpu::ShaderModuleDescriptor descriptor{.nextInChain = &source, .label = label};
  return g_device.CreateShaderModule(&descriptor);
}

namespace texture_upscale {
static constexpr std::string_view UpscaleFragment = R"(
override REPEAT_S: bool = false;
override REPEAT_T: bool = false;
override SCALE: f32 = 4.0;
@group(0) @binding(0) var src: texture_2d<f32>;

fn texel(p: vec2i) -> vec4f {
    let size = vec2i(textureDimensions(src));
    var q = clamp(p, vec2i(0), size - 1);
    if (REPEAT_S) { q.x = ((p.x % size.x) + size.x) % size.x; }
    if (REPEAT_T) { q.y = ((p.y % size.y) + size.y) % size.y; }
    return textureLoad(src, q, 0);
}

// What the eye sees as an edge: brightness where the texture is solid, and its outline.
fn shape(c: vec4f) -> f32 { return dot(c.rgb, vec3f(0.3, 0.55, 0.15)) * c.a + 0.5 * c.a; }

// Lanczos-2, r2 = squared distance in texels.
fn lanczos2(r2: f32) -> f32 {
    let r = sqrt(max(r2, 1e-6));
    if (r >= 2.0) { return 0.0; }
    let x = 3.14159265 * r;
    return (sin(x) / x) * (sin(x * 0.5) / (x * 0.5));
}

@fragment fn fs_main(@builtin(position) frag: vec4f) -> @location(0) vec4f {
    let p = frag.xy / SCALE - 0.5;
    let base = vec2i(floor(p));
    let f = fract(p);
    if (SCALE <= 1.0) { return texel(vec2i(frag.xy)); }

    var c: array<vec4f, 16>; // the 4x4 nearest texels
    var s: array<f32, 36>;   // 6x6, for the gradients
    for (var i = 0; i < 36; i++) {
        let o = vec2i(i % 6, i / 6);
        let t = texel(base + o - 2);
        s[i] = shape(t);
        if (all(o >= vec2i(1)) && all(o <= vec2i(4))) { c[(o.y - 1) * 4 + o.x - 1] = t; }
    }

    // Edge direction: gradients at the 16 nearest texels, weighted by closeness. Only the nearest
    // four see a slanted pixel edge as separate steps instead of one line.
    var xx = 0.0; var xy = 0.0; var yy = 0.0;
    for (var i = 0; i < 16; i++) {
        let o = vec2i(i % 4, i / 4);
        let k = (o.y + 1) * 6 + o.x + 1;
        let g = vec2f(s[k + 1] - s[k - 1], s[k + 6] - s[k - 6]) * 0.5;
        let d = vec2f(o - 1) - f;
        let w = exp(-0.5 * dot(d, d));
        xx += w * g.x * g.x; xy += w * g.x * g.y; yy += w * g.y * g.y;
    }
    let spread = sqrt((xx - yy) * (xx - yy) + 4.0 * xy * xy);
    // 0 in flat or noisy areas, 1 on a clean edge. The constant keeps faint gradients out.
    let edge = clamp(spread / (xx + yy + 0.0015), 0.0, 1.0);
    let angle = 0.5 * atan2(2.0 * xy, xx - yy); // across the edge
    let across = vec2f(cos(angle), sin(angle));
    let along = vec2f(-across.y, across.x);
    let stretch = mix(1.0, 0.35, edge * edge);

    // Colours are weighted by alpha: the colour under fully transparent texels is often garbage.
    var rgb = vec3f(0.0); var rgbW = 0.0; var alpha = 0.0; var alphaW = 0.0;
    for (var i = 0; i < 16; i++) {
        let d = vec2f(f32(i % 4 - 1), f32(i / 4 - 1)) - f;
        let u = dot(d, along) * stretch;
        let v = dot(d, across);
        let w = lanczos2(u * u + v * v);
        let cw = w * (c[i].a + 0.004);
        rgb += cw * c[i].rgb; rgbW += cw;
        alpha += w * c[i].a; alphaW += w;
    }
    var color = vec4f(rgb / select(rgbW, 0.001, abs(rgbW) < 0.001), alpha / max(alphaW, 0.001));

    // Stay between the four nearest texels (no ringing), then narrow the ramp across a clean edge.
    var lo = vec4f(1.0); var hi = vec4f(0.0);
    var loA = vec3f(1.0); var hiA = vec3f(0.0); var solid = false;
    for (var i = 0; i < 4; i++) {
        let t = c[(i / 2 + 1) * 4 + i % 2 + 1];
        lo = min(lo, t); hi = max(hi, t);
        if (t.a > 0.02) { loA = min(loA, t.rgb); hiA = max(hiA, t.rgb); solid = true; }
    }
    if (solid) { lo = vec4f(loA, lo.a); hi = vec4f(hiA, hi.a); }
    color = clamp(color, lo, hi);
    let range = max(hi - lo, vec4f(0.0001));
    let t = (color - lo) / range;
    let sharp = smoothstep(vec4f(0.2), vec4f(0.8), t);
    return mix(color, lo + range * sharp, 0.9 * edge);
}
)"sv;

static std::atomic<uint32_t> s_mode{0};
static std::atomic<uint32_t> s_revision{0};
static wgpu::ShaderModule s_module;
static std::array<wgpu::RenderPipeline, 12> s_pipelines; // [log2 scale][repeat S][repeat T]

void set_mode(Mode mode) noexcept {
  if (s_mode.exchange(static_cast<uint32_t>(mode), std::memory_order_relaxed) != static_cast<uint32_t>(mode)) {
    s_revision.fetch_add(1, std::memory_order_release);
  }
}
Mode mode() noexcept { return static_cast<Mode>(s_mode.load(std::memory_order_relaxed)); }
uint32_t revision() noexcept { return s_revision.load(std::memory_order_acquire); }

static const wgpu::RenderPipeline& pipeline_for(uint32_t scaleLog2, bool repeatS, bool repeatT) {
  auto& pipeline = s_pipelines[scaleLog2 * 4 + (repeatS ? 2 : 0) + (repeatT ? 1 : 0)];
  if (!pipeline) {
    if (!s_module) {
      s_module = compile(UpscaleFragment, "Texture Upscale");
    }
    const std::array constants{
        wgpu::ConstantEntry{.key = "REPEAT_S", .value = repeatS ? 1.0 : 0.0},
        wgpu::ConstantEntry{.key = "REPEAT_T", .value = repeatT ? 1.0 : 0.0},
        wgpu::ConstantEntry{.key = "SCALE", .value = static_cast<double>(1u << scaleLog2)},
    };
    const wgpu::ColorTargetState target{.format = wgpu::TextureFormat::RGBA8Unorm};
    const wgpu::FragmentState fragment{
        .module = s_module,
        .entryPoint = "fs_main",
        .constantCount = constants.size(),
        .constants = constants.data(),
        .targetCount = 1,
        .targets = &target,
    };
    const wgpu::RenderPipelineDescriptor descriptor{
        .label = "Texture Upscale",
        .vertex = {.module = s_module, .entryPoint = "vs_main"},
        .fragment = &fragment,
    };
    pipeline = g_device.CreateRenderPipeline(&descriptor);
  }
  return pipeline;
}

bool wants(const GXTexObj_& obj) noexcept {
  // Tiny textures are colour ramps and masks: linear filtering already draws those correctly.
  constexpr uint32_t kMinSide = 16;
  if (mode() != Mode::Upscaled || std::min<uint32_t>(obj.width(), obj.height()) < kMinSide) {
    return false;
  }
  // Called only when the cache has no texture for these bytes. The same memory missing again within a
  // few frames, several times in a row, means its contents change all the time.
  struct Change {
    uint32_t tick = 0;
    uint32_t streak = 0;
  };
  static absl::flat_hash_map<const void*, Change> s_changes; // GX thread only
  constexpr uint32_t kCloseTicks = 15;
  constexpr uint32_t kMaxStreak = 4;
  if (s_changes.size() > 8192) {
    s_changes.clear();
  }
  const uint32_t tick = g_nsmbwCurrentViTick;
  auto [it, inserted] = s_changes.try_emplace(obj.data, Change{tick, 0});
  if (!inserted) {
    Change& change = it->second;
    if (tick - change.tick > kCloseTicks) {
      change.streak = 0;
    } else if (tick != change.tick) { // within one frame it is another texture at the same address
      change.streak = std::min(change.streak + 1, kMaxStreak);
    }
    change.tick = tick;
  }
  return it->second.streak < kMaxStreak;
}

TextureHandle make(const GXTexObj_& obj, const ConvertedTexture& source) noexcept {
  ZoneScoped;
  // A texture whose mips are different pictures (hasArbitraryMips) is an effect, not detail levels.
  if (source.data.empty() || source.hasArbitraryMips || source.format != wgpu::TextureFormat::RGBA8Unorm) {
    return {};
  }
  const uint64_t texels = static_cast<uint64_t>(source.width) * source.height;
  const uint32_t scaleLog2 = texels <= 512u * 512u ? 2 : texels <= 1024u * 1024u ? 1 : 0;
  if (scaleLog2 == 0 ||
      std::max(source.width, source.height) << scaleLog2 > webgpu::g_graphicsConfig.maxTextureDimension2D) {
    return {};
  }

  const uint32_t sourceMips = std::max(source.mips, 1u);
  const wgpu::TextureDescriptor sourceDescriptor{
      .label = "Upscale source",
      .usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst,
      .size = {source.width, source.height, 1},
      .format = source.format,
      .mipLevelCount = sourceMips,
  };
  const auto sourceTexture = g_device.CreateTexture(&sourceDescriptor);
  size_t offset = 0;
  for (uint32_t mip = 0; mip < sourceMips; ++mip) {
    const wgpu::Extent3D size{std::max(source.width >> mip, 1u), std::max(source.height >> mip, 1u), 1};
    const size_t bytes = static_cast<size_t>(size.width) * size.height * 4;
    if (offset + bytes > source.data.size()) {
      return {};
    }
    const wgpu::TexelCopyTextureInfo destination{.texture = sourceTexture, .mipLevel = mip};
    const wgpu::TexelCopyBufferLayout layout{.bytesPerRow = size.width * 4, .rowsPerImage = size.height};
    g_queue.WriteTexture(&destination, source.data.data() + offset, bytes, &layout, &size);
    offset += bytes;
  }

  // Levels 0..scaleLog2-1 are enlarged from the original; the ones below are the original and its own
  // mips, so a texture drawn small looks as it always did instead of shimmering.
  const wgpu::Extent3D size{source.width << scaleLog2, source.height << scaleLog2, 1};
  const uint32_t mips = scaleLog2 + sourceMips;
  const wgpu::TextureDescriptor descriptor{
      .label = "GX Upscaled Texture",
      .usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::RenderAttachment,
      .size = size,
      .format = source.format,
      .mipLevelCount = mips,
  };
  auto texture = g_device.CreateTexture(&descriptor);
  const auto encoder = g_device.CreateCommandEncoder();
  for (uint32_t level = 0; level < mips; ++level) {
    const uint32_t levelScale = level < scaleLog2 ? scaleLog2 - level : 0;
    const wgpu::TextureViewDescriptor sourceViewDescriptor{
        .baseMipLevel = level < scaleLog2 ? 0 : level - scaleLog2, .mipLevelCount = 1};
    const wgpu::TextureViewDescriptor targetViewDescriptor{.baseMipLevel = level, .mipLevelCount = 1};
    const auto& pipeline = pipeline_for(levelScale, obj.wrap_s() == GX_REPEAT, obj.wrap_t() == GX_REPEAT);
    const wgpu::BindGroupEntry entry{.binding = 0, .textureView = sourceTexture.CreateView(&sourceViewDescriptor)};
    const wgpu::BindGroupDescriptor groupDescriptor{
        .layout = pipeline.GetBindGroupLayout(0), .entryCount = 1, .entries = &entry};
    const auto group = g_device.CreateBindGroup(&groupDescriptor);
    const wgpu::RenderPassColorAttachment attachment{
        .view = texture.CreateView(&targetViewDescriptor),
        .loadOp = wgpu::LoadOp::Clear,
        .storeOp = wgpu::StoreOp::Store,
    };
    const wgpu::RenderPassDescriptor passDescriptor{
        .label = "Texture Upscale", .colorAttachmentCount = 1, .colorAttachments = &attachment};
    const auto pass = encoder.BeginRenderPass(&passDescriptor);
    pass.SetPipeline(pipeline);
    pass.SetBindGroup(0, group);
    pass.Draw(3);
    pass.End();
  }
  // Submitted now, ahead of the frame that samples it: that frame's commands are submitted later.
  const auto commands = encoder.Finish();
  g_queue.Submit(1, &commands);

  auto view = texture.CreateView();
  auto handle = std::make_shared<TextureRef>(std::move(texture), std::move(view), wgpu::TextureView{}, size,
                                             source.format, mips, InvalidTextureFormat);
  handle->isReplacement = true; // sampled like pack art: linear, through its own mips
  note_texture_created("GX Upscaled Texture", size.width, size.height);
  return handle;
}

void shutdown() noexcept {
  s_pipelines = {};
  s_module = {};
}
} // namespace texture_upscale

namespace depth_resolve {
static constexpr std::string_view DepthFragment = R"(
@group(0) @binding(0) var src: texture_depth_multisampled_2d;
@fragment fn fs_main(@builtin(position) frag: vec4f) -> @builtin(frag_depth) f32 {
    return textureLoad(src, vec2i(frag.xy), 0);
}
)"sv;

static wgpu::RenderPipeline s_pipeline;
static wgpu::Texture s_texture;
static wgpu::TextureView s_view;

wgpu::TextureView run(const wgpu::CommandEncoder& cmd, const wgpu::TextureView& source, wgpu::Extent3D size) noexcept {
  if (!s_pipeline) {
    const auto module = compile(DepthFragment, "Depth Resolve");
    const wgpu::DepthStencilState depth{
        .format = webgpu::g_graphicsConfig.depthFormat,
        .depthWriteEnabled = true,
        .depthCompare = wgpu::CompareFunction::Always,
    };
    const wgpu::FragmentState fragment{.module = module, .entryPoint = "fs_main"};
    const wgpu::RenderPipelineDescriptor descriptor{
        .label = "Depth Resolve",
        .vertex = {.module = module, .entryPoint = "vs_main"},
        .depthStencil = &depth,
        .fragment = &fragment,
    };
    s_pipeline = g_device.CreateRenderPipeline(&descriptor);
  }
  if (!s_texture || s_texture.GetWidth() != size.width || s_texture.GetHeight() != size.height) {
    const wgpu::TextureDescriptor descriptor{
        .label = "Resolved depth",
        .usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding,
        .size = {size.width, size.height, 1},
        .format = webgpu::g_graphicsConfig.depthFormat,
    };
    s_texture = g_device.CreateTexture(&descriptor);
    s_view = s_texture.CreateView();
  }
  const wgpu::BindGroupEntry entry{.binding = 0, .textureView = source};
  const wgpu::BindGroupDescriptor groupDescriptor{
      .layout = s_pipeline.GetBindGroupLayout(0), .entryCount = 1, .entries = &entry};
  const auto group = g_device.CreateBindGroup(&groupDescriptor);
  const wgpu::RenderPassDepthStencilAttachment attachment{
      .view = s_view,
      .depthLoadOp = wgpu::LoadOp::Clear,
      .depthStoreOp = wgpu::StoreOp::Store,
      .depthClearValue = 0.f,
  };
  const wgpu::RenderPassDescriptor passDescriptor{.label = "Depth Resolve", .depthStencilAttachment = &attachment};
  const auto pass = cmd.BeginRenderPass(&passDescriptor);
  pass.SetPipeline(s_pipeline);
  pass.SetBindGroup(0, group);
  pass.Draw(3);
  pass.End();
  return s_view;
}

void shutdown() noexcept {
  s_pipeline = {};
  s_texture = {};
  s_view = {};
}
} // namespace depth_resolve
} // namespace aurora::gfx
