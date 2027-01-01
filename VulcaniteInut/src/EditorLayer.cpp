#include <cfloat>
#include <filesystem>
#include <string>
#include <utility>

#include <imgui.h>
#include <imgui_internal.h>   // BeginViewportSideBar:顶部场景标签栏
#include <ImGuizmo.h>         // BeginFrame + 操作轴拖动状态(撤销历史/快捷键协调)

#include "Renderer/GraphicsContext.h"
#include "Core/PathUtils.h"

#include "Application.h"

#include "EditorLayer.h"
#include "Window/EditorWindow.h"
#include "Window/TextureRegion.h"
#include "Window/AnimationEditor.h"

namespace {
	std::string GetSceneTabTitle(const Vulcanite::Scene& scene) {
		if (!scene.GetFilePath().empty()) {
			const std::string stem = Vulcanite::PathToUtf8(Vulcanite::PathFromUtf8(scene.GetFilePath()).stem());
			if (!stem.empty()) {
				return stem;
			}
		}
		return scene.GetName();
	}
}

EditorLayer::EditorLayer(EditorWindowList& windows, Vulcanite::SceneManager& scenes,
	MenuAction onSaveScene, SceneSaveAction onSaveSceneById, SceneCloseAction onCloseScene,
	EditorHistoryActions historyActions,
	const std::string& name)
	:Layer(name), m_OnSaveScene(std::move(onSaveScene)), m_OnSaveSceneById(std::move(onSaveSceneById)),
	 m_OnCloseScene(std::move(onCloseScene)), m_History(std::move(historyActions)),
	 m_Scenes(&scenes), m_Windows(&windows) {

}

EditorLayer::~EditorLayer() {

}

void EditorLayer::OnAttach() {
	// 开启离屏渲染:场景先画到离屏纹理,ViewPort 窗口里用 ImGui::Image 显示。
	// 只通过平台无关的 GraphicsContext 接口访问,不依赖具体图形后端。
	m_GraphicsContext = Vulcanite::Application::Get().GetWindow().GetGraphicsContext();
	if (m_GraphicsContext != nullptr) {
		m_GraphicsContext->SetOffscreenEnabled(true);
	}
}

void EditorLayer::OnDetach() {
	// 注意:此时 Application 已进入析构(s_Instance 早已置空),不能再调用 Application::Get()。
	// 窗口在 Application 的成员里晚于 LayerStack 销毁,所以 OnAttach 里缓存的上下文指针仍有效。
	if (m_GraphicsContext != nullptr) {
		m_GraphicsContext->SetOffscreenEnabled(false);
		m_GraphicsContext = nullptr;
	}
}

void EditorLayer::OnImGuiRender() {
    // ImGuizmo 要求每帧在 ImGui::NewFrame 之后调用一次 BeginFrame;
    // EditorLayer 是第一个绘制 UI 的层,放在这里最合适。
    ImGuizmo::BeginFrame();

    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu("文件")) {
            if (ImGui::MenuItem("保存场景", "Ctrl+S") && m_OnSaveScene) {
                m_OnSaveScene();
            }
            ImGui::Separator();
            if (ImGui::MenuItem("退出")) { Vulcanite::Application::Get().Close(); }
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("编辑")) {
            const bool canUndo = m_History.CanUndo && m_History.CanUndo();
            if (ImGui::MenuItem("撤销", "Ctrl+Z", false, canUndo) && m_History.Undo) {
                m_History.Undo();
            }
            const bool canRedo = m_History.CanRedo && m_History.CanRedo();
            if (ImGui::MenuItem("重做", "Ctrl+Y", false, canRedo) && m_History.Redo) {
                m_History.Redo();
            }
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("工具")) {
            ImGui::MenuItem("控制台");
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("窗口")) {
            // 与各窗口右上角的 × 共用同一个 m_Open 标志:点击菜单可重新打开已关闭的窗口
            for (auto& window : *m_Windows) {
                if (window != nullptr && window->ShowInWindowMenu()) {
                    ImGui::MenuItem(window->GetName(), nullptr, window->GetOpenFlag());
                }
            }
            ImGui::EndMenu();
        }
        ImGui::EndMainMenuBar();
    }

    // 快捷键:输入框正在编辑或任意弹窗打开时,保存/撤销/重做都跳过,
    // 避免在「新建场景」命名、关闭确认等操作中误触发。
    const ImGuiIO& io = ImGui::GetIO();
    const bool anyPopupOpen = ImGui::IsPopupOpen("",
        ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    const bool gizmoUsing = ImGuizmo::IsUsingAny();
    const bool textOrPopupBlocked = io.WantTextInput || anyPopupOpen || gizmoUsing;
    if (m_OnSaveScene && !textOrPopupBlocked
        && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S)) {
        m_OnSaveScene();
    }

    // Ctrl+Z 撤销,Ctrl+Y / Ctrl+Shift+Z 重做。
    // 正在拖动控件时先不响应,等鼠标松开、当前操作进入历史后再撤销/重做。
    if (!textOrPopupBlocked && !ImGui::IsAnyItemActive()) {
        if (m_History.Undo && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z)) {
            m_History.Undo();
        } else if (m_History.Redo
            && (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y)
                || ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z))) {
            m_History.Redo();
        }
    }

    // 顶部场景标签栏:在 DockSpace 之前画,占用视口顶部一条区域。
    DrawSceneTabs();

    // 停靠标签上的小 × 是 ImGui 处理 DockNode 时画的(发生在窗口自己的 Begin 之前),
    // 所以要在整帧 UI 绘制期间把 TabCloseButtonMinWidth* 设成 FLT_MAX → 标签上的 × 永不显示;
    // dock node 右上角那个 × 不受影响(它由 p_open/HasCloseButton 控制)。画完立即恢复全局 style。
    ImGuiStyle& style = ImGui::GetStyle();
    const float oldTabCloseSelected = style.TabCloseButtonMinWidthSelected;
    const float oldTabCloseUnselected = style.TabCloseButtonMinWidthUnselected;
    style.TabCloseButtonMinWidthSelected = FLT_MAX;
    style.TabCloseButtonMinWidthUnselected = FLT_MAX;

    ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_None);

    // Sprite Inspector 里点了「打开纹理区域选择窗口」:在绘制窗口之前打开对应窗口(本帧即可显示)。
    if (RequestOpenTextureRegionWindow) {
        RequestOpenTextureRegionWindow = false;
        if (m_Windows != nullptr) {
            for (auto& window : *m_Windows) {
                if (auto* textureRegionWindow = dynamic_cast<TextureRegionWindow*>(window.get())) {
                    textureRegionWindow->Open();
                    break;
                }
            }
        }
    }
    // AnimationPlayer Inspector 里点了「打开帧编辑窗口」:同样在绘制窗口前打开。
    if (RequestOpenAnimationEditorWindow) {
        RequestOpenAnimationEditorWindow = false;
        if (m_Windows != nullptr) {
            for (auto& window : *m_Windows) {
                if (auto* animationEditorWindow = dynamic_cast<AnimationEditorWindow*>(window.get())) {
                    animationEditorWindow->Open();
                    break;
                }
            }
        }
    }

    // 编辑器窗口的绘制已经各自搬进 Window/ 下的类;
    // VulcanInutApp 统一创建并持有 m_Windows,这里只负责按顺序逐个绘制。
    // 右上角 × 把对应窗口的 m_Open 置 false → 之后这里不再绘制它。
    if (m_Windows != nullptr) {
        for (auto& window : *m_Windows) {
            if (window != nullptr && window->IsOpen()) {
                window->DrawWindowList();
            }
        }
    }

    style.TabCloseButtonMinWidthSelected = oldTabCloseSelected;
    style.TabCloseButtonMinWidthUnselected = oldTabCloseUnselected;

    // 所有窗口绘制完成后,检测场景内容是否出现了尚未入历史的新版本。
    // 拖动/输入期间 uiBusy 为 true,由 App 延迟到交互结束后合并成一步快照;
    // ImGuizmo 拖动操作轴时不经过 ImGui item active 状态,需要额外用 IsUsingAny() 合并为一步撤销。
    // App 的帧末回调还会在这里检测编辑器会话(打开场景/选中实体/展开目录)变化并自动保存。
    if (m_History.Tick) {
        m_History.Tick(ImGui::IsAnyItemActive() || ImGuizmo::IsUsingAny());
    }
}

void EditorLayer::DrawSceneTabs() {
	if (m_Scenes == nullptr) {
		return;
	}

	// 与 Godot 顶部场景标签类似:主菜单下方一条横向标签栏,占满视口宽度。
	// BeginViewportSideBar 是 ImGui 内部用于 main menu bar / status bar 的接口,
	// 必须在 DockSpaceOverViewport 之前调用,让 dockspace 自动使用剩余工作区。
	ImGuiViewport* viewport = ImGui::GetMainViewport();
	const float barHeight = ImGui::GetFrameHeight() + 2.0f;
	const ImGuiWindowFlags barFlags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings
		| ImGuiWindowFlags_NoScrollWithMouse;
	// BeginViewportSideBar 创建的是普通窗口,默认 WindowPadding.y 会占掉上下各 8px,
	// 把高度只有 GetFrameHeight()+2 的标签栏裁掉一截(标签文字显示不全)。
	// 竖向 padding 置 0,让标签栏完整占用这条 28px 高的窗口。
	const float horizontalPadding = ImGui::GetStyle().WindowPadding.x;
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(horizontalPadding, 0.0f));
	const bool barOpen = ImGui::BeginViewportSideBar("##SceneTabs", viewport, ImGuiDir_Up, barHeight, barFlags);
	ImGui::PopStyleVar();

	if (barOpen) {
		Vulcanite::Scene* activeScene = m_Scenes->GetActiveScene();
		const Vulcanite::UUID activeId = activeScene != nullptr ? activeScene->GetUUID() : Vulcanite::UUID(0);
		const bool activeChangedExternally = (activeId != m_LastActiveSceneInTabBar);

		Vulcanite::UUID sceneToActivate = Vulcanite::UUID(0);
		Vulcanite::UUID sceneToClose = Vulcanite::UUID(0);
		Vulcanite::UUID visibleSceneId = Vulcanite::UUID(0);   // 本帧 ImGui 实际显示为选中的标签

		const auto& loadedScenes = m_Scenes->GetLoadedScenes();
		if (loadedScenes.empty()) {
			ImGui::TextUnformatted("没有打开的场景");
		} else if (ImGui::BeginTabBar("##OpenedSceneTabs", ImGuiTabBarFlags_AutoSelectNewTabs | ImGuiTabBarFlags_FittingPolicyScroll)) {
			for (const auto& scenePtr : loadedScenes) {
				Vulcanite::Scene* scene = scenePtr.get();
				if (scene == nullptr) {
					continue;
				}

				const Vulcanite::UUID sceneId = scene->GetUUID();
				const std::string label = GetSceneTabTitle(*scene) + "###scene_" + sceneId.ToString();

				ImGuiTabItemFlags flags = ImGuiTabItemFlags_None;
				if (scene->IsDirty()) {
					flags |= ImGuiTabItemFlags_UnsavedDocument;   // ImGui 自带的未保存圆点
				}
				if (activeChangedExternally && sceneId == activeId) {
					flags |= ImGuiTabItemFlags_SetSelected;        // 外部切换(双击/拖放打开)后同步选中标签
				}

				bool open = true;
				const bool selected = ImGui::BeginTabItem(label.c_str(), &open, flags);
				if (selected) {
					visibleSceneId = sceneId;
					ImGui::EndTabItem();
				}
				if (!open) {
					sceneToClose = sceneId;          // × 被点击:等遍历结束后再关闭/弹确认
				}
			}
			ImGui::EndTabBar();
		}

		// 标签栏本帧显示的是 activeId 对应的选中态;若本帧点击了新标签,
		// active 在下面改变,下一帧 activeChangedExternally 会触发 SetSelected。
		m_LastActiveSceneInTabBar = activeId;

		// 外部切换(双击文件/拖放/关闭)后的下一帧,ImGui 标签栏还停留在旧选中项,
		// SetSelected 要到再下一帧才生效。这一帧 BeginTabItem 返回的旧标签不能当成
		// 用户点击,否则会把刚切过去的场景又切回来,形成每帧来回切换。
		// 而正常帧里 ImGui 显示的是另一个场景标签,就说明是用户点击了它。
		if (!activeChangedExternally && visibleSceneId != Vulcanite::UUID(0) && visibleSceneId != activeId) {
			sceneToActivate = visibleSceneId;
		}

		// 所有会修改 m_Scenes 的操作都延迟到遍历结束之后
		if (sceneToActivate != Vulcanite::UUID(0) && m_Scenes->GetScene(sceneToActivate) != nullptr) {
			m_Scenes->SetActiveScene(sceneToActivate);
			SelectedEntity = entt::null;
		}

		if (sceneToClose != Vulcanite::UUID(0)) {
			Vulcanite::Scene* closingScene = m_Scenes->GetScene(sceneToClose);
			if (closingScene != nullptr) {
				if (closingScene->IsDirty()) {
					m_PendingCloseScene = sceneToClose;
					m_CloseSceneError.clear();
					ImGui::OpenPopup("关闭场景##confirm_close_scene");
				} else if (m_OnCloseScene) {
					m_OnCloseScene(sceneToClose);
				}
			}
		}

		DrawCloseSceneConfirm();
	}

	// 退出确认框也画在这条 sidebar 窗口的 ID 栈里,保证 popup ID 跨帧一致。
	DrawExitConfirm();

	ImGui::End();
}

bool EditorLayer::HandleCloseRequest() {
	if (m_ForceClose) {
		return true;   // 用户已在确认框里选择"保存并退出"或"不保存退出"
	}
	if (m_Scenes == nullptr) {
		return true;
	}

	for (const auto& scenePtr : m_Scenes->GetLoadedScenes()) {
		if (scenePtr != nullptr && scenePtr->IsDirty()) {
			if (!m_ShowExitConfirm) {
				m_OpenExitModalRequested = true;
				m_ExitError.clear();
			}
			m_ShowExitConfirm = true;
			return false;   // 拦截关闭,等待用户决定
		}
	}
	return true;
}

void EditorLayer::DrawCloseSceneConfirm() {
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	if (!ImGui::BeginPopupModal("关闭场景##confirm_close_scene", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		return;
	}

	Vulcanite::Scene* scene = (m_Scenes != nullptr && m_PendingCloseScene != Vulcanite::UUID(0))
		? m_Scenes->GetScene(m_PendingCloseScene)
		: nullptr;
	if (scene == nullptr) {
		m_PendingCloseScene = Vulcanite::UUID(0);
		m_CloseSceneError.clear();
		ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
		return;
	}

	const std::string title = GetSceneTabTitle(*scene);
	ImGui::Text("场景 \"%s\" 有未保存的修改。", title.c_str());
	ImGui::TextUnformatted("关闭之前要保存吗?");
	if (!m_CloseSceneError.empty()) {
		ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "%s", m_CloseSceneError.c_str());
	}
	ImGui::Separator();

	if (ImGui::Button("保存并关闭", ImVec2(120.0f, 0.0f))) {
		const Vulcanite::UUID id = m_PendingCloseScene;
		if (m_OnSaveSceneById && m_OnSaveSceneById(id)) {
			m_PendingCloseScene = Vulcanite::UUID(0);
			m_CloseSceneError.clear();
			ImGui::CloseCurrentPopup();
			if (m_OnCloseScene) {
				m_OnCloseScene(id);
			}
		} else {
			m_CloseSceneError = "保存场景失败,请检查日志";
		}
	}
	ImGui::SameLine();
	if (ImGui::Button("不保存", ImVec2(120.0f, 0.0f))) {
		const Vulcanite::UUID id = m_PendingCloseScene;
		m_PendingCloseScene = Vulcanite::UUID(0);
		m_CloseSceneError.clear();
		ImGui::CloseCurrentPopup();
		if (m_OnCloseScene) {
			m_OnCloseScene(id);
		}
	}
	ImGui::SameLine();
	if (ImGui::Button("取消", ImVec2(120.0f, 0.0f))) {
		m_PendingCloseScene = Vulcanite::UUID(0);
		m_CloseSceneError.clear();
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

void EditorLayer::DrawExitConfirm() {
	static constexpr const char* kPopupId = "退出引擎##unsaved_scenes";

	if (m_OpenExitModalRequested) {
		m_OpenExitModalRequested = false;
		ImGui::OpenPopup(kPopupId);
	}
	if (!m_ShowExitConfirm && !ImGui::IsPopupOpen(kPopupId)) {
		return;
	}

	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	if (!ImGui::BeginPopupModal(kPopupId, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		return;
	}

	// 每次绘制时重新收集,列表始终反映当前最真实的未保存状态。
	std::vector<const Vulcanite::Scene*> dirtyScenes;
	if (m_Scenes != nullptr) {
		for (const auto& scenePtr : m_Scenes->GetLoadedScenes()) {
			if (scenePtr != nullptr && scenePtr->IsDirty()) {
				dirtyScenes.push_back(scenePtr.get());
			}
		}
	}

	if (dirtyScenes.empty()) {
		ImGui::TextUnformatted("当前没有未保存的场景。");
	} else {
		ImGui::Text("存在 %d 个尚未保存的场景:", static_cast<int>(dirtyScenes.size()));
		ImGui::Spacing();
		for (const Vulcanite::Scene* scene : dirtyScenes) {
			const std::string title = GetSceneTabTitle(*scene);
			ImGui::BulletText("%s", title.c_str());
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("%s",
					scene->GetFilePath().empty() ? "(尚未保存到文件)" : scene->GetFilePath().c_str());
			}
		}
		ImGui::Spacing();
		ImGui::TextDisabled("不保存退出会丢失这些场景中尚未保存的修改。");
	}

	if (!m_ExitError.empty()) {
		ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + 420.0f);
		ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "%s", m_ExitError.c_str());
		ImGui::PopTextWrapPos();
	}
	ImGui::Separator();

	if (ImGui::Button("保存并退出", ImVec2(120.0f, 0.0f))) {
		bool allSaved = true;
		std::vector<Vulcanite::UUID> dirtyIds;
		if (m_Scenes != nullptr) {
			for (const auto& scenePtr : m_Scenes->GetLoadedScenes()) {
				if (scenePtr != nullptr && scenePtr->IsDirty()) {
					dirtyIds.push_back(scenePtr->GetUUID());
				}
			}
		}
		for (const Vulcanite::UUID& sceneId : dirtyIds) {
			if (!m_OnSaveSceneById || !m_OnSaveSceneById(sceneId)) {
				allSaved = false;
				break;
			}
		}
		if (allSaved) {
			m_ForceClose = true;
			m_ShowExitConfirm = false;
			m_ExitError.clear();
			ImGui::CloseCurrentPopup();
			Vulcanite::Application::Get().Close();
		} else {
			m_ExitError = "保存场景失败,请检查日志";
		}
	}
	ImGui::SameLine();
	if (ImGui::Button("不保存退出", ImVec2(120.0f, 0.0f))) {
		m_ForceClose = true;
		m_ShowExitConfirm = false;
		m_ExitError.clear();
		ImGui::CloseCurrentPopup();
		Vulcanite::Application::Get().Close();
	}
	ImGui::SameLine();
	if (ImGui::Button("取消", ImVec2(100.0f, 0.0f))) {
		m_ShowExitConfirm = false;
		m_ExitError.clear();
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}
