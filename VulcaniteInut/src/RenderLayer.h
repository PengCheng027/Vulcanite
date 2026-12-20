#pragma once

#include "Core/Layer.h"

#include "Scene/Scene.h"

#include "Renderer/OrthographicCameraController.h"
#include "Renderer/Pipeline.h"

class RenderLayer : public Vulcanite::Layer {
public:
	explicit RenderLayer(Vulcanite::Scene& scene, const std::string& layerName = "RenderLayer");
	virtual ~RenderLayer();
	void OnAttach() override;
	void OnDetach() override;
	void OnUpdate(Vulcanite::Timestep ts) override;
	void OnEvent(Vulcanite::Event& event) override;
private:
	Vulcanite::OrthographicCameraController m_CameraController;

	// 网格背景管线:全屏四边形 + 片元着色器按世界坐标程序化绘制网格(缩放时密度自适应)
	Vulcanite::Ref<Vulcanite::Pipeline> m_GridPipeline;
	Vulcanite::Scene* m_Scene = nullptr;
};