#include <cmath>

#include "EditorLayer.h"
#include "RenderLayer.h"

#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/SceneManager.h"
#include "Core/EntryPoint.h"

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
	}
}

class VulcanInutApp :public Vulcanite::Application {
public:
	VulcanInutApp(const Vulcanite::ApplicationSpecification& spec)
		:Application(spec) {
		// 场景数据由 SceneManager 拥有;在 Layer 显示之前创建好默认场景
		Vulcanite::Scene& scene = m_SceneManager.CreateScene("Default");
		PopulateDemoScene(scene);

		PushLayer(new EditorLayer(m_SceneManager));
		// RenderLayer 只持 Manager 指针,每帧用 GetActiveScene() 取当前场景(以后切换场景自动生效)
		PushLayer(new RenderLayer(m_SceneManager));
	}
private:
	Vulcanite::SceneManager m_SceneManager;
};

Vulcanite::Application* Vulcanite::CreateApplication(ApplicationCommandLineArgs args) {
	ApplicationSpecification spec;
	spec.Name = "Vulcanite Engine";
	spec.CommandLineArgs = args;

	return new VulcanInutApp(spec);
}
