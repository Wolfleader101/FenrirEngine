// Parenting from C#: Entity.Parent and SetParent record a re-parent on the call context, played back in order with the
// other structural changes, keeping the child's world transform unless asked to keep its local one; refused with a
// logged error under the child's own descendant or another scene's entity; and a destroyed parent's children as C++
// leaves them.

#include "FixtureCalls.hpp"
#include "HeadlessApp.hpp"
#include "ScriptingProbe.hpp"
#include "TestExtension.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <optional>
#include <string>

#include "FenrirApp/App.hpp"
#include "FenrirECS/DefaultComponents.hpp"
#include "FenrirECS/Entity.hpp"
#include "FenrirECS/WorldTransform.hpp"
#include "FenrirScripting/Scripting.hpp"

using namespace Fenrir;
using namespace Fenrir::Testing;
using namespace Fenrir::Testing::ScriptFixture;

namespace
{
    constexpr const char* ParentingType = "Fenrir.ScriptFixture.Parenting";
    constexpr const char* ParentingSystemType = "Fenrir.ScriptFixture.ParentingSystem";

    template <typename Result, typename... Args>
    Result Parenting(Scripting& scripting, const char* method, Args... arguments)
    {
        return CallIn<Result>(ParentingType, scripting, method, arguments...);
    }

    bool Near(const Math::Vec3& left, const Math::Vec3& right)
    {
        return std::abs(left.x - right.x) < 1e-4F && std::abs(left.y - right.y) < 1e-4F &&
               std::abs(left.z - right.z) < 1e-4F;
    }

    std::string Text(const Math::Vec3& value)
    {
        return "(" + std::to_string(value.x) + ", " + std::to_string(value.y) + ", " + std::to_string(value.z) + ")";
    }

    // The parent of every worked example: at (10, 0, 0), turned a quarter about +Y (+X to -Z), and doubled.
    Entity MakeParent(EntityList& entities)
    {
        Entity parent = entities.CreateEntity();
        parent.GetComponent<Transform>() =
            Transform(Math::Vec3(10.0F, 0.0F, 0.0F),
                      Math::AngleAxis(Math::DegToRad(90.0F), Math::Vec3(0.0F, 1.0F, 0.0F)), Math::Vec3(2.0F));
        return parent;
    }

    Entity ParentOf(const Entity& entity)
    {
        return entity.GetComponent<Relationship>().parent;
    }

    // How many children the entity's Relationship links, walking firstChild and nextSibling.
    int ChildCount(const Entity& entity)
    {
        int count = 0;
        entity.ForEachChild([&](const Entity&) { ++count; });
        return count;
    }
} // namespace

TEST_CASE("setting Parent from C# re-parents keeping the child's world transform", "[scripting][parenting]")
{
    HeadlessApp headless;
    auto scripting = Scripting::Install(headless.Get(), ConfigFor(fixture));
    auto& entities = headless.Get().GetActiveScene().GetEntityList();
    const Entity parent = MakeParent(entities);
    const Entity child = entities.CreateEntity();
    child.GetComponent<Transform>().pos = Math::Vec3(10.0F, 0.0F, -2.0F);

    Parenting<void>(scripting, "SetParent", child.GetId(), parent.GetId());
    (void)ScriptingProbe::ApplyChanges(scripting);

    {
        INFO("The child is not the parent's child after playback");
        REQUIRE(ParentOf(child) == parent);
    }
    const Math::Vec3 world = GetWorldTransform(child).pos;
    {
        INFO("The child moved in the world to " + Text(world) + ", not staying at (10, 0, -2)");
        REQUIRE(Near(world, Math::Vec3(10.0F, 0.0F, -2.0F)));
    }
    const Math::Vec3 local = child.GetComponent<Transform>().pos;
    {
        INFO("The child's local position is " + Text(local) + ", not (1, 0, 0) under the turned, doubled parent");
        REQUIRE(Near(local, Math::Vec3(1.0F, 0.0F, 0.0F)));
    }
}

TEST_CASE("SetParent from C# keeping the local transform leaves the child's Transform as it was",
          "[scripting][parenting]")
{
    HeadlessApp headless;
    auto scripting = Scripting::Install(headless.Get(), ConfigFor(fixture));
    auto& entities = headless.Get().GetActiveScene().GetEntityList();
    const Entity parent = MakeParent(entities);
    const Entity child = entities.CreateEntity();
    child.GetComponent<Transform>().pos = Math::Vec3(1.0F, 2.0F, 3.0F);

    Parenting<void>(scripting, "SetParentKeepingLocal", child.GetId(), parent.GetId());
    (void)ScriptingProbe::ApplyChanges(scripting);

    {
        INFO("The child is not the parent's child after playback");
        REQUIRE(ParentOf(child) == parent);
    }
    const Math::Vec3 local = child.GetComponent<Transform>().pos;
    {
        INFO("The child's local position changed to " + Text(local) + " from (1, 2, 3)");
        REQUIRE(Near(local, Math::Vec3(1.0F, 2.0F, 3.0F)));
    }
    const Math::Vec3 world = GetWorldTransform(child).pos;
    {
        INFO("The child is at " + Text(world) + " in the world, not (16, 4, -2) under the parent");
        REQUIRE(Near(world, Math::Vec3(16.0F, 4.0F, -2.0F)));
    }
}

TEST_CASE("setting Parent to Entity.None from C# unparents keeping the world transform", "[scripting][parenting]")
{
    HeadlessApp headless;
    auto scripting = Scripting::Install(headless.Get(), ConfigFor(fixture));
    auto& entities = headless.Get().GetActiveScene().GetEntityList();
    const Entity parent = MakeParent(entities);
    const Entity child = entities.CreateEntity();
    parent.AddChild(child);
    child.GetComponent<Transform>().pos = Math::Vec3(1.0F, 0.0F, 0.0F);

    Parenting<void>(scripting, "SetParent", child.GetId(), NullEntity);
    (void)ScriptingProbe::ApplyChanges(scripting);

    {
        INFO("The child still has a parent after unparenting");
        REQUIRE_FALSE(ParentOf(child).IsValid());
    }
    {
        INFO("The parent still lists the child");
        REQUIRE(ChildCount(parent) == 0);
    }
    const Math::Vec3 local = child.GetComponent<Transform>().pos;
    {
        INFO("The unparented child's Transform is " + Text(local) + ", not the (10, 0, -2) it was at in the world");
        REQUIRE(Near(local, Math::Vec3(10.0F, 0.0F, -2.0F)));
    }
}

TEST_CASE("Entity.Parent reads the parent from C#, and no entity for one with none", "[scripting][parenting]")
{
    HeadlessApp headless;
    auto scripting = Scripting::Install(headless.Get(), ConfigFor(fixture));
    auto& entities = headless.Get().GetActiveScene().GetEntityList();
    const Entity parent = entities.CreateEntity();
    const Entity child = entities.CreateEntity();
    parent.AddChild(child);

    {
        INFO("C# did not read the child's parent");
        REQUIRE(Parenting<std::uint32_t>(scripting, "ParentOf", child.GetId()) == parent.GetId());
    }
    {
        INFO("C# read a parent for an entity with none");
        REQUIRE(Parenting<std::uint32_t>(scripting, "ParentOf", parent.GetId()) == NullEntity);
    }
}

TEST_CASE("a re-parent from a C# system is not seen inside that system and is after it returns",
          "[scripting][parenting]")
{
    HeadlessApp headless;
    auto scripting = Scripting::Install(headless.Get(), ConfigFor(fixture));
    auto& entities = headless.Get().GetActiveScene().GetEntityList();
    const Entity parent = entities.CreateEntity();
    const Entity child = entities.CreateEntity();

    CallIn<void>(ParentingSystemType, scripting, "Arm", child.GetId(), parent.GetId());
    headless.Get().RunFrame(HeadlessApp::FrameDelta);

    {
        INFO("The system saw its own re-parent before it returned");
        REQUIRE(CallIn<std::uint32_t>(ParentingSystemType, scripting, "SeenInside") == NullEntity);
    }
    {
        INFO("The re-parent did not land when the system returned");
        REQUIRE(ParentOf(child) == parent);
    }
}

TEST_CASE("re-parenting from C# under the parent it has keeps its place among the children", "[scripting][parenting]")
{
    HeadlessApp headless;
    auto scripting = Scripting::Install(headless.Get(), ConfigFor(fixture));
    auto& entities = headless.Get().GetActiveScene().GetEntityList();
    const Entity parent = entities.CreateEntity();
    const Entity first = entities.CreateEntity();
    const Entity second = entities.CreateEntity();
    parent.AddChild(first);
    parent.AddChild(second);

    Parenting<void>(scripting, "SetParent", first.GetId(), parent.GetId());
    (void)ScriptingProbe::ApplyChanges(scripting);

    INFO("The child re-parented under the parent it had moved from first to last among its children");
    REQUIRE(parent.GetComponent<Relationship>().firstChild == first);
}

TEST_CASE("re-parents from C# play back in the order recorded", "[scripting][parenting]")
{
    HeadlessApp headless;
    auto scripting = Scripting::Install(headless.Get(), ConfigFor(fixture));
    auto& entities = headless.Get().GetActiveScene().GetEntityList();
    const Entity first = entities.CreateEntity();
    const Entity second = entities.CreateEntity();
    const Entity child = entities.CreateEntity();

    Parenting<void>(scripting, "SetParent", child.GetId(), first.GetId());
    Parenting<void>(scripting, "SetParent", child.GetId(), second.GetId());
    (void)ScriptingProbe::ApplyChanges(scripting);

    {
        INFO("The child is not under the parent named last");
        REQUIRE(ParentOf(child) == second);
    }
    {
        INFO("The first parent still lists the child");
        REQUIRE(ChildCount(first) == 0);
    }
    {
        INFO("The second parent does not list the child exactly once");
        REQUIRE(ChildCount(second) == 1);
    }
}

TEST_CASE("re-parenting an entity under its own descendant from C# is refused with an error", "[scripting][parenting]")
{
    HeadlessApp headless;
    auto scripting = Scripting::Install(headless.Get(), ConfigFor(fixture));
    auto& entities = headless.Get().GetActiveScene().GetEntityList();
    const Entity top = entities.CreateEntity();
    const Entity middle = entities.CreateEntity();
    const Entity bottom = entities.CreateEntity();
    top.AddChild(middle);
    middle.AddChild(bottom);

    Parenting<void>(scripting, "SetParent", top.GetId(), bottom.GetId());
    (void)ScriptingProbe::ApplyChanges(scripting);

    {
        INFO("The entity was parented under its own descendant");
        REQUIRE_FALSE(ParentOf(top).IsValid());
    }
    {
        INFO("The middle entity left the top one");
        REQUIRE(ParentOf(middle) == top);
    }
    {
        INFO("The bottom entity left the middle one, or gained a child");
        REQUIRE((ParentOf(bottom) == middle && ChildCount(bottom) == 0));
    }
    {
        INFO("No error named the descendant: " + Errors(headless));
        REQUIRE(headless.Logger().Contains(LogLevel::Error, "descendant"));
    }
}

TEST_CASE("re-parenting under another scene's entity from C# is refused with an error", "[scripting][parenting]")
{
    HeadlessApp headless;
    auto scripting =
        Scripting::Install(headless.Get(), ConfigFor(fixture, {MakeComponent<TestNative::Tether>("Test.Tether")}));
    {
        INFO("The component with an Entity field was refused: " + Errors(headless));
        REQUIRE(scripting.HasScripts());
    }
    auto& entities = headless.Get().GetActiveScene().GetEntityList();
    Scene& other = headless.Get().CreateScene("other");
    const Entity elsewhere = other.GetEntityList().CreateEntity();
    const Entity child = entities.CreateEntity();
    Entity holder = entities.CreateEntity();
    holder.AddComponent<TestNative::Tether>(TestNative::Tether{elsewhere, 0});

    Parenting<void>(scripting, "SetParentToTethered", child.GetId(), holder.GetId());
    (void)ScriptingProbe::ApplyChanges(scripting);

    {
        INFO("The child was parented under another scene's entity");
        REQUIRE_FALSE(ParentOf(child).IsValid());
    }
    {
        INFO("The other scene's entity gained a child");
        REQUIRE(ChildCount(elsewhere) == 0);
    }
    {
        INFO("No error said the parent is in another scene: " + Errors(headless));
        REQUIRE(headless.Logger().Contains(LogLevel::Error, "another scene"));
    }
}

TEST_CASE("re-parenting an entity that is not alive from C# throws", "[scripting][parenting]")
{
    HeadlessApp headless;
    auto scripting = Scripting::Install(headless.Get(), ConfigFor(fixture));
    auto& entities = headless.Get().GetActiveScene().GetEntityList();
    const Entity dead = entities.CreateEntity();
    const std::uint32_t id = dead.GetId();
    entities.DestroyEntity(id);

    const auto message = Parenting<std::optional<std::string>>(scripting, "TrySetParentOfDead", id).value_or("");
    INFO("Re-parenting a dead entity said: " + message);
    REQUIRE(message.find("not alive") != std::string::npos);
}

// C++ destroys only the entity itself (EntityList::DestroyEntity): its children stay alive with their Transforms, so
// each is where its Transform alone puts it, with a link to the destroyed parent that reads as no parent. C# follows.
TEST_CASE("a parent destroyed from C# leaves its children alive, unparented where their Transforms put them",
          "[scripting][parenting]")
{
    HeadlessApp headless;
    auto scripting = Scripting::Install(headless.Get(), ConfigFor(fixture));
    auto& entities = headless.Get().GetActiveScene().GetEntityList();
    const Entity parent = MakeParent(entities);
    const Entity first = entities.CreateEntity();
    const Entity second = entities.CreateEntity();
    parent.AddChild(first);
    parent.AddChild(second);
    first.GetComponent<Transform>().pos = Math::Vec3(1.0F, 0.0F, 0.0F);

    Parenting<void>(scripting, "Destroy", parent.GetId());
    (void)ScriptingProbe::ApplyChanges(scripting);

    {
        INFO("Destroying the parent destroyed its children");
        REQUIRE((first.IsValid() && second.IsValid()));
    }
    {
        INFO("C# read a parent for a destroyed parent's child");
        REQUIRE(Parenting<std::uint32_t>(scripting, "ParentOf", first.GetId()) == NullEntity);
    }
    const Math::Vec3 world = GetWorldTransform(first).pos;
    {
        INFO("The child is at " + Text(world) + " in the world, not at its Transform's (1, 0, 0)");
        REQUIRE(Near(world, Math::Vec3(1.0F, 0.0F, 0.0F)));
    }
}

TEST_CASE("a destroyed parent's child re-parented from C# leaves its siblings behind", "[scripting][parenting]")
{
    HeadlessApp headless;
    auto scripting = Scripting::Install(headless.Get(), ConfigFor(fixture));
    auto& entities = headless.Get().GetActiveScene().GetEntityList();
    const Entity parent = entities.CreateEntity();
    const Entity first = entities.CreateEntity();
    const Entity second = entities.CreateEntity();
    parent.AddChild(first);
    parent.AddChild(second);
    Parenting<void>(scripting, "Destroy", parent.GetId());
    (void)ScriptingProbe::ApplyChanges(scripting);

    // The destroyed parent left the two linked as siblings; re-parenting one must lift it out of those links.
    const Entity holder = entities.CreateEntity();
    Parenting<void>(scripting, "SetParent", first.GetId(), holder.GetId());
    (void)ScriptingProbe::ApplyChanges(scripting);
    {
        INFO("The re-parented child is not under its new parent");
        REQUIRE(ParentOf(first) == holder);
    }
    {
        INFO("The new parent lists " + std::to_string(ChildCount(holder)) + " children, not the one re-parented");
        REQUIRE(ChildCount(holder) == 1);
    }
}

TEST_CASE("an entity created from C# reads no parent until playback, and is parented at once", "[scripting][parenting]")
{
    HeadlessApp headless;
    auto scripting = Scripting::Install(headless.Get(), ConfigFor(fixture));
    auto& entities = headless.Get().GetActiveScene().GetEntityList();
    const Entity parent = entities.CreateEntity();

    const auto seen = Parenting<std::uint32_t>(scripting, "CreateUnder", parent.GetId());
    {
        INFO("A created entity read a parent before playback");
        REQUIRE(seen == NullEntity);
    }
    (void)ScriptingProbe::ApplyChanges(scripting);
    const std::uint32_t created = Parenting<std::uint32_t>(scripting, "Created");
    INFO("The created entity is not under the parent after playback");
    REQUIRE(ParentOf(entities.GetEntity(created)) == parent);
}

TEST_CASE("re-parenting from C# keeping the world transform under a parent of zero scale is refused with an error",
          "[scripting][parenting]")
{
    HeadlessApp headless;
    auto scripting = Scripting::Install(headless.Get(), ConfigFor(fixture));
    auto& entities = headless.Get().GetActiveScene().GetEntityList();
    const Entity flat = entities.CreateEntity();
    flat.GetComponent<Transform>().scale = Math::Vec3(1.0F, 0.0F, 1.0F);
    const Entity child = entities.CreateEntity();
    child.GetComponent<Transform>().pos = Math::Vec3(1.0F, 2.0F, 3.0F);

    Parenting<void>(scripting, "SetParent", child.GetId(), flat.GetId());
    (void)ScriptingProbe::ApplyChanges(scripting);

    {
        INFO("The child was parented where no Transform keeps its place");
        REQUIRE_FALSE(ParentOf(child).IsValid());
    }
    {
        INFO("The child's Transform changed");
        REQUIRE(Near(child.GetComponent<Transform>().pos, Math::Vec3(1.0F, 2.0F, 3.0F)));
    }
    {
        INFO("No error named the zero scale: " + Errors(headless));
        REQUIRE(headless.Logger().Contains(LogLevel::Error, "zero component"));
    }
}
