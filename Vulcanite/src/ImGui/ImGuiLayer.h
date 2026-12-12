#pragma once

#include "Core/Layer.h"

#include "Platform/Vulkan/VulkanCommon.h"

namespace Vulcanite {
	class ImGuiLayer :public Layer {
	public:
		ImGuiLayer(const std::string& name = "ImGuiLayer");
		virtual ~ImGuiLayer();

		void OnAttach() override;

		void Begin();
		void End();

		void BlockEvents(bool block) { m_BlockEvents = block; }

		void SetDartThemeColors();

		uint32_t GetActiveWidgetID() const;

		void Render(vk::CommandBuffer commandBuffer);
	private:
		bool m_BlockEvents = true;
	};
}