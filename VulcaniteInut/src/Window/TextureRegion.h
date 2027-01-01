#pragma once

#include <cstdint>
#include <string>

#include <entt/entt.hpp>
#include <glm/glm.hpp>

#include "Core/TextureFilter.h"
#include "Renderer/Texture.h"
#include "Window/EditorWindow.h"

namespace Vulcanite {
	class SceneManager;
}

// 独立的纹理区域选择窗口:
//  - 显示当前选中 Sprite2D 的整张纹理,四角各有一个圆形拖动点;
//  - 拖动任意角点修改窗口内的草稿(不直接写 Texture2DComponent);
//  - 默认吸附到整数像素边界,保证图集格子 UV 对齐;可关闭吸附自由选择;
//  - 左上角 X / Y 与黄色裁剪框宽(X) / 高(Y) 提供 4 个整数像素输入框,与拖动/读数双向同步;
//  - 支持「重置为整张纹理」,并实时显示 UV 与像素范围;
//  - 拖动/重置只修改窗口内的草稿,不写 Texture2DComponent、不标脏、不进入撤销历史;
//  - 只有底部右侧的「确定」才把草稿写入 UVMin/UVMax(整次窗口编辑作为一步修改);
//    「取消」和标题栏 × 都丢弃草稿并关闭窗口。
// 草稿在打开窗口 / 切换目标 / 换纹理时从 Texture2DComponent 读取;点「确定」写回组件后,
// 与 Inspector 数值框、场景保存、撤销/重做同步(整次窗口编辑为一步修改)。
class TextureRegionWindow : public EditorWindow {
public:
	explicit TextureRegionWindow(Vulcanite::SceneManager& scenes,
		const std::string& name = "Texture Region", uint32_t width = 620, uint32_t height = 670);
	~TextureRegionWindow() override;

	void DrawWindowList() override;

private:
	// 切换预览纹理;路径或过滤模式变化时重新加载(加载失败也不会每帧重试)。
	// 预览纹理使用和 Texture2DComponent 相同的过滤模式,绘制时再通过采样器回调精确匹配。
	void EnsurePreviewTexture(const std::string& path, Vulcanite::TextureFilterMode filterMode);

	Vulcanite::SceneManager* m_Scenes = nullptr;

	// 预览纹理(仅用于本窗口的 ImGui 图片),与场景渲染的材质缓存相互独立。
	std::string m_PreviewPath;
	Vulcanite::TextureFilterMode m_PreviewFilter = Vulcanite::TextureFilterMode::Linear;
	Vulcanite::Ref<Vulcanite::Texture2D> m_PreviewTexture;
	uint64_t m_PreviewTextureId = 0;

	bool m_SnapToPixel = true;                // 拖动时吸附整数像素边界
	int m_DragCorner = -1;                    // 正在拖动的角:0=左上 1=右上 2=左下 3=右下;-1=无

	// ===== 未应用的草稿(不写入场景,因此拖动不会标脏/入撤销历史)=====
	bool m_DraftValid = false;
	entt::entity m_DraftTarget = entt::null;  // 草稿所属实体;切换选中/重新打开窗口时重新读取组件 UV
	std::string m_DraftTexturePath;
	glm::vec2 m_DraftUVMin{ 0.0f, 0.0f };
	glm::vec2 m_DraftUVMax{ 1.0f, 1.0f };
	// 最近一次从组件读取到的 UV:检测窗口打开期间组件被 Inspector / 撤销等外部修改,
	// 发现外部变化时以组件当前值为准刷新草稿,避免旧草稿覆盖外部修改。
	glm::vec2 m_LastComponentUVMin{ 0.0f, 0.0f };
	glm::vec2 m_LastComponentUVMax{ 1.0f, 1.0f };
};
