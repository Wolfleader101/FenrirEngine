// RendererConfig read from a project file (ADR-0084): Project::Get<T> fills it over its code defaults, through the
// description FenrirRenderer generates.

#include <memory>

#include <catch2/catch_test_macros.hpp>

#include "FenrirAssets/Project.hpp"
#include "FenrirRenderer/Generated/FenrirRendererTypes.hpp"
#include "FenrirRenderer/Renderer.hpp"
#include "RecordingLogger.hpp"

TEST_CASE("A project file fills RendererConfig over its code defaults", "[renderer][project]")
{
    auto messages = std::make_shared<RendererTest::LoggedMessages>();
    RendererTest::RecordingLogger logger(messages);
    Fenrir::Project project = Fenrir::Project::Load(FENRIR_RENDERER_PROJECT_FIXTURE, {}, logger);

    const Fenrir::RendererConfig config = project.Get<Fenrir::RendererConfig>();

    INFO("the file reads with no diagnostic");
    REQUIRE(project.Diagnostics().empty());
    INFO("an enumerator by its name");
    REQUIRE(config.vsync == Fenrir::Vsync::Off);
    INFO("a number and an optional");
    REQUIRE(config.msaa == 4);
    REQUIRE(config.debugValidation == false);
    REQUIRE(config.shadowCascades == 2);
    INFO("a field the file leaves keeps its default");
    REQUIRE(config.framesInFlight == 2);
}
