#pragma once

#include "Window/EditorWindow.h"

namespace Vulcanite {
	class SceneManager;
}

class Node;
class NodeLibrary;

// 点击 Hierarchy 的 + 时打开的"创建节点"窗口。
// 它是一个普通 EditorWindow(由 VulcanInutApp 持有),但默认关闭,
// 且 ShowInWindowMenu() 返回 false → 不出现在主菜单栏的「窗口」菜单里。
// 列表里的节点类型、图标、创建逻辑全部来自 NodeLibrary / Node 派生类。
class CreateNodeWindow : public EditorWindow {
public:
	explicit CreateNodeWindow(Vulcanite::SceneManager& scenes, NodeLibrary& nodeLibrary,
		const std::string& name = "CreateNode", uint32_t width = 300, uint32_t height = 500);
	virtual ~CreateNodeWindow();

	void DrawWindowList() override;

	// 临时工具窗口:不进「窗口」菜单,只能通过 Hierarchy 的 + 按钮打开
	bool ShowInWindowMenu() const override { return false; }

private:
	Vulcanite::SceneManager* m_Scenes = nullptr;
	NodeLibrary* m_NodeLibrary = nullptr;

	// 当前选中的节点原型(不拥有;指向 NodeLibrary 里的 Node 派生类实例)
	const Node* m_SelectedNode = nullptr;
};
