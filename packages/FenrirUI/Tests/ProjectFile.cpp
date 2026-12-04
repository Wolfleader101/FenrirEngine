// UISettings read from a project file (ADR-0084): Project::Get<T> fills it over its code defaults, through the
// description FenrirUI generates.

#include <catch2/catch_test_macros.hpp>

#include "FenrirAssets/Project.hpp"
#include "FenrirUI/Generated/FenrirUITypes.hpp"
#include "FenrirUI/UI.hpp"
#include "UITestApp.hpp"

TEST_CASE("A project file fills UISettings over its code defaults", "[ui][project]")
{
    UITest::SilentLogger logger;
    Fenrir::Project project = Fenrir::Project::Load(FENRIR_UI_PROJECT_FIXTURE, {}, logger);

    const Fenrir::UISettings settings = project.Get<Fenrir::UISettings>();

    INFO("the file reads with no diagnostic");
    REQUIRE(project.Diagnostics().empty());
    INFO("each field the file sets replaces its default");
    REQUIRE_FALSE(settings.offscreenGroups);
    REQUIRE_FALSE(settings.antiAliasing);
}
