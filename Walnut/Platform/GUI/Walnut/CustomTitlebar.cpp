#include "CustomTitlebar.h"

#ifdef WL_PLATFORM_WINDOWS

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

#include <windowsx.h>

#include <memory>
#include <unordered_map>

namespace Walnut {

	struct TitlebarHook
	{
		WNDPROC PreviousWndProc = nullptr;
		TitlebarHitTestCallback HitTestCallback;
	};

	static std::unordered_map<HWND, std::unique_ptr<TitlebarHook>> s_TitlebarHooks;

	static int GetVerticalFrameThickness(HWND hWnd)
	{
		const UINT dpi = GetDpiForWindow(hWnd);
		return GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
	}

	static LRESULT CALLBACK TitlebarWndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
	{
		auto it = s_TitlebarHooks.find(hWnd);
		if (it == s_TitlebarHooks.end())
			return DefWindowProcW(hWnd, message, wParam, lParam);

		const TitlebarHook& hook = *it->second;

		switch (message)
		{
			case WM_NCCALCSIZE:
			{
				if (!wParam)
					break;

				// Keep the default left, right and bottom frame, but remove the titlebar
				RECT& clientRect = ((NCCALCSIZE_PARAMS*)lParam)->rgrc[0];
				const LONG windowTop = clientRect.top;
				CallWindowProcW(hook.PreviousWndProc, hWnd, message, wParam, lParam);
				clientRect.top = windowTop;

				// Maximized windows extend past the monitor by the thickness of their frame
				if (IsZoomed(hWnd))
					clientRect.top += GetVerticalFrameThickness(hWnd);

				return 0;
			}
			case WM_NCHITTEST:
			{
				// The default handler takes care of the remaining native frame
				const LRESULT hit = CallWindowProcW(hook.PreviousWndProc, hWnd, message, wParam, lParam);
				if (hit != HTCLIENT)
					return hit;

				POINT position = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
				ScreenToClient(hWnd, &position);

				const bool resizeable = GetWindowLongPtrW(hWnd, GWL_STYLE) & WS_THICKFRAME;
				if (resizeable && !IsZoomed(hWnd) && position.y < GetVerticalFrameThickness(hWnd))
					return HTTOP;

				return hook.HitTestCallback(position.x, position.y) ? HTCAPTION : HTCLIENT;
			}
		}

		return CallWindowProcW(hook.PreviousWndProc, hWnd, message, wParam, lParam);
	}

	bool InstallCustomTitlebar(GLFWwindow* window, const TitlebarHitTestCallback& hitTestCallback)
	{
		HWND hWnd = glfwGetWin32Window(window);
		if (!hWnd || s_TitlebarHooks.contains(hWnd))
			return false;

		auto hook = std::make_unique<TitlebarHook>();
		hook->PreviousWndProc = (WNDPROC)GetWindowLongPtrW(hWnd, GWLP_WNDPROC);
		hook->HitTestCallback = hitTestCallback;
		s_TitlebarHooks[hWnd] = std::move(hook);

		SetWindowLongPtrW(hWnd, GWLP_WNDPROC, (LONG_PTR)TitlebarWndProc);

		// Make Windows recalculate the client area
		SetWindowPos(hWnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
		return true;
	}

	void RemoveCustomTitlebar(GLFWwindow* window)
	{
		HWND hWnd = glfwGetWin32Window(window);
		auto it = s_TitlebarHooks.find(hWnd);
		if (it == s_TitlebarHooks.end())
			return;

		SetWindowLongPtrW(hWnd, GWLP_WNDPROC, (LONG_PTR)it->second->PreviousWndProc);
		s_TitlebarHooks.erase(it);
	}

}

#else

namespace Walnut {

	bool InstallCustomTitlebar(GLFWwindow* window, const TitlebarHitTestCallback& hitTestCallback)
	{
		return false;
	}

	void RemoveCustomTitlebar(GLFWwindow* window)
	{
	}

}

#endif
