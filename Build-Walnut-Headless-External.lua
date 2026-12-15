-- WalnutExternal-Headless.lua

IncludeDir = {}
IncludeDir["glm"] = "../vendor/glm"
IncludeDir["spdlog"] = "../vendor/spdlog/include"

group "Dependencies"
   include "vendor/premake/Build-yaml-cpp.lua"
group ""

group "Core"
    include "Walnut/Build-Walnut-Headless.lua"

    -- Optional modules
    if os.isfile("Walnut-Modules/Walnut-Networking/Build-Walnut-Networking.lua") then
        include "Walnut-Modules/Walnut-Networking/Build-Walnut-Networking.lua"
    end
group ""