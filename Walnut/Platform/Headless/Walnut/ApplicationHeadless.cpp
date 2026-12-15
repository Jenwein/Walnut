#include "ApplicationHeadless.h"

#include "Walnut/Core/Log.h"

#include <chrono>
#include <thread>

extern bool g_ApplicationRunning;

static Walnut::Application* s_Instance = nullptr;

namespace Walnut {

	Application::Application(const ApplicationSpecification& specification)
		: m_Specification(specification)
	{
		s_Instance = this;

		Init();
	}

	Application::~Application()
	{
		Shutdown();

		s_Instance = nullptr;
	}

	Application& Application::Get()
	{
		return *s_Instance;
	}

	void Application::Init()
	{
		// Intialize logging
		Log::Init();
	}

	void Application::Shutdown()
	{
		for (auto& layer : m_LayerStack)
			layer->OnDetach();

		m_LayerStack.clear();

		g_ApplicationRunning = false;

		Log::Shutdown();
	}

	void Application::Run()
	{
		m_Running = true;

		auto lastFrameTime = std::chrono::steady_clock::now();

		// Main loop
		while (m_Running)
		{
			for (auto& layer : m_LayerStack)
				layer->OnUpdate(m_TimeStep);

			if (m_Specification.SleepDuration > 0)
				std::this_thread::sleep_for(std::chrono::milliseconds(m_Specification.SleepDuration));

			const auto time = std::chrono::steady_clock::now();
			m_FrameTime = std::chrono::duration<float>(time - lastFrameTime).count();
			m_TimeStep = glm::min<float>(m_FrameTime, 0.0333f);
			lastFrameTime = time;
		}

	}

	void Application::Close()
	{
		m_Running = false;
	}

	float Application::GetTime()
	{
		return m_AppTimer.Elapsed();
	}

}
