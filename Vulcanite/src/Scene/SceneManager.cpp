#include <algorithm>
#include <filesystem>
#include <system_error>

#include "Core/PathUtils.h"
#include "Core/VulLog.h"
#include "Scene/SceneManager.h"
#include "Scene/SceneSerializer.h"

namespace Vulcanite {
	Scene& SceneManager::CreateScene(const std::string& name) {
		// 直接在 vector 里构造 unique_ptr:unique_ptr 不可拷贝,不能先建局部变量再 emplace_back(会尝试拷贝)
		m_Scenes.emplace_back(CreateScope<Scene>(name));
		Scene& scene = *m_Scenes.back();
		m_ActiveScene = scene.GetUUID();
		return scene;
	}

	Scene* SceneManager::GetScene(UUID sceneId) {
		auto itScene = std::find_if(m_Scenes.begin(), m_Scenes.end(), [sceneId](const Scope<Scene>& comScen) {
			return 	comScen->GetUUID() == sceneId;
		});

		if (itScene == m_Scenes.end()) {
			return nullptr;
		}

		return itScene->get();
	}

	Scene* SceneManager::GetActiveScene() {
		return GetScene(m_ActiveScene);
	}

	void SceneManager::SetActiveScene(UUID sceneId) {
		if (GetScene(sceneId) != nullptr) {
			m_ActiveScene = sceneId;
		}
	}

	Scene* SceneManager::LoadScene(const std::string& path) {
		if (path.empty()) {
			VULCANITE_CORE_ERROR("SceneManager::LoadScene: empty path");
			return nullptr;
		}

		// 还没有存档是首次运行的正常情况:只警告并返回 nullptr,不进入 Deserialize 刷 ERROR。
		std::error_code existsError;
		if (!std::filesystem::exists(Vulcanite::PathFromUtf8(path), existsError) || existsError) {
			VULCANITE_CORE_WARN("SceneManager::LoadScene: scene file does not exist: {0}", path);
			return nullptr;
		}

		// 先在临时 Scene 上反序列化;失败时它会被自动销毁,当前活动场景完全不受影响。
		Scope<Scene> scene = CreateScope<Scene>();
		SceneSerializer serializer(*scene);
		if (!serializer.Deserialize(path)) {
			VULCANITE_CORE_ERROR("SceneManager::LoadScene failed: {0}", path);
			return nullptr;
		}

		scene->SetFilePath(path);
		m_Scenes.emplace_back(std::move(scene));
		Scene* loaded = m_Scenes.back().get();
		m_ActiveScene = loaded->GetUUID();
		VULCANITE_CORE_INFO("Scene loaded: {0}", path);
		return loaded;
	}

	bool SceneManager::SaveScene(Scene& scene, const std::string& path) {
		// path 为空时写回场景自己的文件路径(Load 后或上次 Save 后记录在 Scene 上)
		const std::string targetPath = path.empty() ? scene.GetFilePath() : path;
		if (targetPath.empty()) {
			VULCANITE_CORE_ERROR("SceneManager::SaveScene: scene has no file path");
			return false;
		}

		// 首次保存到 assets/scenes/... 时目录可能还不存在
		const std::filesystem::path fsPath = Vulcanite::PathFromUtf8(targetPath);
		if (fsPath.has_parent_path()) {
			std::error_code ec;
			std::filesystem::create_directories(fsPath.parent_path(), ec);
			if (ec) {
				VULCANITE_CORE_ERROR("SceneManager::SaveScene: cannot create directory for '{0}': {1}",
					targetPath, ec.message());
				return false;
			}
		}

		SceneSerializer serializer(scene);
		if (!serializer.Serialize(targetPath)) {
			return false;
		}

		scene.SetFilePath(targetPath);
		scene.MarkSaved();
		VULCANITE_CORE_INFO("Scene saved: {0}", targetPath);
		return true;
	}

	void SceneManager::CloseScene(UUID sceneId) {
		for (auto itScene = m_Scenes.begin(); itScene != m_Scenes.end(); ++itScene) {
			if ((*itScene)->GetUUID() == sceneId) {
				if (m_ActiveScene == sceneId) {
					m_ActiveScene = UUID(0);
				}
				m_Scenes.erase(itScene);
				return;
			}
		}
	}
}
