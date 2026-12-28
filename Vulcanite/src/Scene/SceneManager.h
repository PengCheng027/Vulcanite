#pragma once

#include <vector>
#include <string>

#include "Scene/Scene.h"

#include "Core/UUID.h"
#include "Core/Base.h"

namespace Vulcanite {
	class SceneManager {
	public:
		Scene& CreateScene(const std::string& name = "Untitled");
		Scene* GetScene(UUID sceneId);
		Scene* GetActiveScene();
		void SetActiveScene(UUID sceneId);

		// 当前已加载(打开)的全部场景,供编辑器场景标签栏枚举。
		const std::vector<Scope<Scene>>& GetLoadedScenes() const { return m_Scenes; }

		Scene* LoadScene(const std::string& path);
		bool SaveScene(Scene& scene, const std::string& path = "");
		void CloseScene(UUID sceneId);
	private:
		std::vector<Scope<Scene>> m_Scenes;
		UUID m_ActiveScene;
	};

}