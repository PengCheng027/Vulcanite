#pragma once

#include <memory>
#include <unordered_map>
#include <vector>

#include "Node/Node.h"

// 节点类型登记表 + 创建/删除入口。
//  - 每种节点类型只在这里登记一次(一个 Node 派生类实例 = 原型);
//  - CreateNode 通过 Node::AddNode 虚派发,不需要 NodeType 的 switch / if-else;
//  - 登记表记住"哪个实体由哪个原型创建",所以 DeleteNode(scene, entity)
//    能通过 Node::DeleteNode 虚派发,调用方同样不需要按类型分支。
class NodeLibrary {
public:
	NodeLibrary();
	~NodeLibrary();

	NodeLibrary(const NodeLibrary&) = delete;
	NodeLibrary& operator=(const NodeLibrary&) = delete;

	const std::vector<std::unique_ptr<Node>>& GetNodeTypes() const { return m_NodeTypes; }

	// 用指定节点原型在 scene 中创建实体;nodeType 的生命周期由本登记表保证。
	Vulcanite::Entity CreateNode(const Node& nodeType, Vulcanite::Scene& scene);

	// 删除一个由 CreateNode 创建的实体(虚派发到对应 Node::DeleteNode)。
	// 返回 false:实体无效、不属于该场景,或不是由本登记表创建的。
	bool DeleteNode(Vulcanite::Scene& scene, Vulcanite::Entity entity);

	// 查询创建该实体的 Node 原型(用于显示创建节点时使用的图标等)。
	// 不是通过 CreateNode 创建的实体返回 nullptr。
	const Node* FindNodeType(entt::entity entity) const;

private:
	std::vector<std::unique_ptr<Node>> m_NodeTypes;
	std::unordered_map<entt::entity, const Node*> m_EntityTypes;
};
