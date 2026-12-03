// WindowConfig read from a project file (ADR-0084): Project::Get<T> fills it over its code defaults, through the
// description FenrirWindow generates.

#include <memory>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "FenrirAssets/Project.hpp"
#include "FenrirWindow/Generated/FenrirWindowTypes.hpp"
#include "FenrirWindow/WindowTypes.hpp"
#include "WindowTestApp.hpp"

TEST_CASE("A project file fills WindowConfig over its code defaults", "[window][project]")
{
    auto errors = std::make_shared<std::vector<std::string>>();
    WindowTests::RecordingLogger logger(errors);
    Fenrir::Project project = Fenrir::Project::Load(FENRIR_WINDOW_PROJECT_FIXTURE, {}, logger);

    const Fenrir::WindowConfig config = project.Get<Fenrir::WindowConfig>();

    INFO("the file reads with no diagnostic");
    REQUIRE(project.Diagnostics().empty());
    INFO("each field the file sets replaces its default");
    REQUIRE(config.title == "From the project");
    REQUIRE_FALSE(config.visible);
    REQUIRE_THAT(config.minimisedFrameSleep, Catch::Matchers::WithinAbs(0.02, 1e-9));
    INFO("a field the file leaves keeps its default");
    REQUIRE(config.stopOnMainWindowClose);
}
