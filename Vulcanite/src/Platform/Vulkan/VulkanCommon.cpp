#include "Core/Assert.h"

#include "Platform/Vulkan/VulkanCommon.h"

namespace Vulcanite {
	void CreateBuffer(const vk::raii::Device& device, const vk::raii::PhysicalDevice& physicalDevice,
		vk::DeviceSize size, vk::BufferUsageFlags usage, vk::MemoryPropertyFlags properties,
		vk::raii::Buffer& oBuffer, vk::raii::DeviceMemory& oDeviceMemory) {

		vk::BufferCreateInfo bufferInfo{};
		bufferInfo.size = size;
		bufferInfo.usage = usage;
		bufferInfo.sharingMode = vk::SharingMode::eExclusive;

		oBuffer = vk::raii::Buffer{ device, bufferInfo };
		VULCANITE_CORE_ASSERT(*oBuffer, "failed to create buffer!");

		const vk::MemoryRequirements memRequirements = oBuffer.getMemoryRequirements();

		vk::MemoryAllocateInfo allocInfo{};
		allocInfo.allocationSize = memRequirements.size;
		allocInfo.memoryTypeIndex = FindMemoryType(physicalDevice, memRequirements.memoryTypeBits, properties);

		oDeviceMemory = vk::raii::DeviceMemory{ device, allocInfo };
		VULCANITE_CORE_ASSERT(*oDeviceMemory, "failed to allocate buffer memory!");

		oBuffer.bindMemory(*oDeviceMemory, 0);
	}

	uint32_t FindMemoryType(const vk::raii::PhysicalDevice& physicalDevice, uint32_t typeFilter, vk::MemoryPropertyFlags properties) {
		const vk::PhysicalDeviceMemoryProperties memProperties = physicalDevice.getMemoryProperties();

		for (uint32_t i = 0; i < memProperties.memoryTypeCount; i++) {
			if ((typeFilter & (1 << i)) && (memProperties.memoryTypes[i].propertyFlags & properties) == properties) {
				return i;
			}
		}

		VULCANITE_CORE_ASSERT(false, "failed to find suitable memory type!");
		return UINT32_MAX;  // Debug 下断言已中断;Release 下返回显式失败值避免未定义行为
	}

	vk::raii::CommandBuffer BeginSingleTimeCommands(const vk::raii::Device& device, const vk::raii::CommandPool& commandPool) {
		vk::CommandBufferAllocateInfo allocInfo{};
		allocInfo.level = vk::CommandBufferLevel::ePrimary;
		allocInfo.commandPool = *commandPool;
		allocInfo.commandBufferCount = 1;

		// 临时命令缓冲:离开作用域由 RAII 自动 vkFreeCommandBuffers
		std::vector<vk::raii::CommandBuffer> commandBuffers = device.allocateCommandBuffers(allocInfo);
		vk::raii::CommandBuffer& commandBuffer = commandBuffers.front();

		vk::CommandBufferBeginInfo beginInfo{};
		beginInfo.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit;

		commandBuffer.begin(beginInfo);

		return std::move(commandBuffer);
	}

	void Create2DImage(const vk::raii::Device& device, const vk::raii::PhysicalDevice& physDevice,
		uint32_t width, uint32_t height, vk::Format format, vk::ImageTiling tiling,
		vk::ImageUsageFlags usage, vk::MemoryPropertyFlags properties,
		vk::raii::Image& oImage, vk::raii::DeviceMemory& oDevMemory) {

		vk::ImageCreateInfo imageInfo;
		imageInfo.imageType = vk::ImageType::e2D;
		imageInfo.format = format;
		imageInfo.extent = vk::Extent3D(width, height, 1);
		imageInfo.mipLevels = 1;
		imageInfo.arrayLayers = 1;
		imageInfo.samples = vk::SampleCountFlagBits::e1;
		imageInfo.tiling = tiling;
		imageInfo.usage = usage;
		imageInfo.sharingMode = vk::SharingMode::eExclusive;

		oImage = vk::raii::Image(device, imageInfo);
		VULCANITE_CORE_ASSERT(*oImage, "failed to create Image!");

		vk::MemoryRequirements memRequirements = oImage.getMemoryRequirements();
		vk::MemoryAllocateInfo allocInfo;
		allocInfo.allocationSize = memRequirements.size;
		allocInfo.memoryTypeIndex = FindMemoryType(physDevice, memRequirements.memoryTypeBits, properties);
		
		oDevMemory = vk::raii::DeviceMemory(device, allocInfo);
		VULCANITE_CORE_ASSERT(*oDevMemory, "failed to create DevMemory!");

		oImage.bindMemory(oDevMemory, 0);
	}

	void TransitionImageLayout(vk::raii::CommandBuffer& commandBuffer, const vk::raii::Image& image,
		vk::ImageLayout oldLayout, vk::ImageLayout newLayout) {

		vk::ImageMemoryBarrier barrier;
		barrier.oldLayout = oldLayout;
		barrier.newLayout = newLayout;
		barrier.srcQueueFamilyIndex = vk::QueueFamilyIgnored;
		barrier.dstQueueFamilyIndex = vk::QueueFamilyIgnored;
		barrier.image = image;
		barrier.subresourceRange = { vk::ImageAspectFlagBits::eColor,0,1,0,1 };

		vk::PipelineStageFlags sourceStage;
		vk::PipelineStageFlags destinationStage;

		if (oldLayout == vk::ImageLayout::eUndefined && newLayout == vk::ImageLayout::eTransferDstOptimal) {
			barrier.srcAccessMask = {};
			barrier.dstAccessMask = vk::AccessFlagBits::eTransferWrite;

			sourceStage = vk::PipelineStageFlagBits::eTopOfPipe;
			destinationStage = vk::PipelineStageFlagBits::eTransfer;
		}
		else if (oldLayout == vk::ImageLayout::eTransferDstOptimal && newLayout == vk::ImageLayout::eShaderReadOnlyOptimal) {
			barrier.srcAccessMask = vk::AccessFlagBits::eTransferWrite;
			barrier.dstAccessMask = vk::AccessFlagBits::eShaderRead;

			sourceStage = vk::PipelineStageFlagBits::eTransfer;
			destinationStage = vk::PipelineStageFlagBits::eFragmentShader;
		}
		else {
			VULCANITE_CORE_ASSERT(false, "unsupported layout transition!");
		}

		commandBuffer.pipelineBarrier(sourceStage, destinationStage, {}, {}, {}, barrier);
	}

	void CopyBufferToImage(vk::raii::CommandBuffer& commandBuffer, const vk::raii::Buffer& buffer, vk::raii::Image& image, uint32_t width, uint32_t height) {
		vk::BufferImageCopy region;
		region.bufferOffset = 0;
		region.bufferRowLength = 0;
		region.bufferImageHeight = 0;
		region.imageSubresource = { vk::ImageAspectFlagBits::eColor ,0,0 ,1 };
		region.imageOffset = vk::Offset3D(0, 0, 0);
		region.imageExtent = vk::Extent3D(width, height, 1);

		commandBuffer.copyBufferToImage(buffer, image, vk::ImageLayout::eTransferDstOptimal, region);
	}

	void EndSingleTimeCommands(vk::raii::Queue& queue,vk::raii::CommandBuffer&& commandBuffer) {
		commandBuffer.end();

		vk::SubmitInfo submitInfo;
		submitInfo.commandBufferCount = 1;
		submitInfo.pCommandBuffers = &*commandBuffer;
		queue.submit(submitInfo, nullptr);
		queue.waitIdle();
	}

	[[nodiscard]] vk::DescriptorType ToVkDescriptorType(Vulcanite::DescriptorType type) {
		switch (type) {
			case Vulcanite::DescriptorType::UniformBuffer: return vk::DescriptorType::eUniformBuffer;
			case Vulcanite::DescriptorType::Texture2D: return vk::DescriptorType::eCombinedImageSampler;
		}

		VULCANITE_CORE_ASSERT(false, "unknown DescriptorType");
		return vk::DescriptorType::eUniformBuffer;
	}

	[[nodiscard]] vk::ShaderStageFlags ToVkShaderStage(Vulcanite::ShaderStage stage) {
		vk::ShaderStageFlags flags{};
		if (Vulcanite::HasShaderStage(stage, Vulcanite::ShaderStage::Vertex)) {
			flags |= vk::ShaderStageFlagBits::eVertex;
		}

		if (Vulcanite::HasShaderStage(stage, Vulcanite::ShaderStage::Fragment)) {
			flags |= vk::ShaderStageFlagBits::eFragment;
		}

		VULCANITE_CORE_ASSERT(static_cast<bool>(flags), "ShaderStage is nullptr!");
		return flags;
	}

	std::vector<vk::DescriptorSetLayoutBinding> ToVkBindings(const std::vector<Vulcanite::DescriptorBinding>& bindings) {
		std::vector<vk::DescriptorSetLayoutBinding> result;
		result.reserve(bindings.size());
		for (const auto& bind : bindings) {
			vk::DescriptorSetLayoutBinding vkDesSetLayoutBin{};
			vkDesSetLayoutBin.binding = bind.Binding;
			vkDesSetLayoutBin.descriptorCount = bind.Count;
			vkDesSetLayoutBin.descriptorType = ToVkDescriptorType(bind.Type);
			vkDesSetLayoutBin.stageFlags = ToVkShaderStage(bind.Stages);
			result.push_back(vkDesSetLayoutBin);
		}
		return result;
	}
}