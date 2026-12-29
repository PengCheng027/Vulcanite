#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// 单个场景的撤销/重做历史。
// 只保存不透明的场景快照字符串,不依赖 ImGui / SceneManager:
//  - 每个场景独立一个实例,最多 kMaxUndoSteps 步撤销;
//  - 当前索引之后的快照就是可重做历史;
//  - 新编辑会截断当前索引之后的重做历史;
//  - 超过上限时丢弃最旧的快照。
class SceneHistory {
public:
	static constexpr std::size_t kMaxUndoSteps = 10;

	void Reset(const std::string& snapshot, uint64_t editRevision);
	bool IsInitialized() const { return !m_States.empty(); }

	// 提交一个新快照;内容与当前快照相同时不算新操作。
	// 无论是否提交,都会把编辑版本号同步到 editRevision。
	bool Commit(const std::string& snapshot, uint64_t editRevision);

	// 当前状态被成功保存:把它记为新的"未修改"基线(不清空撤销/重做)。
	void MarkSaved();
	bool IsDirty() const;

	bool CanUndo() const { return m_CurrentIndex > 0; }
	bool CanRedo() const { return m_CurrentIndex + 1 < m_States.size(); }

	// 返回目标快照;不改变当前索引。调用方恢复成功后再调用 StepBack/StepForward。
	const std::string* GetUndoSnapshot() const;
	const std::string* GetRedoSnapshot() const;
	void StepBack();
	void StepForward();

	uint64_t GetObservedRevision() const { return m_ObservedRevision; }
	void ObserveRevision(uint64_t editRevision) { m_ObservedRevision = editRevision; }

	std::size_t GetUndoCount() const { return m_CurrentIndex; }
	std::size_t GetRedoCount() const { return m_States.empty() ? 0 : m_States.size() - 1 - m_CurrentIndex; }

private:
	std::vector<std::string> m_States;   // 最多 kMaxUndoSteps + 1 个快照
	std::size_t m_CurrentIndex = 0;
	std::string m_SavedSnapshot;
	uint64_t m_ObservedRevision = 0;
};
