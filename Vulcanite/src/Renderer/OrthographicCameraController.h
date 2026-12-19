#pragma once

#include <glm/glm.hpp>

#include "Events/Event.h"
#include "Renderer/OrthographicCamera.h"

namespace Vulcanite {
	class MouseScrolledEvent;
	class MouseMovedEvent;
	class MouseButtonPressedEvent;
	class MouseButtonReleasedEvent;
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

		// 是否正在按住鼠标中键拖拽平移(拖拽期间鼠标可能移出 ViewPort,
		// 调用方据此继续把鼠标移动/松开事件转发进来)
		bool IsPanning() const { return m_IsPanning; }

	private:
		bool OnMouseScrolled(MouseScrolledEvent& event);
		bool OnMouseMoved(MouseMovedEvent& event);
		bool OnMouseButtonPressed(MouseButtonPressedEvent& event);
		bool OnMouseButtonReleased(MouseButtonReleasedEvent& event);

		// 按屏幕像素增量平移相机:世界位移 = 像素增量 / m_ZoomLevel
		void Pan(float deltaXPixels, float deltaYPixels);
		void RecalculateProjection();

		bool m_IsPanning = false;
		bool m_HasPanAnchor = false;
		glm::vec2 m_LastMousePos{ 0.0f, 0.0f };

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