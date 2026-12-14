#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "FenrirApp/App.hpp"
#include "FenrirECS/Entity.hpp"

namespace
{
    // Keeps the errors it is given, and calls `onError` (if any) after each; a second ConsoleLogger in one process
    // throws.
    class RecordingLogger : public Fenrir::ILogger
    {
      public:
        explicit RecordingLogger(std::shared_ptr<std::vector<std::string>> errors,
                                 std::function<void()> onError = nullptr)
            : m_errors(std::move(errors)), m_onError(std::move(onError))
        {
        }
        void AddLogger(std::shared_ptr<ILogger>) override
        {
        }
        void RemoveLogger(std::shared_ptr<ILogger>) override
        {
        }

      protected:
        void LogImpl(std::string_view) override
        {
        }
        void InfoImpl(std::string_view) override
        {
        }
        void WarnImpl(std::string_view) override
        {
        }
        void ErrorImpl(std::string_view message) override
        {
            m_errors->emplace_back(message);
            if (m_onError)
            {
                m_onError();
            }
        }
        void FatalImpl(std::string_view) override
        {
        }

      private:
        std::shared_ptr<std::vector<std::string>> m_errors;
        std::function<void()> m_onError;
    };

    struct Health
    {
        int value = 0;
    };
} // namespace

using Fenrir::App;
using Fenrir::Scene;

TEST_CASE("Creating scenes leaves other scenes and their entities where they were", "[app][scenes]")
{
    auto errors = std::make_shared<std::vector<std::string>>();
    App app(std::make_unique<RecordingLogger>(errors));
    Scene& first = app.CreateScene("First");
    Fenrir::Entity entity = first.GetEntityList().CreateEntity();
    entity.AddComponent<Health>(Health{42});

    for (int i = 0; i < 100; ++i)
    {
        app.CreateScene("Scene" + std::to_string(i));
    }

    INFO("creating more scenes moved the first scene");
    REQUIRE(&app.GetScene("First") == &first);
    INFO("the first scene lost its name when more scenes were created");
    REQUIRE(first.GetName() == "First");
    INFO("the first scene's entity lost its component when more scenes were created");
    REQUIRE(entity.HasComponent<Health>());
    INFO("the first scene's entity's component changed when more scenes were created");
    REQUIRE(entity.GetComponent<Health>().value == 42);
    INFO("creating scenes logged an error");
    REQUIRE(errors->empty());
}

TEST_CASE("HasScene says whether a scene of that name exists, without logging", "[app][scenes]")
{
    auto errors = std::make_shared<std::vector<std::string>>();
    App app(std::make_unique<RecordingLogger>(errors));
    app.CreateScene("Level");
    app.ChangeActiveScene("Level");

    INFO("HasScene did not find the scene the app starts with");
    REQUIRE(app.HasScene("Default"));
    INFO("HasScene did not find a created scene");
    REQUIRE(app.HasScene("Level"));
    INFO("HasScene found a scene that was never made");
    REQUIRE_FALSE(app.HasScene("Missing"));
    INFO("HasScene matched a name by prefix");
    REQUIRE_FALSE(app.HasScene("Lev"));

    app.DestroyScene("Default");
    INFO("HasScene still found a destroyed scene");
    REQUIRE_FALSE(app.HasScene("Default"));
    INFO("HasScene logged an error for a missing name");
    REQUIRE(errors->empty());
}

TEST_CASE("Destroying a scene before the active one keeps the same scene active", "[app][scenes]")
{
    auto errors = std::make_shared<std::vector<std::string>>();
    App app(std::make_unique<RecordingLogger>(errors));
    app.CreateScene("First");
    app.CreateScene("Second");
    Scene& third = app.CreateScene("Third");
    app.ChangeActiveScene("Third");

    app.DestroyScene("First");

    INFO("destroying an earlier scene changed which scene object is active");
    REQUIRE(&app.GetActiveScene() == &third);
    INFO("destroying an earlier scene made another scene active");
    REQUIRE(app.GetActiveScene().GetName() == "Third");
    INFO("destroying an inactive scene logged an error");
    REQUIRE(errors->empty());
}

TEST_CASE("Destroying the active scene is refused with a logged error", "[app][scenes]")
{
    auto errors = std::make_shared<std::vector<std::string>>();
    App app(std::make_unique<RecordingLogger>(errors));
    Scene& level = app.CreateScene("Level");
    Fenrir::Entity entity = level.GetEntityList().CreateEntity();
    entity.AddComponent<Health>(Health{7});
    app.ChangeActiveScene("Level");

    app.DestroyScene("Level");

    INFO("the active scene stopped being active when destroying it was refused");
    REQUIRE(&app.GetActiveScene() == &level);
    INFO("the active scene was removed although destroying it was refused");
    REQUIRE(&app.GetScene("Level") == &level);
    INFO("the active scene's entity changed although destroying it was refused");
    REQUIRE(entity.GetComponent<Health>().value == 7);
    INFO("refusing to destroy the active scene did not log exactly one error");
    REQUIRE(errors->size() == 1);
}

namespace
{
    std::vector<std::string> SceneNames(App& app)
    {
        std::vector<std::string> names;
        app.ForEachScene([&names](Scene& scene) { names.push_back(scene.GetName()); });
        return names;
    }
} // namespace

TEST_CASE("Scene requests made during a frame take effect after its last phase, in the order made", "[app][scenes]")
{
    auto errors = std::make_shared<std::vector<std::string>>();
    App app(std::make_unique<RecordingLogger>(errors));
    app.CreateScene("Title");
    app.CreateScene("Level");
    std::vector<std::string> seenAtRender;
    std::string activeAtRender;
    bool requested = false;
    app.AddSequentialSystem(Fenrir::SchedulePriority::Update, [&requested](App& running) {
        if (requested)
            return;
        requested = true;
        // Destroying Default is refused while it is active, so this succeeds only if the activate lands first.
        running.RequestChangeActiveScene("Title");
        running.RequestDestroyScene("Default");
        running.RequestChangeActiveScene("Level");
    });
    app.AddSequentialSystem(Fenrir::SchedulePriority::Render, [&](App& running) {
        if (seenAtRender.empty())
        {
            seenAtRender = SceneNames(running);
            activeAtRender = running.GetActiveScene().GetName();
        }
    });

    app.RunFrame(0.0);

    INFO("a destroy request took effect before the frame's last phase");
    REQUIRE(seenAtRender == std::vector<std::string>{"Default", "Title", "Level"});
    INFO("an activate request took effect before the frame's last phase");
    REQUIRE(activeAtRender == "Default");
    INFO("the destroy request was not applied at the end of the frame, after the activate made before it");
    REQUIRE(SceneNames(app) == std::vector<std::string>{"Title", "Level"});
    INFO("the last activate request did not leave its scene active");
    REQUIRE(app.GetActiveScene().GetName() == "Level");
    INFO("requests applied in the order made logged an error");
    REQUIRE(errors->empty());
}

TEST_CASE("A restart made of create, a request to activate and a request to destroy the old scene in one frame leaves "
          "only the new scene, active",
          "[app][scenes]")
{
    auto errors = std::make_shared<std::vector<std::string>>();
    App app(std::make_unique<RecordingLogger>(errors));
    app.CreateScene("Level");
    app.ChangeActiveScene("Level");
    app.DestroyScene("Default");
    app.AddSequentialSystem(Fenrir::SchedulePriority::Update, [](App& running) {
        if (running.GetTime().frameCount != 1)
            return;
        running.CreateScene("Level Again");
        running.RequestChangeActiveScene("Level Again");
        running.RequestDestroyScene("Level");
    });

    app.RunFrame(0.0);

    INFO("the restart did not leave only the new scene");
    REQUIRE(SceneNames(app) == std::vector<std::string>{"Level Again"});
    INFO("the restart did not leave the new scene active");
    REQUIRE(app.GetActiveScene().GetName() == "Level Again");
    INFO("the restart logged an error");
    REQUIRE(errors->empty());
}

TEST_CASE("Scene requests refused at their turn, to destroy the active scene or name a scene that does not exist, are "
          "logged errors, and later requests still apply",
          "[app][scenes]")
{
    auto errors = std::make_shared<std::vector<std::string>>();
    App app(std::make_unique<RecordingLogger>(errors));
    Scene& level = app.CreateScene("Level");
    Scene& defaultScene = app.GetActiveScene();
    Fenrir::Entity entity = defaultScene.GetEntityList().CreateEntity();
    entity.AddComponent<Health>(Health{7});

    app.RequestDestroyScene("Default");
    app.RequestChangeActiveScene("Missing");
    app.RequestDestroyScene("Missing");
    app.RequestChangeActiveScene("Level");
    app.RunFrame(0.0);

    INFO("the active scene was destroyed by request");
    REQUIRE(&app.GetScene("Default") == &defaultScene);
    INFO("the active scene's entity changed although the request to destroy it was refused");
    REQUIRE(entity.GetComponent<Health>().value == 7);
    INFO("the request after the refused ones did not apply");
    REQUIRE(&app.GetActiveScene() == &level);
    INFO("the three refused requests did not log exactly one error each");
    REQUIRE(errors->size() == 3);
}

TEST_CASE("A scene request made while the requests are applied waits for the next frame", "[app][scenes]")
{
    auto errors = std::make_shared<std::vector<std::string>>();
    // The refused request below logs while the requests are applied; the logger then makes a request of its own.
    App* running = nullptr;
    bool requested = false;
    App app(std::make_unique<RecordingLogger>(errors, [&running, &requested] {
        if (running == nullptr || requested)
            return;
        requested = true;
        running->RequestChangeActiveScene("Level");
    }));
    running = &app;
    app.CreateScene("Level");

    app.RequestChangeActiveScene("Missing");
    app.RunFrame(0.0);

    INFO("a request made while the requests were applied took effect in the same frame");
    REQUIRE(app.GetActiveScene().GetName() == "Default");
    app.RunFrame(0.0);
    INFO("a request made while the requests were applied did not take effect at the end of the next frame");
    REQUIRE(app.GetActiveScene().GetName() == "Level");
    INFO("the request to activate a missing scene did not log exactly one error");
    REQUIRE(errors->size() == 1);
}

TEST_CASE("Scene requests from systems run in parallel take effect in the order the systems were registered",
          "[app][scenes]")
{
    auto errors = std::make_shared<std::vector<std::string>>();
    App app(std::make_unique<RecordingLogger>(errors), 2);
    app.CreateScene("First");
    app.CreateScene("Second");
    app.AddSystems(Fenrir::SchedulePriority::Update,
                   {[](App& running) {
                        // Late, so without the hold its request would come second.
                        std::this_thread::sleep_for(std::chrono::milliseconds(50));
                        running.RequestChangeActiveScene("First");
                    },
                    [](App& running) { running.RequestChangeActiveScene("Second"); }});

    app.RunFrame(0.0);

    INFO("parallel systems' requests did not take effect in the order the systems were registered");
    REQUIRE(app.GetActiveScene().GetName() == "Second");
    INFO("the parallel systems' requests logged an error");
    REQUIRE(errors->empty());
}

TEST_CASE("A scene created from inside a system exists at once and is not active", "[app][scenes]")
{
    auto errors = std::make_shared<std::vector<std::string>>();
    App app(std::make_unique<RecordingLogger>(errors));
    bool foundAtOnce = false;
    std::vector<std::string> seenInPostUpdate;
    std::string activeInPostUpdate;
    app.AddSequentialSystem(Fenrir::SchedulePriority::Update, [&foundAtOnce](App& running) {
        Scene& made = running.CreateScene("Made");
        foundAtOnce = &running.GetScene("Made") == &made;
    });
    app.AddSequentialSystem(Fenrir::SchedulePriority::PostUpdate, [&](App& running) {
        seenInPostUpdate = SceneNames(running);
        activeInPostUpdate = running.GetActiveScene().GetName();
    });

    app.RunFrame(0.0);

    INFO("a scene created from a system could not be found by name in that system");
    REQUIRE(foundAtOnce);
    INFO("a scene created from a system was not there for the next phase");
    REQUIRE(seenInPostUpdate == std::vector<std::string>{"Default", "Made"});
    INFO("creating a scene from a system made it active");
    REQUIRE(activeInPostUpdate == "Default");
    INFO("a scene created from a system was active at the end of the frame");
    REQUIRE(app.GetActiveScene().GetName() == "Default");
    INFO("creating a scene from a system logged an error");
    REQUIRE(errors->empty());
}

TEST_CASE("A scene created while every scene is visited is not visited by that pass", "[app][scenes]")
{
    auto errors = std::make_shared<std::vector<std::string>>();
    App app(std::make_unique<RecordingLogger>(errors));
    app.CreateScene("Level");
    std::vector<std::string> visited;

    app.ForEachScene([&](Scene& scene) {
        visited.push_back(scene.GetName());
        app.CreateScene(scene.GetName() + " Copy");
    });

    INFO("the pass did not visit exactly the scenes there were when it started");
    REQUIRE(visited == std::vector<std::string>{"Default", "Level"});
    INFO("the scenes created during the pass were not kept");
    REQUIRE(SceneNames(app) == std::vector<std::string>{"Default", "Level", "Default Copy", "Level Copy"});
}

TEST_CASE("The immediate scene calls take effect at once while scene requests wait for the frame's end",
          "[app][scenes]")
{
    auto errors = std::make_shared<std::vector<std::string>>();
    App app(std::make_unique<RecordingLogger>(errors));
    app.CreateScene("Now");
    app.CreateScene("Later");
    app.CreateScene("Gone");
    std::string activeInPostUpdate;
    std::vector<std::string> seenInPostUpdate;
    app.AddSequentialSystem(Fenrir::SchedulePriority::Update, [](App& running) {
        if (running.GetTime().frameCount != 1)
            return;
        running.ChangeActiveScene("Now");
        running.DestroyScene("Gone");
        running.RequestChangeActiveScene("Later");
    });
    app.AddSequentialSystem(Fenrir::SchedulePriority::PostUpdate, [&](App& running) {
        if (running.GetTime().frameCount != 1)
            return;
        activeInPostUpdate = running.GetActiveScene().GetName();
        seenInPostUpdate = SceneNames(running);
    });

    app.RunFrame(0.0);

    INFO("the immediate activate did not take effect at once, or the request did not wait");
    REQUIRE(activeInPostUpdate == "Now");
    INFO("the immediate destroy did not take effect at once");
    REQUIRE(seenInPostUpdate == std::vector<std::string>{"Default", "Now", "Later"});
    INFO("the request did not take effect at the frame's end");
    REQUIRE(app.GetActiveScene().GetName() == "Later");
    INFO("the immediate and requested calls logged an error");
    REQUIRE(errors->empty());
}
