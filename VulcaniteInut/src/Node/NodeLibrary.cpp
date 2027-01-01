#include "Node/AnimationPlayerNode.h"
#include "Node/Camera2DNode.h"
#include "Node/EmptyNode.h"
#include "Node/NodeLibrary.h"
#include "Node/Sprite2DNode.h"
#include "Scene/Components.h"

NodeLibrary::NodeLibrary() {
	// 顺序就是 CreateNodeWindow 列表里的显示顺序
	m_NodeTypes.emplace_back(std::make_unique<EmptyNode>());
	m_NodeTypes.emplace_back(std::make_unique<Sprite2DNode>());
	m_NodeTypes.emplace_back(std::make_unique<Camera2DNode>());
	m_NodeTypes.emplace_back(std::make_unique<AnimationPlayerNode>());
}

NodeLibrary::~NodeLibrary() = default;

Vulcanite::Entity NodeLibrary::CreateNode(const Node& nodeType, Vulcanite::Scene& scene) {
	// 虚派发:具体创建哪些组件由对应 Node 派生类决定(AddNode 同时挂上 NodeComponent)。
	return nodeType.AddNode(scene);
}

const Node* NodeLibrary::FindNodeType(Vulcanite::NodeType type) const {
	for (const auto& node : m_NodeTypes) {
		if (node != nullptr && node->GetType() == type) {
			return node.get();
		}
	}
	return nullptr;
}

const Node* NodeLibrary::FindNodeType(const Vulcanite::Scene& scene, entt::entity entity) const {
	const auto& registry = scene.GetRegistry();
	if (!registry.all_of<Vulcanite::NodeComponent>(entity)) {
		return nullptr;
	}

	// NodeComponent 是实体节点类型的唯一数据源
	const Vulcanite::NodeType type = registry.get<Vulcanite::NodeComponent>(entity).Type;
	return FindNodeType(type);
}

bool NodeLibrary::DeleteNode(Vulcanite::Scene& scene, Vulcanite::Entity entity) {
	if (!entity || entity.GetScene() != &scene) {
		return false;
	}

	// 从实体自身的 NodeComponent 找原型(NodeLibrary 不保存任何实体映射)
	const Node* nodeType = FindNodeType(scene, entity.GetHandle());
	if (nodeType == nullptr) {
		return false;
	}

	// 虚派发:普通节点由 Node::DeleteNode 销毁实体;特殊类型可重写补充清理
	nodeType->DeleteNode(scene, entity);
	return true;
}
