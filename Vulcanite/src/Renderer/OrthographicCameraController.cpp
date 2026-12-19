#include <cmath>
#include <algorithm>

#include "Events/MouseEvent.h"

#include "Core/Timestep.h"

#include "OrthographicCameraController.h"

namespace Vulcanite {
	OrthographicCameraController::OrthographicCameraController(float aspectRatio, bool rotation)
		:m_AspectRatio(aspectRatio), m_Rotation(rotation), m_ViewportWidth(1280.0f),
		m_ViewportHeight(1280.0f / (aspectRatio > 0.0f ? aspectRatio : 1.0f)),
		m_Camera(-1.0f, 1.0f, 1.0f, -1.0f) {
		RecalculateProjection();
	}

	void OrthographicCameraController::OnUpdate(Timestep ts) {
	
	}

	void OrthographicCameraController::OnEvent(Event& e) {
		EventDispatcher dispatcher(e);
		dispatcher.Dispatch<MouseScrolledEvent>(BIND_EVENT_FN(OrthographicCameraController::OnMouseScrolled));
		dispatcher.Dispatch<MouseButtonPressedEvent>(BIND_EVENT_FN(OrthographicCameraController::OnMouseButtonPressed));
		dispatcher.Dispatch<MouseButtonReleasedEvent>(BIND_EVENT_FN(OrthographicCameraController::OnMouseButtonReleased));
		dispatcher.Dispatch<MouseMovedEvent>(BIND_EVENT_FN(OrthographicCameraController::OnMouseMoved));
	}

	void OrthographicCameraController::OnResize(float width, float height) {
		if (width <= 0.0f || height <= 0.0f) {
			return;
		}

		if (width == m_ViewportWidth && height == m_ViewportHeight) {
			return;
		}

		m_ViewportWidth = width;
		m_ViewportHeight = height;
		m_AspectRatio = width / height;
		RecalculateProjection();
	}

	void OrthographicCameraController::SetZoomLevel(float zoomLevel) {
		m_ZoomLevel = std::clamp(zoomLevel, m_ZoomMin, m_ZoomMax);
		RecalculateProjection();
	}

	float OrthographicCameraController::GetZoomLevel() const {
		return m_ZoomLevel;
	}

	OrthographicCamera& OrthographicCameraController::GetCamera() {
		return m_Camera;
	}

	const OrthographicCamera& OrthographicCameraController::GetCamera() const {
		return m_Camera;
	}

	bool OrthographicCameraController::OnMouseScrolled(MouseScrolledEvent& event) {
		m_ZoomLevel *= std::pow(m_ZoomStep, event.GetYOffset());
		m_ZoomLevel = std::clamp(m_ZoomLevel, m_ZoomMin, m_ZoomMax);
		RecalculateProjection();
		return false;
	}

	bool OrthographicCameraController::OnMouseButtonPressed(MouseButtonPressedEvent& e) {
		if (e.GetMouseButton() == Mouse::ButtonMiddle) {
			m_IsPanning = true;
			m_HasPanAnchor = false;   // 第一个 MouseMoved 只记录起点,避免按下瞬间跳变
		}
		return false;
	}

	bool OrthographicCameraController::OnMouseButtonReleased(MouseButtonReleasedEvent& e) {
		if (e.GetMouseButton() == Mouse::ButtonMiddle) {
			m_IsPanning = false;
			m_HasPanAnchor = false;
		}
		return false;
	}

	bool OrthographicCameraController::OnMouseMoved(MouseMovedEvent& e) {
		if (!m_IsPanning) {
			return false;
		}

		const glm::vec2 mousePos(e.GetX(), e.GetY());
		if (!m_HasPanAnchor) {
			m_LastMousePos = mousePos;
			m_HasPanAnchor = true;
		}
		else {
			const glm::vec2 delta = mousePos - m_LastMousePos;
			m_LastMousePos = mousePos;
			Pan(delta.x, delta.y);
		}
		return false;
	}

	void OrthographicCameraController::Pan(float deltaXPixels, float deltaYPixels) {
		if (m_ZoomLevel <= 0.0f) {
			return;
		}

		// 屏幕像素 → 世界单位:除以 ZoomLevel。
		// 放大(ZoomLevel 变大)后,同样像素位移对应的世界位移更小 —— 相机移动变慢,
		// 同时画面内容 1:1 跟随鼠标。
		m_CameraPosition.x -= deltaXPixels / m_ZoomLevel;
		m_CameraPosition.y += deltaYPixels / m_ZoomLevel;   // 屏幕 Y 向下、世界 Y 向上(投影做了 Y 翻转)
		m_Camera.SetPosition(m_CameraPosition);
	}

	void OrthographicCameraController::RecalculateProjection() {
		const float halfW = m_ViewportWidth / (2.0f * m_ZoomLevel);
		const float halfH = m_ViewportHeight / (2.0f * m_ZoomLevel);

		m_Camera.SetProjection(-halfW, halfW, halfH, -halfH);
	}
}