#include <imgui.h>

#include "EditorLayer.h"            // ViewPortWidth / ViewPortHeight
#include "Scene/Components.h"

#include "Node/Camera2DNode.h"

Camera2DNode::Camera2DNode()
	: Node(Vulcanite::NodeType::Camera2D,
		"相机 (Camera)",
		"相机:2D 正交相机。\n添加 CameraComponent,在 ViewPort 中会画出它可观察的范围线框。",
		"assets/textures/icons/node_camera.png") {
}

Camera2DNode::~Camera2DNode() {

}

Vulcanite::Entity Camera2DNode::AddNode(Vulcanite::Scene& scene) const {
	// 场景里还没有主相机时,新建的相机才设为 Primary
	const bool hasPrimary = scene.GetPrimaryCameraEntity() != entt::null;
	Vulcanite::Entity entity = scene.CreateEntity(MakeUniqueEntityName(scene, "Camera"));
	entity.AddComponent<Vulcanite::NodeComponent>(Vulcanite::NodeType::Camera2D);
	auto& camera = entity.AddComponent<Vulcanite::CameraComponent>();
	camera.Primary = !hasPrimary;

	return entity;
}

bool Camera2DNode::DrawInspectors(Vulcanite::Scene& scene, Vulcanite::Entity entity) const {
	if (!entity.IsValid()) {
		return false;
	}

	// 公共属性:Name / UUID / Transform
	bool changed = Node::DrawInspectors(scene, entity);

	// CameraComponent 可能被单独移除 —— 存在才绘制相机控件
	auto& registry = scene.GetRegistry();
	const entt::entity handle = entity.GetHandle();
	if (registry.all_of<Vulcanite::CameraComponent>(handle)) {
		auto& camera = registry.get<Vulcanite::CameraComponent>(handle);
		ImGui::SeparatorText("Camera");
		ImGui::Text("Projection: Orthographic");
		changed |= ImGui::DragFloat("Orthographic Size", &camera.OrthographicSize, 0.02f, 0.05f, 100.0f);
		changed |= ImGui::Checkbox("Primary", &camera.Primary);

		// 当前 ViewPort 宽高比下,相机可观察的 XY 平面范围(宽 x 高,世界单位)
		const float aspect = (ViewPortHeight > 0.0f) ? (ViewPortWidth / ViewPortHeight) : 1.0f;
		ImGui::Text("Visible XY: %.2f x %.2f", 2.0f * camera.OrthographicSize * aspect, 2.0f * camera.OrthographicSize);
	}
	return changed;
}
