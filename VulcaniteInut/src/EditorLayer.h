#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <glm/glm.hpp>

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

// 编辑器 ViewPort 当前帧使用的相机矩阵(由 RenderLayer 每帧渲染前写入):
// ViewPort 里的 ImGuizmo 操作轴用同一份视图/投影矩阵做屏幕投影,保证和离屏渲染结果对齐。
inline glm::mat4 ViewPortViewMatrix{ 1.0f };
inline glm::mat4 ViewPortProjectionMatrix{ 1.0f };

// 当前选中的实体(GPU 拾取 / Hierarchy 点击写入,Inspector 读取;RenderLayer 用它画选中覆盖)
inline entt::entity SelectedEntity = entt::null;

// Inspector 的「打开纹理区域选择窗口」按钮写入;EditorLayer 在绘制窗口前处理并打开 TextureRegionWindow。
inline bool RequestOpenTextureRegionWindow = false;

// Inspector 的「打开帧编辑窗口」按钮写入;EditorLayer 在绘制窗口前处理并打开 AnimationEditorWindow。
inline bool RequestOpenAnimationEditorWindow = false;

// 撤销/重做由 VulcanInutApp 注入(每个场景独立历史);EditorLayer 只负责菜单、快捷键和帧末提交检测。
// Tick 在所有 UI 绘制完成后调用:App 用它提交历史快照,并自动保存编辑器会话(标签/选中/展开目录)。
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

	// 由 Application 的关闭请求拦截回调调用。
	// 返回 true:允许退出;返回 false:已弹出未保存场景确认框,暂不退出。
	bool HandleCloseRequest();

private:
	// 顶部场景标签栏(Godot 风格:多场景同时打开、dirty 标记、关闭按钮)
	void DrawSceneTabs();
	void DrawCloseSceneConfirm();
	void DrawExitConfirm();

	MenuAction m_OnSaveScene;
	SceneSaveAction m_OnSaveSceneById;
	SceneCloseAction m_OnCloseScene;
	EditorHistoryActions m_History;
	Vulcanite::SceneManager* m_Scenes = nullptr;

	Vulcanite::UUID m_PendingCloseScene = Vulcanite::UUID(0);   // 待确认关闭的 dirty 场景
	Vulcanite::UUID m_LastActiveSceneInTabBar = Vulcanite::UUID(0);
	std::string m_CloseSceneError;

	// 退出引擎时"存在尚未保存的场景"确认框
	bool m_ShowExitConfirm = false;
	bool m_OpenExitModalRequested = false;
	bool m_ForceClose = false;          // 用户已确认保存退出/不保存退出,第二次关闭请求直接放行
	std::string m_ExitError;

	// 由窗口(GraphicsContext)持有;窗口在 Application 的成员析构顺序里晚于 LayerStack,
	// 所以本层 OnDetach 执行时它仍然有效。
	// 保存下来是为了不在 OnDetach 里调用 Application::Get()(此时 s_Instance 已为空)。
	Vulcanite::GraphicsContext* m_GraphicsContext = nullptr;

	// 不拥有窗口:VulcanInutApp 集中创建并持有所有 EditorWindow
	EditorWindowList* m_Windows = nullptr;
};
