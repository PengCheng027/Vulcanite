#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <unordered_map>

#include "Core/VulLog.h"

#include "EditorLayer.h"
#include "Node/NodeLibrary.h"
#include "RenderLayer.h"

#include "Window/CreateNode.h"
#include "Window/Hierarchy.h"
#include "Window/Inspector.h"
#include "Window/ViewPort.h"
#include "Window/FileManager.h"

#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/SceneManager.h"
#include "Scene/SceneSerializer.h"
#include "SceneHistory.h"
#include "Core/EntryPoint.h"

namespace {
	// 默认场景文件,相对可执行文件的工作目录(通常为 bin/Debug)。
	// 场景内容仍是 JSON,使用 Vulcanite 自定义扩展名 .vucs(file manager 只显示 .vucs 文件)
	constexpr const char* kDefaultScenePath = "assets/scenes/default.vucs";

	// 同一个场景文件可能以相对路径 / 绝对路径、不同斜杠形式出现;
	// 比较时统一:绝对化 → lexically_normal → 统一 / → 小写。
	std::string NormalizePathKey(const std::string& filePath) {
		if (filePath.empty()) {
			return {};
		}
		std::error_code ec;
		std::filesystem::path normalized = std::filesystem::absolute(std::filesystem::path(filePath), ec);
		if (ec) {
			normalized = std::filesystem::path(filePath);
		}
		normalized = normalized.lexically_normal();
		const std::u8string utf8 = normalized.generic_u8string();
		std::string key(reinterpret_cast<const char*>(utf8.data()), utf8.size());
		std::transform(key.begin(), key.end(), key.begin(),
			[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return key;
	}

	bool SameScenePath(const std::string& a, const std::string& b) {
		return !a.empty() && !b.empty() && NormalizePathKey(a) == NormalizePathKey(b);
	}

	// HSV → RGB(h ∈ [0,1] 色相,s 饱和度,v 明度,均 ∈ [0,1])
	glm::vec3 HsvToRgb(float h, float s, float v) {
		float r = v, g = v, b = v;
		float i = floorf(h * 6.0f);
		float f = h * 6.0f - i;
		float p = v * (1.0f - s);
		float q = v * (1.0f - s * f);
		float t = v * (1.0f - s * (1.0f - f));

		switch (static_cast<int>(i) % 6) {
		case 0: r = v; g = t; b = p; break;
		case 1: r = q; g = v; b = p; break;
		case 2: r = p; g = v; b = t; break;
		case 3: r = p; g = q; b = v; break;
		case 4: r = t; g = p; b = v; break;
		case 5: r = v; g = p; b = q; break;
		}
		return { r, g, b };
	}

	// 原来在 RenderLayer::OnAttach 里创建的演示场景:8×8 彩虹方块网格
	// (场景内容属于 Scene/App;RenderLayer 只负责渲染)
	void PopulateDemoScene(Vulcanite::Scene& scene) {
		for (int x = 0; x < 8; ++x) {
			for (int y = 0; y < 8; ++y) {
				auto e = scene.CreateEntity("Quad " + std::to_string(x) + "," + std::to_string(y));
				auto& tr = scene.GetRegistry().get<Vulcanite::TransformComponent>(e.GetHandle());
				tr.Translation = { -1.26f + x * 0.36f, -0.84f + y * 0.24f, 0.0f };
				tr.Scale = { 0.18f, 0.18f, 1.0f };

				const float hue = (x + y) / 14.0f;
				const glm::vec3 rgb = HsvToRgb(hue, 0.85f, 1.0f);
				scene.GetRegistry().emplace<Vulcanite::SpriteRendererComponent>(
					e.GetHandle(), glm::vec4{ rgb.r, rgb.g, rgb.b, 1.0f });
			}
		}

		// ===== 主相机:只有 Transform + CameraComponent(没有 Sprite → 不是场景图形,不参加 GPU 拾取) =====
		// 编辑器 ViewPort 中会用线框画出它的正交相机的可观察 XY 平面范围。
		auto camEntity = scene.CreateEntity("Main Camera");
		auto& camera = camEntity.AddComponent<Vulcanite::CameraComponent>();
		camera.OrthographicSize = 1.0f;   // 可见高度 2.0 世界单位;宽度 = 2*size*aspect(当前 ViewPort)
		camera.Primary = true;
	}
}

class VulcanInutApp :public Vulcanite::Application {
public:
	VulcanInutApp(const Vulcanite::ApplicationSpecification& spec)
		:Application(spec) {
		// 场景数据由 SceneManager 拥有。启动时优先加载上次保存的默认场景文件;
		// 首次运行(文件不存在)或加载失败时,回退到空的 Default 场景(给它同样的默认保存路径)。
		std::error_code fsError;
		Vulcanite::Scene* scene = nullptr;
		if (std::filesystem::exists(kDefaultScenePath, fsError) && !fsError) {
			scene = m_SceneManager.LoadScene(kDefaultScenePath);
		}
		if (scene == nullptr) {
			Vulcanite::Scene& created = m_SceneManager.CreateScene("Default");
			created.SetFilePath(kDefaultScenePath);
			//PopulateDemoScene(created);
		}
		if (Vulcanite::Scene* startupScene = m_SceneManager.GetActiveScene()) {
			ResetSceneHistory(*startupScene);
		}

		// ===== 集中管理所有编辑器窗口:所有权在这里,EditorLayer 只按顺序调用 DrawWindowList() =====
		// 顺序 = 每帧绘制顺序;每个窗口自己负责 ImGui::Begin/End 与内容。
		// Viewport 的 .vucs 文件拖放:鼠标释放时回调 App → 反序列化并替换当前场景
		m_Windows.push_back(std::make_unique<ViewPortWindow>(m_SceneManager,
			[this](const std::string& path) { LoadSceneFromFile(path); }));

		// CreateNodeWindow:默认关闭,点 Hierarchy 的 + 时打开;
		// ShowInWindowMenu() 为 false → 不会出现在「窗口」菜单里。
		// 先建对象拿裸指针交给 HierarchyWindow(它不拥有),最后再 push 到列表末尾 → 显示在最上层。
		auto createNodeWindow = std::make_unique<CreateNodeWindow>(m_SceneManager, m_NodeLibrary);
		CreateNodeWindow* createNodeWindowPtr = createNodeWindow.get();

		m_Windows.push_back(std::make_unique<HierarchyWindow>(m_SceneManager, m_NodeLibrary, *createNodeWindowPtr));
		m_Windows.push_back(std::make_unique<InspectorWindow>(m_SceneManager, m_NodeLibrary));
		m_Windows.push_back(std::make_unique<FileManagerWindow>("",
			[this](const std::string& directory, const std::string& name, std::string& outPath, std::string& error) {
				return CreateProjectScene(directory, name, outPath, error);
			},
			[this](const std::string& path) { return LoadSceneFromFile(path); },
			[this](const std::string& path, std::string& error) { return DeleteProjectScene(path, error); }));
		m_Windows.push_back(std::move(createNodeWindow));

		// 文件菜单只保留「保存场景」;场景标签栏负责切换/关闭打开的多个场景;
		// 撤销/重做历史由 App 按场景 UUID 分别持有。
		PushLayer(new EditorLayer(m_Windows, m_SceneManager,
			[this]() { SaveActiveScene(); },
			[this](Vulcanite::UUID id) { return SaveSceneByUuid(id); },
			[this](Vulcanite::UUID id) { CloseSceneByUuid(id); },
			EditorHistoryActions{
				[this]() { return UndoActiveScene(); },
				[this]() { return RedoActiveScene(); },
				[this]() { return CanUndoActiveScene(); },
				[this]() { return CanRedoActiveScene(); },
				[this](bool uiBusy) { TickSceneHistories(uiBusy); },
			}));
		// RenderLayer 只持 Manager 指针,每帧用 GetActiveScene() 取当前场景(以后切换场景自动生效)
		PushLayer(new RenderLayer(m_SceneManager));
	}

private:
	// ===== 每场景独立的撤销/重做历史 =====
	SceneHistory& EnsureSceneHistory(Vulcanite::Scene& scene) {
		const std::string key = scene.GetUUID().ToString();
		SceneHistory& history = m_SceneHistories[key];
		if (!history.IsInitialized()) {
			Vulcanite::SceneSerializer serializer(scene);
			history.Reset(serializer.SerializeToString(), scene.GetEditRevision());
		}
		return history;
	}

	void ResetSceneHistory(Vulcanite::Scene& scene) {
		Vulcanite::SceneSerializer serializer(scene);
		SceneHistory& history = m_SceneHistories[scene.GetUUID().ToString()];
		history.Reset(serializer.SerializeToString(), scene.GetEditRevision());
	}

	void EraseSceneHistory(Vulcanite::UUID sceneId) {
		m_SceneHistories.erase(sceneId.ToString());
	}

	void SyncSceneDirty(Vulcanite::Scene& scene, const SceneHistory& history) {
		// 只改脏标记,不递增编辑版本号(内容本身没有变化)。
		scene.SetDirtyFlag(history.IsDirty());
	}

	// 把场景当前内容提交为一个历史快照;内容未变(或版本号已观察过)时不做任何事。
	bool CommitSceneHistory(Vulcanite::Scene& scene, SceneHistory& history) {
		const uint64_t revision = scene.GetEditRevision();
		if (history.GetObservedRevision() == revision) {
			return false;
		}
		const std::string snapshot = Vulcanite::SceneSerializer(scene).SerializeToString();
		const bool committed = history.Commit(snapshot, revision);
		SyncSceneDirty(scene, history);
		return committed;
	}

	// 每帧 UI 绘制结束后由 EditorLayer 调用。
	void TickSceneHistories(bool uiBusy) {
		if (uiBusy) {
			return;   // 拖动/输入中:等交互结束,把整个过程合并为一步撤销
		}
		// 检查所有已打开场景,而不只是 active:
		// 刚切换标签时,旧场景可能还有一次刚结束、尚未入库的修改。
		for (const auto& scenePtr : m_SceneManager.GetLoadedScenes()) {
			Vulcanite::Scene* scene = scenePtr.get();
			if (scene == nullptr) {
				continue;
			}
			SceneHistory& history = EnsureSceneHistory(*scene);
			CommitSceneHistory(*scene, history);
		}
	}

	bool CanUndoActiveScene() {
		Vulcanite::Scene* scene = m_SceneManager.GetActiveScene();
		return scene != nullptr && EnsureSceneHistory(*scene).CanUndo();
	}

	bool CanRedoActiveScene() {
		Vulcanite::Scene* scene = m_SceneManager.GetActiveScene();
		return scene != nullptr && EnsureSceneHistory(*scene).CanRedo();
	}

	bool UndoActiveScene() {
		return StepActiveSceneHistory(true);
	}

	bool RedoActiveScene() {
		return StepActiveSceneHistory(false);
	}

	bool StepActiveSceneHistory(bool undo) {
		Vulcanite::Scene* scene = m_SceneManager.GetActiveScene();
		if (scene == nullptr) {
			return false;
		}
		SceneHistory& history = EnsureSceneHistory(*scene);

		// 还有未入库的新编辑时先提交,否则一次撤销会跳过刚刚完成的修改。
		CommitSceneHistory(*scene, history);

		const std::string* snapshot = undo ? history.GetUndoSnapshot() : history.GetRedoSnapshot();
		if (snapshot == nullptr) {
			return false;
		}
		const std::string target = *snapshot;

		// 快照恢复会重建实体 handle:先按 UUID 记住当前选中实体,恢复后再找回。
		bool hadSelection = false;
		Vulcanite::UUID selectedId(0);
		{
			auto& registry = scene->GetRegistry();
			if (SelectedEntity != entt::null && registry.valid(SelectedEntity)
				&& registry.all_of<Vulcanite::IDComponent>(SelectedEntity)) {
				selectedId = registry.get<Vulcanite::IDComponent>(SelectedEntity).ID;
				hadSelection = true;
			}
		}

		Vulcanite::SceneSerializer serializer(*scene);
		if (!serializer.DeserializeFromString(target)) {
			VULCANITE_CORE_ERROR("Undo/Redo restore failed for scene: {0}", scene->GetName());
			return false;
		}

		SelectedEntity = entt::null;
		if (hadSelection) {
			auto& registry = scene->GetRegistry();
			auto view = registry.view<Vulcanite::IDComponent>();
			for (entt::entity entity : view) {
				if (view.get<Vulcanite::IDComponent>(entity).ID == selectedId) {
					SelectedEntity = entity;
					break;
				}
			}
		}

		if (undo) {
			history.StepBack();
		} else {
			history.StepForward();
		}
		history.ObserveRevision(scene->GetEditRevision());
		SyncSceneDirty(*scene, history);
		return true;
	}

	bool SaveSceneByUuid(Vulcanite::UUID sceneId) {
		Vulcanite::Scene* scene = m_SceneManager.GetScene(sceneId);
		if (scene == nullptr) {
			return false;
		}
		SceneHistory& history = EnsureSceneHistory(*scene);
		// 保存前先把当前内容入库(即使正在拖动):磁盘文件要对应一个可撤销的历史状态。
		CommitSceneHistory(*scene, history);
		if (scene->GetFilePath().empty()) {
			scene->SetFilePath(kDefaultScenePath);
		}
		// SaveScene 会创建缺少的父目录(assets/scenes),成功后把路径记录到 Scene 并 MarkSaved
		if (!m_SceneManager.SaveScene(*scene)) {
			return false;
		}
		// 保存不清空撤销栈,只把当前状态设为新的"未修改"基线。
		history.MarkSaved();
		SyncSceneDirty(*scene, history);
		return true;
	}

	void SaveActiveScene() {
		Vulcanite::Scene* scene = m_SceneManager.GetActiveScene();
		if (scene == nullptr) {
			VULCANITE_CORE_ERROR("Save scene failed: no active scene");
			return;
		}
		if (!SaveSceneByUuid(scene->GetUUID())) {
			VULCANITE_CORE_ERROR("Save scene failed: {0}", scene->GetFilePath());
		}
	}

	// 打开 .vucs 文件(拖放到 Viewport / 双击 FileManager / 右键打开)。
	// 已打开的路径不重复加载,只切换 active 标签;新路径会追加为新标签,不再关闭旧场景。
	bool LoadSceneFromFile(const std::string& path) {
		if (path.empty()) {
			return false;
		}

		for (const auto& scene : m_SceneManager.GetLoadedScenes()) {
			if (scene != nullptr && SameScenePath(scene->GetFilePath(), path)) {
				if (m_SceneManager.GetActiveScene() != scene.get()) {
					m_SceneManager.SetActiveScene(scene->GetUUID());
					SelectedEntity = entt::null;
				}
				return true;
			}
		}

		// LoadScene 在失败(文件损坏/不存在等)时返回 nullptr,且不会改动当前活动场景
		Vulcanite::Scene* loaded = m_SceneManager.LoadScene(path);
		if (loaded == nullptr) {
			VULCANITE_CORE_ERROR("Loading scene failed: {0}", path);
			return false;
		}
		ResetSceneHistory(*loaded);   // 新打开的场景从干净状态开始,不记录加载操作本身
		SelectedEntity = entt::null;   // 旧实体/旧场景的选中项不再有效
		return true;
	}

	// 关闭一个打开的场景标签。关闭 active 时切换到另一个已打开场景;没有其它场景则新建空的 Default。
	void CloseSceneByUuid(Vulcanite::UUID sceneId) {
		Vulcanite::Scene* scene = m_SceneManager.GetScene(sceneId);
		if (scene == nullptr) {
			return;
		}
		const bool wasActive = m_SceneManager.GetActiveScene() == scene;

		Vulcanite::Scene* fallback = nullptr;
		if (wasActive) {
			for (const auto& loaded : m_SceneManager.GetLoadedScenes()) {
				if (loaded != nullptr && loaded.get() != scene) {
					fallback = loaded.get();
					break;
				}
			}
		}

		m_SceneManager.CloseScene(sceneId);
		EraseSceneHistory(sceneId);

		if (wasActive) {
			SelectedEntity = entt::null;
			if (fallback != nullptr) {
				m_SceneManager.SetActiveScene(fallback->GetUUID());
			} else {
				Vulcanite::Scene& fresh = m_SceneManager.CreateScene("Default");
				fresh.SetFilePath(kDefaultScenePath);
				ResetSceneHistory(fresh);
			}
		}
	}

	// FileManager 右键「新建场景」:在指定文件夹下生成一个空的 .vucs 场景文件(不自动打开)。
	bool CreateProjectScene(const std::string& directory, const std::string& sceneName,
		std::string& outPath, std::string& error) {
		std::error_code ec;
		const std::filesystem::path dir(directory);
		if (directory.empty() || !std::filesystem::is_directory(dir, ec) || ec) {
			error = "目标文件夹不存在";
			return false;
		}

		const std::filesystem::path target = dir / (sceneName + ".vucs");
		if (std::filesystem::exists(target, ec) && !ec) {
			error = "同名场景文件已存在: " + sceneName + ".vucs";
			return false;
		}

		Vulcanite::Scene scene(sceneName);
		Vulcanite::SceneSerializer serializer(scene);
		const std::string targetPath = target.string();
		if (!serializer.Serialize(targetPath)) {
			error = "写入场景文件失败";
			return false;
		}

		outPath = targetPath;
		VULCANITE_CORE_INFO("Scene created: {0}", targetPath);
		return true;
	}

	// FileManager 右键「删除场景」:删除磁盘文件;若已作为标签打开则先关闭。
	// 已打开且 dirty 的场景不直接删除,避免悄悄丢未保存修改。
	bool DeleteProjectScene(const std::string& path, std::string& error) {
		Vulcanite::Scene* loaded = nullptr;
		for (const auto& scene : m_SceneManager.GetLoadedScenes()) {
			if (scene != nullptr && SameScenePath(scene->GetFilePath(), path)) {
				loaded = scene.get();
				break;
			}
		}
		if (loaded != nullptr && loaded->IsDirty()) {
			error = "该场景有未保存修改,请先在标签页中保存或关闭后再删除";
			return false;
		}

		std::error_code ec;
		const bool removed = std::filesystem::remove(std::filesystem::path(path), ec);
		if (ec) {
			error = "删除场景文件失败: " + ec.message();
			return false;
		}
		if (!removed) {
			error = "场景文件不存在";
			return false;
		}

		if (loaded != nullptr) {
			CloseSceneByUuid(loaded->GetUUID());
		}
		VULCANITE_CORE_INFO("Scene deleted: {0}", path);
		return true;
	}

	Vulcanite::SceneManager m_SceneManager;
	std::unordered_map<std::string, SceneHistory> m_SceneHistories;   // key = Scene UUID 字符串,每场景独立
	NodeLibrary m_NodeLibrary;    // 节点类型登记表(每种类型一个 Node 原型;图标纹理随原型加载)
	EditorWindowList m_Windows;   // App 集中拥有:ViewPort / Hierarchy / Inspector ...
};

Vulcanite::Application* Vulcanite::CreateApplication(ApplicationCommandLineArgs args) {
	ApplicationSpecification spec;
	spec.Name = "Vulcanite Engine";
	spec.CommandLineArgs = args;

	return new VulcanInutApp(spec);
}
