#pragma once

#include <functional>
#include <memory>
#include <string>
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

// 撤销/重做由 VulcanInutApp 注入(每个场景独立历史);EditorLayer 只负责菜单、快捷键和帧末提交检测。
struct EditorHistoryActions {
	std::function<bool()> Undo;
	std::function<bool()> Redo;
	std::function<bool()> CanUndo;
	std::function<bool()> CanRedo;
	std::function<void(bool uiBusy)> Tick;
};

class EditorLayer :public Vulcanite::Layer {
public:
	// 场景保存/关闭由 VulcanInutApp 注入(它持有 SceneManager / 默认路径);
	// EditorLayer 负责菜单、顶部场景标签栏 UI。
	using MenuAction = std::function<void()>;
	using SceneSaveAction = std::function<bool(Vulcanite::UUID)>;
	using SceneCloseAction = std::function<void(Vulcanite::UUID)>;

	explicit EditorLayer(EditorWindowList& windows, Vulcanite::SceneManager& scenes,
		MenuAction onSaveScene = {}, SceneSaveAction onSaveSceneById = {}, SceneCloseAction onCloseScene = {},
		EditorHistoryActions historyActions = {},
		const std::string& name = "EditorLayer");
	~EditorLayer();
	void OnAttach() override;
	void OnDetach() override;
	void OnImGuiRender() override;

private:
	// 顶部场景标签栏(Godot 风格:多场景同时打开、dirty 标记、关闭按钮)
	void DrawSceneTabs();
	void DrawCloseSceneConfirm();

	MenuAction m_OnSaveScene;
	SceneSaveAction m_OnSaveSceneById;
	SceneCloseAction m_OnCloseScene;
	EditorHistoryActions m_History;
	Vulcanite::SceneManager* m_Scenes = nullptr;

	Vulcanite::UUID m_PendingCloseScene = Vulcanite::UUID(0);   // 待确认关闭的 dirty 场景
	Vulcanite::UUID m_LastActiveSceneInTabBar = Vulcanite::UUID(0);
	std::string m_CloseSceneError;

	// 由窗口(GraphicsContext)持有;窗口在 Application 的成员析构顺序里晚于 LayerStack,
	// 所以本层 OnDetach 执行时它仍然有效。
	// 保存下来是为了不在 OnDetach 里调用 Application::Get()(此时 s_Instance 已为空)。
	Vulcanite::GraphicsContext* m_GraphicsContext = nullptr;

	// 不拥有窗口:VulcanInutApp 集中创建并持有所有 EditorWindow
	EditorWindowList* m_Windows = nullptr;
};
