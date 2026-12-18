#pragma once

#include "Core/Layer.h"

#include "Renderer/OrthographicCameraController.h"

class RenderLayer : public Vulcanite::Layer {
public:
	RenderLayer(const std::string& layerName = "RenderLayer");
	virtual ~RenderLayer();
	void OnAttach() override;
	void OnDetach() override;
	void OnUpdate(Vulcanite::Timestep ts) override;
	void OnEvent(Vulcanite::Event& event) override;
private:
	Vulcanite::OrthographicCameraController m_CameraController;
};