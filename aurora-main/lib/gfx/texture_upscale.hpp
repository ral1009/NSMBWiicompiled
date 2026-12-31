#pragma once

#include "texture.hpp"
#include "texture_convert.hpp"

namespace aurora::gfx::texture_upscale {
// How the game's own textures are drawn (pack art is always filtered). Aurora setting, live.
enum class Mode : uint32_t {
  Original = 0, // the filter each texture asks for, blocky "nearest" included
  Smooth = 1,   // linear filtering everywhere
  Upscaled = 2, // Smooth, plus textures enlarged 2-4x with an edge-following filter as they load
};
void set_mode(Mode mode) noexcept;
Mode mode() noexcept;
// Bumped by set_mode: cached textures were made for the old mode.
uint32_t revision() noexcept;

// Whether to call make() for this texture: the mode is on, the size is right, and it isn't one the
// game rewrites every few frames (a movie), which would be enlarged again each time.
bool wants(const GXTexObj_& obj) noexcept;
// An enlarged texture made from `source` (RGBA8, all mips), or null when this texture is left alone.
// Runs on the GX thread; the work itself is one small GPU pass per mip level.
TextureHandle make(const GXTexObj_& obj, const ConvertedTexture& source) noexcept;
void shutdown() noexcept;
} // namespace aurora::gfx::texture_upscale

namespace aurora::gfx::depth_resolve {
// Copies sample 0 of a multisampled depth buffer into a single-sample one, for the depth copies and
// depth reads that cannot take a multisampled source. The returned view is reused by the next call.
wgpu::TextureView run(const wgpu::CommandEncoder& cmd, const wgpu::TextureView& source, wgpu::Extent3D size) noexcept;
void shutdown() noexcept;
} // namespace aurora::gfx::depth_resolve
