#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "Renderer/Texture.h"
#include "Window/EditorWindow.h"

// 文件图标类别(索引同时用作纹理数组下标;None = 无图标)
enum class FileIconKind : std::uint8_t {
	None = 0,
	Scene = 1,
	Image = 2,
	Audio = 3,
};

class FileManagerWindow : public EditorWindow {
public:
	// 场景文件操作由 VulcanInutApp 注入(创建/打开/删除涉及 SceneManager 与磁盘 IO)。
	using CreateSceneAction = std::function<bool(const std::string& directoryPath,
		const std::string& sceneName, std::string& outPath, std::string& error)>;
	using OpenSceneAction = std::function<bool(const std::string& path)>;
	using DeleteSceneAction = std::function<bool(const std::string& path, std::string& error)>;

	explicit FileManagerWindow(const std::string& workDir = "",
		CreateSceneAction onCreateScene = {}, OpenSceneAction onOpenScene = {}, DeleteSceneAction onDeleteScene = {},
		const std::string& name = "FileManager",
		uint32_t width = 300, uint32_t height = 500);
	virtual ~FileManagerWindow();

	void DrawWindowList() override;

	// ===== 会话持久化(EditorSession)=====
	// 已展开文件夹的原始路径列表;VulcanInutApp 退出/自动保存时读取。
	std::vector<std::string> GetExpandedFolders() const;
	// 恢复上次展开的文件夹(不存在的目录自动忽略);需在 RefreshFileTree 之后调用。
	void RestoreExpandedFolders(const std::vector<std::string>& folderPaths);
	// 当前选中的文件/文件夹路径(空 = 未选中)。
	const std::string& GetSelectedPath() const { return m_SelectedPath; }
	// 按路径恢复选中项:在缓存树中查找实际节点,找不到则清空选中。
	void RestoreSelectedPath(const std::string& path);

private:
	struct FileNode {
		std::string Name;                                   // UTF-8 显示名
		std::string Path;                                   // UTF-8 完整路径(同时用作 ImGui ID 和 tooltip)
		bool IsDirectory = false;
		FileIconKind IconKind = FileIconKind::None;          // 文件按扩展名分类后的图标种类
		std::vector<FileNode> Children;
	};

	std::string m_WorkDir;                                  // 显示用工作路径
	std::filesystem::path m_RootPath;                       // 实际扫描的根目录
	std::vector<FileNode> m_RootNodes;                      // 缓存的目录树(刷新时重建,不用每帧扫盘)
	std::string m_SelectedPath;
	std::string m_ErrorMessage;
	std::string m_StatusMessage;
	bool m_StatusIsError = false;

	// FileManager 的目录展开状态不依赖 ImGui 内部状态存储,而是显式记录:
	// key = 规范化路径(用于匹配), value = 实际节点路径(用于保存与展示)。
	// 这样折叠/展开、刷新、重启后都能准确还原上次打开的文件夹。
	std::unordered_map<std::string, std::string> m_ExpandedFolders;

	CreateSceneAction m_OnCreateScene;
	OpenSceneAction m_OnOpenScene;
	DeleteSceneAction m_OnDeleteScene;

	// 右键菜单只记录请求,等递归绘制结束后再在 FileManager 窗口层级打开弹窗。
	bool m_RequestNewScenePopup = false;
	std::string m_NewSceneDirectory;
	char m_NewSceneName[128] = "NewScene";
	bool m_FocusNewSceneInput = false;
	int m_NewSceneSelectAllFrames = 0;
	std::string m_NewSceneError;

	bool m_RequestDeletePopup = false;
	std::string m_PendingDeletePath;
	std::string m_DeleteSceneError;

	// 新建成功后,下一帧自动展开其父目录以显示新文件;画完树后清空。
	std::string m_RevealDirectory;

	// Aseprite 绘制的 16×16 纹理:Texture2D 负责加载/持有,id 用于 ImDrawList::AddImage
	Vulcanite::Ref<Vulcanite::Texture2D> m_FolderIconTexture;
	uint64_t m_FolderIconTextureId = 0;

	// 按 FileIconKind 索引:Scene / Image / Audio 各一张文件类型图标
	std::array<Vulcanite::Ref<Vulcanite::Texture2D>, 4> m_FileIconTextures;
	std::array<uint64_t, 4> m_FileIconTextureIds{};

	void RefreshFileTree();
	void BuildFileTree(const std::filesystem::path& dir, std::vector<FileNode>& outNodes, int depth) const;
	std::string ResolveNodePath(const std::string& path) const;   // 按规范化路径在缓存树中查找实际节点路径
	void DrawFileNode(const FileNode& node);
	void DrawTreeIcon(uint64_t textureId);   // 紧跟在 TreeNodeEx 之后调用:按当前 item rect 画 16×16 图标
	void OpenSceneFromFile(const std::string& path);
	void RequestCreateScene(const std::string& directory);
	void RequestDeleteScene(const std::string& path);
	void FocusNewSceneNameInput();
	void DrawNewScenePopup();
	void DrawDeleteScenePopup();
};
