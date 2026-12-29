#include <unordered_set>

#include <imgui.h>

#include "Application.h"
#include "Core/Assert.h"
#include "Renderer/GraphicsContext.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"

#include "Node/Node.h"

namespace {
	const ImVec4 kAxisXColor(0.92f, 0.36f, 0.36f, 1.0f);
	const ImVec4 kAxisYColor(0.47f, 0.80f, 0.43f, 1.0f);
	const ImVec4 kAxisZColor(0.36f, 0.62f, 0.96f, 1.0f);
	const ImVec4 kVectorLabelColor(0.72f, 0.80f, 0.90f, 1.0f);
	const ImVec4 kMetaValueColor(0.72f, 0.76f, 0.82f, 1.0f);

	// 单个轴向滑块:前面带彩色轴标识(X/Y/Z),字段背景带一点同色系底色。
	bool DrawAxisFloat(const char* axisLabel, const char* id, float& value, float speed,
		float fieldWidth, const ImVec4& axisColor) {
		ImGui::AlignTextToFramePadding();
		ImGui::TextColored(axisColor, "%s", axisLabel);
		ImGui::SameLine(0.0f, 4.0f);

		const ImVec4 frameBg = ImGui::GetStyleColorVec4(ImGuiCol_FrameBg);
		const ImVec4 tintedBg(
			frameBg.x + (axisColor.x - frameBg.x) * 0.10f,
			frameBg.y + (axisColor.y - frameBg.y) * 0.10f,
			frameBg.z + (axisColor.z - frameBg.z) * 0.10f,
			frameBg.w);
		ImGui::PushStyleColor(ImGuiCol_FrameBg, tintedBg);
		ImGui::SetNextItemWidth(fieldWidth);
		const bool changed = ImGui::DragFloat(id, &value, speed, 0.0f, 0.0f, "%.3f");
		ImGui::PopStyleColor();
		return changed;
	}

	// 三轴向量控件:上一行是属性名(Translation / Scale),下一行是 X / Y / Z 三个滑块。
	// 字段宽度按 Inspector 可用宽度自适应,窄面板下仍能完整显示。
	bool DrawVec3Control(const char* label, glm::vec3& values, float speed = 0.01f) {
		ImGui::PushID(label);
		ImGui::TextColored(kVectorLabelColor, "%s", label);

		const float availableWidth = ImGui::GetContentRegionAvail().x;
		const float axisLabelWidth = ImGui::CalcTextSize("X").x;
		const float axisGap = 4.0f;
		const float groupGap = 8.0f;
		float fieldWidth = (availableWidth - axisLabelWidth * 3.0f - axisGap * 3.0f - groupGap * 2.0f) / 3.0f;
		if (fieldWidth < 28.0f) {
			fieldWidth = 28.0f;
		}

		bool changed = false;
		changed |= DrawAxisFloat("X", "##X", values.x, speed, fieldWidth, kAxisXColor);
		ImGui::SameLine(0.0f, groupGap);
		changed |= DrawAxisFloat("Y", "##Y", values.y, speed, fieldWidth, kAxisYColor);
		ImGui::SameLine(0.0f, groupGap);
		changed |= DrawAxisFloat("Z", "##Z", values.z, speed, fieldWidth, kAxisZColor);
		ImGui::PopID();
		return changed;
	}
}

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
	float metaLabelWidth = ImGui::CalcTextSize("Name").x;
	const float uuidLabelWidth = ImGui::CalcTextSize("UUID").x;
	if (uuidLabelWidth > metaLabelWidth) {
		metaLabelWidth = uuidLabelWidth;
	}
	metaLabelWidth += 14.0f;   // "Name" 在本字体里可能比 "UUID" 更宽,取两者最大值再加间距

	// 组件可能不存在(运行时被移除、或实体不是通过本节点类型创建的),
	// 所以先 all_of 判断,存在才绘制对应控件。
	if (registry.all_of<Vulcanite::TagComponent>(handle)) {
		const auto& tag = registry.get<Vulcanite::TagComponent>(handle);
		ImGui::TextDisabled("Name");
		ImGui::SameLine(metaLabelWidth);
		ImGui::TextUnformatted(tag.Tag.c_str());
	}

	if (registry.all_of<Vulcanite::IDComponent>(handle)) {
		const auto& id = registry.get<Vulcanite::IDComponent>(handle);
		ImGui::TextDisabled("UUID");
		ImGui::SameLine(metaLabelWidth);
		ImGui::TextColored(kMetaValueColor, "%s", id.ID.ToString().c_str());
	}

	if (registry.all_of<Vulcanite::TransformComponent>(handle)) {
		auto& transform = registry.get<Vulcanite::TransformComponent>(handle);
		ImGui::SeparatorText("Transform");
		changed |= DrawVec3Control("Translation", transform.Translation);
		changed |= DrawVec3Control("Scale", transform.Scale);
	}

	return changed;
}
