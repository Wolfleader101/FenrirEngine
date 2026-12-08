using Fenrir.Scripting;

namespace Fenrir.ScriptFixture;

// Re-parenting from C#, called by the tests through Iris; they play the changes back as the runner does. An entity is
// passed as its value, uint.MaxValue for no entity.
public static class Parenting
{
    private static Entity Named(uint value) => value == uint.MaxValue ? Entity.None : new Entity(value);

    // entity.Parent = parent: keeps the child's world transform, and unparents for no entity.
    public static void SetParent(uint child, uint parent) => new Entity(child).Parent = Named(parent);

    public static void SetParentKeepingLocal(uint child, uint parent) =>
        new Entity(child).SetParent(Named(parent), keepWorldTransform: false);

    // The child's parent's value: uint.MaxValue for none.
    public static uint ParentOf(uint child) => new Entity(child).Parent.Value;

    // Parents the child under the entity the holder's Tether names, which the test puts in another scene.
    public static void SetParentToTethered(uint child, uint holder) =>
        new Entity(child).Parent = new Entity(holder).Get<Tether>().Target;

    public static void Destroy(uint entity) => new Entity(entity).Destroy();

    private static uint created = uint.MaxValue;

    // Creates an entity and parents it under `parent` at once; returns the parent it read before playback.
    public static uint CreateUnder(uint parent)
    {
        var entity = Entity.Create();
        entity.Parent = new Entity(parent);
        created = entity.Value;
        return entity.Parent.Value;
    }

    // The entity CreateUnder made.
    public static uint Created() => created;

    // What re-parenting an entity that is not alive says: the message, or "no exception".
    public static string? TrySetParentOfDead(uint child)
    {
        try
        {
            new Entity(child).Parent = Entity.None;
            return "no exception";
        }
        catch (InvalidOperationException exception)
        {
            return exception.Message;
        }
    }
}

// Once armed, re-parents a child under a parent and reads the child's parent back in the same system: the change lands
// when the system returns, so the read sees the parent it had.
[System(Phase.Update)]
public sealed class ParentingSystem : ISystem
{
    private static bool armed;
    private static uint child;
    private static uint parent;
    private static uint seenInside = uint.MaxValue;

    public static void Arm(uint childValue, uint parentValue)
    {
        armed = true;
        child = childValue;
        parent = parentValue;
        seenInside = uint.MaxValue;
    }

    // The parent the system read just after setting it: uint.MaxValue for none.
    public static uint SeenInside() => seenInside;

    public void OnUpdate(in SystemContext context)
    {
        if (!armed)
            return;
        armed = false;
        var entity = new Entity(child);
        entity.Parent = new Entity(parent);
        seenInside = entity.Parent.Value;
    }
}
