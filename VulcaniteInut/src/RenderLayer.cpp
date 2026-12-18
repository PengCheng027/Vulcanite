#include <glm/gtc/matrix_transform.hpp>

#include "Renderer/Renderer2D.h"
#include "Renderer/GraphicsContext.h"

#include "Application.h"

#include "EditorLayer.h"
#include "RenderLayer.h"

namespace {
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
}

RenderLayer::RenderLayer(const std::string& layerName)
	:Layer(layerName) {

}

RenderLayer::~RenderLayer() {

}

void RenderLayer::OnAttach() {

}

void RenderLayer::OnDetach() {

}

void RenderLayer::OnUpdate(Vulcanite::Timestep ts) {
	using namespace Vulcanite;
	m_CameraController.OnResize(ViewPortWidth, ViewPortHeight);

	Renderer2D::BeginSence(m_CameraController.GetCamera().GetViewProjectionMatrix());

	// 演示场景:8×8 彩虹方块网格(用来验证离屏渲染 + ViewPort 显示)
	const glm::mat4 transform = glm::scale(glm::mat4(1.0f), glm::vec3(0.18f));
	for (int x = 0; x < 8; ++x) {
		for (int y = 0; y < 8; ++y) {
			const float fx = -1.26f + x * 0.36f;
			const float fy = -0.84f + y * 0.24f;

			const float hue = (x + y) / 14.0f;
			const glm::vec3 rgb = HsvToRgb(hue, 0.85f, 1.0f);

			Renderer2D::DrawQuad({ fx, fy, 0.0f }, { rgb.r, rgb.g, rgb.b, 1.0f }, transform);
		}
	}

	Renderer2D::EndSence();
}

void RenderLayer::OnEvent(Vulcanite::Event& event) {
	if (ViewPortHovered) {
		m_CameraController.OnEvent(event);
	}
}