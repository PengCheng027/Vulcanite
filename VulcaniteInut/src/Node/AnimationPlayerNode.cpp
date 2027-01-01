#include <imgui.h>

#include "EditorLayer.h"            // RequestOpenAnimationEditorWindow
#include "Scene/AnimationPlayer.h"
#include "Scene/Components.h"

#include "Node/AnimationPlayerNode.h"
#include "Node/SpriteInspector.h"

AnimationPlayerNode::AnimationPlayerNode()
	: Node(Vulcanite::NodeType::AnimationPlayer,
		"动画播放器 (AnimationPlayer)",
		"动画播放器:按精灵表网格或自定义帧序列逐帧播放动画。\n"
		"网格:拖入精灵表并设置列数/行数(帧按行优先:左上→右,再下一行);\n"
		"自定义:点击「打开帧编辑窗口」自由增删帧、逐帧指定纹理/UV 并调整播放速度。",
		"assets/textures/icons/node_animation_player.png") {
}

AnimationPlayerNode::~AnimationPlayerNode() {

}

Vulcanite::Entity AnimationPlayerNode::AddNode(Vulcanite::Scene& scene) const {
	Vulcanite::Entity entity = scene.CreateEntity(MakeUniqueEntityName(scene, "AnimationPlayer"));

	auto& transform = entity.GetComponent<Vulcanite::TransformComponent>();
	transform.Translation = { 0.0f, 0.0f, 0.0f };
	transform.Scale = { 0.5f, 0.5f, 1.0f };

	// 与 Sprite2D 相同的渲染组件 + 动画播放器组件。
	entity.AddComponent<Vulcanite::SpriteRendererComponent>(glm::vec4{ 0.95f, 0.55f, 0.25f, 1.0f });
	entity.AddComponent<Vulcanite::Texture2DComponent>();
	entity.AddComponent<Vulcanite::AnimationPlayerComponent>();
	entity.AddComponent<Vulcanite::NodeComponent>(Vulcanite::NodeType::AnimationPlayer);
	return entity;
}

bool AnimationPlayerNode::DrawInspectors(Vulcanite::Scene& scene, Vulcanite::Entity entity) const {
	if (!entity.IsValid()) {
		return false;
	}

	// 公共属性:Name / UUID / Transform
	bool changed = Node::DrawInspectors(scene, entity);

	auto& registry = scene.GetRegistry();
	const entt::entity handle = entity.GetHandle();
	auto* anim = registry.try_get<Vulcanite::AnimationPlayerComponent>(handle);

	// 先显示 Texture 2D,方便直接把精灵表拖进 Inspector;动画节点不显示手动 UV 编辑(UV 由帧网格驱动)。
	changed |= SpriteInspector::DrawTexture2D(scene, entity, false);

	if (anim != nullptr) {
		Vulcanite::Animation::Normalize(*anim);
		const bool customFrames = !anim->Frames.empty();

		ImGui::SeparatorText("Animation Player");
		ImGui::PushID("animation_player_component");
		bool configChanged = false;

		// ===== 帧网格:列数 / 行数(仅精灵表网格模式;自定义帧序列时隐藏已失效的网格设置)=====
		if (!customFrames)
		{
			int columns = anim->Columns;
			int rows = anim->Rows;
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted("列数");
			ImGui::SameLine();
			ImGui::SetNextItemWidth(70.0f);
			const bool columnsChanged = ImGui::DragInt("##columns", &columns, 0.1f, 1, Vulcanite::Animation::kMaxColumns);
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("精灵表每行的帧数\n帧按行优先排列:左上→右,再下一行");
			}
			ImGui::SameLine(0.0f, 14.0f);
			ImGui::TextUnformatted("行数");
			ImGui::SameLine();
			ImGui::SetNextItemWidth(70.0f);
			const bool rowsChanged = ImGui::DragInt("##rows", &rows, 0.1f, 1, Vulcanite::Animation::kMaxRows);
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("精灵表的行数");
			}

			if (columnsChanged || rowsChanged) {
				const bool wasFullSheet = (anim->StartFrame == 0
					&& anim->FrameCount == anim->Columns * anim->Rows);
				anim->Columns = columns;
				anim->Rows = rows;
				if (wasFullSheet) {
					anim->FrameCount = anim->Columns * anim->Rows;
				}
				Vulcanite::Animation::Normalize(*anim);
				anim->PlaybackTime = 0.0f;   // 网格变了,从起始帧重新预览
				configChanged = true;
			}
		}
		else {
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted("帧序列");
			ImGui::SameLine();
			ImGui::TextDisabled("自定义 (%d 帧)", static_cast<int>(anim->Frames.size()));
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("每帧可独立指定纹理与 UV 区域\n在「帧编辑窗口」中增删/排序帧、修改纹理与速度");
			}
		}

		// ===== 播放速度 / 循环 =====
		{
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted("FPS");
			ImGui::SameLine();
			ImGui::SetNextItemWidth(70.0f);
			if (ImGui::DragFloat("##fps", &anim->FramesPerSecond, 0.1f,
					Vulcanite::Animation::kMinFPS, Vulcanite::Animation::kMaxFPS, "%.1f")) {
				Vulcanite::Animation::Normalize(*anim);
				configChanged = true;
			}
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("每秒播放帧数");
			}
			ImGui::SameLine(0.0f, 14.0f);
			if (ImGui::Checkbox("循环", &anim->Loop)) {
				configChanged = true;
			}
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("播放到最后一帧后是否回到起始帧继续播放");
			}
		}

		// ===== 起始帧 / 播放帧数(仅精灵表网格模式)=====
		if (!customFrames)
		{
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted("起始帧");
			ImGui::SameLine();
			ImGui::SetNextItemWidth(60.0f);
			int startFrame = anim->StartFrame;
			if (ImGui::DragInt("##start_frame", &startFrame, 0.1f, 0,
					Vulcanite::Animation::TotalFrames(*anim) - 1)) {
				anim->StartFrame = startFrame;
				Vulcanite::Animation::Normalize(*anim);
				anim->PlaybackTime = 0.0f;
				configChanged = true;
			}
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("从 0 开始、行优先计数的起始帧(0 = 左上角)");
			}
			ImGui::SameLine(0.0f, 10.0f);
			ImGui::TextUnformatted("帧数");
			ImGui::SameLine();
			ImGui::SetNextItemWidth(60.0f);
			int frameCount = anim->FrameCount;
			const int maxFrameCount = Vulcanite::Animation::TotalFrames(*anim) - anim->StartFrame;
			if (ImGui::DragInt("##frame_count", &frameCount, 0.1f, 1, maxFrameCount)) {
				anim->FrameCount = frameCount;
				Vulcanite::Animation::Normalize(*anim);
				anim->PlaybackTime = 0.0f;
				configChanged = true;
			}
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("从起始帧开始连续播放的帧数");
			}
		}

		// ===== 预览播放控制(仅运行时,不写入场景文件,不标脏) =====
		{
			ImGui::PushID("playback_controls");
			if (ImGui::Button(anim->Playing ? "暂停" : "播放", ImVec2(64.0f, 0.0f))) {
				Vulcanite::Animation::TogglePlay(*anim);
			}
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("运行时预览控制,不写入场景文件");
			}
			ImGui::SameLine();
			if (ImGui::Button("重新播放", ImVec2(80.0f, 0.0f))) {
				Vulcanite::Animation::Restart(*anim);
			}
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("回到起始播放位置重新播放");
			}
			ImGui::SameLine();
			ImGui::AlignTextToFramePadding();
			ImGui::Text("帧 %d / %d",
				Vulcanite::Animation::CurrentFrameIndex(*anim) + 1,
				Vulcanite::Animation::DisplayFrameCount(*anim));
			ImGui::PopID();
		}

		if (ImGui::Button("打开帧编辑窗口", ImVec2(ImGui::GetContentRegionAvail().x, 0.0f))) {
			RequestOpenAnimationEditorWindow = true;
		}
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("在独立窗口中自由设置帧数、每帧纹理/UV 区域与播放速度");
		}

		changed |= configChanged;
		ImGui::PopID();
	}

	// 其余 Sprite 渲染属性(Visible / 排序等)放在后面;纹理已设置时 Color 自动禁用。
	changed |= SpriteInspector::DrawSpriteRenderer(scene, entity);
	return changed;
}
