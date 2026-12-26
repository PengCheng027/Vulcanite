#pragma once

#include "Window/EditorWindow.h"

namespace Vulcanite {
	class SceneManager;
}

class CreateNodeWindow;
class NodeLibrary;

class HierarchyWindow : public EditorWindow {
public:
	explicit HierarchyWindow(Vulcanite::SceneManager& scenes, NodeLibrary& nodeLibrary, CreateNodeWindow& createNodeWindow,
		const std::string& name = "Hierarchy", uint32_t width = 300, uint32_t height = 500);
	virtual ~HierarchyWindow();

	void DrawWindowList() override;

private:
	Vulcanite::SceneManager* m_Scenes = nullptr;
	NodeLibrary* m_NodeLibrary = nullptr;             // 按实体查回创建它时用的 Node 原型(图标)
	CreateNodeWindow* m_CreateNodeWindow = nullptr;   // 点击 + 时打开它(由 VulcanInutApp 拥有)
};
