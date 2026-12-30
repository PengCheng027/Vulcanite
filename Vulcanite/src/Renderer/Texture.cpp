#include "Core/Assert.h"
#include "Renderer/Texture.h"
#include "Renderer/RendererAPI.h"

#include "Platform/Vulkan/VulkanTexture2D.h"

namespace Vulcanite {
	Ref<Texture2D> Texture2D::Create(const std::string& path, TextureFilterMode filterMode) {
		switch (RendererAPI::GetAPI()) {
			case Vulcanite::RendererAPI::API::None: VULCANITE_CORE_ASSERT(false, "RendererAPI::None is currently not supported!"); return nullptr;
			case Vulcanite::RendererAPI::API::Vulkan: return CreateRef<VulkanTexture2D>(path, filterMode);
			case Vulcanite::RendererAPI::API::D3D: VULCANITE_CORE_ASSERT(false, "RendererAPI::None is currently not supported!"); return nullptr;
		}

		VULCANITE_CORE_ASSERT(false, "Unknown RendererAPI!");
		return nullptr;
	}
}
