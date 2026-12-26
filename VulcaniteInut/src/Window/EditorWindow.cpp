#include <cfloat>

#include <imgui.h>

#include "Window/EditorWindow.h"

EditorWindow::EditorWindow(const std::string& name, uint32_t width, uint32_t height) 
	:m_Name(name),m_Width(width),m_Height(height){

}

EditorWindow::~EditorWindow() {
	
}

uint32_t EditorWindow::GetWidth() const {
	return m_Width;
}

uint32_t EditorWindow::GetHeight() const {
	return m_Height;
}

const char* EditorWindow::GetName() const {
	return m_Name.c_str();
}

bool EditorWindow::BeginWindow() {
	// 停靠标签上的小 ×:ImGuiTabItem 用 TabCloseButtonMinWidth* 决定是否显示。
	// 设为 FLT_MAX → close_button_visible 恒为 false(不过 dock node 右上角自己的 × 不受影响,
	// 它由 p_open/HasCloseButton 控制,仍显示并关闭这个窗口)。
	// 只在这一个 Begin 调用期间生效,随后恢复全局 style,不影响其它 ImGui 窗口。
	ImGuiStyle& style = ImGui::GetStyle();
	const float oldSelected = style.TabCloseButtonMinWidthSelected;
	const float oldUnselected = style.TabCloseButtonMinWidthUnselected;
	style.TabCloseButtonMinWidthSelected = FLT_MAX;
	style.TabCloseButtonMinWidthUnselected = FLT_MAX;

	const bool open = ImGui::Begin(GetName(), GetOpenFlag());

	style.TabCloseButtonMinWidthSelected = oldSelected;
	style.TabCloseButtonMinWidthUnselected = oldUnselected;
	return open;
}

void EditorWindow::DrawWindowList() {
	
}