#pragma once

// The demo scaffold's scripting, built only with FENRIR_ENABLE_SCRIPTING (FENRIR_DEMO_SCRIPTING): the extensions a demo
// app's C# scripts run with.

#include <filesystem>
#include <vector>

#include "FenrirAssets/Project.hpp"
#include "FenrirScripting/Scripting.hpp"
#include "FenrirScripting/ScriptingExtension.hpp"

namespace FenrirDemo::Detail
{
    /**
     * @brief Every scripting extension of the packages the scaffold installs (Input, Window, Assets, Renderer,
     * DebugDrawing, and Text, Painting and UI where FenrirUI's is built), in the order their contracts build on each
     * other, then the scaffold's own: the Fenrir.Demo assembly, with the
     * CSharpScene marker as a read-only scene resource and DemoSceneClickEvent as a native event.
     */
    [[nodiscard]] std::vector<Fenrir::ScriptingExtension> DemoScriptingExtensions();

    /**
     * @brief The scripting config the project gives over the scaffold's defaults: `scriptAssembly`, the app's
     * (DemoConfig::scriptAssembly), beside the running executable, where fenrir_add_demo_app puts the scripts, not
     * beside the asset root, which a project may move. One the project file sets is relative to that file.
     */
    [[nodiscard]] Fenrir::ScriptingConfig DemoScriptingConfig(Fenrir::Project& project,
                                                              const std::filesystem::path& scriptAssembly);
} // namespace FenrirDemo::Detail
