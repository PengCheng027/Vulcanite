#include "Node/Camera2DNode.h"
#include "Node/EmptyNode.h"
#include "Node/NodeLibrary.h"
#include "Node/Sprite2DNode.h"

NodeLibrary::NodeLibrary() {
	// 顺序就是 CreateNodeWindow 列表里的显示顺序
	m_NodeTypes.emplace_back(std::make_unique<EmptyNode>());
	m_NodeTypes.emplace_back(std::make_unique<Sprite2DNode>());
	m_NodeTypes.emplace_back(std::make_unique<Camera2DNode>());
}

NodeLibrary::~NodeLibrary() = default;

Vulcanite::Entity NodeLibrary::CreateNode(const Node& nodeType, Vulcanite::Scene& scene) {
	// 虚派发:具体创建哪些组件由对应 Node 派生类决定
	Vulcanite::Entity entity = nodeType.AddNode(scene);
	if (entity) {
		m_EntityTypes[entity.GetHandle()] = &nodeType;
	}
	return entity;
}

const Node* NodeLibrary::FindNodeType(entt::entity entity) const {
	const auto it = m_EntityTypes.find(entity);
	return it != m_EntityTypes.end() ? it->second : nullptr;
}

bool NodeLibrary::DeleteNode(Vulcanite::Scene& scene, Vulcanite::Entity entity) {
	const auto it = m_EntityTypes.find(entity.GetHandle());
	if (it == m_EntityTypes.end()) {
		return false;
	}

	const Node* nodeType = it->second;
	m_EntityTypes.erase(it);

	if (!entity || entity.GetScene() != &scene) {
		return false;
	}

	// 虚派发:普通节点由 Node::DeleteNode 销毁实体;特殊类型可重写补充清理
	nodeType->DeleteNode(scene, entity);
	return true;
}
