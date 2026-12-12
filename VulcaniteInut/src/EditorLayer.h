#pragma once

#include "Core/Layer.h"

class EditorLayer :public Vulcanite::Layer {
public:
	EditorLayer(const std::string& name = "EditorLayer");
	~EditorLayer();
	void OnAttach() override;
	void OnDetach() override;
	void OnUpdate(Vulcanite::Timestep ts) override;
	void OnEvent(Vulcanite::Event& event) override;
	void OnImGuiRender() override;
};