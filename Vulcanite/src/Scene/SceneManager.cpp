#include <algorithm>
#include "Scene/SceneManager.h"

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
		return nullptr;
	}

	bool SceneManager::SaveScene(Scene& scene, const std::string& path) {
		return false;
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