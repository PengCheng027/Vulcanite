#pragma once

#include <glm/glm.hpp>

#include "Events/Event.h"
#include "Renderer/OrthographicCamera.h"

namespace Vulcanite {
	class MouseScrolledEvent;
	class Timestep;

	class OrthographicCameraController {
	public:
		explicit OrthographicCameraController(float aspectRatio = 16.0f / 9.0f, bool rotaion = false);

		void OnUpdate(Timestep ts);
		void OnEvent(Event& e);
		void OnResize(float width, float height);

		void SetZoomLevel(float zoomLevel);
		float GetZoomLevel() const;

		OrthographicCamera& GetCamera();
		const OrthographicCamera& GetCamera() const;

	private:
		bool OnMouseScrolled(MouseScrolledEvent& event);
		void RecalculateProjection();

		float m_AspectRatio = 16.0f / 9.0f;
		float m_ViewportWidth = 1280.0f;
		float m_ViewportHeight = 720.0f;

		float m_ZoomLevel = 320.0f;
		float m_ZoomStep = 1.1f;
		float m_ZoomMin = 10.0f, m_ZoomMax = 4000.0f;

		OrthographicCamera m_Camera{ -1.0f,1.0f,1.0f,-1.0f };

		bool m_Rotation = false;

		glm::vec3 m_CameraPosition = { 0.0f,0.0f,0.0f };
		float m_CameraRotaion = 0.0f;
		float m_CameraTranslationSpeed = 5.0f, m_CameraRotaionSpeed = 180.0f;
	};
}