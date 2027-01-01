#include <glm/gtc/matrix_transform.hpp>

#include "Renderer/Renderer2D.h"
#include "Renderer/GraphicsContext.h"

#include "Scene/Components.h"
#include "Scene/Entity.h"
#include "Scene/AnimationPlayer.h"

#include "Application.h"

#include "EditorLayer.h"
#include "RenderLayer.h"

// HSV → RGB 与演示实体的创建已移到 VulcanInutApp.cpp(场景内容归 Scene/App 管,RenderLayer 只负责画)

RenderLayer::RenderLayer(Vulcanite::SceneManager& scenes, const std::string& layerName)
	:Layer(layerName), m_Scenes(&scenes) {
}

RenderLayer::~RenderLayer() {

}

namespace {
	// 同一路径可能同时被 Linear 与 Nearest 两种采样方式使用;缓存 key 必须带上过滤模式。
	std::string MakeTextureMaterialKey(const std::string& texturePath, Vulcanite::TextureFilterMode filterMode) {
		std::string key;
		key.reserve(texturePath.size() + 2);
		key.push_back(filterMode == Vulcanite::TextureFilterMode::Nearest ? 'N' : 'L');
		key += texturePath;
		return key;
	}
}

Vulcanite::Ref<Vulcanite::Material> RenderLayer::GetTextureMaterial(const std::string& texturePath,
	Vulcanite::TextureFilterMode filterMode) {
	using namespace Vulcanite;
	const std::string cacheKey = MakeTextureMaterialKey(texturePath, filterMode);
	auto existing = m_TextureMaterials.find(cacheKey);
	if (existing != m_TextureMaterials.end()) {
		return existing->second;
	}

	Ref<Material> material = nullptr;
	if (m_TexturePipeline != nullptr) {
		Ref<Texture2D> texture = Texture2D::Create(texturePath, filterMode);
		if (texture != nullptr && texture->IsLoaded()) {
			material = Material::Create(std::string("SpriteTexture: ") + texturePath
				+ (filterMode == TextureFilterMode::Nearest ? " [Nearest]" : " [Linear]"));
			material->SetTexture(0, texture);
		}
	}
	// 加载失败也写入缓存(nullptr):避免文件不存在时每帧重复解码、刷错误日志。
	m_TextureMaterials.emplace(cacheKey, material);
	return material;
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

	// ===== 选中高亮专用管线:片元输出 alpha=0.35,开启 alpha 混合与后面的场景颜色混合 =====
	// 顶点布局与 Renderer2D::Vertex 一致(28 字节 stride),颜色来自顶点色。
	PipelineSpe selectionSpec;
	selectionSpec.VertexShaderPath   = "assets/spir_v/shader_selection.vert.spv";
	selectionSpec.FragmentShaderPath = "assets/spir_v/shader_selection.frag.spv";
	selectionSpec.Layout = BufferLayout{
		VertexAttribute(ShaderDataType::Float2, "m_Pos"),
		VertexAttribute(ShaderDataType::Float3, "m_Color"),
		VertexAttribute(ShaderDataType::Float2, "m_UV"),
	};
	selectionSpec.SampleCount = 1;
	selectionSpec.Blend = BlendMode::Alpha;   // src*a + dst*(1-a)

	m_SelectionPipeline = Pipeline::CreatePipeline(selectionSpec);

	// ===== 精灵纹理管线:默认四边形布局 + set 1 纹理采样 =====
	// 开启 Alpha 混合,PNG 的透明区域才能和后面的网格/场景正确合成。
	PipelineSpe textureSpec;
	textureSpec.VertexShaderPath   = "assets/spir_v/shader_texture.vert.spv";
	textureSpec.FragmentShaderPath = "assets/spir_v/shader_texture.frag.spv";
	textureSpec.Layout = BufferLayout{
		VertexAttribute(ShaderDataType::Float2, "m_Pos"),
		VertexAttribute(ShaderDataType::Float3, "m_Color"),
		VertexAttribute(ShaderDataType::Float2, "m_UV"),
	};
	textureSpec.Bindings = PipelineSpe::TexturedBindings();
	textureSpec.Blend = BlendMode::Alpha;
	textureSpec.SampleCount = 1;
	m_TexturePipeline = Pipeline::CreatePipeline(textureSpec);
}

void RenderLayer::OnDetach() {
	// 纹理材质持有描述符集:释放前等 GPU 完成上一帧,避免 vkFreeDescriptorSets 校验警告。
	if (Vulcanite::GraphicsContext* context = Vulcanite::Application::Get().GetWindow().GetGraphicsContext()) {
		context->WaitIdle();
	}
	m_TextureMaterials.clear();
	m_TexturePipeline = nullptr;
	m_SelectionPipeline = nullptr;
	m_GridPipeline = nullptr;
}

void RenderLayer::OnUpdate(Vulcanite::Timestep ts) {
	using namespace Vulcanite;
	m_CameraController.OnResize(ViewPortWidth, ViewPortHeight);
	ViewPortViewMatrix = m_CameraController.GetCamera().GetViewMatrix();
	ViewPortProjectionMatrix = m_CameraController.GetCamera().GetProjectionMatrix();

	const float zoom = m_CameraController.GetZoomLevel();
	const glm::vec3 camPos = m_CameraController.GetCamera().GetPosition();
	const float halfW = ViewPortWidth  / (2.0f * zoom);
	const float halfH = ViewPortHeight / (2.0f * zoom);

	Renderer2D::BeginSence(m_CameraController.GetCamera().GetViewProjectionMatrix());
	const Ref<Pipeline> defaultQuadPipeline = Renderer2D::GetQuadPipeline();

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

	// 演示场景:8×8 彩虹方块网格(实体由 VulcanInutApp 在创建 Scene 时生成)
	// 每帧向 SceneManager 要当前活动场景;绘制顺序来自 Scene::BuildRenderQueue()
	// (与 GPU 拾取构建 PickBatch 共用同一份顺序:可见 + 按 SortingLayer/OrderInLayer 从底到顶)
	Scene* scene = m_Scenes->GetActiveScene();
	if (scene != nullptr) {
		auto& registry = scene->GetRegistry();

		// 先推进当前场景里的精灵表动画(只改运行时 PlaybackTime/Playing,不标脏、不写回 UV)。
		auto animationView = registry.view<AnimationPlayerComponent>();
		for (entt::entity handle : animationView) {
			Animation::Update(animationView.get<AnimationPlayerComponent>(handle), ts.GetSeconds());
		}

		for (entt::entity handle : scene->BuildRenderQueue()) {
			Entity entity(handle, scene);
			auto& transform = entity.GetComponent<TransformComponent>();
			auto& sprite = entity.GetComponent<SpriteRendererComponent>();

			// 有有效纹理时走纹理管线(纹理按原色显示);否则回退到 SpriteRenderer 的纯色方块。
			const auto* texture = registry.try_get<Texture2DComponent>(handle);
			const auto* animation = registry.try_get<AnimationPlayerComponent>(handle);

			// 解析本帧实际使用的纹理与 UV:
			//  - 普通 Sprite2D:Texture 2D 组件自带的纹理/UV;
			//  - AnimationPlayer 网格模式:节点纹理 + 当前格子的 UV;
			//  - AnimationPlayer 自定义帧序列:当前帧的纹理(空则回退节点纹理)+ 该帧 UV。
			std::string drawTexturePath = texture != nullptr ? texture->TextureFilePath : std::string();
			TextureFilterMode drawFilterMode = texture != nullptr ? texture->FilterMode : TextureFilterMode::Linear;
			glm::vec2 uvMin = texture != nullptr ? texture->UVMin : glm::vec2(0.0f, 0.0f);
			glm::vec2 uvMax = texture != nullptr ? texture->UVMax : glm::vec2(1.0f, 1.0f);
			if (animation != nullptr) {
				if (const AnimationFrame* frame = Animation::CurrentFrame(*animation)) {
					if (!frame->TexturePath.empty()) {
						drawTexturePath = frame->TexturePath;
					}
				}
				Animation::GetCurrentUV(*animation, uvMin, uvMax);
			}
			Ref<Material> textureMaterial = nullptr;
			if (m_TexturePipeline != nullptr && !drawTexturePath.empty()) {
				textureMaterial = GetTextureMaterial(drawTexturePath, drawFilterMode);
			}

			if (textureMaterial != nullptr) {
				Renderer2D::SetQuadPipeline(m_TexturePipeline);
				Renderer2D::SetQuadMaterial(textureMaterial);
				Renderer2D::DrawQuadTexture({ 0.0f, 0.0f, 0.0f }, transform.GetTransform(),
					uvMin, uvMax);
			} else {
				// 切回默认纯色管线前先把材质清掉,否则命令会带着材质进入没有 set 1 的管线。
				Renderer2D::SetQuadMaterial(nullptr);
				Renderer2D::SetQuadPipeline(defaultQuadPipeline);
				Renderer2D::DrawQuad(transform.GetTransform(), sprite.GetColor());
			}
		}

		// 后面还有选中高亮、相机线框和可能切换的网格管线,统一恢复到无材质默认四边形状态。
		Renderer2D::SetQuadMaterial(nullptr);
		Renderer2D::SetQuadPipeline(defaultQuadPipeline);

		// ===== 选中高亮:用和选中实体完全相同的 Transform 再画一个浅蓝色 Quad 覆盖它 =====
		// 位置/旋转/缩放都来自同一个 TransformComponent::GetTransform() → 大小完全一致。
		// 画在所有场景实体之后,所以在最上层(后面有中键平移对焦框时仍会叠在它上面)。
		if (SelectedEntity != entt::null && scene->GetRegistry().valid(SelectedEntity)) {
			if (registry.all_of<TransformComponent, SpriteRendererComponent>(SelectedEntity)) {
				const auto& selTransform = registry.get<TransformComponent>(SelectedEntity);
				const auto& selSprite = registry.get<SpriteRendererComponent>(SelectedEntity);
				if (selSprite.Visible && m_SelectionPipeline != nullptr) {
					// 开启 BlendMode::Alpha 与后面已画好的场景颜色混合 → 不会完全盖住原方块。
					// 用 DrawQuadTexture 传入 UV 0..1:selection 片元着色器靠局部 UV 计算边框位置。
					// (颜色是线性值,写到 sRGB 附件显示出来是淡蓝/亮金黄)
					Ref<Pipeline> scenePipeline = Renderer2D::GetQuadPipeline();   // 默认管线(记住以便恢复)
					Renderer2D::SetQuadPipeline(m_SelectionPipeline);            // 先把场景实体按默认管线 flush
					Renderer2D::DrawQuadTexture(
						{ 0.0f, 0.0f, 0.0f },
						selTransform.GetTransform(),
						glm::vec2(0.0f, 0.0f), glm::vec2(1.0f, 1.0f),
						glm::vec4{ 0.50f, 0.78f, 1.0f, 1.0f });
					Renderer2D::SetQuadPipeline(scenePipeline);                  // 高亮按 selection 管线 flush,恢复默认
				}
			}
		}

		// ===== 游戏相机 Gizmo:在编辑器视角里框出它可观察的 XY 平面范围 =====
		// 正交相机在自身局部空间的可见范围:高 = 2*OrthographicSize,宽 = 高*aspect。
		// 用相机实体的世界姿态(平移*旋转,忽略 Scale)把四角变换到世界坐标,再用线框画出来。
		// LineBatch 会在 EndSence 时(所有四边形之后)绘制 → 线框压在场景图形之上、始终可见。
		const float aspect = (ViewPortHeight > 0.0f) ? (ViewPortWidth / ViewPortHeight) : 1.0f;
		auto cameraView = scene->GetRegistry().view<CameraComponent, TransformComponent>();
		for (entt::entity camEntity : cameraView) {
			const auto& cam = cameraView.get<CameraComponent>(camEntity);
			const auto& camTransform = cameraView.get<TransformComponent>(camEntity);

			const float halfH = cam.OrthographicSize;
			const float halfW = halfH * aspect;

			const glm::mat4 camWorld =
				glm::translate(glm::mat4(1.0f), camTransform.Translation) *
				glm::toMat4(glm::quat(camTransform.Rotation));

			const glm::vec4 localCorners[4] = {
				{ -halfW, -halfH, 0.0f, 1.0f },
				{  halfW, -halfH, 0.0f, 1.0f },
				{  halfW,  halfH, 0.0f, 1.0f },
				{ -halfW,  halfH, 0.0f, 1.0f },
			};
			glm::vec3 corners[4];
			for (int i = 0; i < 4; ++i) {
				const glm::vec4 world = camWorld * localCorners[i];
				corners[i] = { world.x, world.y, 0.0f };
			}

			// 亮青绿色线框,2 逻辑像素宽(世界线宽 = 像素数 / 编辑器 zoom → 不随缩放变粗变细)
			Renderer2D::DrawPolyline(corners, 4, 2.0f / zoom,
				glm::vec4{ 0.30f, 0.95f, 0.78f, 1.0f }, true);
		}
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
