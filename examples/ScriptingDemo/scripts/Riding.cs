using Fenrir.Assets;
using Fenrir.Math;
using Fenrir.Renderer;
using Fenrir.Scripting;

// Outside any Fenrir.* namespace, as a game's scripts are, so `Renderer` names the class and not the namespace.
namespace ScriptingDemo.Scripts;

// PARENTING FROM C#
//
// A small box, the Rider, is spawned from C# beside Box 2 and made its child: setting Entity.Parent re-parents it keeping
// where it is in the world, so it does not jump, and from then on it moves with Box 2, bobbing up and down and turning
// about it as Box 2 spins. Like creating an entity, a re-parent is a structural change: it lands when this system
// returns, so the Rider's Parent reads Box 2 only from the next frame, which is when this logs that it follows.

// Marks the Rider, so the scene gets one.
public struct Rider : IComponent
{
    public int Reported; // Nonzero once the log has said the Rider follows Box 2.
}

[System(Phase.Update, Order = 21)]
public sealed class RiderSetup : ISystem
{
    public void OnUpdate(in SystemContext context)
    {
        // Box 2 is the entity with a Bob (Bobbing.cs).
        Entity box = Entity.None;
        foreach (var (entity, _) in context.Query<Bob>())
            box = entity;
        if (box == Entity.None)
            return;

        bool ridden = false;
        foreach (var (entity, rider) in context.Query<Rider>())
        {
            ridden = true;
            if (rider.Reported == 0 && entity.Parent == box)
            {
                rider.Reported = 1;
                context.Log.Info("The Rider follows Box 2: C# parented it under the box, keeping where it was.");
            }
        }
        if (ridden)
            return;

        // A smaller copy of the box, two units to the side of Box 2 in the world, named, then put under Box 2. The spawn, the
        // Transform and Name that replace the ones it gives, and the re-parent land in that order when this system returns.
        Entity spawned = Renderer.SpawnModel(Assets.Load<Model>("BoxTextured/BoxTextured.gltf"));
        Vector3 beside = box.WorldTransform.Position + new Vector3(2.0f, 0.0f, 0.0f);
        spawned.Add(new Transform { Position = beside, Rotation = Quaternion.Identity, Scale = new Vector3(0.4f, 0.4f, 0.4f) });
        var name = new Name();
        name.SetText("Rider (child of Box 2)");
        spawned.Add(name);
        spawned.Add(new Rider());
        spawned.Parent = box;
    }
}
