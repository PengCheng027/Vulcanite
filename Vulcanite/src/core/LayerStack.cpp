#include <algorithm>

#include "Core/LayerStack.h"

namespace Vulcanite {
	LayerStack::LayerStack() {
		m_LayerInsert = m_Layers.begin();
	}

	LayerStack::~LayerStack() {

		Clear();   // 若 Application 已提前清理过,这里是空操作
	}

	void LayerStack::Clear() {
		for (Layer* layer : m_Layers) {
			layer->OnDetach();   // 让图层在销毁前释放自己持有的渲染资源
			delete layer;
		}
		m_Layers.clear();
		m_LayerInsert = m_Layers.begin();
	}

	void LayerStack::PushLayer(Layer* layer) {
		m_LayerInsert = m_Layers.emplace(m_LayerInsert, layer);
	}

	void LayerStack::PushOverlay(Layer* overlay) {
		m_Layers.emplace_back(overlay);
	}

	void LayerStack::PopLayer(Layer* layer) {
		auto it = std::find(m_Layers.begin(), m_Layers.end(), layer);
		if (it != m_Layers.end()) {
			m_Layers.erase(it);
			m_LayerInsert--;
		}
	}

	void LayerStack::PopOverlay(Layer* overlay) {
		auto it = std::find(m_Layers.begin(), m_Layers.end(), overlay);
		if (it != m_Layers.end()) {
			m_Layers.erase(it);
		}
	}
}