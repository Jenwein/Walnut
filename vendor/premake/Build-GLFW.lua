project "GLFW"
   kind "StaticLib"
   language "C"
   cdialect "C99"
   staticruntime "off"
   warnings "off"

   files
   {
      "../glfw/include/GLFW/glfw3.h",
      "../glfw/include/GLFW/glfw3native.h",

      "../glfw/src/internal.h",
      "../glfw/src/platform.h",
      "../glfw/src/mappings.h",
      "../glfw/src/context.c",
      "../glfw/src/init.c",
      "../glfw/src/input.c",
      "../glfw/src/monitor.c",
      "../glfw/src/platform.c",
      "../glfw/src/vulkan.c",
      "../glfw/src/window.c",
      "../glfw/src/egl_context.c",
      "../glfw/src/osmesa_context.c",

      "../glfw/src/null_platform.h",
      "../glfw/src/null_joystick.h",
      "../glfw/src/null_init.c",
      "../glfw/src/null_joystick.c",
      "../glfw/src/null_monitor.c",
      "../glfw/src/null_window.c",
   }

   includedirs { "../glfw/include" }

   targetdir ("%{wks.location}/bin/" .. outputdir .. "/%{prj.name}")
   objdir ("%{wks.location}/bin-int/" .. outputdir .. "/%{prj.name}")

   filter "system:windows"
      systemversion "latest"
      defines { "_GLFW_WIN32", "_CRT_SECURE_NO_WARNINGS", "UNICODE", "_UNICODE" }
      files
      {
         "../glfw/src/win32_platform.h",
         "../glfw/src/win32_joystick.h",
         "../glfw/src/win32_thread.h",
         "../glfw/src/win32_time.h",
         "../glfw/src/win32_init.c",
         "../glfw/src/win32_joystick.c",
         "../glfw/src/win32_module.c",
         "../glfw/src/win32_monitor.c",
         "../glfw/src/win32_thread.c",
         "../glfw/src/win32_time.c",
         "../glfw/src/win32_window.c",
         "../glfw/src/wgl_context.c",
      }

   filter "system:linux"
      pic "On"
      defines { "_GLFW_X11", "_DEFAULT_SOURCE" }
      files
      {
         "../glfw/src/x11_platform.h",
         "../glfw/src/x11_init.c",
         "../glfw/src/x11_monitor.c",
         "../glfw/src/x11_window.c",
         "../glfw/src/xkb_unicode.c",
         "../glfw/src/glx_context.c",
         "../glfw/src/linux_joystick.c",
         "../glfw/src/posix_module.c",
         "../glfw/src/posix_poll.c",
         "../glfw/src/posix_thread.c",
         "../glfw/src/posix_time.c",
      }

   filter "configurations:Debug"
      runtime "Debug"
      symbols "On"

   filter "configurations:Release"
      runtime "Release"
      optimize "On"
      symbols "On"

   filter "configurations:Dist"
      runtime "Release"
      optimize "On"
      symbols "Off"
