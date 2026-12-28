#pragma once

#include <memory>
#include <vector>

#include "Node/Node.h"

// 节点类型登记表 + 创建/删除入口。
//  - 每种节点类型只在这里登记一次(一个 Node 派生类实例 = 原型);
//  - CreateNode 通过 Node::AddNode 虚派发,不需要 NodeType 的 switch / if-else;
//  - 实体的节点类型只保存在实体自己的 NodeComponent 里,不再维护外部的实体映射表;
//    FindNodeType / DeleteNode 用 NodeComponent.Type 查回原型后虚派发。
class NodeLibrary {
public:
	NodeLibrary();
	~NodeLibrary();

	NodeLibrary(const NodeLibrary&) = delete;
	NodeLibrary& operator=(const NodeLibrary&) = delete;

	const std::vector<std::unique_ptr<Node>>& GetNodeTypes() const { return m_NodeTypes; }

	// 用指定节点原型在 scene 中创建实体;nodeType 的生命周期由本登记表保证。
	Vulcanite::Entity CreateNode(const Node& nodeType, Vulcanite::Scene& scene);

	// 实体的 NodeComponent.Type → Node 原型;没有该组件 / 类型未登记时返回 nullptr。
	const Node* FindNodeType(const Vulcanite::Scene& scene, entt::entity entity) const;

	// 只按 NodeType 找原型(不涉及实体;反序列化恢复 NodeComponent 后查找时也用它)。
	const Node* FindNodeType(Vulcanite::NodeType type) const;

	// 删除一个带 NodeComponent 的实体(虚派发到对应 Node::DeleteNode)。
	// 返回 false:实体无效、不属于该场景、没有 NodeComponent 或类型未登记。
	bool DeleteNode(Vulcanite::Scene& scene, Vulcanite::Entity entity);

private:
	std::vector<std::unique_ptr<Node>> m_NodeTypes;
};
