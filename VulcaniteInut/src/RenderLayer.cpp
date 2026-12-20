#include <glm/gtc/matrix_transform.hpp>

#include "Renderer/Renderer2D.h"
#include "Renderer/GraphicsContext.h"

#include "Scene/Components.h"
#include "Scene/Entity.h"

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

RenderLayer::RenderLayer(Vulcanite::Scene& scene, const std::string& layerName)
	:Layer(layerName) {
	m_Scene = &scene;
}

RenderLayer::~RenderLayer() {

}

void RenderLayer::OnAttach() {
	using namespace Vulcanite;

	// 网格背景管线:顶点布局必须与 Renderer2D 的 Vertex 一致(28 字节 stride),
	// 片元着色器只使用世界坐标与顶点色,不需要材质 set。
	PipelineSpe gridSpec;
	gridSpec.VertexShaderPath   = "assets/spir_v/shader_grid.vert.spv";
	gridSpec.FragmentShaderPath = "assets/spir_v/shader_grid.frag.spv";
	gridSpec.Layout = BufferLayout{
		VertexAttribute(ShaderDataType::Float2, "m_Pos"),
		VertexAttribute(ShaderDataType::Float3, "m_Color"),
		VertexAttribute(ShaderDataType::Float2, "m_UV"),
	};
	gridSpec.SampleCount = 1;
	// 同一管线也负责画对焦框:对焦框用 alpha 叠加在场景之上,所以开启 alpha 混合。
	// 网格背景自身输出 alpha=1,混合后结果与之前相同。
	gridSpec.Blend = BlendMode::Alpha;

	m_GridPipeline = Pipeline::CreatePipeline(gridSpec);

	for (int x = 0; x < 8; ++x) {
		for (int y = 0; y < 8; ++y) {
			auto e = m_Scene->CreateEntity("Quad");
			auto& tr = m_Scene->GetRegistry().get<Vulcanite::TransformComponent>(e.GetHandle());
			tr.Translation = { -1.26f + x * 0.36f, -0.84f + y * 0.24f, 0.0f };
			tr.Scale = { 0.18f, 0.18f, 1.0f };

			const float hue = (x + y) / 14.0f;
			const glm::vec3 rgb = HsvToRgb(hue, 0.85f, 1.0f);
			m_Scene->GetRegistry().emplace<Vulcanite::SpriteRendererComponent>(
				e.GetHandle(), glm::vec4{ rgb.r, rgb.g, rgb.b, 1.0f });
		}
	}
}

void RenderLayer::OnDetach() {
	m_GridPipeline = nullptr;
}

void RenderLayer::OnUpdate(Vulcanite::Timestep ts) {
	using namespace Vulcanite;
	m_CameraController.OnResize(ViewPortWidth, ViewPortHeight);

	const float zoom = m_CameraController.GetZoomLevel();
	const glm::vec3 camPos = m_CameraController.GetCamera().GetPosition();
	const float halfW = ViewPortWidth  / (2.0f * zoom);
	const float halfH = ViewPortHeight / (2.0f * zoom);

	Renderer2D::BeginSence(m_CameraController.GetCamera().GetViewProjectionMatrix());

	// ===== 网格背景:1 个铺满可见区域的四边形,片元着色器按世界坐标画网格 =====
	// 网格间距在 shader 里根据屏幕导数自适应(缩放时密度保持适中),CPU 侧无需生成线条几何。
	if (m_GridPipeline != nullptr) {
		Ref<Pipeline> scenePipeline = Renderer2D::GetQuadPipeline();   // 记住默认管线
		Renderer2D::SetQuadPipeline(m_GridPipeline);

		Renderer2D::DrawQuad(
			{ camPos.x, camPos.y, 0.0f },
			{ 0.018f, 0.020f, 0.025f, 1.0f },                          // 背景色(线性值)
			glm::scale(glm::mat4(1.0f), glm::vec3(2.0f * halfW, 2.0f * halfH, 1.0f)));

		Renderer2D::SetQuadPipeline(scenePipeline);                    // 恢复默认管线,后面画场景物体
	}

	// 演示场景:8×8 彩虹方块网格(用来验证离屏渲染 + ViewPort 显示)
	auto& registry = m_Scene->GetRegistry();
	for (entt::entity handle : registry.view<entt::entity>()) {
		Entity entity(handle, m_Scene);
		auto& transform = entity.GetComponent<TransformComponent>();
		auto& spirte = entity.GetComponent<SpriteRendererComponent>();

		Renderer2D::DrawQuad(transform.GetTransform(), spirte.GetColor());
	}

	// ===== 对焦框:仅在中键拖拽平移期间绘制,指示相机中心 =====
	// 复用网格管线(shader_grid 的 UV.x∈[1,2] 模式),不新增第 3 条管线。
	// 框固定 120 逻辑像素大小(世界尺寸 = 120/zoom),不随缩放变大。
	if (m_CameraController.IsPanning() && m_GridPipeline != nullptr) {
		Renderer2D::SetQuadPipeline(m_GridPipeline);   // 把场景物体按默认管线 flush 出去

		const float frameSizeWorld = 120.0f / zoom;
		Renderer2D::DrawQuadTexture(
			{ camPos.x, camPos.y, 0.0f },              // 相机中心(即 ViewPort 屏幕中心)
			glm::scale(glm::mat4(1.0f), glm::vec3(frameSizeWorld, frameSizeWorld, 1.0f)),
			glm::vec2(1.0f, 0.0f), glm::vec2(2.0f, 1.0f));   // UV 1..2 → 着色器判定为对焦框
	}

	Renderer2D::EndSence();
}

void RenderLayer::OnEvent(Vulcanite::Event& event) {
	// 悬停在 ViewPort 上,或正在中键拖拽平移(拖拽期间鼠标可能移出 ViewPort)时,
	// 把事件交给相机控制器处理(缩放 / 平移)
	if (!ViewPortHovered && !m_CameraController.IsPanning()) {
		return;
	}

	const bool wasPanning = m_CameraController.IsPanning();
	m_CameraController.OnEvent(event);
	const bool isPanning = m_CameraController.IsPanning();

	if (!wasPanning && isPanning) {
		// 中键按下:记录光标位置并隐藏/锁定鼠标
		Vulcanite::Application::Get().GetWindow().SetCursorCaptured(true);
	}
	else if (wasPanning && !isPanning) {
		// 中键松开:恢复鼠标显示并回到按下时记录的位置
		Vulcanite::Application::Get().GetWindow().SetCursorCaptured(false);
	}
}