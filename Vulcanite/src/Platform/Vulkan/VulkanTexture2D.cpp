#include <stb_image.h>

#include "Platform/Vulkan/VulkanTexture2D.h"

namespace Vulcanite {
	VulkanTexture2D::VulkanTexture2D(const std::string& path) {
		
	}

	VulkanTexture2D::VulkanTexture2D(const TextureSpecification& textureSpec) {
	
	}

	VulkanTexture2D::~VulkanTexture2D() {
		
	}

	const TextureSpecification& VulkanTexture2D::GetSpecification() const {
		return m_TextureSpec;
	}

	uint32_t VulkanTexture2D::GetWidth() const {
		return m_TextureSpec.Width;
	}

	uint32_t VulkanTexture2D::GetHeight() const {
		return m_TextureSpec.Height;
	}

	uint32_t VulkanTexture2D::GetRendererID() const {
		return m_RendererID;
	}

	const std::string& VulkanTexture2D::GetPath() const {
		return m_Path;
	}

	void VulkanTexture2D::SetData(void* data, uint32_t size) {
		
	}

	void VulkanTexture2D::Bind(uint32_t slot) const {
		
	}

	bool VulkanTexture2D::IsLoaded() const {
		return m_IsLoaded;
	}

	bool VulkanTexture2D::operator==(const Texture& other) const {
		return m_RendererID == other.GetRendererID();
	}
}