// ScriptingConfig read from a project file (ADR-0084): Project::Get<T> fills it over its code defaults, through the
// description FenrirScripting generates, its paths resolved against the file's directory.

#include <filesystem>

#include <catch2/catch_test_macros.hpp>

#include "FenrirAssets/Project.hpp"
#include "FenrirScripting/Generated/FenrirScriptingTypes.hpp"
#include "FenrirScripting/Scripting.hpp"
#include "Support/HeadlessApp.hpp"

TEST_CASE("A project file fills ScriptingConfig over its code defaults", "[scripting][project]")
{
    Fenrir::Testing::RecordingLogger logger;
    const std::filesystem::path file = FENRIR_SCRIPTING_PROJECT_FIXTURE;
    Fenrir::Project project = Fenrir::Project::Load(file, {}, logger);

    const Fenrir::ScriptingConfig config = project.Get<Fenrir::ScriptingConfig>();

    INFO("the file reads with no diagnostic");
    REQUIRE(project.Diagnostics().empty());
    INFO("a relative path resolves against the project file's directory");
    REQUIRE(config.scriptAssembly.lexically_normal() ==
            (std::filesystem::absolute(file).parent_path() / "scripts/Game.dll").lexically_normal());
    INFO("a bool and a whole number of milliseconds");
    REQUIRE_FALSE(config.hotReload);
    REQUIRE(config.reloadInterval == 50);
    INFO("a field the file leaves keeps its default");
    REQUIRE(config.reloadDebounce == 400);
}
