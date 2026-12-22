#pragma once

#include "Core/Layer.h"

#include "Scene/SceneManager.h"

namespace Vulcanite {
	class GraphicsContext;
}

inline float ViewPortWidth = 16;
inline float ViewPortHeight = 9;
inline bool ViewPortHovered = false;

// 当前选中的实体(GPU 拾取 / Hierarchy 点击写入,Inspector 读取;RenderLayer 用它画选中覆盖)
inline entt::entity SelectedEntity = entt::null;

class EditorLayer :public Vulcanite::Layer {
public:
	EditorLayer(Vulcanite::SceneManager& scenes, const std::string& name = "EditorLayer");
	~EditorLayer();
	void OnAttach() override;
	void OnDetach() override;
	void OnUpdate(Vulcanite::Timestep ts) override;
	void OnEvent(Vulcanite::Event& event) override;
	void OnImGuiRender() override;

private:
	// 由窗口(GraphicsContext)持有;窗口在 Application 的成员析构顺序里晚于 LayerStack,
	// 所以本层 OnDetach 执行时它仍然有效。
	// 保存下来是为了不在 OnDetach 里调用 Application::Get()(此时 s_Instance 已为空)。
	Vulcanite::GraphicsContext* m_GraphicsContext = nullptr;
	Vulcanite::SceneManager* m_Scenes = nullptr;
};
