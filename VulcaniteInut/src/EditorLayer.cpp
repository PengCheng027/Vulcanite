#include <cfloat>

#include <imgui.h>

#include "Renderer/GraphicsContext.h"

#include "Application.h"

#include "EditorLayer.h"
#include "Window/EditorWindow.h"



EditorLayer::EditorLayer(EditorWindowList& windows, const std::string& name)
	:Layer(name), m_Windows(&windows) {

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

        if (ImGui::BeginMenu("窗口")) {
            // 与各窗口右上角的 × 共用同一个 m_Open 标志:点击菜单可重新打开已关闭的窗口
            for (auto& window : *m_Windows) {
                if (window != nullptr && window->ShowInWindowMenu()) {
                    ImGui::MenuItem(window->GetName(), nullptr, window->GetOpenFlag());
                }
            }
            ImGui::EndMenu();
        }
        ImGui::EndMainMenuBar();
    }

    // 停靠标签上的小 × 是 ImGui 处理 DockNode 时画的(发生在窗口自己的 Begin 之前),
    // 所以要在整帧 UI 绘制期间把 TabCloseButtonMinWidth* 设成 FLT_MAX → 标签上的 × 永不显示;
    // dock node 右上角那个 × 不受影响(它由 p_open/HasCloseButton 控制)。画完立即恢复全局 style。
    ImGuiStyle& style = ImGui::GetStyle();
    const float oldTabCloseSelected = style.TabCloseButtonMinWidthSelected;
    const float oldTabCloseUnselected = style.TabCloseButtonMinWidthUnselected;
    style.TabCloseButtonMinWidthSelected = FLT_MAX;
    style.TabCloseButtonMinWidthUnselected = FLT_MAX;

    ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_None);

    // 编辑器窗口的绘制已经各自搬进 Window/ 下的类;
    // VulcanInutApp 统一创建并持有 m_Windows,这里只负责按顺序逐个绘制。
    // 右上角 × 把对应窗口的 m_Open 置 false → 之后这里不再绘制它。
    if (m_Windows != nullptr) {
        for (auto& window : *m_Windows) {
            if (window != nullptr && window->IsOpen()) {
                window->DrawWindowList();
            }
        }
    }

    style.TabCloseButtonMinWidthSelected = oldTabCloseSelected;
    style.TabCloseButtonMinWidthUnselected = oldTabCloseUnselected;
}
