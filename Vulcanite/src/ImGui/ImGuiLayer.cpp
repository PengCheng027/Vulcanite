#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_vulkan.h>

#include "Core/Assert.h"
#include "Application.h"

#include "Platform/Vulkan/VulkanContext.h"

#include "ImGuiLayer.h"

namespace Vulcanite {
	ImGuiLayer::ImGuiLayer(const std::string& name)
		:Layer(name){
	
	}

	ImGuiLayer::~ImGuiLayer() {

	}

	void ImGuiLayer::OnAttach() {
		SetDartThemeColors();
	}

	void ImGuiLayer::Begin() {
		// DisplaySize 要在 NewFrame 之前设置(放在这里才生效)
		Application& app = Application::Get();
		ImGuiIO& io = ImGui::GetIO();
		io.DisplaySize = io.DisplaySize = ImVec2(static_cast<float>(app.GetWindow().GetWidth()), 
			static_cast<float>(app.GetWindow().GetHeight()));

		ImGui_ImplVulkan_NewFrame();
		ImGui_ImplGlfw_NewFrame();
		ImGui::NewFrame();
	}

	void ImGuiLayer::End() {
		ImGui::Render();

		ImDrawData* drawData = ImGui::GetDrawData();
		if (drawData != nullptr) {
			auto srgbToLinear = [](float c) {
				return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
			};

			for (ImDrawList* cmdList : drawData->CmdLists) {
				for (ImDrawVert& vert : cmdList->VtxBuffer) {
					const ImVec4 c = ImGui::ColorConvertU32ToFloat4(vert.col); // 仍是 sRGB 编码的数值
					const ImVec4 lin(srgbToLinear(c.x), srgbToLinear(c.y), srgbToLinear(c.z), c.w);
					vert.col = ImGui::ColorConvertFloat4ToU32(lin);
				}
			}
		}
	}

	void ImGuiLayer::SetDartThemeColors() {
		
	}

	uint32_t ImGuiLayer::GetActiveWidgetID() const {
		return GImGui->ActiveId;
	}

	void ImGuiLayer::Render(vk::CommandBuffer commandBuffer) {
		ImDrawData* drawData = ImGui::GetDrawData();
		if (drawData == nullptr || !commandBuffer) {
			VULCANITE_CORE_ASSERT(false, "ImGuiLayer render failed!");
			return;
		}

		ImGui_ImplVulkan_RenderDrawData(drawData, commandBuffer);
	}
}