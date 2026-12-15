# Walnut

Walnut is a simple application framework built with Dear ImGui and designed to be used with Vulkan - basically this means you can seamlessly blend real-time Vulkan rendering with a great UI library to build desktop applications. The plan is to expand Walnut to include common utilities to make immediate-mode desktop apps and simple Vulkan applications.

Walnut currently supports Windows. This repository is a fork of [StudioCherno/Walnut](https://github.com/StudioCherno/Walnut), based on its `dev` branch.

![WalnutExample](https://hazelengine.com/images/ForestLauncherScreenshot.jpg)
_<center>Forest Launcher - an application made with Walnut</center>_

## Requirements
- Visual Studio 2022 or newer with the "Desktop development with C++" workload and the MSVC v143 toolset
- [Vulkan SDK](https://vulkan.lunarg.com/sdk/home#windows), with the `VULKAN_SDK` environment variable set (the installer does this)

## Getting Started
Clone the repository including its submodules:

```
git clone --recursive https://github.com/Jenwein/Walnut
```

Run `scripts/Setup-ExampleProject.bat` to generate `WalnutApp.sln`, then open it and run the WalnutApp project to see a basic example (code in `WalnutApp/src/WalnutApp.cpp`). Run the script again after adding or removing source files.

Build output goes to `bin/` and `bin-int/`. Applications log to `logs/` in their working directory. There are three configurations:
- `Debug` - no optimization, Vulkan validation messages are logged
- `Release` - optimized
- `Dist` - optimized, without a console window

## Using Walnut in your own application
Add this repository as a submodule and include one of these scripts in your Premake workspace. The workspace has to define `outputdir`, see `Build-Walnut-ExampleProject.lua`.
- `Build-Walnut-External.lua` - the GUI framework, link against `Walnut`
- `Build-Walnut-Headless-External.lua` - applications without a window, such as servers, link against `Walnut-Headless`

`WalnutApp/Build-Walnut-App.lua` shows the required include directories and defines.

### 3rd party libraries
- [Dear ImGui](https://github.com/ocornut/imgui)
- [GLFW](https://github.com/glfw/glfw)
- [stb_image](https://github.com/nothings/stb)
- [GLM](https://github.com/g-truc/glm) (included for convenience)
- [spdlog](https://github.com/gabime/spdlog)
- [yaml-cpp](https://github.com/jbeder/yaml-cpp)
- [Walnut-Networking](https://github.com/StudioCherno/Walnut-Networking)

### Additional
- Walnut uses the [Roboto](https://fonts.google.com/specimen/Roboto) font ([Apache License, Version 2.0](https://www.apache.org/licenses/LICENSE-2.0))
