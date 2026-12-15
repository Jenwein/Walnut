project "yaml-cpp"
   kind "StaticLib"
   language "C++"
   cppdialect "C++17"
   staticruntime "off"
   warnings "off"

   files
   {
      "../yaml-cpp/src/**.h",
      "../yaml-cpp/src/**.cpp",
      "../yaml-cpp/include/**.h",
   }

   includedirs { "../yaml-cpp/include" }

   defines { "YAML_CPP_STATIC_DEFINE" }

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
