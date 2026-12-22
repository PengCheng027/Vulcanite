#pragma once

#include "Platform/Vulkan/VulkanCommon.h"

#include "Renderer/Pipeline.h"

namespace Vulcanite {
	class VulkanPipeline : public Pipeline {
	public:
		// renderPass 为空时使用上下文的主 renderPass(默认行为);
		// 传入自定义 renderPass 用于附件格式不同的目标(如 GPU 拾取的 R32_UINT ID pass)。
		explicit VulkanPipeline(const PipelineSpe& spec, vk::RenderPass renderPass = nullptr);
		~VulkanPipeline() override;

		// ===== Pipeline 接口(平台无关)=====
		void Bind() const override;
		bool IsValid() const override;
		const PipelineSpe& GetSpec() const override;

		vk::PipelineLayout GetLayout() const { return *m_PipelineLayout; }
		vk::Pipeline GetPipelineHandle() const { return *m_GraphicsPipeline; }
		void BindDescriptorSet(vk::CommandBuffer cmd, vk::DescriptorSet set, uint32_t firstSet = 0) const;

		// 这条管线的 pipeline layout 是否包含 set 1(材质)。
		// 录制时用它做防御:只有管线确实声明了 set 1,才允许/才需要绑材质描述符集;
		// 否则对 1 个 set 的 layout 绑 set 1 会触发 VUID-vkCmdBindDescriptorSets-firstSet-00360。
		bool UsesMaterialSet() const { return m_UsesMaterialSet; }

	private:
		// 创建三步,顺序有依赖:描述符布局 → 管线布局 → 图形管线
		// 三者都需要 vk::raii::Device,统一通过 VulkanContext::GetDeviceRaii() 借用;
		void CreatePipelineLayout();
		void CreateGraphicsPipeline();

		// ===== 借用句柄(不拥有):生命周期由 VulkanContext 保证 =====
		// 注意这里必须是裸句柄 vk::Device / vk::RenderPass:
		// 若声明成 vk::raii::Device,析构时会 vkDestroyDevice,直接把上下文拆掉。
		vk::Device m_Device = nullptr;
		vk::RenderPass m_RenderPass = nullptr;
		uint32_t m_Subpass = 0;
		bool m_Valid = false;
		bool m_UsesMaterialSet = false;   // 布局里是否包含 set 1(由 spec 的 Bindings 决定)

		// 规格:值语义保存,以后 Recreate(热重载 / 换 renderPass)直接复用
		PipelineSpe m_Spec;

		// ===== 本类拥有:RAII 析构时自动销毁,不再有 Destroy() =====
		// { nullptr } 是 Vulkan-Hpp 提供"延迟创建"构造:先空着,后面整体赋值。
		vk::raii::PipelineLayout m_PipelineLayout{ nullptr };
		vk::raii::Pipeline m_GraphicsPipeline{ nullptr };
	};
}
