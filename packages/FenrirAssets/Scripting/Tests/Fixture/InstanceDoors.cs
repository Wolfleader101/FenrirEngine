using Fenrir.Assets;
using Fenrir.Scripting;

namespace AssetsScriptFixture;

// The instance doors from C# (Assets.Instantiate, Unpack and FindInInstance). Instantiate gives its counts as text, in
// the form SceneDoors writes a load's in, so a test compares them with C++'s whole; the root it reserved is kept for
// Root to give back.
public static class InstanceDoors
{
    private static Entity root = Entity.None;

    public static uint Root() => root.Value;

    public static string Instantiate(string path) => Keep(Assets.Instantiate(path));

    public static string InstantiateUnder(string path, uint parent) =>
        Keep(Assets.Instantiate(path, new Entity(parent)));

    public static bool Unpack(uint instance) => Assets.Unpack(new Entity(instance));

    public static uint Find(uint instance, string sourceId) =>
        Assets.FindInInstance(new Entity(instance), sourceId).Value;

    public static string Keep(InstanceResult result)
    {
        root = result.Root;
        return Describe(result);
    }

    public static string Describe(InstanceResult result) =>
        $"{result.Status}: entities {result.Entities}, skipped {result.EntitiesSkipped}, components {result.Components}, " +
        $"unknown {result.UnknownComponentsKept}, dropped {result.FieldsDropped}, emptied {result.ReferencesEmptied}, " +
        $"resources skipped {result.ResourcesSkipped}";
}

// A game's system that instances a scene file into the active scene, once armed: on its next update it calls
// Instantiate under the parent given, whose instance the change buffer places after the system. The tests read what
// the call gave.
[System(Phase.Update)]
public sealed class InstancePlacer : ISystem
{
    private static string? path;
    private static uint parent;
    private static string result = "";

    public static string Result() => result;

    public static void Arm(string file, uint under)
    {
        path = file;
        parent = under;
        result = "";
    }

    public void OnUpdate(in SystemContext context)
    {
        if (path is null)
        {
            return;
        }
        result = InstanceDoors.Keep(Assets.Instantiate(path, new Entity(parent)));
        path = null;
    }
}
