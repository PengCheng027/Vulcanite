#include <atomic>

#include <stb_image.h>

#include "Core/Assert.h"

#include "Platform/Vulkan/VulkanTexture2D.h"

namespace {
	// 进程级纹理 id 分配器:
	//  - 0 保留表示"无效 / 未加载",所以从 1 开始;
	//  - 原子量:纹理可能从资源线程加载;relaxed 足够(只要求唯一,不要求顺序);
	//  - 单调递增、永不复用 → 生命周期内稳定,不同纹理必然不同。
	std::atomic<uint32_t> s_NextTextureId{ 1 };
}

namespace Vulcanite {
	VulkanTexture2D::VulkanTexture2D(const std::string& path, TextureFilterMode filterMode) {
		int texWidth, texHeight, texChannels;
		stbi_uc* pixels = stbi_load(path.c_str(), &texWidth, &texHeight, &texChannels, STBI_rgb_alpha);
		vk::DeviceSize imageSize = static_cast<vk::DeviceSize>(texWidth) * texHeight * 4;

		// 加载失败必须早退,否则下面会 memcpy(nullptr, ...)
		if (pixels == nullptr) {
			VULCANITE_CORE_ERROR("failed to load texture image: {0} ({1})", path, stbi_failure_reason());
			return;
		}

		vk::raii::Buffer stagingBuffer = nullptr;
		vk::raii::DeviceMemory stagingBufferMemory = nullptr;

		const vk::raii::Device& device = VulkanContext::Get()->GetDeviceRaii();
		const vk::raii::PhysicalDevice& physicalDevice = VulkanContext::Get()->GetPhysicalDeviceRaii();
		const vk::raii::CommandPool& commandPool = VulkanContext::Get()->GetCommandPoolRaii();
		vk::raii::Queue& graphicQueue = VulkanContext::Get()->GetGraphicsQueue();

		CreateBuffer(device, physicalDevice, imageSize, vk::BufferUsageFlagBits::eTransferSrc,
			vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent, stagingBuffer, stagingBufferMemory);

		void* data = stagingBufferMemory.mapMemory(0, imageSize);
		memcpy(data, pixels, imageSize);
		stagingBufferMemory.unmapMemory();

		stbi_image_free(pixels);

		Create2DImage(device, physicalDevice, texWidth, texHeight, vk::Format::eR8G8B8A8Srgb, vk::ImageTiling::eOptimal,
			vk::ImageUsageFlagBits::eTransferDst | vk::ImageUsageFlagBits::eSampled, vk::MemoryPropertyFlagBits::eDeviceLocal,
			m_TextureImage, m_TextureImageMemory);

		vk::raii::CommandBuffer commandBuffer = BeginSingleTimeCommands(device, commandPool);
		TransitionImageLayout(commandBuffer, m_TextureImage, vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferDstOptimal);
		CopyBufferToImage(commandBuffer, stagingBuffer, m_TextureImage, static_cast<uint32_t>(texWidth), static_cast<uint32_t>(texHeight));
		TransitionImageLayout(commandBuffer, m_TextureImage, vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::eShaderReadOnlyOptimal);
		EndSingleTimeCommands(graphicQueue, std::move(commandBuffer));

		vk::ImageViewCreateInfo viewInfo{};
		viewInfo.image = *m_TextureImage;
		viewInfo.viewType = vk::ImageViewType::e2D;
		viewInfo.format = vk::Format::eR8G8B8A8Srgb;
		viewInfo.subresourceRange = { vk::ImageAspectFlagBits::eColor,0,1,0,1 };
		m_ImageView = vk::raii::ImageView{ device,viewInfo };

		vk::PhysicalDeviceProperties properties = physicalDevice.getProperties();
		vk::SamplerCreateInfo samplerInfo;
		const bool nearest = (filterMode == TextureFilterMode::Nearest);
		samplerInfo.magFilter = nearest ? vk::Filter::eNearest : vk::Filter::eLinear;
		samplerInfo.minFilter = nearest ? vk::Filter::eNearest : vk::Filter::eLinear;
		samplerInfo.mipmapMode = nearest ? vk::SamplerMipmapMode::eNearest : vk::SamplerMipmapMode::eLinear;
		samplerInfo.addressModeU = vk::SamplerAddressMode::eRepeat;
		samplerInfo.addressModeV = vk::SamplerAddressMode::eRepeat;
		samplerInfo.addressModeW = vk::SamplerAddressMode::eRepeat;
		samplerInfo.mipLodBias = 0.0f;
		// 最近邻(像素风)不使用各向异性过滤;线性模式保持原有设置。
		samplerInfo.anisotropyEnable = nearest ? vk::False : vk::True;
		samplerInfo.maxAnisotropy = nearest ? 1.0f : properties.limits.maxSamplerAnisotropy;
		samplerInfo.compareEnable = vk::False;
		samplerInfo.compareOp = vk::CompareOp::eAlways;
		m_TextureSampler = vk::raii::Sampler(device, samplerInfo);

		// ===== 记录纹理状态 =====
		// 这些必须在"上传成功之后"才赋值:IsLoaded 是外部判断纹理可否采样的唯一标志,
		// RendererID 是平台无关层的纹理身份(0 表示无效),宽度/高度给上层做 UV/尺寸计算。
		m_Path = path;
		m_TextureSpec.Width = static_cast<uint32_t>(texWidth);
		m_TextureSpec.Height = static_cast<uint32_t>(texHeight);
		m_TextureSpec.Format = ImageFormat::RGBA8;      // 上传时统一转成了 RGBA8(stbi 的 STBI_rgb_alpha)
		m_TextureSpec.FilterMode = filterMode;
		m_RendererID = s_NextTextureId.fetch_add(1, std::memory_order_relaxed);
		m_Width = static_cast<uint32_t>(texWidth);
		m_Height = static_cast<uint32_t>(texHeight);
		m_IsLoaded = true;
		m_Path = path;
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

	const vk::raii::Sampler& VulkanTexture2D::GetSampler() const {
		return m_TextureSampler;
	}

	const vk::raii::ImageView& VulkanTexture2D::GetImageView() const {
		return m_ImageView;
	}
}
