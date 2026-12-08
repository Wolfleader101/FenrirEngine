// SpawnModel from C# (spec seam 7: SpawnModel returning a usable root): recorded through the change buffer, its root
// usable in the same system, and the tree it makes the one C++'s SpawnModel makes. The fixture model is
// two_parts.gltf: a node "Body" with two meshes and a child node "Tip".

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "FenrirECS/DefaultComponents.hpp"
#include "FenrirECS/WorldTransform.hpp"
#include "FenrirRenderer/Components.hpp"
#include "FenrirRenderer/SpawnModel.hpp"
#include "FenrirSkeleton/SkeletonPose.hpp"
#include "FenrirSkeleton/Skeletons.hpp"
#include "RendererScriptingApp.hpp"

using namespace Fenrir;
using namespace Fenrir::Testing;

namespace
{
    // One entity of a spawned tree, as a caller sees it: its name, place, what it draws, and its children, in order.
    struct Node
    {
        std::string name;
        Math::Vec3 position{0.0f};
        Math::Quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
        Math::Vec3 scale{1.0f};
        bool draws = false;
        AssetHandle<Mesh> mesh;
        AssetHandle<Material> material;
        std::vector<Node> children;
    };

    Node DescribeTree(const Entity& entity)
    {
        Node node;
        node.name = entity.GetComponent<Name>().Get();
        const Transform& transform = entity.GetComponent<Transform>();
        node.position = transform.pos;
        node.rotation = transform.rot;
        node.scale = transform.scale;
        if (entity.HasComponent<MeshRenderer>())
        {
            node.draws = true;
            node.mesh = entity.GetComponent<MeshRenderer>().mesh;
            node.material = entity.GetComponent<MeshRenderer>().material;
        }
        entity.ForEachChild([&](const Entity& child) { node.children.push_back(DescribeTree(child)); });
        return node;
    }

    // Whether two trees are the same, below their roots (whose places a caller sets).
    bool SameBelow(const Node& a, const Node& b)
    {
        if (a.name != b.name || a.draws != b.draws || a.mesh.index != b.mesh.index ||
            a.mesh.generation != b.mesh.generation || a.material.index != b.material.index ||
            a.material.generation != b.material.generation || a.children.size() != b.children.size())
        {
            return false;
        }
        for (std::size_t i = 0; i < a.children.size(); ++i)
        {
            const Node& x = a.children[i];
            const Node& y = b.children[i];
            if (x.position != y.position || x.rotation != y.rotation || x.scale != y.scale || !SameBelow(x, y))
            {
                return false;
            }
        }
        return true;
    }
} // namespace

TEST_CASE("SpawnModel from C# returns a root usable in the same system, over the tree C++'s SpawnModel makes",
          "[renderer][scripting]")
{
    RendererScriptingApp test;
    const Entity parent = test.Entities().CreateEntity();
    test.Call<void>(ModelSpawnerType, "Arm", parent.GetId());
    test.Frame();

    {
        INFO("The root C# got should have been alive in the system that spawned it");
        REQUIRE(test.Call<bool>(ModelSpawnerType, "RootAliveAtOnce"));
    }
    const auto rootId = test.Call<std::uint32_t>(ModelSpawnerType, "Root");
    REQUIRE(test.Entities().HasEntity(rootId));
    const Entity root = test.Entities().GetEntity(rootId);
    {
        INFO("The Transform C# gave the root in the same system should have played back after the spawn's");
        REQUIRE(root.GetComponent<Transform>().pos == Math::Vec3(4.0f, 5.0f, 6.0f));
    }
    {
        INFO("The root should be the child of the parent C# named");
        REQUIRE(root.GetComponent<Relationship>().parent == parent);
    }

    const auto model = test.Store().Load<Model>("two_parts.gltf", AssetOwner::App()).handle;
    const Entity expected = SpawnModel(test.Get(), test.Get().GetActiveScene(), model);
    const Node spawned = DescribeTree(root);
    const Node made = DescribeTree(expected);
    INFO("The tree under the root should be C++'s: two_parts, Body drawing its first mesh, under it Tip and "
         "Body mesh 2 drawing the second, with the same names, places, meshes and materials, in order");
    REQUIRE(spawned.name == "two_parts");
    REQUIRE(spawned.children.size() == 1);
    REQUIRE(spawned.children[0].children.size() == 2);
    REQUIRE(SameBelow(spawned, made));
}

TEST_CASE("SpawnModel from C# with no parent spawns at the top of the scene", "[renderer][scripting]")
{
    RendererScriptingApp test;
    test.Call<void>(ModelSpawnerType, "Arm", noEntity);
    test.Frame();

    const auto rootId = test.Call<std::uint32_t>(ModelSpawnerType, "Root");
    REQUIRE(test.Entities().HasEntity(rootId));
    INFO("The root should have no parent");
    REQUIRE_FALSE(test.Entities().GetEntity(rootId).GetComponent<Relationship>().parent.IsValid());
}

TEST_CASE(
    "SpawnModel from C# gives a skinned model its SkinnedMeshes, naming the spawned skeleton, and its SkeletonPose",
    "[renderer][scripting][skinning]")
{
    RendererScriptingApp test(FENRIR_ANIMATION_FIXTURES);
    // The skinning source the playback gives the skeletons through; installed after scripting, which it need not
    // precede, since SpawnModel finds it when its changes play back.
    Skeletons skeletons = Skeletons::Install(test.Get());
    const auto model = test.Store().Load<Model>("rig.gltf", AssetOwner::App());
    REQUIRE(model.Ok());
    const auto rootId =
        test.Call<std::uint32_t>(RendererCallsType, "SpawnHandle", model.handle.index, model.handle.generation);
    REQUIRE(test.Entities().HasEntity(rootId));
    test.ApplyChanges();

    int skinned = 0;
    int ready = 0;
    std::vector<Entity> tree;
    std::function<void(const Entity&)> visit = [&](const Entity& entity) {
        tree.push_back(entity);
        entity.ForEachChild(visit);
    };
    visit(test.Entities().GetEntity(rootId));
    for (const Entity& entity : tree)
    {
        if (entity.HasComponent<SkeletonPose>() &&
            Skeletons::GetPoseState(test.Get().GetActiveScene(), entity) == PoseState::Ready)
        {
            ++ready;
        }
        if (!entity.HasComponent<SkinnedMesh>())
        {
            continue;
        }
        ++skinned;
        const Entity skeleton = entity.GetComponent<SkinnedMesh>().skeleton;
        INFO("The SkinnedMesh should name the spawned owner, the mesh entity's parent, which carries the pose");
        CHECK(skeleton.IsValid());
        CHECK(entity.GetComponent<Relationship>().parent == skeleton);
        CHECK(skeleton.HasComponent<SkeletonPose>());
        CHECK(entity.HasComponent<MeshRenderer>());
    }
    CHECK(skinned >= 1);
    CHECK(ready == 1);
}

TEST_CASE("a root SpawnModel made from C# is re-parented in the same call, keeping its world transform and its tree",
          "[renderer][scripting][parenting]")
{
    RendererScriptingApp test;
    Entity holder = test.Entities().CreateEntity();
    holder.GetComponent<Transform>().pos = Math::Vec3(3.0f, 0.0f, 0.0f);
    const auto model = test.Store().Load<Model>("two_parts.gltf", AssetOwner::App()).handle;
    // Where a root of this model sits when nothing parents it: C++'s SpawnModel at the top of the scene.
    const Math::Vec3 alone = SpawnModel(test.Get(), test.Get().GetActiveScene(), model).GetComponent<Transform>().pos;

    const auto rootId =
        test.Call<std::uint32_t>(RendererCallsType, "SpawnUnder", model.index, model.generation, holder.GetId());
    test.ApplyChanges();

    REQUIRE(test.Entities().HasEntity(rootId));
    const Entity root = test.Entities().GetEntity(rootId);
    {
        INFO("The spawned root is not under the holder after playback");
        REQUIRE(root.GetComponent<Relationship>().parent == holder);
    }
    {
        INFO("The root moved in the world: it should stay where an unparented root sits");
        const Math::Vec3 world = GetWorldTransform(root).pos;
        REQUIRE((std::abs(world.x - alone.x) < 1e-4f && std::abs(world.y - alone.y) < 1e-4f &&
                 std::abs(world.z - alone.z) < 1e-4f));
    }
    {
        INFO("The root's tree did not come with it: its one child should be Body");
        REQUIRE(DescribeTree(root).children.size() == 1);
        REQUIRE(DescribeTree(root).children[0].name == "Body");
    }
}
