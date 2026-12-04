// The project file (ADR-0084): `Project::Load` reads a `Fenrir::Project` envelope with no App, and `Get<T>` fills each
// settings type over the caller's code defaults, through the project's own type registry. The fixtures in
// fixtures/project/ are copied to a temporary directory, so their paths resolve there.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "AssetsTest.hpp"
#include "DataAssetsTest.hpp"
#include "FenrirAssets/Generated/FenrirAssetsTypes.hpp"
#include "FenrirAssets/Project.hpp"
#include "FenrirSerialisation/Diagnostic.hpp"
#include "FenrirSerialisation/Value.hpp"
#include "Generated/DataAssetsTestPackageTypes.hpp"

using AssetsTest::CountContaining;
using AssetsTest::GraphicsSettings;
using AssetsTest::RecordingLogger;
using AssetsTest::TempRoot;
using Catch::Matchers::WithinAbs;

namespace
{
    // A RecordingLogger that keeps its `Info`s too, where `Load` logs the stack.
    class StackLogger final : public RecordingLogger
    {
      public:
        StackLogger(std::shared_ptr<std::vector<std::string>> errors,
                    std::shared_ptr<std::vector<std::string>> warnings, std::shared_ptr<std::vector<std::string>> infos)
            : RecordingLogger(std::move(errors), std::move(warnings)), m_infos(std::move(infos))
        {
        }

      protected:
        void InfoImpl(std::string_view message) override
        {
            m_infos->emplace_back(message);
        }

      private:
        std::shared_ptr<std::vector<std::string>> m_infos;
    };

    // A logger keeping errors, warnings and infos apart, and the project files' directory.
    struct ProjectTest
    {
        std::shared_ptr<std::vector<std::string>> errors = std::make_shared<std::vector<std::string>>();
        std::shared_ptr<std::vector<std::string>> warnings = std::make_shared<std::vector<std::string>>();
        std::shared_ptr<std::vector<std::string>> infos = std::make_shared<std::vector<std::string>>();
        StackLogger logger{errors, warnings, infos};
        TempRoot root;

        // Copies the stack's project file and its platform files into the temporary directory.
        void CopyStack()
        {
            for (const std::string_view name : {"stack.project.json5", "stack.project.windows.json5",
                                                "stack.project.linux.json5", "stack.project.macos.json5"})
            {
                root.Copy(AssetsTest::Fixtures() / "project" / name, name);
            }
        }

        // Loads the stack's project file with `overrides` as its `--set`s.
        Fenrir::Project LoadStack(const std::vector<std::string>& overrides)
        {
            return Fenrir::Project::Load(root.Path() / "stack.project.json5", overrides, logger);
        }

        // Copies the fixture project file `name` into the temporary directory, and loads it from there.
        Fenrir::Project LoadFixture(std::string_view name)
        {
            root.Copy(AssetsTest::Fixtures() / "project" / name, name);
            return Load(name);
        }

        // Loads the project file `name` in the temporary directory, with no overrides.
        Fenrir::Project Load(std::string_view name)
        {
            return Fenrir::Project::Load(root.Path() / name, {}, logger);
        }

        // `relative` resolved against the temporary directory, as the project resolves a path its file sets.
        [[nodiscard]] std::string Beside(std::string_view relative) const
        {
            return (root.Path() / relative).lexically_normal().generic_string();
        }
    };

    // How many of `diagnostics` are of `severity`.
    std::size_t CountOf(const std::vector<Fenrir::Serialisation::Diagnostic>& diagnostics,
                        Fenrir::Serialisation::DiagnosticSeverity severity)
    {
        std::size_t count = 0;
        for (const Fenrir::Serialisation::Diagnostic& diagnostic : diagnostics)
        {
            count += diagnostic.severity == severity ? 1 : 0;
        }
        return count;
    }

    // The upgrader from GraphicsSettings' version 1: `shadowSize` became `shadowResolution`.
    void RenameShadowSize(std::uint32_t, Fenrir::Serialisation::Value& tree)
    {
        for (Fenrir::Serialisation::Member& member : tree.AsObject().members)
        {
            if (member.key == "shadowSize")
            {
                member.key = "shadowResolution";
            }
        }
    }
} // namespace

TEST_CASE("A project file fills each config over the caller's code defaults", "[assets][project]")
{
    ProjectTest test;
    Fenrir::Project project = test.LoadFixture("game.project.json5");

    Fenrir::AssetsConfig defaults;
    defaults.hotReload = false;
    defaults.reloadDebounce = 7;
    const Fenrir::AssetsConfig assets = project.Get<Fenrir::AssetsConfig>(defaults);
    const Fenrir::ProjectConfig game = project.Get<Fenrir::ProjectConfig>();

    INFO("the fields the file sets replace the defaults");
    REQUIRE(assets.reloadInterval == 100);
    REQUIRE(game.name == "Fixture Game");
    REQUIRE(game.firstScene == "scenes/start.scene.json5");
    INFO("the fields it leaves out keep the caller's defaults, not the type's");
    REQUIRE_FALSE(assets.hotReload);
    REQUIRE(assets.reloadDebounce == 7);
    INFO("a relative root resolves against the project file's directory");
    REQUIRE(assets.root.generic_string() == test.Beside("content"));
    INFO("the file read cleanly");
    REQUIRE(project.Diagnostics().empty());
    REQUIRE(test.errors->empty());
    REQUIRE(test.warnings->empty());
    REQUIRE(project.File() == test.root.Path() / "game.project.json5");
}

TEST_CASE("Paths a project file sets resolve against its directory wherever they are held", "[assets][project]")
{
    ProjectTest test;
    Fenrir::Project project = test.LoadFixture("game.project.json5");

    GraphicsSettings defaults;
    defaults.grading.strength = 0.25f;
    const GraphicsSettings graphics = project.Get<GraphicsSettings>(defaults);

    INFO("a field that is no path reads as it is");
    REQUIRE(graphics.shadowResolution == 2048);
    INFO("a path field");
    REQUIRE(graphics.skybox.generic_string() == test.Beside("sky/day.hdr"));
    INFO("each path of a list, `..` and all");
    REQUIRE(graphics.shaderDirectories.size() == 2);
    REQUIRE(graphics.shaderDirectories[0].generic_string() == test.Beside("shaders"));
    REQUIRE(graphics.shaderDirectories[1].generic_string() == test.Beside("../shared/shaders"));
    INFO("an optional's path");
    REQUIRE(graphics.capture.has_value());
    REQUIRE(graphics.capture->generic_string() == test.Beside("captures"));
    INFO("a nested struct's path, beside the default its file leaves");
    REQUIRE(graphics.grading.lut.generic_string() == test.Beside("luts/warm.png"));
    REQUIRE_THAT(graphics.grading.strength, WithinAbs(0.25, 1e-6));
    REQUIRE(project.Diagnostics().empty());
}

TEST_CASE("A path the project file does not set is the caller's, and an absolute one is kept", "[assets][project]")
{
    ProjectTest test;
    const TempRoot elsewhere;
    const std::string absolute = (elsewhere.Path() / "skies").generic_string();
    test.root.Write("game.project.json5", std::string(R"({
  format: 1,
  type: "Fenrir::Project",
  version: 1,
  data: {
    "AssetsTest::GraphicsSettings": {version: 2, skybox: ")") +
                                              absolute + R"("},
  },
})");
    Fenrir::Project project = test.Load("game.project.json5");

    GraphicsSettings defaults;
    defaults.grading.lut = "luts/default.png";
    Fenrir::AssetsConfig assetDefaults;
    assetDefaults.root = "my-assets";
    const GraphicsSettings graphics = project.Get<GraphicsSettings>(defaults);
    const Fenrir::AssetsConfig assets = project.Get<Fenrir::AssetsConfig>(assetDefaults);

    INFO("an absolute path is kept as the file has it");
    REQUIRE(graphics.skybox.generic_string() == absolute);
    INFO("a caller's relative default is left as the caller gave it");
    REQUIRE(graphics.grading.lut == std::filesystem::path("luts/default.png"));
    REQUIRE(assets.root == std::filesystem::path("my-assets"));
    REQUIRE(project.Diagnostics().empty());
}

TEST_CASE("With a project file, an empty asset root is assets/ beside it", "[assets][project]")
{
    ProjectTest test;
    Fenrir::Project project = test.LoadFixture("old.project.json5");

    const Fenrir::AssetsConfig assets = project.Get<Fenrir::AssetsConfig>();

    REQUIRE(assets.root.generic_string() == test.Beside("assets"));
}

TEST_CASE("An unknown field warns once and is dropped", "[assets][project]")
{
    ProjectTest test;
    Fenrir::Project project = test.LoadFixture("typo.project.json5");

    const Fenrir::AssetsConfig first = project.Get<Fenrir::AssetsConfig>();
    const Fenrir::AssetsConfig second = project.Get<Fenrir::AssetsConfig>();

    INFO("the fields beside it read, both times");
    REQUIRE(first.reloadDebounce == 50);
    REQUIRE(second.reloadDebounce == 50);
    REQUIRE(first.hotReload);
    INFO("the misspelt field is one warning, though the type was asked for twice");
    REQUIRE(CountContaining(*test.warnings, "hotReloda") == 1);
    REQUIRE(project.Diagnostics().size() == 1);
    REQUIRE(project.Diagnostics()[0].severity == Fenrir::Serialisation::DiagnosticSeverity::Warning);
    REQUIRE(project.Diagnostics()[0].line == 8);
    REQUIRE(test.errors->empty());
}

TEST_CASE("A type the build does not know is kept with no diagnostic", "[assets][project]")
{
    ProjectTest test;
    Fenrir::Project project = test.LoadFixture("game.project.json5");
    static_cast<void>(project.Get<Fenrir::AssetsConfig>());
    static_cast<void>(project.Get<Fenrir::ProjectConfig>());

    const Fenrir::Serialisation::Value* telemetry = project.Entry("Game::Telemetry");
    REQUIRE(telemetry != nullptr);
    REQUIRE(telemetry->Kind() == Fenrir::Serialisation::ValueKind::Object);
    REQUIRE(telemetry->AsObject().Find("endpoint") != nullptr);
    REQUIRE(project.Diagnostics().empty());
    REQUIRE(test.errors->empty());
    REQUIRE(test.warnings->empty());
}

TEST_CASE("A missing project file is one error, and every config keeps its defaults", "[assets][project]")
{
    ProjectTest test;
    Fenrir::Project project = test.Load("absent.project.json5");

    Fenrir::ProjectConfig defaults;
    defaults.name = "Defaulted";
    const Fenrir::ProjectConfig game = project.Get<Fenrir::ProjectConfig>(defaults);
    const Fenrir::AssetsConfig assets = project.Get<Fenrir::AssetsConfig>();

    INFO("one error, naming the file");
    REQUIRE(test.errors->size() == 1);
    REQUIRE(CountContaining(*test.errors, "absent.project.json5") == 1);
    REQUIRE(project.Diagnostics().size() == 1);
    INFO("the caller's defaults stand");
    REQUIRE(game.name == "Defaulted");
    INFO("with no project file, the asset root stays empty: assets/ beside the executable");
    REQUIRE(assets.root.empty());
    REQUIRE(project.File().empty());
}

TEST_CASE("A file that is no project envelope is one error and sets nothing", "[assets][project]")
{
    ProjectTest test;
    test.root.Write("scene.project.json5", R"({
  format: 1,
  type: "Fenrir::Scene",
  version: 1,
  data: {"Fenrir::ProjectConfig": {name: "Wrong"}},
})");
    Fenrir::Project project = test.Load("scene.project.json5");

    INFO("nothing in its data is read");
    REQUIRE(project.Get<Fenrir::ProjectConfig>().name.empty());
    INFO("one error, at its `type`");
    REQUIRE(test.errors->size() == 1);
    REQUIRE(CountContaining(*test.errors, "Fenrir::Project") == 1);
    REQUIRE(project.Diagnostics().size() == 1);
    REQUIRE(project.Diagnostics()[0].line == 3);
}

TEST_CASE("A project file that does not parse is one error, and the project holds nothing", "[assets][project]")
{
    ProjectTest test;
    test.root.Write("game.project.json5", R"({
  format: 1,
  type: "Fenrir::Project",
  data: {"Fenrir::ProjectConfig": {name: "Broken"
)");
    test.root.Write("game.project.local.json5", R"({
  format: 1,
  type: "Fenrir::Project",
  version: 1,
  data: {"Fenrir::ProjectConfig": {name: "Local"}},
})");
    Fenrir::Project project = test.Load("game.project.json5");

    INFO("one error, the reader's, naming the file");
    REQUIRE(test.errors->size() == 1);
    REQUIRE(CountContaining(*test.errors, "game.project.json5") == 1);
    REQUIRE(project.Diagnostics().size() == 1);
    INFO("the layers above it are not read, so the caller's defaults stand");
    REQUIRE(project.Get<Fenrir::ProjectConfig>().name.empty());
    INFO("the project holds no file, as a missing one does");
    REQUIRE(project.File().empty());
}

TEST_CASE("An upgrader registered on the project raises an older entry", "[assets][project]")
{
    ProjectTest test;
    Fenrir::Project project = test.LoadFixture("old.project.json5");

    REQUIRE(project.RegisterUpgrader<GraphicsSettings>(1, RenameShadowSize));
    const GraphicsSettings graphics = project.Get<GraphicsSettings>();

    INFO("the renamed field reads under its new name, and the rest as written");
    REQUIRE(graphics.shadowResolution == 512);
    REQUIRE_FALSE(graphics.bloom);
    INFO("the upgrade is clean");
    REQUIRE(project.Diagnostics().empty());
    REQUIRE(test.errors->empty());
    REQUIRE(test.warnings->empty());
}

TEST_CASE("An older entry with no upgrader is MissingStep, and the type keeps the caller's defaults",
          "[assets][project]")
{
    ProjectTest test;
    Fenrir::Project project = test.LoadFixture("old.project.json5");

    GraphicsSettings defaults;
    defaults.shadowResolution = 4096;
    const GraphicsSettings graphics = project.Get<GraphicsSettings>(defaults);
    const Fenrir::ProjectConfig game = project.Get<Fenrir::ProjectConfig>();

    INFO("nothing of the older entry applies, not even the fields that would read");
    REQUIRE(graphics.shadowResolution == 4096);
    REQUIRE(graphics.bloom);
    INFO("one error, the missing step's");
    REQUIRE(CountOf(project.Diagnostics(), Fenrir::Serialisation::DiagnosticSeverity::Error) == 1);
    REQUIRE(test.errors->size() == 1);
    REQUIRE(CountContaining(*test.errors, "has no upgrader from version 1") == 1);
    INFO("the other types in the file still read");
    REQUIRE(game.name == "Old Game");
}

TEST_CASE("An upgrader that could never run is refused", "[assets][project]")
{
    ProjectTest test;
    Fenrir::Project project = test.LoadFixture("old.project.json5");

    INFO("GraphicsSettings is at version 2, so no step runs from 2");
    REQUIRE_FALSE(project.RegisterUpgrader<GraphicsSettings>(2, RenameShadowSize));
    INFO("one error, logged");
    REQUIRE(test.errors->size() == 1);
}

TEST_CASE("A project moves, keeping what it read", "[assets][project]")
{
    ProjectTest test;
    Fenrir::Project loaded = test.LoadFixture("game.project.json5");

    Fenrir::Project moved = std::move(loaded);

    INFO("the moved-to project reads the file the first one loaded");
    REQUIRE(moved.Get<Fenrir::ProjectConfig>().name == "Fixture Game");
}

TEST_CASE("A path a project file sets resolves as UTF-8, beyond the system code page", "[assets][project]")
{
    ProjectTest test;
    // "ciel/été/空.hdr", spelt in escapes so the source's encoding cannot change it.
    const std::string sky = "ciel/\xC3\xA9t\xC3\xA9/\xE7\xA9\xBA.hdr";
    test.root.Write("game.project.json5", std::string(R"({
  format: 1,
  type: "Fenrir::Project",
  version: 1,
  data: {"AssetsTest::GraphicsSettings": {version: 2, skybox: ")") +
                                              sky + R"("}},
})");
    Fenrir::Project project = test.Load("game.project.json5");

    const GraphicsSettings graphics = project.Get<GraphicsSettings>();

    INFO("the path is the project directory joined with the file's text, character for character");
    const std::u8string expected =
        (test.root.Path() /
         std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(sky.data()), sky.size())))
            .lexically_normal()
            .generic_u8string();
    REQUIRE(graphics.skybox.generic_u8string() == expected);
    REQUIRE(project.Diagnostics().empty());
}

TEST_CASE("A broken part of a project file is reported, and the rest still reads", "[assets][project]")
{
    ProjectTest test;
    test.root.Write("game.project.json5", R"({
  format: 1,
  type: "Fenrir::Project",
  version: 1,
  sub: {},
  data: {
    "Fenrir::AssetsConfig": 3,
    "Fenrir::ProjectConfig": {name: "Partial"},
  },
})");
    Fenrir::Project project = test.Load("game.project.json5");

    INFO("the types beside the broken entry read");
    REQUIRE(project.Get<Fenrir::ProjectConfig>().name == "Partial");
    INFO("an entry that is no object is one error, and is skipped");
    REQUIRE(CountContaining(*test.errors, "Fenrir::AssetsConfig") == 1);
    REQUIRE(project.Entry("Fenrir::AssetsConfig") == nullptr);
    INFO("a `sub` is one warning");
    REQUIRE(CountContaining(*test.warnings, "`sub`") == 1);
    REQUIRE(project.Diagnostics().size() == 2);
}

namespace
{
    // The local file the stack tests write: it cannot be committed under its own ignore line.
    constexpr std::string_view LocalFile = R"(// The developer's own layer, above the platform file.
{
  format: 1,
  type: "Fenrir::Project",
  version: 1,
  data: {
    "AssetsTest::GraphicsSettings": {
      version: 2,
      skybox: "sky/local.hdr",
      // Replaces the list below whole.
      shaderDirectories: ["local-shaders"],
      grading: {lut: "luts/local.png"},
    },
    "Fenrir::ProjectConfig": {name: "Local Game"},
  },
})";

    // The stack tests' `--set`s: a bool, a nested struct's field, and two bare words read as strings.
    const std::vector<std::string> StackOverrides = {
        "AssetsTest::GraphicsSettings.bloom=true",
        "AssetsTest::GraphicsSettings.grading.strength=0.9",
        "Fenrir::AssetsConfig.root=elsewhere",
        "Fenrir::ProjectConfig.firstScene=scenes/debug.scene.json5",
    };

    using Layer = Fenrir::Project::Layer;
} // namespace

TEST_CASE("The project, platform and local files and the command line merge field by field", "[assets][project]")
{
    ProjectTest test;
    test.CopyStack();
    test.root.Write("stack.project.local.json5", LocalFile);
    Fenrir::Project project = test.LoadStack(StackOverrides);

    const GraphicsSettings graphics = project.Get<GraphicsSettings>();
    const Fenrir::AssetsConfig assets = project.Get<Fenrir::AssetsConfig>();
    const Fenrir::ProjectConfig game = project.Get<Fenrir::ProjectConfig>();

    INFO("each field is the highest layer's that sets it");
    REQUIRE(graphics.shadowResolution == 4096);
    REQUIRE(graphics.bloom);
    REQUIRE(graphics.skybox.generic_string() == test.Beside("sky/local.hdr"));
    REQUIRE(assets.reloadInterval == 100);
    REQUIRE(assets.reloadDebounce == 20);
    REQUIRE(game.name == "Local Game");
    REQUIRE(game.firstScene == "scenes/debug.scene.json5");
    INFO("a nested struct merges by field: the local lut, the command line's strength");
    REQUIRE(graphics.grading.lut.generic_string() == test.Beside("luts/local.png"));
    REQUIRE_THAT(graphics.grading.strength, WithinAbs(0.9, 1e-6));
    INFO("a list replaces the list below it whole");
    REQUIRE(graphics.shaderDirectories.size() == 1);
    REQUIRE(graphics.shaderDirectories[0].generic_string() == test.Beside("local-shaders"));
    INFO("a field no layer sets keeps the caller's default");
    REQUIRE_FALSE(graphics.capture.has_value());
    REQUIRE(assets.hotReload);
    INFO("every layer read cleanly");
    REQUIRE(project.Diagnostics().empty());
    REQUIRE(test.errors->empty());
    REQUIRE(test.warnings->empty());
}

TEST_CASE("A layer file's path resolves against its directory, and a --set's against the working directory",
          "[assets][project]")
{
    ProjectTest test;
    test.CopyStack();
    test.root.Write("stack.project.local.json5", LocalFile);
    Fenrir::Project project = test.LoadStack(StackOverrides);

    const GraphicsSettings graphics = project.Get<GraphicsSettings>();
    const Fenrir::AssetsConfig assets = project.Get<Fenrir::AssetsConfig>();

    INFO("the local file's skybox is beside the local file");
    REQUIRE(graphics.skybox.generic_string() == test.Beside("sky/local.hdr"));
    INFO("the command line's root is in the working directory, not beside the project file");
    REQUIRE(assets.root.generic_string() ==
            (std::filesystem::current_path() / "elsewhere").lexically_normal().generic_string());
}

TEST_CASE("Provenance names the layer that set each field", "[assets][project]")
{
    ProjectTest test;
    test.CopyStack();
    test.root.Write("stack.project.local.json5", LocalFile);
    Fenrir::Project project = test.LoadStack(StackOverrides);
    constexpr std::string_view graphics = "AssetsTest::GraphicsSettings";

    INFO("before any Get, as the files spell the fields");
    REQUIRE(project.Provenance(graphics, "shadowResolution") == Layer::Platform);
    REQUIRE(project.Provenance("Fenrir::AssetsConfig", "reloadInterval") == Layer::Project);

    static_cast<void>(project.Get<GraphicsSettings>());
    static_cast<void>(project.Get<Fenrir::AssetsConfig>());

    INFO("each layer, and the default for a field none sets");
    REQUIRE(project.Provenance("Fenrir::AssetsConfig", "reloadInterval") == Layer::Project);
    REQUIRE(project.Provenance("Fenrir::AssetsConfig", "reloadDebounce") == Layer::Platform);
    REQUIRE(project.Provenance(graphics, "shadowResolution") == Layer::Platform);
    REQUIRE(project.Provenance(graphics, "skybox") == Layer::Local);
    REQUIRE(project.Provenance(graphics, "shaderDirectories") == Layer::Local);
    REQUIRE(project.Provenance(graphics, "bloom") == Layer::CommandLine);
    REQUIRE(project.Provenance("Fenrir::AssetsConfig", "root") == Layer::CommandLine);
    REQUIRE(project.Provenance(graphics, "capture") == Layer::Default);
    REQUIRE(project.Provenance("Fenrir::AssetsConfig", "hotReload") == Layer::Default);
    INFO("a nested struct's fields each by its own layer, and the struct by the highest inside it");
    REQUIRE(project.Provenance(graphics, "grading.lut") == Layer::Local);
    REQUIRE(project.Provenance(graphics, "grading.strength") == Layer::CommandLine);
    REQUIRE(project.Provenance(graphics, "grading") == Layer::CommandLine);
    INFO("a type no layer holds is all defaults");
    REQUIRE(project.Provenance("Fenrir::WindowConfig", "width") == Layer::Default);
}

TEST_CASE("Provenance follows an upgrader's rename", "[assets][project]")
{
    ProjectTest test;
    test.root.Copy(AssetsTest::Fixtures() / "project" / "old.project.json5", "old.project.json5");
    test.root.Write("old.project.local.json5", R"({
  format: 1,
  type: "Fenrir::Project",
  version: 1,
  data: {"AssetsTest::GraphicsSettings": {version: 2, bloom: true}},
})");
    Fenrir::Project project = Fenrir::Project::Load(test.root.Path() / "old.project.json5", {}, test.logger);

    REQUIRE(project.RegisterUpgrader<GraphicsSettings>(1, RenameShadowSize));
    const GraphicsSettings graphics = project.Get<GraphicsSettings>();

    INFO("each layer's entry is upgraded from its own version, then merged");
    REQUIRE(graphics.shadowResolution == 512);
    REQUIRE(graphics.bloom);
    REQUIRE(project.Provenance("AssetsTest::GraphicsSettings", "shadowResolution") == Layer::Project);
    REQUIRE(project.Provenance("AssetsTest::GraphicsSettings", "shadowSize") == Layer::Default);
    REQUIRE(project.Provenance("AssetsTest::GraphicsSettings", "bloom") == Layer::Local);
    REQUIRE(project.Diagnostics().empty());
}

TEST_CASE("Load logs the stack once: each layer's file and each field set, with its value and layer",
          "[assets][project]")
{
    ProjectTest test;
    test.CopyStack();
    test.root.Write("stack.project.local.json5", LocalFile);
    Fenrir::Project project = test.LoadStack(StackOverrides);

    REQUIRE(test.infos->size() == 1);
    const std::string& stack = test.infos->front();
    INFO(stack);
    INFO("each layer, found");
    REQUIRE(stack.find("project: " + test.Beside("stack.project.json5") + " (found)") != std::string::npos);
    REQUIRE(stack.find("platform: ") != std::string::npos);
    REQUIRE(stack.find("local: " + test.Beside("stack.project.local.json5") + " (found)") != std::string::npos);
    REQUIRE(stack.find("command line: 4 `--set`") != std::string::npos);
    INFO("each field set, with its value and the layer that set it");
    REQUIRE(stack.find("AssetsTest::GraphicsSettings.shadowResolution = 4096 (platform)") != std::string::npos);
    REQUIRE(stack.find("AssetsTest::GraphicsSettings.shaderDirectories = [\"local-shaders\"] (local)") !=
            std::string::npos);
    REQUIRE(stack.find("AssetsTest::GraphicsSettings.grading.lut = \"luts/local.png\" (local)") != std::string::npos);
    REQUIRE(stack.find("AssetsTest::GraphicsSettings.grading.strength = 0.9 (command line)") != std::string::npos);
    REQUIRE(stack.find("Fenrir::AssetsConfig.reloadInterval = 100 (project)") != std::string::npos);
    REQUIRE(stack.find("Fenrir::ProjectConfig.firstScene = \"scenes/debug.scene.json5\" (command line)") !=
            std::string::npos);
    INFO("an entry's version is no field");
    REQUIRE(stack.find(".version") == std::string::npos);
    INFO("a Get logs nothing more");
    static_cast<void>(project.Get<GraphicsSettings>());
    REQUIRE(test.infos->size() == 1);
}

TEST_CASE("A missing platform or local file is absent, with no diagnostic", "[assets][project]")
{
    ProjectTest test;
    test.root.Copy(AssetsTest::Fixtures() / "project" / "stack.project.json5", "stack.project.json5");
    Fenrir::Project project = test.LoadStack({});

    const GraphicsSettings graphics = project.Get<GraphicsSettings>();

    INFO("the project file alone sets what it sets");
    REQUIRE(graphics.shadowResolution == 2048);
    REQUIRE(project.Provenance("AssetsTest::GraphicsSettings", "shadowResolution") == Layer::Project);
    INFO("the log names them absent");
    REQUIRE(test.infos->size() == 1);
    REQUIRE(CountContaining(*test.infos, "stack.project.local.json5 (absent)") == 1);
    REQUIRE(CountContaining(*test.infos, "command line: 0 `--set`") == 1);
    REQUIRE(project.Diagnostics().empty());
    REQUIRE(test.errors->empty());
    REQUIRE(test.warnings->empty());
}

TEST_CASE("A broken layer file still applies what reads, and is named in its diagnostics", "[assets][project]")
{
    ProjectTest test;
    test.CopyStack();
    test.root.Write("stack.project.local.json5", R"({
  format: 1,
  type: "Fenrir::Project",
  version: 1,
  data: {
    "Fenrir::ProjectConfig": {name: "Local Game", nmae: "typo"},
    "Fenrir::AssetsConfig": {reloadInterval: "often"},
  },
})");
    Fenrir::Project project = test.LoadStack({});

    const Fenrir::ProjectConfig game = project.Get<Fenrir::ProjectConfig>();
    const Fenrir::AssetsConfig assets = project.Get<Fenrir::AssetsConfig>();

    INFO("the fields that read apply");
    REQUIRE(game.name == "Local Game");
    INFO("one that does not keeps the value below it, the project file's");
    REQUIRE(assets.reloadInterval == 100);
    INFO("the unknown field warns, and the bad value errs, each naming the local file and its line");
    REQUIRE(CountContaining(*test.warnings, "stack.project.local.json5:6:") == 1);
    REQUIRE(CountContaining(*test.errors, "stack.project.local.json5:7:") == 1);
}

TEST_CASE("An older entry in a higher layer with no upgrader is skipped, and the layers below it apply",
          "[assets][project]")
{
    ProjectTest test;
    test.CopyStack();
    test.root.Write("stack.project.local.json5", R"({
  format: 1,
  type: "Fenrir::Project",
  version: 1,
  data: {"AssetsTest::GraphicsSettings": {shadowSize: 256}},
})");
    Fenrir::Project project = test.LoadStack({});

    GraphicsSettings defaults;
    defaults.shadowResolution = 64;
    const GraphicsSettings graphics = project.Get<GraphicsSettings>(defaults);

    INFO("the stale local file is skipped; the project and platform files still apply");
    REQUIRE(graphics.shadowResolution == 4096);
    REQUIRE_FALSE(graphics.bloom);
    REQUIRE_THAT(graphics.grading.strength, WithinAbs(0.75, 1e-6));
    REQUIRE(project.Provenance("AssetsTest::GraphicsSettings", "shadowResolution") == Layer::Platform);
    REQUIRE(project.Provenance("AssetsTest::GraphicsSettings", "bloom") == Layer::Project);
    INFO("one error, the missing step's, naming the local file");
    REQUIRE(test.errors->size() == 1);
    REQUIRE(CountContaining(*test.errors, "stack.project.local.json5") == 1);
}

TEST_CASE("A --set that is no Type.field=value is an error, and the others apply", "[assets][project]")
{
    ProjectTest test;
    test.CopyStack();
    const std::vector<std::string> overrides = {
        "nonsense",
        "Fenrir::ProjectConfig=3",
        "Fenrir::ProjectConfig..name=x",
        "Fenrir::ProjectConfig.name=[1,",
        "Fenrir::ProjectConfig.firstScene=\"quoted.scene.json5\"",
        "Fenrir::AssetsConfig.reloadInterval=7",
        "Fenrir::AssetsConfig.reloadInterval=8",
    };
    Fenrir::Project project = test.LoadStack(overrides);

    const Fenrir::ProjectConfig game = project.Get<Fenrir::ProjectConfig>();
    const Fenrir::AssetsConfig assets = project.Get<Fenrir::AssetsConfig>();

    INFO("each malformed one is one error naming it");
    REQUIRE(test.errors->size() == 4);
    REQUIRE(CountContaining(*test.errors, "`nonsense`") == 1);
    REQUIRE(CountContaining(*test.errors, "`Fenrir::ProjectConfig.name=[1,`") == 1);
    INFO("the name stays the project file's");
    REQUIRE(game.name == "Stack Game");
    INFO("a quoted string reads as JSON5");
    REQUIRE(game.firstScene == "quoted.scene.json5");
    INFO("a later --set of the same field wins");
    REQUIRE(assets.reloadInterval == 8);
    REQUIRE(project.Provenance("Fenrir::AssetsConfig", "reloadInterval") == Layer::CommandLine);
}

TEST_CASE("The logged stack writes a string's commas and brackets as they are", "[assets][project]")
{
    ProjectTest test;
    test.CopyStack();
    Fenrir::Project project = test.LoadStack({R"(Fenrir::ProjectConfig.name="a, [b]}")"});

    REQUIRE(test.infos->size() == 1);
    INFO(test.infos->front());
    REQUIRE(CountContaining(*test.infos, R"(Fenrir::ProjectConfig.name = "a, [b]}" (command line))") == 1);
    REQUIRE(project.Get<Fenrir::ProjectConfig>().name == "a, [b]}");
}
