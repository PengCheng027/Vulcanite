#include <unordered_set>

#include <imgui.h>

#include "Application.h"
#include "Core/Assert.h"
#include "Renderer/GraphicsContext.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"

#include "Node/Node.h"

Node::Node(Vulcanite::NodeType nodeType, const std::string& name, const std::string& description, const std::string& iconPath)
	: m_Type(nodeType), m_Name(name), m_Description(description), m_IconTexturePath(iconPath) {
	if (!m_IconTexturePath.empty()) {
		m_IconTexture = Vulcanite::Texture2D::Create(m_IconTexturePath);
		// Texture2D::Create 读图失败时仍返回对象,所以必须同时检查 IsLoaded()
		// 注意:VULCANITE_ASSERT 只接受 (条件, 消息) 两个参数(不支持 fmt 占位符的额外参数)
		VULCANITE_ASSERT(m_IconTexture != nullptr && m_IconTexture->IsLoaded(),
			"Create icon texture failed (see Texture2D log above)");

		// 把 Texture2D 的 ImageView 注册给 ImGui,列表直接用 GetIconTextureID() 画图标
		if (Vulcanite::GraphicsContext* context = Vulcanite::Application::Get().GetWindow().GetGraphicsContext()) {
			m_IconTextureID = context->RegisterImGuiTexture(m_IconTexture);
		}
	}
}

Node::~Node() {

}

Vulcanite::NodeType Node::GetType() const {
	return m_Type;
}

const std::string& Node::GetName() const {
	return m_Name;
}

const std::string& Node::GetDescription() const {
	return m_Description;
}

const std::string& Node::GetIconTexturePath() const {
	return m_IconTexturePath;
}

const Vulcanite::Ref<Vulcanite::Texture2D>& Node::GetIconTexture() const {
	return m_IconTexture;
}

uint64_t Node::GetIconTextureID() const {
	return m_IconTextureID;
}

std::string Node::MakeUniqueEntityName(const Vulcanite::Scene& scene, const std::string& prefix) const {
	std::unordered_set<std::string> existingNames;
	auto view = scene.GetRegistry().view<Vulcanite::TagComponent>();
	for (entt::entity entity : view) {
		existingNames.insert(view.get<Vulcanite::TagComponent>(entity).Tag);
	}

	for (int index = 1; ; ++index) {
		std::string candidate = prefix + " " + std::to_string(index);
		if (existingNames.find(candidate) == existingNames.end()) {
			return candidate;
		}
	}
}

void Node::DeleteNode(Vulcanite::Scene& scene, Vulcanite::Entity entity) const {
	// 默认的删除就是销毁 Entity(Entity 的所有组件由 EnTT registry 一并回收)。
	// 枚举类型本身不参与删除;需要特殊清理的类型可以重写本虚函数。
	if (entity && entity.GetScene() == &scene) {
		scene.DestroyEntity(entity);
	}
}

bool Node::DrawInspectors(Vulcanite::Scene& scene, Vulcanite::Entity entity) const {
	if (!entity.IsValid()) {
		return false;
	}

	bool changed = false;
	auto& registry = scene.GetRegistry();
	const entt::entity handle = entity.GetHandle();

	// 组件可能不存在(运行时被移除、或实体不是通过本节点类型创建的),
	// 所以先 all_of 判断,存在才绘制对应控件。
	if (registry.all_of<Vulcanite::TagComponent>(handle)) {
		const auto& tag = registry.get<Vulcanite::TagComponent>(handle);
		ImGui::Text("Name: %s", tag.Tag.c_str());
	}

	if (registry.all_of<Vulcanite::IDComponent>(handle)) {
		const auto& id = registry.get<Vulcanite::IDComponent>(handle);
		ImGui::Text("UUID: %s", id.ID.ToString().c_str());
	}

	if (registry.all_of<Vulcanite::TransformComponent>(handle)) {
		auto& transform = registry.get<Vulcanite::TransformComponent>(handle);
		changed |= ImGui::DragFloat3("Translation", &transform.Translation.x, 0.01f);
		changed |= ImGui::DragFloat3("Scale", &transform.Scale.x, 0.01f);
	}

	return changed;
}
