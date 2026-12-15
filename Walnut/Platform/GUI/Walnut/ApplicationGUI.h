#pragma once

#include "Walnut/Layer.h"
#include "Walnut/Image.h"

#include <string>
#include <vector>
#include <queue>
#include <mutex>
#include <memory>
#include <functional>
#include <filesystem>

#include "imgui.h"
#include "imgui_internal.h"
#include "backends/imgui_impl_vulkan.h"

#include "vulkan/vulkan.h"

void check_vk_result(VkResult err);

struct GLFWwindow;

namespace Walnut {

	struct ApplicationSpecification
	{
		std::string Name = "Walnut App";
		uint32_t Width = 1600;
		uint32_t Height = 900;

		std::filesystem::path IconPath;

		bool WindowResizeable = true;

		// Uses custom Walnut titlebar instead of the
		// native one. Windows only, requires UseDockspace
		bool CustomTitlebar = false;

		// Uses a dockspace which takes up the
		// entire window
		bool UseDockspace = true;

		// Window will be created in the center
		// of primary monitor
		bool CenterWindow = false;
	};

	class Application
	{
	public:
		Application(const ApplicationSpecification& applicationSpecification = ApplicationSpecification());
		~Application();

		static Application& Get();

		void Run();
		void SetMenubarCallback(const std::function<void()>& menubarCallback);

		template<typename T>
		void PushLayer()
		{
			static_assert(std::is_base_of<Layer, T>::value, "Pushed type is not subclass of Layer!");
			m_LayerStack.emplace_back(std::make_shared<T>())->OnAttach();
		}

		void PushLayer(const std::shared_ptr<Layer>& layer) { m_LayerStack.emplace_back(layer); layer->OnAttach(); }

		const std::vector<std::shared_ptr<Layer>>& GetLayerStack() const { return m_LayerStack; }

		void Close();

		bool IsMaximized() const;
		std::shared_ptr<Image> GetApplicationIcon() const { return m_AppHeaderIcon; }

		float GetTime();
		GLFWwindow* GetWindowHandle() const { return m_WindowHandle; }
		bool IsTitleBarHovered() const;

		static VkInstance GetInstance();
		static VkPhysicalDevice GetPhysicalDevice();
		static VkDevice GetDevice();

		static VkCommandBuffer GetCommandBuffer(bool begin);
		static void FlushCommandBuffer(VkCommandBuffer commandBuffer);

		static void SubmitResourceFree(std::function<void()>&& func);

		static ImFont* GetFont(const std::string& name);

		template<typename Func>
		void QueueEvent(Func&& func)
		{
			std::scoped_lock<std::mutex> lock(m_EventQueueMutex);
			m_EventQueue.push(std::forward<Func>(func));
		}

		static ImGui_ImplVulkanH_Window* GetMainWindowData();
		static VkCommandBuffer GetActiveCommandBuffer();
	private:
		void Init();
		void Shutdown();

		// For custom titlebars
		void UI_DrawTitlebar(float& outTitlebarHeight);
		void UI_DrawMenubar();
		bool IsTitleBarDragArea(float x, float y) const;
	private:
		ApplicationSpecification m_Specification;
		GLFWwindow* m_WindowHandle = nullptr;
		bool m_Running = false;

		float m_TimeStep = 0.0f;
		float m_FrameTime = 0.0f;
		double m_LastFrameTime = 0.0;

		// Relative to the main window
		ImRect m_TitlebarDragRect;
		ImRect m_TitlebarMenubarRect;

		std::vector<std::shared_ptr<Layer>> m_LayerStack;
		std::function<void()> m_MenubarCallback;

		std::mutex m_EventQueueMutex;
		std::queue<std::function<void()>> m_EventQueue;

		// Resources
		// TODO(Yan): move out of application class since this can't be tied
		//            to application lifetime
		std::shared_ptr<Walnut::Image> m_AppHeaderIcon;
		std::shared_ptr<Walnut::Image> m_IconClose;
		std::shared_ptr<Walnut::Image> m_IconMinimize;
		std::shared_ptr<Walnut::Image> m_IconMaximize;
		std::shared_ptr<Walnut::Image> m_IconRestore;
	};

	// Implemented by CLIENT
	Application* CreateApplication(int argc, char** argv);
}