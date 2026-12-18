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

	void OrthographicCameraController::RecalculateProjection() {
		const float halfW = m_ViewportWidth / (2.0f * m_ZoomLevel);
		const float halfH = m_ViewportHeight / (2.0f * m_ZoomLevel);

		m_Camera.SetProjection(-halfW, halfW, halfH, -halfH);
	}
}