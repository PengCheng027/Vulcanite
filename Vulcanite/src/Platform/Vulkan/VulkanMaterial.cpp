#include "Core/Assert.h"

#include "Platform/Vulkan/VulkanTexture2D.h"
#include "Platform/Vulkan/VulkanMaterial.h"
#include "Platform/Vulkan/VulkanContext.h"

namespace Vulcanite {
	VulkanMaterial::VulkanMaterial(const std::string& name) {
		m_DescriptorSet = VulkanContext::Get()->CreateMaterialDescriptorSet();
		m_Name = name;
		VulkanContext* context = VulkanContext::Get();
		VULCANITE_CORE_ASSERT(context != nullptr, "VulkanContext 未初始化!");
		if (context == nullptr) {
			return;
		}

		m_DescriptorSet = context->CreateMaterialDescriptorSet();
		VULCANITE_CORE_ASSERT(*m_DescriptorSet, "材质描述符集分配失败!");
	}

	void VulkanMaterial::SetColor(const glm::vec4& color) {
		m_Color = color;
	}

	const glm::vec4& VulkanMaterial::GetColor() const {
		return m_Color;
	}

	const std::string& VulkanMaterial::GetName() const {
		return m_Name;
	}

	void VulkanMaterial::SetTexture(uint32_t slot, const Ref<Texture2D>& texture) {
		if (slot >= MaxTextureSlots) {
			VULCANITE_CORE_ASSERT(false, "纹理槽越界!");
			return;
		}

		m_Textures[slot] = texture;
		WriteTexture(slot);
	}

	Ref<Texture2D> VulkanMaterial::GetTexture(uint32_t slot) const {
		return slot < MaxTextureSlots ? m_Textures[slot] : nullptr;
	}	

	bool VulkanMaterial::HasTexture(uint32_t slot) const {
		return slot < MaxTextureSlots && m_Textures[slot] != nullptr;
	}

	const vk::raii::DescriptorSet& VulkanMaterial::GetDescriptorSet() const {
		return m_DescriptorSet;
	}

	void VulkanMaterial::WriteTexture(uint32_t slot) {
		if (!*m_DescriptorSet) {
			return;
		}

		const Ref<Texture2D>& texture = m_Textures[slot];
		if (texture == nullptr) {
			return;
		}

		VulkanTexture2D* vkTexture = dynamic_cast<VulkanTexture2D*>(texture.get());
		VULCANITE_CORE_ASSERT(vkTexture != nullptr, "材质纹理不是 Vulkan 实现!");
		if (vkTexture == nullptr) {
			return;
		}

		vk::DescriptorImageInfo imageInfo{};
		imageInfo.sampler = vkTexture->GetSampler();
		imageInfo.imageView = vkTexture->GetImageView();
		imageInfo.imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal;

		vk::WriteDescriptorSet write{};
		write.dstSet = *m_DescriptorSet;
		write.dstBinding = slot;
		write.dstArrayElement = 0;
		write.descriptorType = vk::DescriptorType::eCombinedImageSampler;
		write.descriptorCount = 1;
		write.setImageInfo(imageInfo);

		VulkanContext::Get()->GetDeviceRaii().updateDescriptorSets(write, {});
	}
}