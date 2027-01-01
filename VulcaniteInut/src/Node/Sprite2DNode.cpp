#include "Scene/Components.h"

#include "Node/Sprite2DNode.h"
#include "Node/SpriteInspector.h"

Sprite2DNode::Sprite2DNode()
	: Node(Vulcanite::NodeType::Sprite2D,
		"精灵 (Sprite / Quad)",
		"精灵:2D 方块渲染。\n未设置纹理时显示纯色方块;可从 FileManager 把图片拖入 Inspector 的 Texture 2D 区域。",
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
	entity.AddComponent<Vulcanite::Texture2DComponent>();
	entity.AddComponent<Vulcanite::NodeComponent>(Vulcanite::NodeType::Sprite2D);
	return entity;
}

bool Sprite2DNode::DrawInspectors(Vulcanite::Scene& scene, Vulcanite::Entity entity) const {
	if (!entity.IsValid()) {
		return false;
	}

	// 公共属性:Name / UUID / Transform
	bool changed = Node::DrawInspectors(scene, entity);

	// Sprite Renderer 与 Texture 2D 区域(拖放图片、采样方式、UV 区域)由 Sprite2D / AnimationPlayer 共用。
	changed |= SpriteInspector::DrawSpriteRenderer(scene, entity);
	changed |= SpriteInspector::DrawTexture2D(scene, entity, true);
	return changed;
}
