// The project file and the command line (ADR-0084, examples/DemoScaffold/README.md): DemoRunOptions::FromCommandLine
// reads `--project` and `--set`, and DemoScaffold::Install fills its configs and the app's packages' from the project.

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "DemoTestApp.hpp"
#include "FenrirAssets/AssetStore.hpp"
#include "FenrirAssets/Generated/FenrirAssetsTypes.hpp"
#include "FenrirAssets/Project.hpp"

#ifdef FENRIR_DEMO_TESTS_PHYSICS
#include "FenrirPhysics/Generated/FenrirPhysicsTypes.hpp"
#include "FenrirPhysics/Physics.hpp"
#endif
#ifdef FENRIR_DEMO_SCRIPTING
#include "DemoScripting.hpp"
#include "FenrirCore/ExecutableDirectory.hpp"
#endif

using namespace DemoScaffoldTests;

namespace
{
    // A directory of its own under the system's temporary directory, removed with everything in it.
    class TempDirectory
    {
      public:
        TempDirectory()
        {
            static std::atomic<int> made = 0;
            m_path = std::filesystem::temp_directory_path() /
                     std::format("FenrirDemoProject-{}-{}", std::chrono::steady_clock::now().time_since_epoch().count(),
                                 made++);
            std::filesystem::create_directories(m_path);
        }
        TempDirectory(const TempDirectory&) = delete;
        TempDirectory& operator=(const TempDirectory&) = delete;
        ~TempDirectory()
        {
            std::error_code error;
            std::filesystem::remove_all(m_path, error);
        }

        [[nodiscard]] const std::filesystem::path& Path() const noexcept
        {
            return m_path;
        }

        // Writes `text` to the file `name` in the directory, and returns its path.
        std::filesystem::path Write(std::string_view name, std::string_view text) const
        {
            const std::filesystem::path file = m_path / name;
            std::ofstream stream(file, std::ios::binary | std::ios::trunc);
            stream.write(text.data(), static_cast<std::streamsize>(text.size()));
            return file;
        }

      private:
        std::filesystem::path m_path;
    };

    // A project file that moves the asset root to `content/` beside it and names the project.
    constexpr std::string_view probeProject = R"({
  format: 1,
  type: "Fenrir::Project",
  version: 1,
  data: {
    "Fenrir::AssetsConfig": {root: "content"},
    "Fenrir::ProjectConfig": {name: "Probe"},
  },
})";

    FenrirDemo::DemoRunOptions Parse(const std::vector<const char*>& arguments, std::vector<std::string>& problems)
    {
        return FenrirDemo::DemoRunOptions::FromCommandLine(static_cast<int>(arguments.size()), arguments.data(),
                                                           &problems);
    }

    // A null-backend smoke run of three frames from the project file at `project`, with `overrides`.
    FenrirDemo::DemoRunOptions SmokeFrom(const std::filesystem::path& project, std::vector<std::string> overrides = {})
    {
        FenrirDemo::DemoRunOptions run = NullRun();
        run.smokeFrames = 3;
        run.project = project;
        run.overrides = std::move(overrides);
        return run;
    }
} // namespace

TEST_CASE("The command line reads --project and every --set, in order", "[demo][project]")
{
    std::vector<std::string> problems;
    const FenrirDemo::DemoRunOptions run =
        Parse({"Demo.exe", "--set", "Fenrir::RendererConfig.vsync=false", "--project", "game.project.json5", "--set",
               "Fenrir::ProjectConfig.name=Demo"},
              problems);

    INFO("--project takes the path after it");
    REQUIRE(run.project == std::filesystem::path("game.project.json5"));
    INFO("--set repeats, each kept in the order given, wherever --project falls");
    REQUIRE(run.overrides ==
            std::vector<std::string>{"Fenrir::RendererConfig.vsync=false", "Fenrir::ProjectConfig.name=Demo"});
    INFO("nothing was a problem");
    REQUIRE(problems.empty());
}

TEST_CASE("With no arguments the command line sets no project and no override", "[demo][project]")
{
    std::vector<std::string> problems;
    const FenrirDemo::DemoRunOptions run = Parse({"Demo.exe"}, problems);

    REQUIRE_FALSE(run.project.has_value());
    REQUIRE(run.overrides.empty());
    REQUIRE(problems.empty());
}

TEST_CASE("An unknown argument is one problem, and the arguments around it still read", "[demo][project]")
{
    std::vector<std::string> problems;
    const FenrirDemo::DemoRunOptions run = Parse(
        {"Demo.exe", "--set", "Fenrir::ProjectConfig.name=Demo", "--fast", "--project", "a.project.json5"}, problems);

    INFO("the unknown argument is one problem, naming it");
    REQUIRE(problems.size() == 1);
    REQUIRE(problems.front().find("--fast") != std::string::npos);
    INFO("the switches either side of it are read");
    REQUIRE(run.overrides == std::vector<std::string>{"Fenrir::ProjectConfig.name=Demo"});
    REQUIRE(run.project == std::filesystem::path("a.project.json5"));
}

TEST_CASE("A switch with no value after it is a problem, and sets nothing", "[demo][project]")
{
    std::vector<std::string> problems;
    const FenrirDemo::DemoRunOptions project = Parse({"Demo.exe", "--project"}, problems);
    INFO("--project at the end is one problem");
    REQUIRE(problems.size() == 1);
    REQUIRE_FALSE(project.project.has_value());

    problems.clear();
    const FenrirDemo::DemoRunOptions set = Parse({"Demo.exe", "--set"}, problems);
    INFO("--set at the end is one problem");
    REQUIRE(problems.size() == 1);
    REQUIRE(set.overrides.empty());
}

TEST_CASE("The scaffold logs each command-line problem it is given once, as a warning", "[demo][project]")
{
    std::vector<std::string> problems;
    const FenrirDemo::DemoRunOptions parsed = Parse({"Demo.exe", "--fast"}, problems);
    FenrirDemo::DemoRunOptions run = NullRun();
    run.project = parsed.project;
    run.overrides = parsed.overrides;
    DemoTestApp test({EmptyScene("Only")}, run, {},
                     [&](FenrirDemo::DemoConfig& config) { config.runProblems = problems; });

    INFO("the run is not stopped by it");
    REQUIRE(test.demo.RendererStarted());
    INFO("a warning is not an error");
    REQUIRE(test.logged->errors.empty());
}

TEST_CASE("A smoke run through --project takes the asset root and the project's name from the file", "[demo][project]")
{
    const TempDirectory directory;
    const std::filesystem::path project = directory.Write("probe.project.json5", probeProject);
    std::string name;
    DemoTestApp test({EmptyScene("Only")}, SmokeFrom(project), {}, [&](FenrirDemo::DemoConfig& config) {
        config.installPackages = [&name](Fenrir::App&, Fenrir::Project& loaded) -> std::shared_ptr<void> {
            name = loaded.Get<Fenrir::ProjectConfig>().name;
            return nullptr;
        };
    });

    INFO("the asset root is the file's, relative to the file");
    REQUIRE(std::filesystem::weakly_canonical(test.app.GetResource<Fenrir::AssetStore>().Root()) ==
            std::filesystem::weakly_canonical(directory.Path() / "content"));
    INFO("the app's packages are handed the same project");
    REQUIRE(name == "Probe");

    const int exitCode = test.demo.Run();
    INFO("the smoke run passes");
    REQUIRE(exitCode == 0);
}

TEST_CASE("A smoke run through RendererDemo's project file logs the stack with the file's fields", "[demo][project]")
{
    DemoTestApp test({EmptyScene("Only")}, SmokeFrom(FENRIR_RENDERER_DEMO_PROJECT));

    INFO("each field the file sets is logged with its value and its layer");
    REQUIRE(test.logged->InfoContains("Fenrir::ProjectConfig.name = \"RendererDemo\" (project)"));
    REQUIRE(test.logged->InfoContains("Fenrir::WindowConfig.title = \"Fenrir RendererDemo\" (project)"));
    REQUIRE(test.logged->InfoContains("Fenrir::RendererConfig.msaa = 4 (project)"));

    const int exitCode = test.demo.Run();
    INFO("the smoke run passes");
    REQUIRE(exitCode == 0);
}

TEST_CASE("A --set is the project's top layer, over the file", "[demo][project]")
{
    const TempDirectory directory;
    const std::filesystem::path project = directory.Write("probe.project.json5", probeProject);
    std::string name;
    DemoTestApp test({EmptyScene("Only")}, SmokeFrom(project, {"Fenrir::ProjectConfig.name=Overridden"}), {},
                     [&](FenrirDemo::DemoConfig& config) {
                         config.installPackages = [&name](Fenrir::App&,
                                                          Fenrir::Project& loaded) -> std::shared_ptr<void> {
                             name = loaded.Get<Fenrir::ProjectConfig>().name;
                             return nullptr;
                         };
                     });

    INFO("the command line's value wins over the file's");
    REQUIRE(name == "Overridden");
    INFO("a field the --set leaves alone keeps the file's");
    REQUIRE(std::filesystem::weakly_canonical(test.app.GetResource<Fenrir::AssetStore>().Root()) ==
            std::filesystem::weakly_canonical(directory.Path() / "content"));
}

#ifdef FENRIR_DEMO_TESTS_PHYSICS
TEST_CASE("An app's packages install from the project: PhysicsConfig's layers come from the file", "[demo][project]")
{
    const TempDirectory directory;
    const std::filesystem::path project = directory.Write("physics.project.json5", R"({
  format: 1,
  type: "Fenrir::Project",
  version: 1,
  data: {
    "Fenrir::PhysicsConfig": {collisionLayers: [{name: "Ground"}, {name: "Props"}]},
  },
})");
    const Fenrir::Physics* installed = nullptr;
    // As PhysicsDemo's main installs it, with the scaffold keeping it alive and destroying it before the App.
    DemoTestApp test({EmptyScene("Only")}, SmokeFrom(project), {}, [&](FenrirDemo::DemoConfig& config) {
        config.installPackages = [&installed](Fenrir::App& app, Fenrir::Project& loaded) -> std::shared_ptr<void> {
            auto physics =
                std::make_shared<Fenrir::Physics>(Fenrir::Physics::Install(app, loaded.Get<Fenrir::PhysicsConfig>()));
            installed = physics.get();
            return physics;
        };
    });

    INFO("physics is installed");
    REQUIRE(installed != nullptr);
    INFO("with the collision layers the project file names, in its order");
    REQUIRE(installed->Layers().Name(0) == "Ground");
    REQUIRE(installed->Layers().Name(1) == "Props");
}
#endif

#ifdef FENRIR_DEMO_SCRIPTING
TEST_CASE("An app's script assembly is beside the executable, though the project moves the asset root",
          "[demo][project]")
{
    const TempDirectory directory;
    RecordingLogger logger(std::make_shared<LoggedMessages>());
    Fenrir::Project project = Fenrir::Project::Load(directory.Write("probe.project.json5", probeProject), {}, logger);

    const Fenrir::ScriptingConfig scripting =
        FenrirDemo::Detail::DemoScriptingConfig(project, "scripts/Probe.Scripts.dll");

    INFO("the asset root moves to content/ beside the file");
    REQUIRE(project.Get<Fenrir::AssetsConfig>().root.filename() == "content");
    INFO("the scripts stay where fenrir_add_demo_app puts them, beside the executable");
    REQUIRE(scripting.scriptAssembly == Fenrir::ExecutableDirectory() / "scripts/Probe.Scripts.dll");
}

TEST_CASE("A script assembly a project file sets is relative to that file", "[demo][project]")
{
    const TempDirectory directory;
    RecordingLogger logger(std::make_shared<LoggedMessages>());
    Fenrir::Project project = Fenrir::Project::Load(directory.Write("scripted.project.json5", R"({
  format: 1,
  type: "Fenrir::Project",
  version: 1,
  data: {"Fenrir::ScriptingConfig": {scriptAssembly: "bin/Game.dll"}},
})"),
                                                    {}, logger);

    const Fenrir::ScriptingConfig scripting =
        FenrirDemo::Detail::DemoScriptingConfig(project, "scripts/Probe.Scripts.dll");

    INFO("the file's path wins over the app's, resolved beside the file");
    REQUIRE(std::filesystem::weakly_canonical(scripting.scriptAssembly) ==
            std::filesystem::weakly_canonical(directory.Path() / "bin/Game.dll"));
}
#endif

TEST_CASE("A --project naming a missing file makes Run return non-zero without running", "[demo][project]")
{
    const TempDirectory directory;
    int frames = 0;
    FenrirDemo::DemoScene counted = EmptyScene("Counted");
    counted.update = [&frames](Fenrir::App&, Fenrir::Scene&) { ++frames; };
    DemoTestApp test({counted}, SmokeFrom(directory.Path() / "missing.project.json5"));

    const int exitCode = test.demo.Run();

    INFO("the run fails");
    REQUIRE(exitCode != 0);
    INFO("and runs no frame");
    REQUIRE(frames == 0);
    INFO("the missing file is logged as an error");
    REQUIRE_FALSE(test.logged->errors.empty());
}

TEST_CASE("Without --project the scaffold runs on its code defaults", "[demo][project]")
{
    std::string name = "unset";
    DemoTestApp test({EmptyScene("Only")}, NullRun(), {}, [&](FenrirDemo::DemoConfig& config) {
        config.installPackages = [&name](Fenrir::App&, Fenrir::Project& loaded) -> std::shared_ptr<void> {
            name = loaded.Get<Fenrir::ProjectConfig>().name;
            return nullptr;
        };
    });

    INFO("the app's packages get the defaults");
    REQUIRE(name.empty());
    INFO("the asset root is the store's default, beside the executable");
    REQUIRE(test.app.GetResource<Fenrir::AssetStore>().Root().filename() == "assets");
    INFO("an empty project logs no error");
    REQUIRE(test.logged->errors.empty());
}

TEST_CASE("FENRIR_DEMO_BACKEND=opengl is set explicitly, so it is over a project's backend too", "[demo][project]")
{
    const auto setBackend = [](const char* value) {
#ifdef _WIN32
        _putenv_s("FENRIR_DEMO_BACKEND", value);
#else
        setenv("FENRIR_DEMO_BACKEND", value, 1);
#endif
    };
    setBackend("opengl");
    const FenrirDemo::DemoRunOptions opengl = FenrirDemo::DemoRunOptions::FromEnvironment();
    setBackend("");
    const FenrirDemo::DemoRunOptions unset = FenrirDemo::DemoRunOptions::FromEnvironment();

    INFO("opengl names the backend, so the project's is not used");
    REQUIRE(opengl.backend == Fenrir::GraphicsBackend::OpenGL);
    INFO("unset names none, leaving the project's");
    REQUIRE_FALSE(unset.backend.has_value());
}
