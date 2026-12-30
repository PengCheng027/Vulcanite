#pragma once

#include "Renderer/Texture.h"

#include "Platform/Vulkan/VulkanContext.h"

namespace Vulcanite {
	class VulkanTexture2D :public Texture2D {
	public:
		VulkanTexture2D(const std::string& path, TextureFilterMode filterMode = TextureFilterMode::Linear);
		VulkanTexture2D(const TextureSpecification& textureSpec);

		~VulkanTexture2D();
		
		const TextureSpecification& GetSpecification() const override;

		uint32_t GetWidth() const override;
		uint32_t GetHeight() const override;
		uint32_t GetRendererID() const override;

		const std::string& GetPath() const override;

		void SetData(void* data, uint32_t size) override;

		void Bind(uint32_t slot = 0) const override;

		bool IsLoaded() const override;

		bool operator==(const Texture& other) const override;

		const vk::raii::Sampler& GetSampler() const;
		const vk::raii::ImageView& GetImageView() const;
	private:
		TextureSpecification m_TextureSpec;
		
		std::string m_Path;
		bool m_IsLoaded = false;
		uint32_t m_Width = 0, m_Height = 0;
		uint32_t m_RendererID = 0;
		
		vk::raii::Image m_TextureImage = nullptr;
		vk::raii::ImageView m_ImageView = nullptr;
		vk::raii::Sampler m_TextureSampler = nullptr;

		vk::raii::DeviceMemory m_TextureImageMemory = nullptr;
	};
}
