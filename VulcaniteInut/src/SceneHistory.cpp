#include <cstddef>
#include <utility>

#include "SceneHistory.h"

void SceneHistory::Reset(const std::string& snapshot, uint64_t editRevision) {
	m_States.clear();
	m_States.push_back(snapshot);
	m_CurrentIndex = 0;
	m_SavedSnapshot = snapshot;
	m_ObservedRevision = editRevision;
}

bool SceneHistory::Commit(const std::string& snapshot, uint64_t editRevision) {
	if (m_States.empty()) {
		Reset(snapshot, editRevision);
		return false;
	}

	if (snapshot == m_States[m_CurrentIndex]) {
		m_ObservedRevision = editRevision;
		return false;   // 内容没变:保留重做尾部,不产生空操作
	}

	// 新编辑后,当前状态之后的旧 redo 分支失效。
	m_States.erase(m_States.begin() + static_cast<std::ptrdiff_t>(m_CurrentIndex + 1), m_States.end());
	m_States.push_back(snapshot);

	const std::size_t maxStates = kMaxUndoSteps + 1;
	if (m_States.size() > maxStates) {
		const std::size_t removeCount = m_States.size() - maxStates;
		m_States.erase(m_States.begin(),
			m_States.begin() + static_cast<std::ptrdiff_t>(removeCount));
	}

	m_CurrentIndex = m_States.size() - 1;
	m_ObservedRevision = editRevision;
	return true;
}

void SceneHistory::MarkSaved() {
	if (!m_States.empty()) {
		m_SavedSnapshot = m_States[m_CurrentIndex];
	}
}

bool SceneHistory::IsDirty() const {
	return !m_States.empty() && m_States[m_CurrentIndex] != m_SavedSnapshot;
}

const std::string* SceneHistory::GetUndoSnapshot() const {
	if (!CanUndo()) {
		return nullptr;
	}
	return &m_States[m_CurrentIndex - 1];
}

const std::string* SceneHistory::GetRedoSnapshot() const {
	if (!CanRedo()) {
		return nullptr;
	}
	return &m_States[m_CurrentIndex + 1];
}

void SceneHistory::StepBack() {
	if (CanUndo()) {
		--m_CurrentIndex;
	}
}

void SceneHistory::StepForward() {
	if (CanRedo()) {
		++m_CurrentIndex;
	}
}
