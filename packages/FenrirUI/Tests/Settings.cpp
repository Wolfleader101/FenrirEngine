// UISettings as a described settings type (ADR-0084, ADR-0074): its description, reached through Describe<T> with no
// App, reads a project file's tree into every field, and UI::Install registers it with the app's type registry.

#include <catch2/catch_test_macros.hpp>

#include "FenrirSerialisation/Bridge.hpp"
#include "FenrirSerialisation/Text.hpp"
#include "FenrirTypes/TypeRegistry.hpp"
#include "FenrirUI/Generated/FenrirUITypes.hpp"
#include "FenrirUI/UI.hpp"
#include "UITestApp.hpp"

using namespace Fenrir;

TEST_CASE("UISettings is described in the settings role", "[ui][types]")
{
    const TypeDescription& description = Describe<UISettings>::Description();

    INFO("the description should name UISettings, not " << description.name);
    REQUIRE(description.name == "Fenrir::UISettings");
    INFO("UISettings should be a settings type");
    REQUIRE(description.role == Role::Settings);
    INFO("UISettings should be at version 1, not " << description.version);
    REQUIRE(description.version == 1);
}

TEST_CASE("A tree setting each of UISettings's fields fills them through FromTree", "[ui][types]")
{
    UITest::SilentLogger logger;
    TypeRegistry registry;
    INFO("FenrirUI's types should register");
    REQUIRE(Generated::RegisterFenrirUITypes(registry));

    // Each field away from its default, so a field the read misses keeps a value the check sees.
    const Serialisation::ReadTreeResult read =
        Serialisation::ReadText("{ offscreenGroups: false, antiAliasing: false }", "ui.project.json5", logger);
    INFO("the tree should read");
    REQUIRE(read.tree.has_value());

    UISettings settings;
    const Serialisation::BridgeResult result = Serialisation::FromTree(
        *read.tree, Describe<UISettings>::Description(), registry, {}, &settings, "ui.project.json5", logger);

    INFO("the read should succeed, not " << static_cast<int>(result.status));
    REQUIRE(result.status == Serialisation::BridgeStatus::Succeeded);
    INFO("the read should give no diagnostics, not " << result.diagnostics.size());
    REQUIRE(result.diagnostics.empty());
    INFO("offscreenGroups should be read as false");
    REQUIRE_FALSE(settings.offscreenGroups);
    INFO("antiAliasing should be read as false");
    REQUIRE_FALSE(settings.antiAliasing);
}

TEST_CASE("UI::Install registers UISettings with the app's type registry", "[ui][types]")
{
    UITest::UITestApp test;

    INFO("the app's registry should hold UISettings's description");
    REQUIRE(test.app.GetResource<TypeRegistry>().Find("Fenrir::UISettings") == &Describe<UISettings>::Description());
}
