project "ImGui"
   kind "StaticLib"
   language "C++"
   cppdialect "C++17"
   staticruntime "off"
   warnings "off"

   files
   {
      "../imgui/imconfig.h",
      "../imgui/imgui.h",
      "../imgui/imgui_internal.h",
      "../imgui/imstb_rectpack.h",
      "../imgui/imstb_textedit.h",
      "../imgui/imstb_truetype.h",

      "../imgui/imgui.cpp",
      "../imgui/imgui_demo.cpp",
      "../imgui/imgui_draw.cpp",
      "../imgui/imgui_tables.cpp",
      "../imgui/imgui_widgets.cpp",
   }

   includedirs { "../imgui" }

   targetdir ("%{wks.location}/bin/" .. outputdir .. "/%{prj.name}")
   objdir ("%{wks.location}/bin-int/" .. outputdir .. "/%{prj.name}")

   filter "system:windows"
      systemversion "latest"

   filter "system:linux"
      pic "On"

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
