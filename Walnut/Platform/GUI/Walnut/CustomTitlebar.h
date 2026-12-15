#pragma once

#include <functional>

struct GLFWwindow;

namespace Walnut {

	// Returns true if the given client-space position should behave like a native titlebar
	// (drag to move, double click to maximize, window snapping).
	using TitlebarHitTestCallback = std::function<bool(int x, int y)>;

	// Extends the client area of the window over its native titlebar, keeping native resizing,
	// snapping and shadows. Returns false if this isn't supported on the current platform, in which
	// case the window keeps its native titlebar.
	//
	// Install before ImGui_ImplGlfw_Init and remove after ImGui_ImplGlfw_Shutdown, because the ImGui
	// backend also hooks into the window procedure.
	bool InstallCustomTitlebar(GLFWwindow* window, const TitlebarHitTestCallback& hitTestCallback);
	void RemoveCustomTitlebar(GLFWwindow* window);

}
