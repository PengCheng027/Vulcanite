#include <imgui.h>

#include "Scene/Components.h"

#include "Node/Sprite2DNode.h"

Sprite2DNode::Sprite2DNode()
	: Node(NodeType::Sprite2D,
		"精灵 (Sprite / Quad)",
		"精灵:2D 方块渲染。\n添加 SpriteRendererComponent,默认是位于原点的橙色方块。",
		"assets/textures/icons/node_sprite.png") {
}

Sprite2DNode::~Sprite2DNode() {

}

Vulcanite::Entity Sprite2DNode::AddNode(Vulcanite::Scene& scene) const {
	Vulcanite::Entity entity = scene.CreateEntity(MakeUniqueEntityName(scene, "Sprite"));

	auto& transform = entity.GetComponent<Vulcanite::TransformComponent>();
	transform.Translation = { 0.0f, 0.0f, 0.0f };
	transform.Scale = { 0.18f, 0.18f, 1.0f };
	entity.AddComponent<Vulcanite::SpriteRendererComponent>(
		glm::vec4{ 0.95f, 0.55f, 0.25f, 1.0f });
	entity.AddComponent<NodeComponent>(NodeType::Sprite2D);
	return entity;
}

void Sprite2DNode::DrawInspectors(Vulcanite::Scene& scene, Vulcanite::Entity entity) const {
	if (!entity.IsValid()) {
		return;
	}

	// 公共属性:Name / UUID / Transform
	Node::DrawInspectors(scene, entity);

	// SpriteRendererComponent 可能被单独移除 —— 存在才绘制 Sprite 控件
	auto& registry = scene.GetRegistry();
	const entt::entity handle = entity.GetHandle();
	if (registry.all_of<Vulcanite::SpriteRendererComponent>(handle)) {
		auto& sprite = registry.get<Vulcanite::SpriteRendererComponent>(handle);
		ImGui::SeparatorText("Sprite Renderer");
		ImGui::ColorEdit4("Color", &sprite.Color.x);
		ImGui::Checkbox("Visible", &sprite.Visible);
		ImGui::InputInt("Sorting Layer", &sprite.SortingLayer);
		ImGui::InputInt("Order In Layer", &sprite.OrderInLayer);
	}
}
