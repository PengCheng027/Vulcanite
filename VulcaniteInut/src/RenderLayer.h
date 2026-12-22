#pragma once

#include "Core/Layer.h"

#include "Scene/SceneManager.h"

#include "Renderer/OrthographicCameraController.h"
#include "Renderer/Pipeline.h"

class RenderLayer : public Vulcanite::Layer {
public:
	explicit RenderLayer(Vulcanite::SceneManager& scenes, const std::string& layerName = "RenderLayer");
	virtual ~RenderLayer();
	void OnAttach() override;
	void OnDetach() override;
	void OnUpdate(Vulcanite::Timestep ts) override;
	void OnEvent(Vulcanite::Event& event) override;
private:
	Vulcanite::OrthographicCameraController m_CameraController;

	// 网格背景管线:全屏四边形 + 片元着色器按世界坐标程序化绘制网格(缩放时密度自适应)
	Vulcanite::Ref<Vulcanite::Pipeline> m_GridPipeline;

	// 选中高亮专用管线:shader_selection 输出 alpha=0.35,开 BlendMode::Alpha,与后面的场景混合
	Vulcanite::Ref<Vulcanite::Pipeline> m_SelectionPipeline;
	Vulcanite::SceneManager* m_Scenes = nullptr;
};