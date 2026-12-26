#pragma once

#include <memory>
#include <vector>

#include "Core/Layer.h"

#include "Scene/SceneManager.h"

namespace Vulcanite {
	class GraphicsContext;
}

class EditorWindow;
// 编辑器窗口列表:所有权归 VulcanInutApp;EditorLayer 只借用并依次绘制。
using EditorWindowList = std::vector<std::unique_ptr<EditorWindow>>;

inline float ViewPortWidth = 16;
inline float ViewPortHeight = 9;
inline bool ViewPortHovered = false;

// 当前选中的实体(GPU 拾取 / Hierarchy 点击写入,Inspector 读取;RenderLayer 用它画选中覆盖)
inline entt::entity SelectedEntity = entt::null;

class EditorLayer :public Vulcanite::Layer {
public:
	explicit EditorLayer(EditorWindowList& windows, const std::string& name = "EditorLayer");
	~EditorLayer();
	void OnAttach() override;
	void OnDetach() override;
	void OnImGuiRender() override;

private:
	// 由窗口(GraphicsContext)持有;窗口在 Application 的成员析构顺序里晚于 LayerStack,
	// 所以本层 OnDetach 执行时它仍然有效。
	// 保存下来是为了不在 OnDetach 里调用 Application::Get()(此时 s_Instance 已为空)。
	Vulcanite::GraphicsContext* m_GraphicsContext = nullptr;

	// 不拥有窗口:VulcanInutApp 集中创建并持有所有 EditorWindow
	EditorWindowList* m_Windows = nullptr;
};
