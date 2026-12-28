#pragma once

#include <string>

#include "Core/Base.h"
#include "Renderer/Texture.h"
#include "Scene/Components.h"   // NodeType / NodeComponent 已移到引擎的 Scene/Components.h
#include "Scene/Entity.h"

// 节点类型的"原型":每个 Node 派生类代表一种可创建的节点类型,
// 保存该类型的显示信息,并通过虚函数负责实体层面的创建/删除。
// CreateNodeWindow / NodeLibrary 只依赖这个接口,不再按 NodeType 写 if/else。
class Node {
public:
	Node(Vulcanite::NodeType nodeType, const std::string& name, const std::string& description, const std::string& iconPath = "");
	virtual ~Node();

	Vulcanite::NodeType GetType() const;
	const std::string& GetName() const;
	const std::string& GetDescription() const;
	const std::string& GetIconTexturePath() const;

	const Vulcanite::Ref<Vulcanite::Texture2D>& GetIconTexture() const;
	uint64_t GetIconTextureID() const;

	// 在 scene 里创建本类型节点对应的 Entity(纯虚:具体组件由派生类负责)
	virtual Vulcanite::Entity AddNode(Vulcanite::Scene& scene) const = 0;

	// 删除由本类型创建的 Entity。默认直接销毁实体;
	// 如果某类型以后需要在销毁前清理额外数据,可以重写它,调用方不用改。
	virtual void DeleteNode(Vulcanite::Scene& scene, Vulcanite::Entity entity) const;

	// 在 Inspector 里绘制该节点类型的属性控件。
	// 基类实现绘制公共部分(Name / UUID / Transform),派生类重写后先调用基类,
	// 再直接绘制自己负责的组件(不需要 Inspector 判断组件/节点类型)。
	// 返回本次是否修改了场景数据(ImGui 控件返回 true),Inspector 据此标 dirty。
	virtual bool DrawInspectors(Vulcanite::Scene& scene, Vulcanite::Entity entity) const;

protected:
	// 生成 scene 中尚未被占用的 "prefix N" 标签(避免同类型节点重名)。
	std::string MakeUniqueEntityName(const Vulcanite::Scene& scene, const std::string& prefix) const;

private:
	Vulcanite::NodeType m_Type;
	std::string m_Name, m_Description;
	std::string m_IconTexturePath;
	Vulcanite::Ref<Vulcanite::Texture2D> m_IconTexture = nullptr;
	uint64_t m_IconTextureID = 0;
};
