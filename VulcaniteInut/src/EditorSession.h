#pragma once

#include <string>
#include <vector>

// 编辑器会话状态:跨启动恢复的"上次使用现场"。
// 这里只保存场景 / 对象 / 文件树的引用与选择状态,不保存场景内容;
// 场景内容仍由各自的 .vucs 文件负责(未保存修改的退出确认流程保持不变)。
struct EditorSessionState {
	std::string ActiveScene;                   // 当前活动场景的绝对路径
	std::string SelectedEntity;                // 活动场景中选中实体的 UUID 字符串;空 = 未选中
	std::vector<std::string> OpenedScenes;     // 已打开场景的绝对路径,顺序 = 标签顺序
	std::vector<std::string> ExpandedFolders;  // FileManager 中已展开的文件夹绝对路径
	std::string FileManagerSelectedPath;       // FileManager 当前选中的文件/文件夹(可空)
};

// 会话文件读写(默认保存到工作目录下的 editor_session.json,与 imgui.ini 同级)。
namespace EditorSession {
	inline constexpr const char* kDefaultPath = "editor_session.json";
	inline constexpr int kCurrentVersion = 1;

	// 统一成绝对、lexically_normal、正斜杠的 UTF-8 路径;空字符串保持为空。
	std::string NormalizePath(const std::string& path);

	// 序列化为带缩进的 JSON 文本,便于查看和比较是否有变化。
	std::string Serialize(const EditorSessionState& state);

	// 从 JSON 文本解析;失败时清空 outState、写入 outError(如有)并返回 false。
	bool Deserialize(const std::string& text, EditorSessionState& outState, std::string* outError = nullptr);

	// 读取会话文件。文件不存在视为首次启动(返回 false,不记录错误);
	// 文件损坏 / 版本不符会记录警告并回退到默认启动流程。
	bool Load(const std::string& filePath, EditorSessionState& outState);

	// 写回会话文件(覆盖);失败返回 false。
	bool Save(const std::string& filePath, const EditorSessionState& state);
}
