#pragma once

#include <functional>
#include <string>

#include "Window/EditorWindow.h"

namespace Vulcanite {
	class SceneManager;
}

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
	Vulcanite::SceneManager* m_Scenes = nullptr;
	SceneFileDropCallback m_OnSceneFileDropped;
};
