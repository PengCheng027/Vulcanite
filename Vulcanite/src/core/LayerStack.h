#pragma once

#include <vector>

#include "Layer.h"

namespace Vulcanite {
	class LayerStack {
	public:
		LayerStack();
		~LayerStack();

		void PushLayer(Layer* layer);
		void PushOverlay(Layer* overlay);
		void PopLayer(Layer* layer);
		void PopOverlay(Layer* overlay);

		// 让所有层执行 OnDetach 并删除(可重复调用:空列表时是空操作)。
		// 由 Application 在析构开头显式调用:那时 Application 单例、窗口、渲染器都还存活,
		// 层的 OnDetach 里仍可以安全使用 Application::Get() / GetWindow() 等。
		void Clear();

		std::vector<Layer*>::iterator begin() { return m_Layers.begin(); }
		std::vector<Layer*>::iterator end() { return m_Layers.end(); }
	private:
		std::vector<Layer*> m_Layers;
		std::vector<Layer*>::iterator m_LayerInsert;
	};
}