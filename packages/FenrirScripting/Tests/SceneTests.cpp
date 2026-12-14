// Scenes from C# (the Scenes facade): Create makes an inactive scene at once, SetActive and Destroy are scene requests
// applied at the end of the frame in the order made, a restart lands in one frame, the active scene cannot be
// destroyed, bad names are logged errors, Active names the active scene, and script systems run against it.

#include "FixtureCalls.hpp"
#include "HeadlessApp.hpp"
#include "ScriptingProbe.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "FenrirApp/App.hpp"
#include "FenrirScripting/Scripting.hpp"

namespace
{
    using namespace Fenrir;
    using namespace Fenrir::Testing;
    using namespace Fenrir::Testing::ScriptFixture;

    constexpr const char* SceneCallsType = "Fenrir.ScriptFixture.SceneCalls";

    template <typename Result, typename... Args>
    Result Scenes(Scripting& scripting, const char* method, Args... arguments)
    {
        return CallIn<Result>(SceneCallsType, scripting, method, arguments...);
    }

    bool Create(Scripting& scripting, std::string_view name)
    {
        return Scenes<bool>(scripting, "Create", name);
    }

    std::string Active(Scripting& scripting)
    {
        return Scenes<std::optional<std::string>>(scripting, "Active").value_or("<null>");
    }

    std::vector<std::string> SceneNames(App& app)
    {
        std::vector<std::string> names;
        app.ForEachScene([&](Scene& scene) { names.push_back(scene.GetName()); });
        return names;
    }

    std::size_t Errors(const HeadlessApp& headless)
    {
        std::size_t count = 0;
        for (const LoggedMessage& message : headless.Logger().Messages())
        {
            count += message.level == LogLevel::Error ? 1 : 0;
        }
        return count;
    }

    void CreateMakesAnInactiveSceneAtOnce()
    {
        HeadlessApp headless;
        auto scripting = Scripting::Install(headless.Get(), ConfigFor(fixture));
        {
            INFO("The fixture did not load");
            REQUIRE(scripting.HasScripts());
        }
        {
            INFO("Create did not say it made the scene");
            REQUIRE(Create(scripting, "Level"));
        }
        {
            INFO("The scene was not there at once, before any frame");
            REQUIRE(SceneNames(headless.Get()) == std::vector<std::string>{"Default", "Level"});
        }
        {
            INFO("Creating a scene made it active");
            REQUIRE(Active(scripting) == "Default");
            REQUIRE(&headless.Get().GetActiveScene() == &headless.Get().GetScene("Default"));
        }
        headless.Get().RunFrame(HeadlessApp::FrameDelta);
        {
            INFO("A frame made the created scene active");
            REQUIRE(Active(scripting) == "Default");
        }
        {
            INFO("Creating a scene logged an error");
            REQUIRE(Errors(headless) == 0);
        }
    }

    void CreateRefusesANameThatExistsOrNoName()
    {
        HeadlessApp headless;
        auto scripting = Scripting::Install(headless.Get(), ConfigFor(fixture));
        REQUIRE(Create(scripting, "Level"));
        {
            INFO("Create made a second scene called Level");
            REQUIRE_FALSE(Create(scripting, "Level"));
            REQUIRE_FALSE(Create(scripting, "Default"));
            REQUIRE(SceneNames(headless.Get()) == std::vector<std::string>{"Default", "Level"});
        }
        {
            INFO("A name that exists was not a logged error naming it");
            REQUIRE(headless.Logger().Contains(LogLevel::Error, "Level"));
            REQUIRE(headless.Logger().Contains(LogLevel::Error, "Default"));
        }
        {
            INFO("Create made a scene with no name, or did not log it");
            REQUIRE_FALSE(Create(scripting, ""));
            REQUIRE(SceneNames(headless.Get()).size() == 2);
            REQUIRE(Errors(headless) == 3);
        }
    }

    void SetActiveAndDestroyLandAtTheEndOfTheFrameInOrder()
    {
        HeadlessApp headless;
        App& app = headless.Get();
        auto scripting = Scripting::Install(app, ConfigFor(fixture));
        REQUIRE(Create(scripting, "Title"));
        REQUIRE(Create(scripting, "Level"));
        // Destroying Default is allowed only because Title is made active first.
        Scenes<void>(scripting, "SetActive", std::string_view("Title"));
        Scenes<void>(scripting, "Destroy", std::string_view("Default"));
        Scenes<void>(scripting, "SetActive", std::string_view("Level"));
        {
            INFO("A request changed the scenes before the end of a frame");
            REQUIRE(Active(scripting) == "Default");
            REQUIRE(SceneNames(app) == std::vector<std::string>{"Default", "Title", "Level"});
        }
        app.RunFrame(HeadlessApp::FrameDelta);
        {
            INFO("The requests were not applied at the end of the frame, in the order made");
            REQUIRE(Active(scripting) == "Level");
            REQUIRE(SceneNames(app) == std::vector<std::string>{"Title", "Level"});
        }
        {
            INFO("Applying the requests logged an error");
            REQUIRE(Errors(headless) == 0);
        }
    }

    void ARestartFromAScriptSystemLandsInOneFrame()
    {
        HeadlessApp headless;
        App& app = headless.Get();
        auto scripting = Scripting::Install(app, ConfigFor(fixture));
        Scenes<void>(scripting, "Watch");
        Scenes<void>(scripting, "Restart", std::string_view("Default"), std::string_view("Level 2"));

        app.RunFrame(HeadlessApp::FrameDelta);
        {
            INFO("The restart's create, activate and destroy did not land in one frame");
            REQUIRE(SceneNames(app) == std::vector<std::string>{"Level 2"});
            REQUIRE(Active(scripting) == "Level 2");
            REQUIRE(Errors(headless) == 0);
        }

        // The system runs against the new active scene, and a script component lands there.
        Scenes<void>(scripting, "MakeVelocity");
        ScriptingProbe::ApplyChanges(scripting);
        app.RunFrame(HeadlessApp::FrameDelta);
        {
            INFO("The system did not run against the scene active at its frame, or the restart was seen mid-frame");
            REQUIRE(Scenes<std::optional<std::string>>(scripting, "SeenDump").value_or("?") ==
                    "Default=0,created=True,still=Default,Level 2=1");
        }
        {
            INFO("The script component was not stored in the new scene");
            REQUIRE(app.GetActiveScene().GetEntityList().Count(scripting.FindComponent(VelocityName)->type) == 1);
        }
    }

    void DestroyingTheActiveSceneAndBadNamesAreRefusedAtTheirTurn()
    {
        HeadlessApp headless;
        App& app = headless.Get();
        auto scripting = Scripting::Install(app, ConfigFor(fixture));
        REQUIRE(Create(scripting, "Level"));
        Scenes<void>(scripting, "Destroy", std::string_view("Default"));
        Scenes<void>(scripting, "SetActive", std::string_view("Missing"));
        Scenes<void>(scripting, "Destroy", std::string_view("Missing"));
        Scenes<void>(scripting, "SetActive", std::string_view("Level"));
        app.RunFrame(HeadlessApp::FrameDelta);
        {
            INFO("The active scene was destroyed, or a refused request stopped the ones after it");
            REQUIRE(SceneNames(app) == std::vector<std::string>{"Default", "Level"});
            REQUIRE(Active(scripting) == "Level");
        }
        {
            INFO("Each refused request was not a logged error");
            REQUIRE(Errors(headless) == 3);
            REQUIRE(headless.Logger().Contains(LogLevel::Error, "Default is active"));
            REQUIRE(headless.Logger().Contains(LogLevel::Error, "Missing"));
        }
    }

    void ActiveNamesTheActiveScene()
    {
        HeadlessApp headless;
        App& app = headless.Get();
        auto scripting = Scripting::Install(app, ConfigFor(fixture));
        {
            INFO("Active did not name the scene active at install");
            REQUIRE(Active(scripting) == "Default");
        }
        app.ChangeActiveScene(app.CreateScene("From C++").GetName());
        {
            INFO("Active did not follow a change made from C++");
            REQUIRE(Active(scripting) == "From C++");
        }
        const std::string longName = Scenes<std::optional<std::string>>(scripting, "LongName").value_or("");
        REQUIRE(longName.size() == 300);
        REQUIRE(Create(scripting, longName));
        Scenes<void>(scripting, "SetActive", std::string_view(longName));
        app.RunFrame(HeadlessApp::FrameDelta);
        {
            INFO("Active cut a long name short");
            REQUIRE(Active(scripting) == longName);
        }
    }
} // namespace

TEST_CASE("Scenes.Create makes an inactive scene at once", "[scripting][scenes]")
{
    CreateMakesAnInactiveSceneAtOnce();
}

TEST_CASE("Scenes.Create refuses a name that exists, and no name", "[scripting][scenes]")
{
    CreateRefusesANameThatExistsOrNoName();
}

TEST_CASE("Scenes.SetActive and Scenes.Destroy land at the end of the frame in the order made", "[scripting][scenes]")
{
    SetActiveAndDestroyLandAtTheEndOfTheFrameInOrder();
}

TEST_CASE("a restart from a script system lands in one frame, and systems then run against the new scene",
          "[scripting][scenes]")
{
    ARestartFromAScriptSystemLandsInOneFrame();
}

TEST_CASE("destroying the active scene and bad names are refused at their turn, with logged errors",
          "[scripting][scenes]")
{
    DestroyingTheActiveSceneAndBadNamesAreRefusedAtTheirTurn();
}

TEST_CASE("Scenes.Active names the active scene", "[scripting][scenes]")
{
    ActiveNamesTheActiveScene();
}
