#pragma once

#include <string>

#include <glm/glm.hpp>

#include "Platform/Vulkan/VulkanCommon.h"

#include "Renderer/Material.h"

namespace Vulcanite {
	class VulkanMaterial :public Material {
	public:
		explicit VulkanMaterial(const std::string& name = "Material");
		~VulkanMaterial() = default;
		void SetColor(const glm::vec4& color) override;
		const glm::vec4& GetColor() const override;
		const std::string& GetName() const override;

		void SetTexture(uint32_t slot, const Ref<Texture2D>& texture) override;
		Ref<Texture2D> GetTexture(uint32_t slot) const override;
		bool HasTexture(uint32_t slot) const override;

		const vk::raii::DescriptorSet& GetDescriptorSet() const;
	private:
		void WriteTexture(uint32_t slot);

		glm::vec4 m_Color = { 1.0f,1.0f,1.0f,1.0f };
		std::string m_Name = "";

		std::array<Ref<Texture2D>, MaxTextureSlots> m_Textures{};
		vk::raii::DescriptorSet m_DescriptorSet{ nullptr };
	};
}
