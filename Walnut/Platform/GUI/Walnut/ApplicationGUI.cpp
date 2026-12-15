#include "ApplicationGUI.h"

#include "CustomTitlebar.h"

#include "Walnut/UI/UI.h"
#include "Walnut/Core/Log.h"

//
// Adapted from Dear ImGui Vulkan example
//

#include "imgui_internal.h"

#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_vulkan.h"

#include <stdio.h>          // printf, fprintf
#include <stdlib.h>         // abort
#define GLFW_INCLUDE_NONE
#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>
#include <vulkan/vulkan.h>
#include <glm/glm.hpp>

#include "ImGui/ImGuiTheme.h"

#include "stb_image.h"

#include <chrono>
#include <cstring>
#include <deque>
#include <thread>
#include <unordered_map>

// Emedded font
#include "ImGui/Roboto-Regular.embed"
#include "ImGui/Roboto-Bold.embed"
#include "ImGui/Roboto-Italic.embed"

extern bool g_ApplicationRunning;

//#define IMGUI_UNLIMITED_FRAME_RATE
#ifdef WL_DEBUG
#define IMGUI_VULKAN_DEBUG_REPORT
#endif

static constexpr uint32_t VULKAN_API_VERSION = VK_API_VERSION_1_0;

static VkAllocationCallbacks* g_Allocator = NULL;
static VkInstance               g_Instance = VK_NULL_HANDLE;
static VkPhysicalDevice         g_PhysicalDevice = VK_NULL_HANDLE;
static VkDevice                 g_Device = VK_NULL_HANDLE;
static uint32_t                 g_QueueFamily = (uint32_t)-1;
static VkQueue                  g_Queue = VK_NULL_HANDLE;
static VkDebugReportCallbackEXT g_DebugReport = VK_NULL_HANDLE;
static VkPipelineCache          g_PipelineCache = VK_NULL_HANDLE;
static VkDescriptorPool         g_DescriptorPool = VK_NULL_HANDLE;

static ImGui_ImplVulkanH_Window g_MainWindowData;
static int                      g_MinImageCount = 2;
static bool                     g_SwapChainRebuild = false;

// Command buffers allocated by Application::GetCommandBuffer, per swapchain image
static std::vector<std::vector<VkCommandBuffer>> s_AllocatedCommandBuffers;

// Number of main window frames submitted to the queue so far, and the number of the
// last frame that was submitted for each swapchain image
static uint64_t s_SubmittedFrameCount = 0;
static std::vector<uint64_t> s_LastSubmittedFrame;

struct QueuedResourceFree
{
	uint64_t Frame; // Can be freed once the GPU has completed this frame
	std::function<void()> Function;
};
static std::deque<QueuedResourceFree> s_ResourceFreeQueue;

static VkCommandBuffer s_ActiveCommandBuffer = nullptr;

static std::unordered_map<std::string, ImFont*> s_Fonts;

static Walnut::Application* s_Instance = nullptr;

void check_vk_result(VkResult err)
{
	if (err == 0)
		return;
	WL_CORE_ERROR_TAG("Vulkan", "VkResult = {}", (int)err);
	if (err < 0)
		abort();
}

// Startup can't continue, and the Application constructor has no way of reporting failure
[[noreturn]] static void FatalStartupError(std::string_view message)
{
	WL_CORE_FATAL_TAG("Application", "{}", message);
	std::exit(EXIT_FAILURE);
}

static void FreeResources(uint64_t completedFrame)
{
	while (!s_ResourceFreeQueue.empty() && s_ResourceFreeQueue.front().Frame <= completedFrame)
	{
		auto function = std::move(s_ResourceFreeQueue.front().Function);
		s_ResourceFreeQueue.pop_front();
		function();
	}
}

#ifdef IMGUI_VULKAN_DEBUG_REPORT
static VKAPI_ATTR VkBool32 VKAPI_CALL debug_report(VkDebugReportFlagsEXT flags, VkDebugReportObjectTypeEXT objectType, uint64_t object, size_t location, int32_t messageCode, const char* pLayerPrefix, const char* pMessage, void* pUserData)
{
	if (flags & VK_DEBUG_REPORT_ERROR_BIT_EXT)
		WL_CORE_ERROR_TAG("Vulkan", "{}", pMessage);
	else
		WL_CORE_WARN_TAG("Vulkan", "{}", pMessage);
	return VK_FALSE;
}

static bool IsValidationAvailable()
{
	uint32_t layerCount = 0;
	vkEnumerateInstanceLayerProperties(&layerCount, nullptr);
	std::vector<VkLayerProperties> layers(layerCount);
	vkEnumerateInstanceLayerProperties(&layerCount, layers.data());

	for (const auto& layer : layers)
	{
		if (strcmp(layer.layerName, "VK_LAYER_KHRONOS_validation") == 0)
			return true;
	}
	return false;
}
#endif // IMGUI_VULKAN_DEBUG_REPORT

static void SetupVulkan(std::vector<const char*> extensions)
{
	VkResult err;

	// Create Vulkan Instance
	{
		VkApplicationInfo application_info = {};
		application_info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
		application_info.pEngineName = "Walnut";
		application_info.apiVersion = VULKAN_API_VERSION;

		VkInstanceCreateInfo create_info = {};
		create_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
		create_info.pApplicationInfo = &application_info;

#ifdef IMGUI_VULKAN_DEBUG_REPORT
		// The validation layer is part of the Vulkan SDK, so it might not be installed
		const char* layers[] = { "VK_LAYER_KHRONOS_validation" };
		const bool enable_validation = IsValidationAvailable();
		if (enable_validation)
		{
			create_info.enabledLayerCount = 1;
			create_info.ppEnabledLayerNames = layers;
			extensions.push_back(VK_EXT_DEBUG_REPORT_EXTENSION_NAME);
		}
		else
		{
			WL_CORE_WARN_TAG("Vulkan", "Validation layer not found, running without validation");
		}
#endif

		create_info.enabledExtensionCount = (uint32_t)extensions.size();
		create_info.ppEnabledExtensionNames = extensions.data();
		err = vkCreateInstance(&create_info, g_Allocator, &g_Instance);
		check_vk_result(err);

#ifdef IMGUI_VULKAN_DEBUG_REPORT
		if (enable_validation)
		{
			auto vkCreateDebugReportCallbackEXT = (PFN_vkCreateDebugReportCallbackEXT)vkGetInstanceProcAddr(g_Instance, "vkCreateDebugReportCallbackEXT");
			IM_ASSERT(vkCreateDebugReportCallbackEXT != NULL);

			VkDebugReportCallbackCreateInfoEXT debug_report_ci = {};
			debug_report_ci.sType = VK_STRUCTURE_TYPE_DEBUG_REPORT_CALLBACK_CREATE_INFO_EXT;
			debug_report_ci.flags = VK_DEBUG_REPORT_ERROR_BIT_EXT | VK_DEBUG_REPORT_WARNING_BIT_EXT | VK_DEBUG_REPORT_PERFORMANCE_WARNING_BIT_EXT;
			debug_report_ci.pfnCallback = debug_report;
			err = vkCreateDebugReportCallbackEXT(g_Instance, &debug_report_ci, g_Allocator, &g_DebugReport);
			check_vk_result(err);
		}
#endif
	}

	// Select GPU
	{
		uint32_t gpu_count;
		err = vkEnumeratePhysicalDevices(g_Instance, &gpu_count, NULL);
		check_vk_result(err);
		if (gpu_count == 0)
			FatalStartupError("No Vulkan device found");

		VkPhysicalDevice* gpus = (VkPhysicalDevice*)malloc(sizeof(VkPhysicalDevice) * gpu_count);
		err = vkEnumeratePhysicalDevices(g_Instance, &gpu_count, gpus);
		check_vk_result(err);

		// If a number >1 of GPUs got reported, find discrete GPU if present, or use first one available. This covers
		// most common cases (multi-gpu/integrated+dedicated graphics). Handling more complicated setups (multiple
		// dedicated GPUs) is out of scope of this sample.
		int use_gpu = 0;
		for (int i = 0; i < (int)gpu_count; i++)
		{
			VkPhysicalDeviceProperties properties;
			vkGetPhysicalDeviceProperties(gpus[i], &properties);
			if (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
			{
				use_gpu = i;
				break;
			}
		}

		g_PhysicalDevice = gpus[use_gpu];
		free(gpus);
	}

	// Select graphics queue family
	{
		uint32_t count;
		vkGetPhysicalDeviceQueueFamilyProperties(g_PhysicalDevice, &count, NULL);
		VkQueueFamilyProperties* queues = (VkQueueFamilyProperties*)malloc(sizeof(VkQueueFamilyProperties) * count);
		vkGetPhysicalDeviceQueueFamilyProperties(g_PhysicalDevice, &count, queues);
		for (uint32_t i = 0; i < count; i++)
			if (queues[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)
			{
				g_QueueFamily = i;
				break;
			}
		free(queues);
		IM_ASSERT(g_QueueFamily != (uint32_t)-1);
	}

	// Create Logical Device (with 1 queue)
	{
		int device_extension_count = 1;
		const char* device_extensions[] = { "VK_KHR_swapchain" };
		const float queue_priority[] = { 1.0f };
		VkDeviceQueueCreateInfo queue_info[1] = {};
		queue_info[0].sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
		queue_info[0].queueFamilyIndex = g_QueueFamily;
		queue_info[0].queueCount = 1;
		queue_info[0].pQueuePriorities = queue_priority;
		VkDeviceCreateInfo create_info = {};
		create_info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
		create_info.queueCreateInfoCount = sizeof(queue_info) / sizeof(queue_info[0]);
		create_info.pQueueCreateInfos = queue_info;
		create_info.enabledExtensionCount = device_extension_count;
		create_info.ppEnabledExtensionNames = device_extensions;
		err = vkCreateDevice(g_PhysicalDevice, &create_info, g_Allocator, &g_Device);
		check_vk_result(err);
		vkGetDeviceQueue(g_Device, g_QueueFamily, 0, &g_Queue);
	}

	// Create Descriptor Pool
	{
		VkDescriptorPoolSize pool_sizes[] =
		{
			{ VK_DESCRIPTOR_TYPE_SAMPLER, 1000 },
			{ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1000 },
			{ VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1000 },
			{ VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1000 },
			{ VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 1000 },
			{ VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 1000 },
			{ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1000 },
			{ VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1000 },
			{ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1000 },
			{ VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 1000 },
			{ VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, 1000 }
		};
		VkDescriptorPoolCreateInfo pool_info = {};
		pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
		pool_info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
		pool_info.maxSets = 1000 * IM_ARRAYSIZE(pool_sizes);
		pool_info.poolSizeCount = (uint32_t)IM_ARRAYSIZE(pool_sizes);
		pool_info.pPoolSizes = pool_sizes;
		err = vkCreateDescriptorPool(g_Device, &pool_info, g_Allocator, &g_DescriptorPool);
		check_vk_result(err);
	}
}

// All the ImGui_ImplVulkanH_XXX structures/functions are optional helpers used by the demo.
// Your real engine/app may not use them.
static void SetupVulkanWindow(ImGui_ImplVulkanH_Window* wd, VkSurfaceKHR surface, int width, int height)
{
	wd->Surface = surface;

	// Check for WSI support
	VkBool32 res;
	vkGetPhysicalDeviceSurfaceSupportKHR(g_PhysicalDevice, g_QueueFamily, wd->Surface, &res);
	if (res != VK_TRUE)
	{
		FatalStartupError("The selected Vulkan device can't present to the window");
	}

	// Select Surface Format
	const VkFormat requestSurfaceImageFormat[] = { VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_B8G8R8_UNORM, VK_FORMAT_R8G8B8_UNORM };
	const VkColorSpaceKHR requestSurfaceColorSpace = VK_COLORSPACE_SRGB_NONLINEAR_KHR;
	wd->SurfaceFormat = ImGui_ImplVulkanH_SelectSurfaceFormat(g_PhysicalDevice, wd->Surface, requestSurfaceImageFormat, (size_t)IM_ARRAYSIZE(requestSurfaceImageFormat), requestSurfaceColorSpace);

	// Select Present Mode
#ifdef IMGUI_UNLIMITED_FRAME_RATE
	VkPresentModeKHR present_modes[] = { VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR, VK_PRESENT_MODE_FIFO_KHR };
#else
	VkPresentModeKHR present_modes[] = { VK_PRESENT_MODE_FIFO_KHR };
#endif
	wd->PresentMode = ImGui_ImplVulkanH_SelectPresentMode(g_PhysicalDevice, wd->Surface, &present_modes[0], IM_ARRAYSIZE(present_modes));
	//printf("[vulkan] Selected PresentMode = %d\n", wd->PresentMode);

	// Create SwapChain, RenderPass, Framebuffer, etc.
	IM_ASSERT(g_MinImageCount >= 2);
	ImGui_ImplVulkanH_CreateOrResizeWindow(g_Instance, g_PhysicalDevice, g_Device, wd, g_QueueFamily, g_Allocator, width, height, g_MinImageCount, 0);
}

static void CleanupVulkan()
{
	vkDestroyDescriptorPool(g_Device, g_DescriptorPool, g_Allocator);

#ifdef IMGUI_VULKAN_DEBUG_REPORT
	// Remove the debug report callback
	if (g_DebugReport)
	{
		auto vkDestroyDebugReportCallbackEXT = (PFN_vkDestroyDebugReportCallbackEXT)vkGetInstanceProcAddr(g_Instance, "vkDestroyDebugReportCallbackEXT");
		vkDestroyDebugReportCallbackEXT(g_Instance, g_DebugReport, g_Allocator);
		g_DebugReport = VK_NULL_HANDLE;
	}
#endif // IMGUI_VULKAN_DEBUG_REPORT

	vkDestroyDevice(g_Device, g_Allocator);
	vkDestroyInstance(g_Instance, g_Allocator);
}

static void CleanupVulkanWindow()
{
	ImGui_ImplVulkanH_DestroyWindow(g_Instance, g_Device, &g_MainWindowData, g_Allocator);
	vkDestroySurfaceKHR(g_Instance, g_MainWindowData.Surface, g_Allocator);
}

static void FrameRender(Walnut::Application* application, ImGui_ImplVulkanH_Window* wd, ImDrawData* draw_data)
{
	VkResult err;

	VkSemaphore image_acquired_semaphore = wd->FrameSemaphores[wd->SemaphoreIndex].ImageAcquiredSemaphore;
	VkSemaphore render_complete_semaphore = wd->FrameSemaphores[wd->SemaphoreIndex].RenderCompleteSemaphore;
	err = vkAcquireNextImageKHR(g_Device, wd->Swapchain, UINT64_MAX, image_acquired_semaphore, VK_NULL_HANDLE, &wd->FrameIndex);
	if (err == VK_ERROR_OUT_OF_DATE_KHR || err == VK_SUBOPTIMAL_KHR)
		g_SwapChainRebuild = true;
	if (err == VK_ERROR_OUT_OF_DATE_KHR)
		return;
	if (err != VK_SUBOPTIMAL_KHR) // The image was acquired and its semaphore signaled, so this frame still has to be submitted
		check_vk_result(err);

	ImGui_ImplVulkanH_Frame* fd = &wd->Frames[wd->FrameIndex];
	{
		err = vkWaitForFences(g_Device, 1, &fd->Fence, VK_TRUE, UINT64_MAX);    // wait indefinitely instead of periodically checking
		check_vk_result(err);

		err = vkResetFences(g_Device, 1, &fd->Fence);
		check_vk_result(err);
	}
	
	// This fence also covers everything that was submitted to the queue before it
	FreeResources(s_LastSubmittedFrame[wd->FrameIndex]);

	{
		// Free command buffers allocated by Application::GetCommandBuffer
		auto& allocatedCommandBuffers = s_AllocatedCommandBuffers[wd->FrameIndex];
		if (allocatedCommandBuffers.size() > 0)
		{
			vkFreeCommandBuffers(g_Device, fd->CommandPool, (uint32_t)allocatedCommandBuffers.size(), allocatedCommandBuffers.data());
			allocatedCommandBuffers.clear();
		}

		err = vkResetCommandPool(g_Device, fd->CommandPool, 0);
		check_vk_result(err);
		VkCommandBufferBeginInfo info = {};
		info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
		info.flags |= VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
		err = vkBeginCommandBuffer(fd->CommandBuffer, &info);
		s_ActiveCommandBuffer = fd->CommandBuffer;
		check_vk_result(err);
	}
	{
		VkRenderPassBeginInfo info = {};
		info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
		info.renderPass = wd->RenderPass;
		info.framebuffer = fd->Framebuffer;
		info.renderArea.extent.width = wd->Width;
		info.renderArea.extent.height = wd->Height;
		info.clearValueCount = 1;
		info.pClearValues = &wd->ClearValue;
		vkCmdBeginRenderPass(fd->CommandBuffer, &info, VK_SUBPASS_CONTENTS_INLINE);
	}

	for (auto& layer : application->GetLayerStack())
		layer->OnRender();

	// Record dear imgui primitives into command buffer
	ImGui_ImplVulkan_RenderDrawData(draw_data, fd->CommandBuffer);

	// Submit command buffer
	vkCmdEndRenderPass(fd->CommandBuffer);
	{
		VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
		VkSubmitInfo info = {};
		info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
		info.waitSemaphoreCount = 1;
		info.pWaitSemaphores = &image_acquired_semaphore;
		info.pWaitDstStageMask = &wait_stage;
		info.commandBufferCount = 1;
		info.pCommandBuffers = &fd->CommandBuffer;
		info.signalSemaphoreCount = 1;
		info.pSignalSemaphores = &render_complete_semaphore;

		err = vkEndCommandBuffer(fd->CommandBuffer);
		s_ActiveCommandBuffer = nullptr;
		check_vk_result(err);
		err = vkQueueSubmit(g_Queue, 1, &info, fd->Fence);
		check_vk_result(err);
		s_LastSubmittedFrame[wd->FrameIndex] = ++s_SubmittedFrameCount;
	}
}

static void FramePresent(ImGui_ImplVulkanH_Window* wd)
{
	if (g_SwapChainRebuild)
		return;
	VkSemaphore render_complete_semaphore = wd->FrameSemaphores[wd->SemaphoreIndex].RenderCompleteSemaphore;
	VkPresentInfoKHR info = {};
	info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
	info.waitSemaphoreCount = 1;
	info.pWaitSemaphores = &render_complete_semaphore;
	info.swapchainCount = 1;
	info.pSwapchains = &wd->Swapchain;
	info.pImageIndices = &wd->FrameIndex;
	VkResult err = vkQueuePresentKHR(g_Queue, &info);
	if (err == VK_ERROR_OUT_OF_DATE_KHR || err == VK_SUBOPTIMAL_KHR)
		g_SwapChainRebuild = true;
	if (err == VK_ERROR_OUT_OF_DATE_KHR)
		return;
	if (err != VK_SUBOPTIMAL_KHR)
		check_vk_result(err);
	wd->SemaphoreIndex = (wd->SemaphoreIndex + 1) % wd->SemaphoreCount; // Now we can use the next set of semaphores
}

static constexpr const char* DOCKSPACE_WINDOW_NAME = "DockSpaceWindow";

static void glfw_error_callback(int error, const char* description)
{
	WL_CORE_ERROR_TAG("GLFW", "Error {}: {}", error, description);
}

namespace Walnut {

#include "Walnut/Embed/Walnut-Icon.embed"
#include "Walnut/Embed/WindowImages.embed"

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

		// Setup GLFW window
		glfwSetErrorCallback(glfw_error_callback);
		if (!glfwInit())
			FatalStartupError("Could not initialize GLFW");

		glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);

		glfwWindowHint(GLFW_RESIZABLE, m_Specification.WindowResizeable ? GLFW_TRUE : GLFW_FALSE);
		glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);

		m_WindowHandle = glfwCreateWindow(m_Specification.Width, m_Specification.Height, m_Specification.Name.c_str(), NULL, NULL);
		if (!m_WindowHandle)
			FatalStartupError("Could not create window");

		if (m_Specification.CenterWindow)
		{
			if (GLFWmonitor* primaryMonitor = glfwGetPrimaryMonitor())
			{
				const GLFWvidmode* videoMode = glfwGetVideoMode(primaryMonitor);

				int monitorX, monitorY;
				glfwGetMonitorPos(primaryMonitor, &monitorX, &monitorY);

				glfwSetWindowPos(m_WindowHandle,
					monitorX + (videoMode->width - (int)m_Specification.Width) / 2,
					monitorY + (videoMode->height - (int)m_Specification.Height) / 2);
			}
		}

		glfwSetWindowUserPointer(m_WindowHandle, this);

		if (m_Specification.CustomTitlebar)
		{
			const bool installed = m_Specification.UseDockspace &&
				InstallCustomTitlebar(m_WindowHandle, [this](int x, int y) { return IsTitleBarDragArea((float)x, (float)y); });

			if (!installed)
			{
				WL_CORE_WARN_TAG("Application", "Custom titlebar requires Windows and UseDockspace, using the native titlebar");
				m_Specification.CustomTitlebar = false;
			}
		}

		glfwShowWindow(m_WindowHandle);

		// Setup Vulkan
		if (!glfwVulkanSupported())
			FatalStartupError("Vulkan is not supported on this system");
		
		// Set icon
		GLFWimage icon;
		int channels;
		if (!m_Specification.IconPath.empty())
		{
			std::string iconPathStr = m_Specification.IconPath.string();
			icon.pixels = stbi_load(iconPathStr.c_str(), &icon.width, &icon.height, &channels, 4);
			if (icon.pixels)
			{
				glfwSetWindowIcon(m_WindowHandle, 1, &icon);
				stbi_image_free(icon.pixels);
			}
			else
			{
				WL_CORE_ERROR_TAG("Application", "Could not load window icon {}", iconPathStr);
			}
		}

		uint32_t extensions_count = 0;
		const char** extensions = glfwGetRequiredInstanceExtensions(&extensions_count);
		SetupVulkan(std::vector<const char*>(extensions, extensions + extensions_count));

		// Create Window Surface
		VkSurfaceKHR surface;
		VkResult err = glfwCreateWindowSurface(g_Instance, m_WindowHandle, g_Allocator, &surface);
		check_vk_result(err);

		// Create Framebuffers
		int w, h;
		glfwGetFramebufferSize(m_WindowHandle, &w, &h);
		ImGui_ImplVulkanH_Window* wd = &g_MainWindowData;
		SetupVulkanWindow(wd, surface, w, h);

		s_AllocatedCommandBuffers.resize(wd->ImageCount);
		s_LastSubmittedFrame.assign(wd->ImageCount, 0);

		// Setup Dear ImGui context
		IMGUI_CHECKVERSION();
		ImGui::CreateContext();
		ImGuiIO& io = ImGui::GetIO(); (void)io;
		io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;       // Enable Keyboard Controls
		//io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;      // Enable Gamepad Controls
		io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;           // Enable Docking
		io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;         // Enable Multi-Viewport / Platform Windows
		//io.ConfigViewportsNoAutoMerge = true;
		//io.ConfigViewportsNoTaskBarIcon = true;

		// Theme colors
		UI::SetHazelTheme();

		// Style
		ImGuiStyle& style = ImGui::GetStyle();
		style.WindowPadding = ImVec2(10.0f, 10.0f);
		style.FramePadding = ImVec2(8.0f, 6.0f);
		style.ItemSpacing = ImVec2(6.0f, 6.0f);
		style.ChildRounding = 6.0f;
		style.PopupRounding = 6.0f;
		style.FrameRounding = 6.0f;
		style.WindowTitleAlign = ImVec2(0.5f, 0.5f);

		// When viewports are enabled we tweak WindowRounding/WindowBg so platform windows can look identical to regular ones.
		if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
		{
			style.WindowRounding = 0.0f;
			style.Colors[ImGuiCol_WindowBg].w = 1.0f;
		}

		// Setup Platform/Renderer backends
		ImGui_ImplGlfw_InitForVulkan(m_WindowHandle, true);
		ImGui_ImplVulkan_InitInfo init_info = {};
		init_info.ApiVersion = VULKAN_API_VERSION;
		init_info.Instance = g_Instance;
		init_info.PhysicalDevice = g_PhysicalDevice;
		init_info.Device = g_Device;
		init_info.QueueFamily = g_QueueFamily;
		init_info.Queue = g_Queue;
		init_info.PipelineCache = g_PipelineCache;
		init_info.DescriptorPool = g_DescriptorPool;
		init_info.MinImageCount = g_MinImageCount;
		init_info.ImageCount = wd->ImageCount;
		init_info.PipelineInfoMain.RenderPass = wd->RenderPass;
		init_info.PipelineInfoMain.Subpass = 0;
		init_info.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
		init_info.Allocator = g_Allocator;
		init_info.CheckVkResultFn = check_vk_result;
		ImGui_ImplVulkan_Init(&init_info);

		// Load default font
		style.FontSizeBase = 20.0f;
		ImFontConfig fontConfig;
		fontConfig.FontDataOwnedByAtlas = false;
		ImFont* robotoFont = io.Fonts->AddFontFromMemoryTTF((void*)g_RobotoRegular, sizeof(g_RobotoRegular), 20.0f, &fontConfig);
		s_Fonts["Default"] = robotoFont;
		s_Fonts["Bold"] = io.Fonts->AddFontFromMemoryTTF((void*)g_RobotoBold, sizeof(g_RobotoBold), 20.0f, &fontConfig);
		s_Fonts["Italic"] = io.Fonts->AddFontFromMemoryTTF((void*)g_RobotoItalic, sizeof(g_RobotoItalic), 20.0f, &fontConfig);
		io.FontDefault = robotoFont;

		// Load images
		{
			uint32_t w, h;
			void* data = Image::Decode(g_WalnutIcon, sizeof(g_WalnutIcon), w, h);
			m_AppHeaderIcon = std::make_shared<Walnut::Image>(w, h, ImageFormat::RGBA, data);
			free(data);
		}
		{
			uint32_t w, h;
			void* data = Image::Decode(g_WindowMinimizeIcon, sizeof(g_WindowMinimizeIcon), w, h);
			m_IconMinimize = std::make_shared<Walnut::Image>(w, h, ImageFormat::RGBA, data);
			free(data);
		}
		{
			uint32_t w, h;
			void* data = Image::Decode(g_WindowMaximizeIcon, sizeof(g_WindowMaximizeIcon), w, h);
			m_IconMaximize = std::make_shared<Walnut::Image>(w, h, ImageFormat::RGBA, data);
			free(data);
		}
		{
			uint32_t w, h;
			void* data = Image::Decode(g_WindowRestoreIcon, sizeof(g_WindowRestoreIcon), w, h);
			m_IconRestore = std::make_shared<Walnut::Image>(w, h, ImageFormat::RGBA, data);
			free(data);
		}
		{
			uint32_t w, h;
			void* data = Image::Decode(g_WindowCloseIcon, sizeof(g_WindowCloseIcon), w, h);
			m_IconClose = std::make_shared<Walnut::Image>(w, h, ImageFormat::RGBA, data);
			free(data);
		}

	}

	void Application::Shutdown()
	{
		for (auto& layer : m_LayerStack)
			layer->OnDetach();

		m_LayerStack.clear();

		// These can keep layers and their resources alive
		m_MenubarCallback = nullptr;
		{
			std::scoped_lock<std::mutex> lock(m_EventQueueMutex);
			m_EventQueue = {};
		}

		// Release resources
		// NOTE(Yan): to avoid doing this manually, we shouldn't
		//            store resources in this Application class
		m_AppHeaderIcon.reset();
		m_IconClose.reset();
		m_IconMinimize.reset();
		m_IconMaximize.reset();
		m_IconRestore.reset();

		// Cleanup
		VkResult err = vkDeviceWaitIdle(g_Device);
		check_vk_result(err);

		FreeResources(UINT64_MAX);
		s_AllocatedCommandBuffers.clear();
		s_LastSubmittedFrame.clear();
		s_Fonts.clear();

		ImGui_ImplVulkan_Shutdown();
		ImGui_ImplGlfw_Shutdown();
		ImGui::DestroyContext();
		RemoveCustomTitlebar(m_WindowHandle);

		CleanupVulkanWindow();
		CleanupVulkan();

		glfwDestroyWindow(m_WindowHandle);
		glfwTerminate();

		g_ApplicationRunning = false;

		Log::Shutdown();
	}

	void Application::UI_DrawTitlebar(float& outTitlebarHeight)
	{
		const float titlebarHeight = 58.0f;
		const ImVec2 windowPadding = ImGui::GetCurrentWindow()->WindowPadding;

		ImGui::SetCursorPos(windowPadding);
		const ImVec2 titlebarMin = ImGui::GetCursorScreenPos();
		const ImVec2 titlebarMax = { titlebarMin.x + ImGui::GetWindowWidth() - windowPadding.x * 2.0f,
									 titlebarMin.y + titlebarHeight };

		auto* drawList = ImGui::GetWindowDrawList();
		drawList->AddRectFilled(titlebarMin, titlebarMax, UI::Colors::Theme::titlebar);

		// Logo
		const float logoSize = 48.0f;
		const ImVec2 logoMin = { titlebarMin.x + 16.0f, titlebarMin.y + 5.0f };
		drawList->AddImage(m_AppHeaderIcon->GetDescriptorSet(), logoMin, { logoMin.x + logoSize, logoMin.y + logoSize });

		// Centered window title
		{
			const ImVec2 textSize = ImGui::CalcTextSize(m_Specification.Name.c_str());
			const ImVec2 textMin = { (titlebarMin.x + titlebarMax.x - textSize.x) * 0.5f, titlebarMin.y + 8.0f };
			drawList->AddText(textMin, UI::Colors::Theme::text, m_Specification.Name.c_str());
		}

		// Menubar
		ImRect menubarRect(titlebarMin, titlebarMin);
		if (m_MenubarCallback)
		{
			ImGui::SetCursorPos(ImVec2(16.0f * 2.0f + logoSize + windowPadding.x, 6.0f));
			UI_DrawMenubar();
			menubarRect = UI::GetItemRect();
		}

		// Window buttons, from right to left
		const ImU32 buttonColN = UI::Colors::ColorWithMultipliedValue(UI::Colors::Theme::text, 0.9f);
		const ImU32 buttonColH = UI::Colors::ColorWithMultipliedValue(UI::Colors::Theme::text, 1.2f);
		const ImU32 buttonColP = UI::Colors::Theme::textDarker;
		const float buttonSize = 14.0f;
		const float buttonSpacing = 16.0f;

		ImVec2 buttonMin = { titlebarMax.x - 12.0f - buttonSize, titlebarMin.y + 16.0f };

		// Close
		ImGui::SetCursorScreenPos(buttonMin);
		if (ImGui::InvisibleButton("Close", ImVec2(buttonSize, buttonSize)))
			Close();
		UI::DrawButtonImage(m_IconClose, UI::Colors::Theme::text, UI::Colors::ColorWithMultipliedValue(UI::Colors::Theme::text, 1.4f), buttonColP);

		// Maximize/restore
		if (m_Specification.WindowResizeable)
		{
			const bool isMaximized = IsMaximized();

			buttonMin.x -= buttonSize + buttonSpacing;
			ImGui::SetCursorScreenPos(buttonMin);
			if (ImGui::InvisibleButton("Maximize", ImVec2(buttonSize, buttonSize)))
			{
				QueueEvent([isMaximized, windowHandle = m_WindowHandle]()
				{
					if (isMaximized)
						glfwRestoreWindow(windowHandle);
					else
						glfwMaximizeWindow(windowHandle);
				});
			}
			UI::DrawButtonImage(isMaximized ? m_IconRestore : m_IconMaximize, buttonColN, buttonColH, buttonColP);
		}

		// Minimize
		{
			buttonMin.x -= buttonSize + buttonSpacing;
			ImGui::SetCursorScreenPos(buttonMin);
			if (ImGui::InvisibleButton("Minimize", ImVec2(buttonSize, buttonSize)))
				QueueEvent([windowHandle = m_WindowHandle]() { glfwIconifyWindow(windowHandle); });

			const float padY = (buttonSize - (float)m_IconMinimize->GetHeight()) / 2.0f;
			UI::DrawButtonImage(m_IconMinimize, buttonColN, buttonColH, buttonColP, UI::RectExpanded(UI::GetItemRect(), 0.0f, -padY));
		}

		// Everything that isn't a control can be used to drag the window. Stored relative to the
		// window, because that's what the hit test uses.
		const ImVec2 viewportPos = ImGui::GetMainViewport()->Pos;
		const ImVec2 dragMax = { buttonMin.x - buttonSpacing * 0.5f, titlebarMax.y };
		m_TitlebarDragRect = UI::RectOffset(ImRect(titlebarMin, dragMax), -viewportPos.x, -viewportPos.y);
		m_TitlebarMenubarRect = UI::RectOffset(menubarRect, -viewportPos.x, -viewportPos.y);

		outTitlebarHeight = titlebarHeight;
	}

	bool Application::IsTitleBarDragArea(float x, float y) const
	{
		const ImVec2 position(x, y);
		if (!m_TitlebarDragRect.Contains(position) || m_TitlebarMenubarRect.Contains(position))
			return false;

		// Let ImGui handle the mouse if a popup is open (so clicking closes it), or if another
		// ImGui window is on top of the titlebar
		if (ImGui::IsPopupOpen((const char*)nullptr, ImGuiPopupFlags_AnyPopup))
			return false;

		const ImVec2 viewportPos = ImGui::GetMainViewport()->Pos;
		ImGuiWindow* hoveredWindow = nullptr;
		ImGui::FindHoveredWindowEx(ImVec2(viewportPos.x + x, viewportPos.y + y), true, &hoveredWindow, nullptr);
		return hoveredWindow && strcmp(hoveredWindow->Name, DOCKSPACE_WINDOW_NAME) == 0;
	}

	bool Application::IsTitleBarHovered() const
	{
		if (!m_Specification.CustomTitlebar || !glfwGetWindowAttrib(m_WindowHandle, GLFW_HOVERED))
			return false;

		double x, y;
		glfwGetCursorPos(m_WindowHandle, &x, &y);
		return IsTitleBarDragArea((float)x, (float)y);
	}

	void Application::UI_DrawMenubar()
	{
		if (!m_MenubarCallback)
			return;

		if (m_Specification.CustomTitlebar)
		{
			const ImRect menuBarRect = { ImGui::GetCursorPos(), { ImGui::GetContentRegionAvail().x + ImGui::GetCursorScreenPos().x, ImGui::GetFrameHeightWithSpacing() } };

			ImGui::BeginGroup();
			if (UI::BeginMenubar(menuBarRect))
			{
				m_MenubarCallback();
			}

			UI::EndMenubar();
			ImGui::EndGroup();

		}
		else
		{
			if (ImGui::BeginMenuBar())
			{
				m_MenubarCallback();
				ImGui::EndMenuBar();
			}
		}
	}

	void Application::Run()
	{
		m_Running = true;

		ImGui_ImplVulkanH_Window* wd = &g_MainWindowData;
		ImVec4 clear_color = ImVec4(0.45f, 0.55f, 0.60f, 1.00f);
		ImGuiIO& io = ImGui::GetIO();

		// Main loop
		while (!glfwWindowShouldClose(m_WindowHandle) && m_Running)
		{
			// Poll and handle events (inputs, window resize, etc.)
			// You can read the io.WantCaptureMouse, io.WantCaptureKeyboard flags to tell if dear imgui wants to use your inputs.
			// - When io.WantCaptureMouse is true, do not dispatch mouse input data to your main application.
			// - When io.WantCaptureKeyboard is true, do not dispatch keyboard input data to your main application.
			// Generally you may always pass all inputs to dear imgui, and hide them from your application based on those two flags.
			glfwPollEvents();

			// Process custom event queue. Events run without holding the lock, so they can queue further events.
			std::queue<std::function<void()>> events;
			{
				std::scoped_lock<std::mutex> lock(m_EventQueueMutex);
				events.swap(m_EventQueue);
			}
			for (; !events.empty(); events.pop())
				events.front()();

			for (auto& layer : m_LayerStack)
				layer->OnUpdate(m_TimeStep);

			// Resize swap chain?
			int width, height;
			glfwGetFramebufferSize(m_WindowHandle, &width, &height);
			if (width > 0 && height > 0 && (g_SwapChainRebuild || wd->Width != width || wd->Height != height))
			{
				ImGui_ImplVulkan_SetMinImageCount(g_MinImageCount);
				ImGui_ImplVulkanH_CreateOrResizeWindow(g_Instance, g_PhysicalDevice, g_Device, wd, g_QueueFamily, g_Allocator, width, height, g_MinImageCount, 0);
				wd->FrameIndex = 0;

				// The device is idle and all command pools have been destroyed
				s_AllocatedCommandBuffers.clear();
				s_AllocatedCommandBuffers.resize(wd->ImageCount);
				s_LastSubmittedFrame.assign(wd->ImageCount, s_SubmittedFrameCount);

				g_SwapChainRebuild = false;
			}

			// Start the Dear ImGui frame
			ImGui_ImplVulkan_NewFrame();
			ImGui_ImplGlfw_NewFrame();
			ImGui::NewFrame();

			if (m_Specification.UseDockspace)
			{
				// We are using the ImGuiWindowFlags_NoDocking flag to make the parent window not dockable into,
				// because it would be confusing to have two docking targets within each others.
				ImGuiWindowFlags window_flags = ImGuiWindowFlags_NoDocking;

				ImGuiViewport* viewport = ImGui::GetMainViewport();
				ImGui::SetNextWindowPos(viewport->Pos);
				ImGui::SetNextWindowSize(viewport->Size);
				ImGui::SetNextWindowViewport(viewport->ID);
				ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
				ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
				window_flags |= ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove;
				window_flags |= ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus;
				if (!m_Specification.CustomTitlebar && m_MenubarCallback)
					window_flags |= ImGuiWindowFlags_MenuBar;

				const bool isMaximized = IsMaximized();

				ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(1.0f, 1.0f));
				ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 3.0f);

				ImGui::PushStyleColor(ImGuiCol_MenuBarBg, ImVec4{ 0.0f, 0.0f, 0.0f, 0.0f });
				ImGui::Begin(DOCKSPACE_WINDOW_NAME, nullptr, window_flags);
				ImGui::PopStyleColor(); // MenuBarBg
				ImGui::PopStyleVar(2);

				ImGui::PopStyleVar(2);

				{
					ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(50, 50, 50, 255));
					// Draw window border if the window is not maximized
					if (!isMaximized)
						UI::RenderWindowOuterBorders(ImGui::GetCurrentWindow());

					ImGui::PopStyleColor(); // ImGuiCol_Border
				}
				
				if (m_Specification.CustomTitlebar)
				{
					float titleBarHeight;
					UI_DrawTitlebar(titleBarHeight);
					ImGui::SetCursorPosY(titleBarHeight);

				}

				// Dockspace
				ImGuiIO& io = ImGui::GetIO();
				ImGuiStyle& style = ImGui::GetStyle();
				float minWinSizeX = style.WindowMinSize.x;
				style.WindowMinSize.x = 370.0f;
				ImGui::DockSpace(ImGui::GetID("MyDockspace"));
				style.WindowMinSize.x = minWinSizeX;

				if (!m_Specification.CustomTitlebar)
					UI_DrawMenubar();

				for (auto& layer : m_LayerStack)
					layer->OnUIRender();

				ImGui::End();
			}
			else
			{
				// No dockspace - just render windows
				for (auto& layer : m_LayerStack)
					layer->OnUIRender();
			}

			// Rendering
			ImGui::Render();
			ImDrawData* main_draw_data = ImGui::GetDrawData();
			const bool main_is_minimized = (main_draw_data->DisplaySize.x <= 0.0f || main_draw_data->DisplaySize.y <= 0.0f);
			wd->ClearValue.color.float32[0] = clear_color.x * clear_color.w;
			wd->ClearValue.color.float32[1] = clear_color.y * clear_color.w;
			wd->ClearValue.color.float32[2] = clear_color.z * clear_color.w;
			wd->ClearValue.color.float32[3] = clear_color.w;
			if (!main_is_minimized)
				FrameRender(this, wd, main_draw_data);

			// Update and Render additional Platform Windows
			if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
			{
				ImGui::UpdatePlatformWindows();
				ImGui::RenderPlatformWindowsDefault();
			}

			// Present Main Platform Window
			if (!main_is_minimized)
				FramePresent(wd);
			else
				std::this_thread::sleep_for(std::chrono::milliseconds(5));

			const double time = glfwGetTime();
			m_FrameTime = (float)(time - m_LastFrameTime);
			m_TimeStep = glm::min<float>(m_FrameTime, 0.0333f);
			m_LastFrameTime = time;
		}

	}

	void Application::SetMenubarCallback(const std::function<void()>& menubarCallback)
	{
		if (!m_Specification.UseDockspace)
			WL_CORE_WARN_TAG("Application", "Application::SetMenubarCallback - ApplicationSpecification::UseDockspace is false, so the menubar will not be visible.");

		m_MenubarCallback = menubarCallback;
	}

	void Application::Close()
	{
		m_Running = false;
	}

	bool Application::IsMaximized() const
	{
		return (bool)glfwGetWindowAttrib(m_WindowHandle, GLFW_MAXIMIZED);
	}

	float Application::GetTime()
	{
		return (float)glfwGetTime();
	}

	VkInstance Application::GetInstance()
	{
		return g_Instance;
	}

	VkPhysicalDevice Application::GetPhysicalDevice()
	{
		return g_PhysicalDevice;
	}

	VkDevice Application::GetDevice()
	{
		return g_Device;
	}

	VkCommandBuffer Application::GetCommandBuffer(bool begin)
	{
		ImGui_ImplVulkanH_Window* wd = &g_MainWindowData;

		// Use any command queue
		VkCommandPool command_pool = wd->Frames[wd->FrameIndex].CommandPool;

		VkCommandBufferAllocateInfo cmdBufAllocateInfo = {};
		cmdBufAllocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
		cmdBufAllocateInfo.commandPool = command_pool;
		cmdBufAllocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		cmdBufAllocateInfo.commandBufferCount = 1;

		VkCommandBuffer& command_buffer = s_AllocatedCommandBuffers[wd->FrameIndex].emplace_back();
		auto err = vkAllocateCommandBuffers(g_Device, &cmdBufAllocateInfo, &command_buffer);

		VkCommandBufferBeginInfo begin_info = {};
		begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
		begin_info.flags |= VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
		err = vkBeginCommandBuffer(command_buffer, &begin_info);
		check_vk_result(err);

		return command_buffer;
	}

	void Application::FlushCommandBuffer(VkCommandBuffer commandBuffer)
	{
		const uint64_t DEFAULT_FENCE_TIMEOUT = 100000000000;

		VkSubmitInfo end_info = {};
		end_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
		end_info.commandBufferCount = 1;
		end_info.pCommandBuffers = &commandBuffer;
		auto err = vkEndCommandBuffer(commandBuffer);
		check_vk_result(err);

		// Create fence to ensure that the command buffer has finished executing
		VkFenceCreateInfo fenceCreateInfo = {};
		fenceCreateInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
		fenceCreateInfo.flags = 0;
		VkFence fence;
		err = vkCreateFence(g_Device, &fenceCreateInfo, nullptr, &fence);
		check_vk_result(err);

		err = vkQueueSubmit(g_Queue, 1, &end_info, fence);
		check_vk_result(err);

		err = vkWaitForFences(g_Device, 1, &fence, VK_TRUE, DEFAULT_FENCE_TIMEOUT);
		check_vk_result(err);

		vkDestroyFence(g_Device, fence, nullptr);
	}


	void Application::SubmitResourceFree(std::function<void()>&& func)
	{
		// The resource could still be used by the frame that is being built right now, including by additional
		// platform windows. Those are submitted after the main window, so wait for the frame after that.
		s_ResourceFreeQueue.push_back({ s_SubmittedFrameCount + 2, std::move(func) });
	}

	ImFont* Application::GetFont(const std::string& name)
	{
		if (!s_Fonts.contains(name))
			return nullptr;

		return s_Fonts.at(name);
	}

	ImGui_ImplVulkanH_Window* Application::GetMainWindowData()
	{
		return &g_MainWindowData;
	}

	VkCommandBuffer Application::GetActiveCommandBuffer()
	{
		return s_ActiveCommandBuffer;
	}

}
