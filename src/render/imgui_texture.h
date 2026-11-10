#pragma once

#include <imgui.h>

#include "resource/texture_resource.h"

namespace imgui_texture {

ImTextureID textureId(Handle<TextureRes> texture);
ImTextureID textureId(bgfx::TextureHandle texture);
bgfx::TextureHandle resolve(const ResourceManager& resources, ImTextureID id);

bool update(ImTextureData& texture);
void destroy(ImTextureData& texture);

}  // namespace imgui_texture
