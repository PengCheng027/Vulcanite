#include <cmath>
#include <cstdint>

#include <imgui.h>

#include "Core/Assert.h"
#include "Renderer/Renderer2D.h"
#include "Renderer/GraphicsContext.h"

#include "Application.h"

#include "EditorLayer.h"



EditorLayer::EditorLayer(const std::string& name)
	:Layer(name){

}

EditorLayer::~EditorLayer() {

}

void EditorLayer::OnAttach() {
	// 开启离屏渲染:场景先画到离屏纹理,ViewPort 窗口里用 ImGui::Image 显示。
	// 只通过平台无关的 GraphicsContext 接口访问,不依赖具体图形后端。
	m_GraphicsContext = Vulcanite::Application::Get().GetWindow().GetGraphicsContext();
	if (m_GraphicsContext != nullptr) {
		m_GraphicsContext->SetOffscreenEnabled(true);
	}
}

void EditorLayer::OnDetach() {
	// 注意:此时 Application 已进入析构(s_Instance 早已置空),不能再调用 Application::Get()。
	// 窗口在 Application 的成员里晚于 LayerStack 销毁,所以 OnAttach 里缓存的上下文指针仍有效。
	if (m_GraphicsContext != nullptr) {
		m_GraphicsContext->SetOffscreenEnabled(false);
		m_GraphicsContext = nullptr;
	}
}

void EditorLayer::OnUpdate(Vulcanite::Timestep ts) {
	
}

void EditorLayer::OnEvent(Vulcanite::Event& event) {
	
}

void EditorLayer::OnImGuiRender() {
    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu("文件")) {
            if (ImGui::MenuItem("退出")) { Vulcanite::Application::Get().Close(); }
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("工具")) {
            ImGui::MenuItem("控制台");
            ImGui::EndMenu();
        }

        ImGui::EndMainMenuBar();
    }

    ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_None);

    ImGui::Begin("ViewPort");
    {
        ViewPortHovered = ImGui::IsWindowHovered();
        const ImVec2 avail = ImGui::GetContentRegionAvail();
		ViewPortWidth = avail.x;
		ViewPortHeight = avail.y;

        Vulcanite::GraphicsContext* ctx = Vulcanite::Application::Get().GetWindow().GetGraphicsContext();
        if (ctx != nullptr && avail.x > 0.0f && avail.y > 0.0f) {
            // ViewPort 尺寸变化时,在这里同步离屏目标(后端内部会重建纹理并重新注册)
            const ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
            ctx->SetViewportSize(
                static_cast<uint32_t>(avail.x * scale.x),
                static_cast<uint32_t>(avail.y * scale.y));

            // 不透明的纹理句柄 → 直接作为 ImGui::Image 的 ImTextureID 使用
            const uint64_t tex = ctx->GetViewportTextureId();
            if (tex != 0) {
                ImGui::Image(static_cast<ImTextureID>(tex),
                    avail, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f));
            }
        }
    }
    ImGui::End();

    ImGui::Begin("Hierarchy");
    ImGui::End();
}
