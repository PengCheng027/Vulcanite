#include "Node/EmptyNode.h"

EmptyNode::EmptyNode()
	: Node(Vulcanite::NodeType::Empty,
		"空节点 (Empty Entity)",
		"空节点:所有对象的基类。\n只有 ID、Tag 和 Transform,没有可渲染组件。",
		"assets/textures/icons/node_empty.png") {
}

EmptyNode::~EmptyNode() {

}

Vulcanite::Entity EmptyNode::AddNode(Vulcanite::Scene& scene) const {
	// 空节点:只有 Scene::CreateEntity 自带的 ID/Tag/Transform
	Vulcanite::Entity entity = scene.CreateEntity(MakeUniqueEntityName(scene, "Entity"));
	entity.AddComponent<Vulcanite::NodeComponent>(Vulcanite::NodeType::Empty);
	return entity;
}

bool EmptyNode::DrawInspectors(Vulcanite::Scene& scene, Vulcanite::Entity entity) const {
	// 空节点没有额外组件,只画 Node 基类的公共属性(Name / UUID / Transform)
	return Node::DrawInspectors(scene, entity);
}
