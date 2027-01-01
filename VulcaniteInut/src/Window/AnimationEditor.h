#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include <entt/entt.hpp>

#include "Core/TextureFilter.h"
#include "Renderer/Texture.h"
#include "Scene/Components.h"
#include "Window/EditorWindow.h"

namespace Vulcanite {
	class SceneManager;
}

// 独立的 AnimationPlayer 帧编辑窗口:
//  - 顶部时间轴:每帧纹理以固定大小排列在时间刻度上方(纹理左下角/右下角对齐该帧开始/结束时间),
//    金色指针随播放时间从左到右移动并指向当前播放帧;
//    在时间轴上点击帧块选中该帧,拖动帧块(或按 ←/→)左右移动帧——移动时该帧画面浮起金色高亮,
//    原位置留占位;松开确认后重排并选中该帧;
//    拖动下方时间刻度可定位播放时间并暂停;
//  - 时间轴下方帧操作:添加帧(在当前选中帧前插入,打开类似 Texture Region 的裁剪窗口,
//    使用节点 Texture 2D 纹理选择区域)、删除帧(至少保留 1 帧)、编辑裁剪区域(打开同样的裁剪窗口,
//    拖动四角或输入左上角 X/Y、宽/高选择当前帧的显示区域;确认后才写回,可撤销);
//  - 当前帧设置:选择该帧使用的纹理(节点纹理或任意图片,支持从 FileManager 拖入)、
//    设置该帧在纹理上的 UV 裁剪区域,并显示放大预览;
//  - 顶部:播放速度(FPS)、循环、暂停/播放、重新播放、当前帧号;
//  - 旧版精灵表网格模式的动画按网格派生帧;移动帧会自动转换为自定义帧序列,
//    只改 FPS/循环则仍保持网格模式。
// 帧顺序、纹理/UV、FPS/循环的修改实时写入 AnimationPlayerComponent 并标脏,使用原有撤销/重做历史
// (一次拖动在松开时提交,只产生一步撤销);播放/暂停/定位与移动过程中的高亮只改运行时状态。
class AnimationEditorWindow : public EditorWindow {
public:
	explicit AnimationEditorWindow(Vulcanite::SceneManager& scenes,
		const std::string& name = "Animation Editor", uint32_t width = 940, uint32_t height = 780);
	~AnimationEditorWindow() override;

	void DrawWindowList() override;

private:
	struct PreviewEntry {
		Vulcanite::Ref<Vulcanite::Texture2D> Texture;
		uint64_t ImGuiTextureId = 0;
	};

	// 按需加载纹理并注册为 ImGui 图片(缓存 key = 路径 + 过滤模式);失败结果也会缓存,避免重复解码/刷日志。
	const PreviewEntry* GetPreview(const std::string& path, Vulcanite::TextureFilterMode filterMode);
	// 扫描工作目录中的可用图片文件,供每帧纹理下拉框选择。
	void RefreshTextureChoices();
	// 时间轴上帧拖动/重排的跨帧状态。
	struct TimelineDragState {
		bool Pressed = false;       // 在帧块上按下(鼠标仍按住)
		bool Reordering = false;    // 已超过水平拖动阈值,进入左右移动帧模式
		bool Cancelled = false;     // 拖动中按 Esc 取消(松开前保持按下状态,避免误触发刻度定位)
		int SourceFrame = -1;       // 被移动帧在拖动开始时的下标
		int TargetFrame = -1;       // 当前目标位置(松开后落在此下标)
		float PressMouseX = 0.0f;   // 按下时的鼠标 x
		float GrabOffsetX = 0.0f;   // 按下点相对被拖帧左边的偏移
	};

	// 绘制顶部时间轴并处理:点击帧选中/暂停在该帧、拖动帧块或按 ←/→ 左右移动帧、拖动下方刻度定位播放。
	// 仅选中/定位/播放控制不标脏;帧顺序变化会置 frameEdited=true(由调用方写回组件并标脏)。
	void DrawTimeline(Vulcanite::AnimationPlayerComponent& anim,
		std::vector<Vulcanite::AnimationFrame>& frames,
		const std::string& nodeTexturePath,
		Vulcanite::TextureFilterMode nodeFilterMode,
		int& selectedFrame,
		bool& frameEdited);

	// 帧添加/编辑裁剪弹窗的草稿状态(类似 Texture Region 窗口:只有点「确定」才写回帧列表)。
	struct FrameCropState {
		enum class Mode { None = 0, InsertBefore = 1, EditSelected = 2 };
		Mode ActiveMode = Mode::None;
		bool OpenRequested = false;   // 本帧请求 OpenPopup(按钮点击后设置)
		int TargetFrame = -1;         // EditSelected:帧下标;InsertBefore 确认时以当前选中帧下标为准
		std::string TexturePath;      // 正在裁剪的纹理路径(添加:节点纹理;编辑:当前帧生效纹理)
		glm::vec2 UVMin{ 0.0f, 0.0f };
		glm::vec2 UVMax{ 1.0f, 1.0f };
		bool SnapToPixel = true;
		int DragCorner = -1;
	};

	// 绘制「裁剪纹理区域」模态弹窗(添加帧与编辑裁剪区域共用):
	// 整张纹理 + 棋盘格透明底 + 四角拖动选区 + 左上角/裁剪框尺寸数值输入 + 像素吸附/重置/取消/确定;
	// 确认后才写回帧列表。
	void DrawFrameCropPopup(Vulcanite::AnimationPlayerComponent& anim,
		std::vector<Vulcanite::AnimationFrame>& frames,
		Vulcanite::TextureFilterMode nodeFilterMode,
		int& selectedFrame,
		bool& frameEdited);

	Vulcanite::SceneManager* m_Scenes = nullptr;
	std::unordered_map<std::string, PreviewEntry> m_Previews;
	std::vector<std::string> m_TextureChoices;
	int m_SelectedFrame = 0;
	entt::entity m_LastTarget = entt::null;
	TimelineDragState m_TimelineDrag;
	FrameCropState m_FrameCrop;
};
