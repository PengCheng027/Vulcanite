#pragma once

#include "Window/EditorWindow.h"

namespace Vulcanite {
	class SceneManager;
}

class ViewPortWindow : public EditorWindow {
public:
	explicit ViewPortWindow(Vulcanite::SceneManager& scenes,
		const std::string& name = "ViewPort", uint32_t width = 300, uint32_t height = 500);
	virtual ~ViewPortWindow();

	void DrawWindowList() override;

private:
	Vulcanite::SceneManager* m_Scenes = nullptr;
};
