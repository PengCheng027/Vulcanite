#pragma once

// ============================================================================
//  Vulkan-Hpp(RAII)统一入口
//
//  约定:
//   - "拥有者"用 vk::raii::Xxx:析构自动销毁,代码里不再出现 vkDestroyXxx;
//   - "借用者"只存裸句柄 vk::Xxx(或对 RAII 对象的引用),避免二次销毁;
//   - vk::raii::Context 内部用 vk::DynamicLoader 从 vulkan-1.dll 取函数指针,
//     所以扩展函数(如 vkCreateDebugUtilsMessengerEXT)也能被解析,无需手写
//     vkGetInstanceProcAddr 包装;
//   - 创建失败会抛 vk::SystemError,由 VulkanContext::Init() 统一捕获并记录。
// ============================================================================

#include <vulkan/vulkan_raii.hpp>

#include "Renderer/Pipeline.h"

namespace Vulcanite {
	void CreateBuffer(const vk::raii::Device& device, const vk::raii::PhysicalDevice& physicalDevice,
		vk::DeviceSize size, vk::BufferUsageFlags usage, vk::MemoryPropertyFlags properties,
		vk::raii::Buffer& oBuffer, vk::raii::DeviceMemory& oDeviceMemory);

	uint32_t FindMemoryType(const vk::raii::PhysicalDevice& physicalDevice, uint32_t typeFilter, vk::MemoryPropertyFlags properties);

	vk::raii::CommandBuffer BeginSingleTimeCommands(const vk::raii::Device& device, const vk::raii::CommandPool& commandPool);

	void Create2DImage(const vk::raii::Device& device, const vk::raii::PhysicalDevice& physDevice,
		uint32_t width, uint32_t height, vk::Format format, vk::ImageTiling tiling,
		vk::ImageUsageFlags usage, vk::MemoryPropertyFlags properties,
		vk::raii::Image& oImage, vk::raii::DeviceMemory& oDevMemory);

	void TransitionImageLayout(vk::raii::CommandBuffer& commandBuffer, const vk::raii::Image& image, 
		vk::ImageLayout oldLayout, vk::ImageLayout newLayout);

	void CopyBufferToImage(vk::raii::CommandBuffer& commandBuffer, const vk::raii::Buffer& buffer, vk::raii::Image& image, uint32_t width, uint32_t height);

	void EndSingleTimeCommands(vk::raii::Queue& queue, vk::raii::CommandBuffer&& commandBuffer);

	[[nodiscard]] vk::DescriptorType ToVkDescriptorType(Vulcanite::DescriptorType type);

	[[nodiscard]] vk::ShaderStageFlags ToVkShaderStage(Vulcanite::ShaderStage stage);

	std::vector<vk::DescriptorSetLayoutBinding> ToVkBindings(const std::vector<Vulcanite::DescriptorBinding>& bindings);
}