#include <imgui.h>

#include "Scene/Components.h"

#include "Node/Sprite2DNode.h"

Sprite2DNode::Sprite2DNode()
	: Node(Vulcanite::NodeType::Sprite2D,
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
	entity.AddComponent<Vulcanite::NodeComponent>(Vulcanite::NodeType::Sprite2D);
	return entity;
}

bool Sprite2DNode::DrawInspectors(Vulcanite::Scene& scene, Vulcanite::Entity entity) const {
	if (!entity.IsValid()) {
		return false;
	}

	// 公共属性:Name / UUID / Transform
	bool changed = Node::DrawInspectors(scene, entity);

	// SpriteRendererComponent 可能被单独移除 —— 存在才绘制 Sprite 控件
	auto& registry = scene.GetRegistry();
	const entt::entity handle = entity.GetHandle();
	if (registry.all_of<Vulcanite::SpriteRendererComponent>(handle)) {
		auto& sprite = registry.get<Vulcanite::SpriteRendererComponent>(handle);
		ImGui::SeparatorText("Sprite Renderer");
		changed |= ImGui::ColorEdit4("Color", &sprite.Color.x);
		changed |= ImGui::Checkbox("Visible", &sprite.Visible);
		changed |= ImGui::InputInt("Sorting Layer", &sprite.SortingLayer);
		changed |= ImGui::InputInt("Order In Layer", &sprite.OrderInLayer);
	}
	return changed;
}
