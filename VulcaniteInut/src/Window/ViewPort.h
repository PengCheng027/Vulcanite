#pragma once

#include <functional>
#include <string>

#include "Window/EditorWindow.h"

namespace Vulcanite {
	class SceneManager;
}

// ViewPort 操作轴模式(与 ImGuizmo 枚举解耦,头文件不直接依赖第三方库)
enum class GizmoOperation {
	Translate,
	Rotate,
	Scale,
};

enum class GizmoSpace {
	World,
	Local,
};

class ViewPortWindow : public EditorWindow {
public:
	// 文件拖放到 Viewport 图像区域并在鼠标释放时调用:参数是被拖入的 .vucs 文件路径。
	using SceneFileDropCallback = std::function<void(const std::string&)>;

	explicit ViewPortWindow(Vulcanite::SceneManager& scenes,
		SceneFileDropCallback onSceneFileDropped = {},
		const std::string& name = "ViewPort", uint32_t width = 300, uint32_t height = 500);
	virtual ~ViewPortWindow();

	void DrawWindowList() override;

private:
	void DrawGizmoToolbar();
	void HandleGizmoShortcuts();

	Vulcanite::SceneManager* m_Scenes = nullptr;
	SceneFileDropCallback m_OnSceneFileDropped;

	// 变换操作轴状态(仅本窗口使用,切换场景标签时保持用户选择)
	GizmoOperation m_GizmoOperation = GizmoOperation::Translate;
	GizmoSpace m_GizmoSpace = GizmoSpace::World;
	bool m_GizmoSnap = false;
};
