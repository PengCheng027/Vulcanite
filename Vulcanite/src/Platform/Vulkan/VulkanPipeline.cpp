#include <array>
#include <vector>

#include "Core/Assert.h"

#include "Platform/Vulkan/VulkanContext.h"
#include "Platform/Vulkan/VulkanPipeline.h"

#include "Utils/FileUtils.h"

// ============================================================================
//  PipelineSpe → Vulkan-Hpp 枚举/格式 的翻译,全部集中在本文件的匿名命名空间里。
//  内部链接:别的 .cpp 不该再出现这些 switch,也不会有符号冲突。
// ============================================================================
namespace {

	vk::Format ToVkFormat(Vulcanite::ShaderDataType type) {
		switch (type) {
			case Vulcanite::ShaderDataType::Float:	return	vk::Format::eR32Sfloat;
			case Vulcanite::ShaderDataType::Float2:	return	vk::Format::eR32G32Sfloat;
			case Vulcanite::ShaderDataType::Float3:	return	vk::Format::eR32G32B32Sfloat;
			case Vulcanite::ShaderDataType::Float4:	return	vk::Format::eR32G32B32A32Sfloat;
			case Vulcanite::ShaderDataType::Int:	return	vk::Format::eR32Sint;
			case Vulcanite::ShaderDataType::Int2:	return	vk::Format::eR32G32Sint;
			case Vulcanite::ShaderDataType::Int3:	return	vk::Format::eR32G32B32Sint;
			case Vulcanite::ShaderDataType::Int4:	return	vk::Format::eR32G32B32A32Sint;
			// Mat3/Mat4 需要按列拆成多个 location,Bool 没有对应的顶点格式
			default:								return	vk::Format::eUndefined;
		}
	}

	vk::PrimitiveTopology ToVkTopology(Vulcanite::PrimitiveTopology topology) {
		switch (topology) {
			case Vulcanite::PrimitiveTopology::TriangleList: return vk::PrimitiveTopology::eTriangleList;
			case Vulcanite::PrimitiveTopology::LineList:     return vk::PrimitiveTopology::eLineList;
			case Vulcanite::PrimitiveTopology::PointList:    return vk::PrimitiveTopology::ePointList;
		}

		return vk::PrimitiveTopology::eTriangleList;
	}

	vk::CullModeFlags ToVkCullMode(Vulcanite::CullMode mode) {
		switch (mode) {
			case Vulcanite::CullMode::None:         return vk::CullModeFlagBits::eNone;
			case Vulcanite::CullMode::Front:        return vk::CullModeFlagBits::eFront;
			case Vulcanite::CullMode::Back:         return vk::CullModeFlagBits::eBack;
			case Vulcanite::CullMode::FrontAndBack: return vk::CullModeFlagBits::eFrontAndBack;
		}
		return vk::CullModeFlagBits::eNone;
	}

	vk::FrontFace ToVkFrontFace(Vulcanite::FrontFace face) {
		return face == Vulcanite::FrontFace::Clockwise ? vk::FrontFace::eClockwise
			: vk::FrontFace::eCounterClockwise;
	}

	vk::PolygonMode ToVkPolygonMode(Vulcanite::PolygonMode mode) {
		switch (mode) {
			case Vulcanite::PolygonMode::Fill:  return vk::PolygonMode::eFill;
			case Vulcanite::PolygonMode::Line:  return vk::PolygonMode::eLine;
			case Vulcanite::PolygonMode::Point: return vk::PolygonMode::ePoint;
		}
		return vk::PolygonMode::eFill;
	}

	vk::SampleCountFlagBits ToVkSampleCount(uint32_t samples) {
		switch (samples) {
			case 1:  return vk::SampleCountFlagBits::e1;
			case 2:  return vk::SampleCountFlagBits::e2;
			case 4:  return vk::SampleCountFlagBits::e4;
			case 8:  return vk::SampleCountFlagBits::e8;
			case 16: return vk::SampleCountFlagBits::e16;
			case 32: return vk::SampleCountFlagBits::e32;
			case 64: return vk::SampleCountFlagBits::e64;
		}
		VULCANITE_CORE_ASSERT(false, "不支持的采样数!");
		return vk::SampleCountFlagBits::e1;
	}

	void FillColorBlendAttachment(Vulcanite::BlendMode mode, vk::PipelineColorBlendAttachmentState& out) {
		out.blendEnable = (mode == Vulcanite::BlendMode::Alpha);          // 直通 alpha:src*a + dst*(1-a)
		out.srcColorBlendFactor = vk::BlendFactor::eSrcAlpha;
		out.dstColorBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha;
		out.colorBlendOp = vk::BlendOp::eAdd;
		out.srcAlphaBlendFactor = vk::BlendFactor::eOne;
		out.dstAlphaBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha;
		out.alphaBlendOp = vk::BlendOp::eAdd;
	}

	vk::ShaderStageFlags ToVkShaderStage(Vulcanite::ShaderStage stage) {
		vk::ShaderStageFlags flags;
		if (Vulcanite::HasShaderStage(stage, Vulcanite::ShaderStage::Vertex))   flags |= vk::ShaderStageFlagBits::eVertex;
		if (Vulcanite::HasShaderStage(stage, Vulcanite::ShaderStage::Fragment)) flags |= vk::ShaderStageFlagBits::eFragment;
		return flags;
	}

	vk::DescriptorType ToVkDescriptorType(Vulcanite::DescriptorType type) {
		switch (type) {
			case Vulcanite::DescriptorType::UniformBuffer: return vk::DescriptorType::eUniformBuffer;
			case Vulcanite::DescriptorType::Texture2D:     return vk::DescriptorType::eCombinedImageSampler;
		}
		return vk::DescriptorType::eUniformBuffer;
	}
}

namespace Vulcanite {
	VulkanPipeline::VulkanPipeline(const PipelineSpe& spec, vk::RenderPass renderPass)
		:m_Spec(spec) {
		VulkanContext* context = VulkanContext::Get();
		// VulkanContext 析构第一步就把单例指针清空了,这里必须判空
		VULCANITE_CORE_ASSERT(context != nullptr, "VulkanContext 尚未初始化(或已析构)!");
		if (context == nullptr) {
			return;
		}

		// 借用(不拥有):只取裸句柄,避免 RAII 误销毁上下文的对象。
		// 创建本类自己的对象时,再向上下文借 vk::raii::Device&(见下面三个 Create*)
		m_Device = context->GetDeviceRaii();
		m_RenderPass = renderPass;
		if (!m_RenderPass) {
			m_RenderPass = context->GetRenderPass();   // 默认:上下文的主 renderPass
		}
		m_Subpass = 0;

		VULCANITE_CORE_ASSERT(spec.Layout.GetStride() > 0, "PipelineSpe::Layout 未设置!");
		if (spec.Layout.GetStride() == 0) {
			return;
		}

		// 创建失败统一在这里兜住:RAII 构造函数会抛 vk::SystemError,
		// 我们不希望一个着色器写错就把整个进程 terminate,所以记录后让 IsValid() == false。
		try {
			CreatePipelineLayout();
			CreateGraphicsPipeline();
		}
		catch (const vk::SystemError& error) {
			VULCANITE_CORE_ERROR("创建管线失败:{0} + {1} ({2})",
				spec.VertexShaderPath, spec.FragmentShaderPath, error.what());
			m_Valid = false;
		}
	}

	VulkanPipeline::~VulkanPipeline() {
		// 管线可能仍被"已提交但尚未执行完"的命令缓冲引用 —— 例如上层某个 Ref<Pipeline>
		// 在设备空闲之前析构(图层先于窗口销毁就会这样)。此时直接销毁会触发
		// VUID-vkDestroyPipeline-pipeline-00765,所以这里保守地等设备空闲。
		// (成员析构在这之后执行,RAII 会依次销毁 Pipeline / PipelineLayout / DescriptorSetLayout)
		if (m_Device) {
			m_Device.waitIdle();
		}
	}

	void VulkanPipeline::Bind() const {
		if (!m_Valid) {
			VULCANITE_CORE_ASSERT(false, "VulkanPipeline 尚未创建成功,不能绑定!");
			return;
		}

		// 平台无关的 Bind() 不带参数,从上下文取"当前正在录制的命令缓冲"
		VulkanContext* context = VulkanContext::Get();
		if (context == nullptr) {
			return;
		}

		vk::CommandBuffer cmd{ context->GetCurrentCommandBuffer() };
		if (!cmd) {
			VULCANITE_CORE_ASSERT(false, "当前没有正在录制的命令缓冲!");
			return;
		}

		cmd.bindPipeline(vk::PipelineBindPoint::eGraphics, *m_GraphicsPipeline);
	}

	bool VulkanPipeline::IsValid() const {
		return m_Valid;
	}

	const PipelineSpe& VulkanPipeline::GetSpec() const {
		return m_Spec;
	}

	void VulkanPipeline::BindDescriptorSet(vk::CommandBuffer cmd, vk::DescriptorSet set, uint32_t firstSet) const {
		if (!cmd || !*m_PipelineLayout) {
			return;
		}

		cmd.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *m_PipelineLayout, firstSet, set, {});
	}

	void VulkanPipeline::CreatePipelineLayout() {
		VulkanContext* context = VulkanContext::Get();
		if (context == nullptr) {
			return;
		}

		bool usesMaterial = false;
		for (const DescriptorBinding& binding : m_Spec.GetBindings()) {
			if (binding.Set == 0) {
				VULCANITE_CORE_ASSERT(binding.Binding == 0, "set 0 是帧级布局，管线不能新增绑定!");
			}
			else if (binding.Set == 1) {
				usesMaterial = true;
			}
			else {
				VULCANITE_CORE_ASSERT(false, "暂不支持 set > 1!");
			}
		}

		std::vector<vk::DescriptorSetLayout> setLayouts;
		setLayouts.push_back(context->GetFrameDescriptorSetLayout());
		if (usesMaterial) {
			setLayouts.push_back(context->GetMaterialDescriptorSetLayout());
		}

		// 记录下来供录制阶段做防御(见 VulkanPipeline::UsesMaterialSet)
		m_UsesMaterialSet = usesMaterial;

		vk::PipelineLayoutCreateInfo layoutInfo{};
		layoutInfo.setSetLayouts(setLayouts);
		m_PipelineLayout = vk::raii::PipelineLayout{ context->GetDeviceRaii(),layoutInfo };
	}

	void VulkanPipeline::CreateGraphicsPipeline() {
		if (!*m_PipelineLayout) {
			return;
		}

		// ===== 1. 着色器:读 SPIR-V → 建 module(只是容器,真正的"编译"在建管线时) =====
		std::vector<char> vertShaderCode;
		std::vector<char> fragShaderCode;
		if (!ReadFile(m_Spec.VertexShaderPath, vertShaderCode)) {
			VULCANITE_CORE_ERROR("读取顶点着色器失败:{0}", m_Spec.VertexShaderPath);
			return;                                // 早退:m_Valid 保持 false
		}
		if (!ReadFile(m_Spec.FragmentShaderPath, fragShaderCode)) {
			VULCANITE_CORE_ERROR("读取片元着色器失败:{0}", m_Spec.FragmentShaderPath);
			return;
		}

		// 向上下文借设备(只借用引用,不持有)
		const vk::raii::Device& device = VulkanContext::Get()->GetDeviceRaii();

		// RAII 局部对象:离开作用域自动销毁,不需要手动 vkDestroyShaderModule
		vk::ShaderModuleCreateInfo vertModuleInfo{};
		vertModuleInfo.setCodeSize(vertShaderCode.size())
			.setPCode(reinterpret_cast<const uint32_t*>(vertShaderCode.data()));
		vk::raii::ShaderModule vertShaderModule{ device, vertModuleInfo };

		vk::ShaderModuleCreateInfo fragModuleInfo{};
		fragModuleInfo.setCodeSize(fragShaderCode.size())
			.setPCode(reinterpret_cast<const uint32_t*>(fragShaderCode.data()));
		vk::raii::ShaderModule fragShaderModule{ device, fragModuleInfo };

		std::array<vk::PipelineShaderStageCreateInfo, 2> shaderStages{};
		shaderStages[0].stage = vk::ShaderStageFlagBits::eVertex;
		shaderStages[0].module = *vertShaderModule;
		shaderStages[0].pName = "main";            // SPIR-V 入口点名,glslc 编译 GLSL 默认就是 main

		shaderStages[1].stage = vk::ShaderStageFlagBits::eFragment;
		shaderStages[1].module = *fragShaderModule;
		shaderStages[1].pName = "main";

		// ===== 2. 顶点输入:由 PipelineSpe::Layout 驱动,不再依赖 VulkanMesh =====
		vk::VertexInputBindingDescription bindingDescription{};
		bindingDescription.binding = 0;
		bindingDescription.stride = m_Spec.Layout.GetStride();
		bindingDescription.inputRate = vk::VertexInputRate::eVertex;

		const std::vector<VertexAttribute>& layoutAttributes = m_Spec.Layout.GetAttributes();
		std::vector<vk::VertexInputAttributeDescription> attributeDescriptions;
		attributeDescriptions.reserve(layoutAttributes.size());

		for (size_t i = 0; i < layoutAttributes.size(); ++i) {
			const VertexAttribute& attribute = layoutAttributes[i];

			vk::Format format = ToVkFormat(attribute.Type);
			VULCANITE_CORE_ASSERT(format != vk::Format::eUndefined, "顶点属性类型不能作为单个 location!");
			VULCANITE_CORE_ASSERT(!attribute.Normalized, "归一化属性需要 *_UNORM/*_SNORM 格式,当前映射表不支持");

			vk::VertexInputAttributeDescription description{};
			description.binding = 0;
			description.location = static_cast<uint32_t>(i);   // location = 声明顺序,对应着色器的 layout(location = N)
			description.format = format;
			description.offset = attribute.Offset;             // 由 CalculateOffsetsAndStride 算好
			attributeDescriptions.push_back(description);
		}

		vk::PipelineVertexInputStateCreateInfo vertexInputInfo{};
		vertexInputInfo.setVertexBindingDescriptions(bindingDescription);
		vertexInputInfo.setVertexAttributeDescriptions(attributeDescriptions);

		// ===== 3. 图元装配 =====
		vk::PipelineInputAssemblyStateCreateInfo inputAssembly{};
		inputAssembly.topology = ToVkTopology(m_Spec.Topology);
		inputAssembly.primitiveRestartEnable = false;

		// viewport / scissor 都是动态状态,每帧由 RecordCommandBuffer 设置
		vk::PipelineViewportStateCreateInfo viewportState{};
		viewportState.viewportCount = 1;
		viewportState.scissorCount = 1;

		// ===== 4. 光栅化 =====
		// 注意:PolygonMode::Line / Point 需要逻辑设备开启 VkPhysicalDeviceFeatures::fillModeNonSolid,
		// lineWidth > 1.0f 需要 wideLines。当前设备两者都没开,所以这里只用 Fill 才安全。
		vk::PipelineRasterizationStateCreateInfo rasterizer{};
		rasterizer.depthClampEnable = false;
		rasterizer.rasterizerDiscardEnable = false;
		rasterizer.polygonMode = ToVkPolygonMode(m_Spec.Polygon);
		rasterizer.lineWidth = 1.0f;               // 大于 1 需要 wideLines 特性
		rasterizer.cullMode = ToVkCullMode(m_Spec.Cull);
		rasterizer.frontFace = ToVkFrontFace(m_Spec.Face);
		rasterizer.depthBiasEnable = false;

		// ===== 5. 多重采样:必须与 renderPass 的附件采样数一致 =====
		VULCANITE_CORE_ASSERT(m_Spec.SampleCount == 1, "当前 renderPass 是单采样,SampleCount 必须为 1!");
		vk::PipelineMultisampleStateCreateInfo multisampling{};
		multisampling.sampleShadingEnable = false;
		multisampling.rasterizationSamples = ToVkSampleCount(m_Spec.SampleCount);

		// ===== 6. 颜色混合 =====
		vk::PipelineColorBlendAttachmentState colorBlendAttachment{};
		FillColorBlendAttachment(m_Spec.Blend, colorBlendAttachment);   // 这里已经设过 blendEnable,后面不要再覆盖
		colorBlendAttachment.colorWriteMask = vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
			vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA;

		vk::PipelineColorBlendStateCreateInfo colorBlending{};
		colorBlending.logicOpEnable = false;
		colorBlending.logicOp = vk::LogicOp::eCopy;
		colorBlending.setAttachments(colorBlendAttachment);
		colorBlending.blendConstants[0] = 1.0f;
		colorBlending.blendConstants[1] = 1.0f;
		colorBlending.blendConstants[2] = 1.0f;
		colorBlending.blendConstants[3] = 1.0f;

		// ===== 7. 动态状态:viewport/scissor 每帧设置,管线里不固化 =====
		std::array<vk::DynamicState, 2> dynamicStates = {
			vk::DynamicState::eViewport,
			vk::DynamicState::eScissor
		};
		vk::PipelineDynamicStateCreateInfo dynamicState{};
		dynamicState.setDynamicStates(dynamicStates);

		// 当前 renderPass 没有深度附件,所以深度测试/写入必须关闭,且不提供 pDepthStencilState。
		// 将来加了深度附件,再填 vk::PipelineDepthStencilStateCreateInfo 并接上 m_Spec.DepthTest/DepthWrite。
		VULCANITE_CORE_ASSERT(!m_Spec.DepthTest && !m_Spec.DepthWrite,
			"当前 renderPass 没有深度附件,DepthTest/DepthWrite 必须为 false!");

		// ===== 8. 组装并创建 =====
		// 注意:下面 pipelineInfo 里所有指针都指向本函数的局部变量,
		// 因此 createGraphicsPipeline 必须在这个作用域内调用。
		vk::GraphicsPipelineCreateInfo pipelineInfo{};
		pipelineInfo.setStages(shaderStages);
		pipelineInfo.pVertexInputState = &vertexInputInfo;
		pipelineInfo.pInputAssemblyState = &inputAssembly;
		pipelineInfo.pViewportState = &viewportState;
		pipelineInfo.pRasterizationState = &rasterizer;
		pipelineInfo.pMultisampleState = &multisampling;
		pipelineInfo.pDepthStencilState = nullptr;
		pipelineInfo.pColorBlendState = &colorBlending;
		pipelineInfo.pDynamicState = &dynamicState;
		pipelineInfo.layout = *m_PipelineLayout;
		pipelineInfo.renderPass = m_RenderPass;
		pipelineInfo.subpass = m_Subpass;

		// 第二个参数是 Optional<const vk::raii::PipelineCache>:不缓存管线,传 nullptr
		m_GraphicsPipeline = vk::raii::Pipeline{ device, nullptr, pipelineInfo };
		m_Valid = static_cast<bool>(*m_GraphicsPipeline);

		// 着色器 module 的析构在这里自动发生(RAII),不需要手动 destroy
	}

	// ===== 平台无关工厂的实现(必须放在平台层,因为要构造 VulkanPipeline)=====
	Ref<Pipeline> Pipeline::CreatePipeline(const PipelineSpe& spec) {
		Ref<VulkanPipeline> pipeline = CreateRef<VulkanPipeline>(spec);
		if (!pipeline->IsValid()) {
			VULCANITE_CORE_ERROR("创建管线失败:{0} / {1}", spec.VertexShaderPath, spec.FragmentShaderPath);
			return nullptr;
		}
		return pipeline;
	}
}
