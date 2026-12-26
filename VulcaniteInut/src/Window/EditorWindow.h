#pragma once
#include <cstdint>
#include <string>

class EditorWindow {
public:
	EditorWindow(const std::string& name = "", uint32_t width = 300, uint32_t height = 500);
	virtual ~EditorWindow();

	uint32_t GetWidth() const;
	uint32_t GetHeight() const;
	const char* GetName() const;
	virtual void DrawWindowList();

	// 窗口开关(ImGui::Begin 的 p_open 标志):右上角 × 被点击时会变成 false。
	bool IsOpen() const { return m_Open; }
	void Open() { m_Open = true; }
	void Close() { m_Open = false; }
	bool* GetOpenFlag() { return &m_Open; }

	// 是否出现在主菜单栏的「窗口」菜单里。
	// CreateNodeWindow 之类的临时/工具窗口返回 false → 只能由对应按钮打开,不进菜单选项。
	virtual bool ShowInWindowMenu() const { return true; }

protected:
	// 封装 ImGui::Begin(name, GetOpenFlag()):
	//   - 右上角只保留 dock node 的关闭按钮 ×;
	//   - 停靠标签上的那个小 × 在 Begin 期间临时隐藏(修改 TabCloseButtonMinWidth*,之后恢复)。
	// 返回值仍按 ImGui 约定:窗口被关闭/折叠时返回 false。
	bool BeginWindow();

private:
	bool m_Open = true;
	std::string m_Name;
	uint32_t m_Width, m_Height;
};