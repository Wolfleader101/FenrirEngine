// The scene doors from C# (the serialisation csharp spec's "Scenes from C#"): Assets.LoadScene and Assets.CopyScene
// make a scene at once, not active, which Scenes.SetActive activates at the end of the frame; Assets.SaveScene writes
// the active scene, the ids it mints added through the change buffer; Assets.LoadSceneInto reads its file at once and
// adds its entities to the active scene when the change buffer plays back. Each compares what C# gave with what the
// same call gives from C++. A test that saves does so into a temporary asset root of its own.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "AssetsScriptingApp.hpp"

#include "FenrirECS/DefaultComponents.hpp"
#include "FenrirECS/Entity.hpp"
#include "FenrirECS/EntityId.hpp"
#include "FenrirECS/EntityList.hpp"
#include "FenrirScene/Scene.hpp"

namespace
{
    using namespace Fenrir;
    using namespace Fenrir::Testing;
    namespace fs = std::filesystem;

    constexpr const char* SceneDoorsType = "AssetsScriptFixture.SceneDoors";
    constexpr const char* SceneMergerType = "AssetsScriptFixture.SceneMerger";
    constexpr std::string_view LevelPath = "scenes/level1.scene.json5";

    // C#'s LoadStatus and SaveStatus by name, as C#'s enum spells them.
    template <typename Status>
    std::string_view StatusName(Status status)
    {
        if (status == Status::Succeeded)
        {
            return "Succeeded";
        }
        return status == Status::Partial ? "Partial" : "Failed";
    }

    // A load's result in the form the fixture writes C#'s (SceneDoors.Describe).
    std::string Summary(const SceneLoadResult& result)
    {
        return std::format("{}: entities {}, skipped {}, components {}, unknown {}, dropped {}, emptied {}, resources "
                           "skipped {}",
                           StatusName(result.status), result.entities, result.entitiesSkipped, result.components,
                           result.unknownComponentsKept, result.fieldsDropped, result.referencesEmptied,
                           result.resourcesSkipped);
    }

    // A save's result in the form the fixture writes C#'s (SceneDoors.Describe).
    std::string Summary(const SceneSaveResult& result)
    {
        return std::format("{}: entities {}, components {}, entities skipped {}, components skipped {}, kept lost {}, "
                           "null references {}",
                           StatusName(result.status), result.entitiesWritten, result.componentsWritten,
                           result.entitiesSkipped, result.componentsSkipped, result.keptComponentsLost,
                           result.nullReferences);
    }

    // An empty temporary asset root, removed afterwards.
    struct EmptyRoot
    {
        fs::path path;

        EmptyRoot()
        {
            static int counter = 0;
            path = fs::temp_directory_path() / ("fenrir-assets-scripting-scene-doors-" + std::to_string(++counter));
            std::error_code ignored;
            fs::remove_all(path, ignored);
            fs::create_directories(path);
        }

        ~EmptyRoot()
        {
            std::error_code ignored;
            fs::remove_all(path, ignored);
        }
    };

    std::string ReadText(const fs::path& path)
    {
        std::ifstream in(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    }

    // The names of `scene`'s entities, however many of each.
    std::multiset<std::string> NamesOf(Scene& scene)
    {
        EntityList& entities = scene.GetEntityList();
        std::multiset<std::string> names;
        entities.ForEachEntity([&](auto handle) {
            const Entity entity = entities.GetEntity(static_cast<std::uint32_t>(handle));
            names.emplace(entity.GetComponent<Name>().Get());
        });
        return names;
    }

    std::vector<std::string> ChildNames(const Entity& parent)
    {
        std::vector<std::string> names;
        parent.ForEachChild([&](const Entity& child) { names.emplace_back(child.GetComponent<Name>().Get()); });
        return names;
    }

    // A new entity of the active scene called `name`, under `parent` when it is given, with the id `id` when it is.
    Entity Spawn(App& app, const char* name, Entity parent = {}, std::string_view id = {})
    {
        Entity entity = app.GetActiveScene().GetEntityList().CreateEntity();
        entity.GetComponent<Name>().Set(name);
        if (parent.IsValid())
        {
            parent.AddChild(entity);
        }
        if (!id.empty())
        {
            entity.AddComponent<EntityId>(*ParseEntityId(id));
        }
        return entity;
    }
} // namespace

TEST_CASE("LoadScene from C# makes the scene at once, not active, with C++'s counts and entities",
          "[assets][scripting][scenes]")
{
    const std::string path = GENERATE(std::string(LevelPath), std::string("scenes/host.scene.json5"),
                                      std::string("scenes/squad.scene.json5"), std::string("scenes/tower.scene.json5"),
                                      std::string("scenes/unknown-components.scene.json5"));
    INFO(path);
    AssetsScriptingApp test;

    const std::string fromCSharp =
        test.Text(SceneDoorsType, "Load", std::string_view(path), std::string_view("FromCSharp"));
    {
        INFO("The scene was not made at once, or was made active");
        REQUIRE(test.Get().HasScene("FromCSharp"));
        REQUIRE(test.Get().GetActiveScene().GetName() == "Default");
    }
    const SceneLoadResult fromCpp = test.Store().LoadScene(test.Get(), path, "FromCpp");
    {
        INFO("C#'s result differs from C++'s for the same file");
        REQUIRE(fromCSharp == Summary(fromCpp));
    }
    INFO("The scene C# loaded holds other entities than the one C++ loaded");
    REQUIRE(NamesOf(test.Get().GetScene("FromCSharp")) == NamesOf(test.Get().GetScene("FromCpp")));
}

TEST_CASE("Scenes.SetActive activates a scene LoadScene from C# made in the same frame, at the frame's end",
          "[assets][scripting][scenes]")
{
    AssetsScriptingApp test;

    const std::string result =
        test.Text(SceneDoorsType, "LoadAndActivate", std::string_view(LevelPath), std::string_view("FromCSharp"));
    test.Frame();

    INFO(result);
    INFO("Scenes.SetActive did not activate the loaded scene at the end of the frame");
    REQUIRE(test.Get().GetActiveScene().GetName() == "FromCSharp");
}

TEST_CASE("LoadScene from C# refuses a name a scene already has, making no scene", "[assets][scripting][scenes]")
{
    AssetsScriptingApp test;
    const std::size_t before = NamesOf(test.Get().GetActiveScene()).size();

    const std::string result =
        test.Text(SceneDoorsType, "Load", std::string_view(LevelPath), std::string_view("Default"));

    INFO(result);
    INFO("The load was not Failed, or added to the scene of that name");
    REQUIRE(result.starts_with("Failed"));
    REQUIRE(NamesOf(test.Get().GetActiveScene()).size() == before);
}

TEST_CASE("CopyScene from C# makes a named copy of the active scene, not active", "[assets][scripting][scenes]")
{
    AssetsScriptingApp test;
    const Entity hero = Spawn(test.Get(), "Hero", {}, "h3r0a");
    Spawn(test.Get(), "Sidekick", hero, "s1dek");

    const bool copied = test.Call<bool>(SceneDoorsType, "Copy", std::string_view("Play"));

    {
        INFO("CopyScene did not make the copy");
        REQUIRE(copied);
        REQUIRE(test.Get().HasScene("Play"));
    }
    INFO("The copy is active, or holds other entities than the active scene");
    REQUIRE(test.Get().GetActiveScene().GetName() == "Default");
    REQUIRE(NamesOf(test.Get().GetScene("Play")) == NamesOf(test.Get().GetActiveScene()));
}

TEST_CASE("CopyScene from C# refuses a name a scene already has", "[assets][scripting][scenes]")
{
    AssetsScriptingApp test;
    test.Get().CreateScene("Play");

    INFO("A copy under a taken name was not refused");
    REQUIRE_FALSE(test.Call<bool>(SceneDoorsType, "Copy", std::string_view("Play")));
}

TEST_CASE("CopyScene from C# gives an entity the id its copy has only when the change buffer plays back",
          "[assets][scripting][scenes]")
{
    AssetsScriptingApp test;
    const Entity hero = Spawn(test.Get(), "Hero");

    const bool copied = test.Call<bool>(SceneDoorsType, "Copy", std::string_view("Play"));
    {
        INFO("CopyScene did not make the copy, or added the minted id before the change buffer played back");
        REQUIRE(copied);
        REQUIRE_FALSE(hero.HasComponent<EntityId>());
    }
    test.ApplyChanges();

    INFO("Once played back, the entity does not have the id its copy was given");
    REQUIRE(hero.HasComponent<EntityId>());
    std::uint64_t copyId = 0;
    EntityList& copies = test.Get().GetScene("Play").GetEntityList();
    copies.ForEachEntity([&](auto handle) {
        const Entity entity = copies.GetEntity(static_cast<std::uint32_t>(handle));
        if (std::string_view(entity.GetComponent<Name>().Get()) == "Hero")
        {
            copyId = entity.GetComponent<EntityId>().value;
        }
    });
    REQUIRE(copyId == hero.GetComponent<EntityId>().value);
}

TEST_CASE("SaveScene from C# gives an entity its minted id only when the change buffer plays back",
          "[assets][scripting][scenes]")
{
    EmptyRoot root;
    AssetsScriptingApp test(root.path);
    const Entity hero = Spawn(test.Get(), "Hero");

    const std::string saved = test.Text(SceneDoorsType, "Save", std::string_view("csharp.scene.json5"));
    {
        INFO(saved);
        INFO("The save did not succeed, or added the entity's id before the change buffer played back");
        REQUIRE(saved.starts_with("Succeeded"));
        REQUIRE_FALSE(hero.HasComponent<EntityId>());
    }
    test.ApplyChanges();
    {
        INFO("The change buffer did not give the entity its id");
        REQUIRE(hero.HasComponent<EntityId>());
    }
    INFO("C++'s save once the id is placed writes other bytes, so the file C# wrote named another id");
    REQUIRE(test.Store().SaveScene(test.Get().GetActiveScene(), "cpp.scene.json5").status == SaveStatus::Succeeded);
    REQUIRE(ReadText(root.path / "csharp.scene.json5") == ReadText(root.path / "cpp.scene.json5"));
}

TEST_CASE("SaveScene of a subtree from C# writes the bytes C++ writes, with its counts", "[assets][scripting][scenes]")
{
    EmptyRoot root;
    AssetsScriptingApp test(root.path);
    const Entity stage = Spawn(test.Get(), "Stage", {}, "st4ge");
    const Entity hero = Spawn(test.Get(), "Hero", stage, "h3r0a");
    Spawn(test.Get(), "Sidekick", hero, "s1dek");

    const std::string fromCSharp =
        test.Text(SceneDoorsType, "SaveSubtree", hero.GetId(), std::string_view("csharp.scene.json5"));
    const SceneSaveResult fromCpp = test.Store().SaveScene(test.Get().GetActiveScene(), hero, "cpp.scene.json5");

    {
        INFO("C#'s result differs from C++'s");
        REQUIRE(fromCSharp == Summary(fromCpp));
    }
    INFO("C# wrote other bytes than C++");
    REQUIRE(ReadText(root.path / "csharp.scene.json5") == ReadText(root.path / "cpp.scene.json5"));
}

TEST_CASE("LoadSceneInto from C# gives C++'s counts at once and adds the entities when the change buffer plays back",
          "[assets][scripting][scenes]")
{
    AssetsScriptingApp test;
    const Entity mount = Spawn(test.Get(), "Mount");
    const std::size_t before = NamesOf(test.Get().GetActiveScene()).size();
    Scene& reference = test.Get().CreateScene("Reference");
    const SceneLoadResult fromCpp = test.Store().LoadSceneInto(reference, LevelPath);

    const std::string fromCSharp =
        test.Text(SceneDoorsType, "LoadIntoUnder", std::string_view(LevelPath), mount.GetId());
    {
        INFO("C#'s result differs from C++'s for the same file");
        REQUIRE(fromCSharp == Summary(fromCpp));
    }
    {
        INFO("The entities were added before the change buffer played back");
        REQUIRE(NamesOf(test.Get().GetActiveScene()).size() == before);
    }
    test.ApplyChanges();
    INFO("The file's root is not under the mount, holding its children, once the change buffer played back");
    REQUIRE(ChildNames(mount) == std::vector<std::string>{"Level"});
    mount.ForEachChild(
        [](const Entity& level) { REQUIRE(ChildNames(level) == std::vector<std::string>{"Player", "Sun"}); });
}

TEST_CASE("LoadSceneInto from inside a C# system merges the file after the system, giving its counts",
          "[assets][scripting][scenes]")
{
    AssetsScriptingApp test;
    const Entity mount = Spawn(test.Get(), "Mount");
    Scene& reference = test.Get().CreateScene("Reference");
    const SceneLoadResult fromCpp = test.Store().LoadSceneInto(reference, LevelPath);
    test.Call<void>(SceneMergerType, "Arm", std::string_view(LevelPath), mount.GetId());

    test.Frame();

    {
        INFO("The system's call gave other counts than C++'s");
        REQUIRE(test.Text(SceneMergerType, "Result") == Summary(fromCpp));
    }
    INFO("The file's root was not merged under the mount after the system");
    REQUIRE(ChildNames(mount) == std::vector<std::string>{"Level"});
}

TEST_CASE("LoadSceneInto from C# with no parent merges the file's roots at the top", "[assets][scripting][scenes]")
{
    AssetsScriptingApp test;
    const std::size_t before = NamesOf(test.Get().GetActiveScene()).size();

    const std::string result = test.Text(SceneDoorsType, "LoadInto", std::string_view(LevelPath));
    test.ApplyChanges();

    INFO(result);
    INFO("The merge did not add the file's four entities, its root at the top");
    REQUIRE_FALSE(result.starts_with("Failed"));
    REQUIRE(NamesOf(test.Get().GetActiveScene()).size() == before + 4);
    REQUIRE(NamesOf(test.Get().GetActiveScene()).count("Level") == 1);
}

TEST_CASE("LoadSceneInto from C# under a parent destroyed before playback merges the file's roots at the top",
          "[assets][scripting][scenes]")
{
    AssetsScriptingApp test;
    Entity mount = Spawn(test.Get(), "Mount");
    const std::string result = test.Text(SceneDoorsType, "LoadIntoUnder", std::string_view(LevelPath), mount.GetId());
    test.Get().GetActiveScene().GetEntityList().DestroyEntity(mount);

    test.ApplyChanges();

    INFO(result);
    INFO("The file's root was dropped, or not put at the top, when its parent died before the merge");
    REQUIRE(NamesOf(test.Get().GetActiveScene()).count("Level") == 1);
    REQUIRE(NamesOf(test.Get().GetActiveScene()).count("Mount") == 0);
}
