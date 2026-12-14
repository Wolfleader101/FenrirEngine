// Scenes from C# (the Scenes facade): Create makes an inactive scene at once and refuses a taken name or none,
// SetActive and Destroy are scene requests applied at the end of the frame in the order made, a restart lands in one
// frame, script systems then run against the new scene, the active scene cannot be destroyed, names that do not exist
// are refused, and Active names the active scene.

#include "FixtureCalls.hpp"
#include "HeadlessApp.hpp"
#include "ScriptingProbe.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <initializer_list>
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
    Result SceneCall(Scripting& scripting, const char* method, Args... arguments)
    {
        return CallIn<Result>(SceneCallsType, scripting, method, arguments...);
    }

    bool Create(Scripting& scripting, std::string_view name)
    {
        return SceneCall<bool>(scripting, "Create", name);
    }

    void SetActive(Scripting& scripting, std::string_view name)
    {
        SceneCall<void>(scripting, "SetActive", name);
    }

    void Destroy(Scripting& scripting, std::string_view name)
    {
        SceneCall<void>(scripting, "Destroy", name);
    }

    std::string Active(Scripting& scripting)
    {
        return SceneCall<std::optional<std::string>>(scripting, "Active").value_or("<null>");
    }

    std::vector<std::string> SceneNames(App& app)
    {
        std::vector<std::string> names;
        app.ForEachScene([&](Scene& scene) { names.push_back(scene.GetName()); });
        return names;
    }

    std::size_t ErrorCount(const HeadlessApp& headless)
    {
        std::size_t count = 0;
        for (const LoggedMessage& message : headless.Logger().Messages())
        {
            count += message.level == LogLevel::Error ? 1 : 0;
        }
        return count;
    }

    // An app running the fixture, with scenes made from C# by name before any frame.
    struct SceneApp
    {
        explicit SceneApp(std::initializer_list<std::string_view> made = {})
            : scripting(Scripting::Install(headless.Get(), ConfigFor(fixture)))
        {
            {
                INFO("The fixture did not load");
                REQUIRE(scripting.HasScripts());
            }
            for (const std::string_view name : made)
            {
                INFO("Scenes.Create did not make " << name);
                REQUIRE(Create(scripting, name));
            }
        }

        void Frame()
        {
            headless.Get().RunFrame(HeadlessApp::FrameDelta);
        }

        HeadlessApp headless;
        Scripting scripting;
    };
} // namespace

TEST_CASE("Scenes.Create makes an inactive scene at once", "[scripting][scenes]")
{
    SceneApp test;
    {
        INFO("Create did not say it made the scene");
        REQUIRE(Create(test.scripting, "Level"));
    }
    {
        INFO("The scene was not there at once, before any frame");
        REQUIRE(SceneNames(test.headless.Get()) == std::vector<std::string>{"Default", "Level"});
    }
    {
        INFO("Creating a scene made it active");
        REQUIRE(Active(test.scripting) == "Default");
    }
    test.Frame();
    {
        INFO("A frame made the created scene active");
        REQUIRE(Active(test.scripting) == "Default");
    }
    {
        INFO("Creating a scene logged an error");
        REQUIRE(ErrorCount(test.headless) == 0);
    }
}

TEST_CASE("Scenes.Create refuses a name a scene has, or no name, with a logged error", "[scripting][scenes]")
{
    SceneApp test({"Level"});
    {
        INFO("Create made a second scene called Level");
        REQUIRE_FALSE(Create(test.scripting, "Level"));
    }
    {
        INFO("Create made a second scene called Default");
        REQUIRE_FALSE(Create(test.scripting, "Default"));
    }
    {
        INFO("Create made a scene with no name");
        REQUIRE_FALSE(Create(test.scripting, ""));
    }
    {
        INFO("A refused Create left a scene behind");
        REQUIRE(SceneNames(test.headless.Get()) == std::vector<std::string>{"Default", "Level"});
    }
    {
        INFO("Each refused Create was not one logged error");
        REQUIRE(ErrorCount(test.headless) == 3);
    }
    {
        INFO("The error for a taken name did not name it");
        REQUIRE(test.headless.Logger().Contains(LogLevel::Error, "called Level already exists"));
    }
}

TEST_CASE("Scenes.SetActive and Scenes.Destroy land at the end of the frame in the order made", "[scripting][scenes]")
{
    SceneApp test({"Title", "Level"});
    // Destroying Default is allowed only because Title is made active first.
    SetActive(test.scripting, "Title");
    Destroy(test.scripting, "Default");
    SetActive(test.scripting, "Level");
    {
        INFO("A request changed the active scene before the end of a frame");
        REQUIRE(Active(test.scripting) == "Default");
    }
    {
        INFO("A request destroyed a scene before the end of a frame");
        REQUIRE(SceneNames(test.headless.Get()) == std::vector<std::string>{"Default", "Title", "Level"});
    }
    test.Frame();
    {
        INFO("The activates were not applied at the end of the frame, in the order made");
        REQUIRE(Active(test.scripting) == "Level");
    }
    {
        INFO("The destroy was not applied after the activate before it");
        REQUIRE(SceneNames(test.headless.Get()) == std::vector<std::string>{"Title", "Level"});
    }
    {
        INFO("Applying the requests logged an error");
        REQUIRE(ErrorCount(test.headless) == 0);
    }
}

TEST_CASE("A restart from a script system lands in one frame, unseen by the system that made it", "[scripting][scenes]")
{
    SceneApp test;
    SceneCall<void>(test.scripting, "Watch");
    SceneCall<void>(test.scripting, "Restart", std::string_view("Default"), std::string_view("Level 2"));
    test.Frame();
    {
        INFO("The restart's create, activate and destroy did not leave only the new scene");
        REQUIRE(SceneNames(test.headless.Get()) == std::vector<std::string>{"Level 2"});
    }
    {
        INFO("The new scene was not active after the frame");
        REQUIRE(Active(test.scripting) == "Level 2");
    }
    {
        INFO("The system saw its own requests applied mid-frame, or Create failed");
        REQUIRE(SceneCall<std::optional<std::string>>(test.scripting, "SeenDump").value_or("?") ==
                "Default=0,created=True,still=Default");
    }
    {
        INFO("The restart logged an error");
        REQUIRE(ErrorCount(test.headless) == 0);
    }
}

TEST_CASE("After a scene change, script systems query the new active scene, where script components are stored",
          "[scripting][scenes]")
{
    SceneApp test({"Level"});
    SetActive(test.scripting, "Level");
    test.Frame();
    SceneCall<void>(test.scripting, "Watch");
    SceneCall<void>(test.scripting, "MakeVelocity");
    ScriptingProbe::ApplyChanges(test.scripting);
    test.Frame();
    {
        INFO("The system did not query the scene made active from C#");
        REQUIRE(SceneCall<std::optional<std::string>>(test.scripting, "SeenDump").value_or("?") == "Level=1");
    }
    {
        INFO("The script component was not stored in the scene made from C#");
        REQUIRE(test.headless.Get().GetScene("Level").GetEntityList().Count(
                    test.scripting.FindComponent(VelocityName)->type) == 1);
    }
}

TEST_CASE("A request to destroy the active scene is refused at its turn, and the requests after it still apply",
          "[scripting][scenes]")
{
    SceneApp test({"Level"});
    Destroy(test.scripting, "Default");
    SetActive(test.scripting, "Level");
    test.Frame();
    {
        INFO("The active scene was destroyed");
        REQUIRE(SceneNames(test.headless.Get()) == std::vector<std::string>{"Default", "Level"});
    }
    {
        INFO("The refused destroy stopped the activate after it");
        REQUIRE(Active(test.scripting) == "Level");
    }
    {
        INFO("The refused destroy was not a logged error");
        REQUIRE(test.headless.Logger().Contains(LogLevel::Error, "Default is active"));
    }
}

TEST_CASE("Requests naming a scene that does not exist are refused with logged errors", "[scripting][scenes]")
{
    SceneApp test;
    SetActive(test.scripting, "Missing");
    Destroy(test.scripting, "Missing");
    test.Frame();
    {
        INFO("A request for a missing scene changed the scenes");
        REQUIRE(SceneNames(test.headless.Get()) == std::vector<std::string>{"Default"});
    }
    {
        INFO("Each request for a missing scene was not one logged error");
        REQUIRE(ErrorCount(test.headless) == 2);
    }
}

TEST_CASE("Scenes.Active names the active scene, whoever changed it and however long its name", "[scripting][scenes]")
{
    SceneApp test;
    App& app = test.headless.Get();
    {
        INFO("Active did not name the scene active at install");
        REQUIRE(Active(test.scripting) == "Default");
    }
    app.ChangeActiveScene(app.CreateScene("From C++").GetName());
    {
        INFO("Active did not follow a change made from C++");
        REQUIRE(Active(test.scripting) == "From C++");
    }
    // Longer than the first buffer Active reads into, so it has to ask again with room.
    const std::string longName(300, 's');
    {
        INFO("Scenes.Create did not make the scene with the long name");
        REQUIRE(Create(test.scripting, longName));
    }
    SetActive(test.scripting, longName);
    test.Frame();
    {
        INFO("Active cut a long name short");
        REQUIRE(Active(test.scripting) == longName);
    }
}
