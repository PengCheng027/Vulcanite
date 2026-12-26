#pragma once

#include "Window/EditorWindow.h"

namespace Vulcanite {
	class SceneManager;
}

class NodeLibrary;

class InspectorWindow : public EditorWindow {
public:
	explicit InspectorWindow(Vulcanite::SceneManager& scenes, NodeLibrary& nodeLibrary,
		const std::string& name = "Inspector", uint32_t width = 300, uint32_t height = 500);
	virtual ~InspectorWindow();

	void DrawWindowList() override;

private:
	Vulcanite::SceneManager* m_Scenes = nullptr;
	NodeLibrary* m_NodeLibrary = nullptr;   // 按选中实体找到 Node 原型,交给它绘制 Inspector
};
