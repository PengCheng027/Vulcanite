#include <filesystem>
#include <string>
#include <system_error>

#include <imgui.h>

#include "Core/PathUtils.h"
#include "Scene/Components.h"
#include "Window/EditorDragDrop.h"

#include "Node/Sprite2DNode.h"

namespace {
	// 资源路径尽量保存为相对工作目录的路径,场景文件移动/打包后仍然可用;
	// 不在工作目录内的图片保留原绝对路径。
	std::string MakeTexturePathRelativeToWorkingDir(const std::string& droppedPath) {
		std::error_code ec;
		const std::filesystem::path workingDir = std::filesystem::current_path(ec);
		if (ec) {
			return droppedPath;
		}

		const std::filesystem::path relative = std::filesystem::relative(
			Vulcanite::PathFromUtf8(droppedPath), workingDir, ec);
		if (ec || relative.empty()) {
			return droppedPath;
		}
		for (const std::filesystem::path& part : relative) {
			if (part == "..") {
				return droppedPath;
			}
		}
		return Vulcanite::PathToGenericUtf8(relative);
	}

	const ImVec4 kUvLabelColor(0.72f, 0.80f, 0.90f, 1.0f);
	const ImVec4 kUvUColor(0.92f, 0.36f, 0.36f, 1.0f);
	const ImVec4 kUvVColor(0.47f, 0.80f, 0.43f, 1.0f);

	// 恢复整张纹理;返回是否真的修改了 UV。
	bool ResetTextureUVRect(Vulcanite::Texture2DComponent& texture) {
		if (texture.UVMin.x == 0.0f && texture.UVMin.y == 0.0f
			&& texture.UVMax.x == 1.0f && texture.UVMax.y == 1.0f) {
			return false;
		}
		texture.UVMin = { 0.0f, 0.0f };
		texture.UVMax = { 1.0f, 1.0f };
		return true;
	}

	// 单个 UV 分量:彩色 U/V 标签 + 带同色系底色的滑块。
	bool DrawUVFloat(const char* axisLabel, const char* id, float& value, float minValue, float maxValue,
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
		const bool changed = ImGui::DragFloat(id, &value, 0.005f, minValue, maxValue, "%.4f");
		ImGui::PopStyleColor();
		return changed;
	}

	// 图集/子区域纹理坐标编辑:
	//  UV Min = 左上角 (u0,v0),UV Max = 右下角 (u1,v1),坐标已归一化到 0..1。
	//  Min 行的上限取当前 Max、Max 行的下限取当前 Min,拖拽时不会出现反转矩形。
	bool DrawUVRegionEditor(Vulcanite::Texture2DComponent& texture) {
		bool changed = false;
		ImGui::PushID("texture2d_uv_region");
		ImGui::TextColored(kUvLabelColor, "Texture Coordinates");

		const float availableWidth = ImGui::GetContentRegionAvail().x;
		const float labelWidth = ImGui::CalcTextSize("UV Min").x + 16.0f;
		const float axisLabelWidth = ImGui::CalcTextSize("U").x;
		const float axisGap = 4.0f;
		const float groupGap = 8.0f;
		float fieldWidth = (availableWidth - labelWidth - (axisLabelWidth + axisGap) * 2.0f - groupGap) / 2.0f;
		if (fieldWidth < 28.0f) {
			fieldWidth = 28.0f;
		}

		auto drawRow = [&](const char* label, const char* id, glm::vec2& uv,
			float minU, float maxU, float minV, float maxV) {
			ImGui::PushID(id);
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(label);
			ImGui::SameLine(labelWidth);
			changed |= DrawUVFloat("U", "##U", uv.x, minU, maxU, fieldWidth, kUvUColor);
			ImGui::SameLine(0.0f, groupGap);
			changed |= DrawUVFloat("V", "##V", uv.y, minV, maxV, fieldWidth, kUvVColor);
			ImGui::PopID();
		};

		drawRow("UV Min", "uv_min", texture.UVMin,
			0.0f, texture.UVMax.x, 0.0f, texture.UVMax.y);
		drawRow("UV Max", "uv_max", texture.UVMax,
			texture.UVMin.x, 1.0f, texture.UVMin.y, 1.0f);

		ImGui::PopID();
		return changed;
	}

	// 纹理采样过滤:每个纹理独立选择线性/最近邻。像素风图片切到"最近邻"后放大保持清晰像素块。
	bool DrawTextureFilterEditor(Vulcanite::Texture2DComponent& texture) {
		bool changed = false;
		ImGui::PushID("texture2d_filter");
		ImGui::AlignTextToFramePadding();
		ImGui::TextColored(kUvLabelColor, "采样方式");
		ImGui::SameLine();
		int filterIndex = (texture.FilterMode == Vulcanite::TextureFilterMode::Nearest) ? 1 : 0;
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
		if (ImGui::Combo("##filter_mode", &filterIndex, "线性过滤（平滑）\0最近邻（像素风）\0")) {
			texture.FilterMode = (filterIndex == 1)
				? Vulcanite::TextureFilterMode::Nearest
				: Vulcanite::TextureFilterMode::Linear;
			changed = true;
		}
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("线性过滤:放大时平滑混合相邻像素,适合照片/平滑插画\n最近邻:放大时保留清晰像素块,适合像素风图片");
		}
		ImGui::PopID();
		return changed;
	}

	// Texture 2D 资源区域:整块区域都是图片文件的拖放目标。
	bool DrawTexture2DDropTarget(Vulcanite::Texture2DComponent& texture) {
		bool changed = false;
		const float dropWidth = ImGui::GetContentRegionAvail().x;
		const float dropHeight = 40.0f;
		const ImVec2 dropMin = ImGui::GetCursorScreenPos();
		const ImVec2 dropMax(dropMin.x + dropWidth, dropMin.y + dropHeight);

		ImGui::PushID("texture2d_drop_target");
		ImGui::InvisibleButton("##drop", ImVec2(dropWidth, dropHeight));
		const bool hovered = ImGui::IsItemHovered();
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(EditorDragDrop::kImageFilePayload)) {
				if (payload->Data != nullptr && payload->DataSize > 0) {
					const std::string droppedPath(static_cast<const char*>(payload->Data));
					if (!droppedPath.empty()) {
						const std::string texturePath = MakeTexturePathRelativeToWorkingDir(droppedPath);
						if (texturePath != texture.TextureFilePath) {
							texture.TextureFilePath = texturePath;
							changed = true;
						}
					}
				}
			}
			ImGui::EndDragDropTarget();
		}
		ImGui::PopID();

		// 背景与边框画在 InvisibleButton 的区域上,获得比普通按钮更明显的资源槽外观。
		const ImU32 backgroundColor = ImGui::GetColorU32(hovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg);
		const ImU32 borderColor = hovered
			? ImGui::GetColorU32(ImVec4(0.42f, 0.62f, 0.95f, 1.0f))
			: ImGui::GetColorU32(ImGuiCol_Border);
		ImDrawList* drawList = ImGui::GetWindowDrawList();
		drawList->AddRectFilled(dropMin, dropMax, backgroundColor, 4.0f);
		drawList->AddRect(dropMin, dropMax, borderColor, 4.0f, 0, 1.0f);

		std::string label = texture.TextureFilePath.empty()
			? std::string("拖放图片到此处")
			: Vulcanite::PathToUtf8(Vulcanite::PathFromUtf8(texture.TextureFilePath).filename());
		if (label.empty()) {
			label = texture.TextureFilePath;
		}
		const ImVec2 textSize = ImGui::CalcTextSize(label.c_str());
		const ImVec2 textPos(dropMin.x + (dropWidth - textSize.x) * 0.5f,
			dropMin.y + (dropHeight - textSize.y) * 0.5f);
		const ImU32 textColor = ImGui::GetColorU32(
			texture.TextureFilePath.empty() ? ImGuiCol_TextDisabled : ImGuiCol_Text);
		drawList->AddText(textPos, textColor, label.c_str());

		if (hovered) {
			if (texture.TextureFilePath.empty()) {
				ImGui::SetTooltip("将 FileManager 中的图片文件拖到这里");
			} else {
				ImGui::SetTooltip("%s", texture.TextureFilePath.c_str());
			}
		}
		return changed;
	}
}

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

	// SpriteRendererComponent 可能被单独移除 —— 存在才绘制 Sprite 控件
	auto& registry = scene.GetRegistry();
	const entt::entity handle = entity.GetHandle();
	auto* texture = registry.try_get<Vulcanite::Texture2DComponent>(handle);
	const bool hasTexture = texture != nullptr && !texture->TextureFilePath.empty();

	if (registry.all_of<Vulcanite::SpriteRendererComponent>(handle)) {
		auto& sprite = registry.get<Vulcanite::SpriteRendererComponent>(handle);
		ImGui::SeparatorText("Sprite Renderer");

		// 纹理按原色渲染;设置纹理时 Color 仅作为"清除纹理后的回退色",禁用避免误解。
		if (hasTexture) {
			ImGui::BeginDisabled();
		}
		changed |= ImGui::ColorEdit4("Color", &sprite.Color.x);
		if (hasTexture) {
			const bool colorHovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
			ImGui::EndDisabled();
			if (colorHovered) {
				ImGui::SetTooltip("已设置纹理:颜色由纹理决定。清除纹理后会恢复这个纯色回退值。");
			}
		}
		changed |= ImGui::Checkbox("Visible", &sprite.Visible);
		changed |= ImGui::InputInt("Sorting Layer", &sprite.SortingLayer);
		changed |= ImGui::InputInt("Order In Layer", &sprite.OrderInLayer);
	}

	if (texture != nullptr) {
		ImGui::SeparatorText("Texture 2D");
		changed |= DrawTexture2DDropTarget(*texture);
		if (texture->TextureFilePath.empty()) {
			ImGui::TextDisabled("未指定纹理,精灵使用纯色方块");
		} else {
			ImGui::TextWrapped("%s", texture->TextureFilePath.c_str());
			if (ImGui::SmallButton("清除纹理")) {
				texture->TextureFilePath.clear();
				ResetTextureUVRect(*texture);
				texture->FilterMode = Vulcanite::TextureFilterMode::Linear;
				changed = true;
			}
			ImGui::SameLine();
			if (ImGui::SmallButton("重置 UV")) {
				changed |= ResetTextureUVRect(*texture);
			}
			changed |= DrawTextureFilterEditor(*texture);
			changed |= DrawUVRegionEditor(*texture);
		}
	}
	return changed;
}
