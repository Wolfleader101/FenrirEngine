using Fenrir.Assets;
using Fenrir.Scripting;

namespace AssetsScriptFixture;

// The scene doors from C# (Assets.LoadScene, CopyScene, SaveScene and LoadSceneInto). Each gives its result as text, in
// the form the tests write C++'s result in, so a test compares the two whole.
public static class SceneDoors
{
    public static string Load(string path, string name) => Describe(Assets.LoadScene(path, name));

    // Loads `path` into a new scene called `name`, then requests it active for the end of the frame.
    public static string LoadAndActivate(string path, string name)
    {
        SceneLoadResult result = Assets.LoadScene(path, name);
        Scenes.SetActive(name);
        return Describe(result);
    }

    public static bool Copy(string name) => Assets.CopyScene(name);

    public static string Save(string path) => Describe(Assets.SaveScene(path));

    public static string SaveSubtree(uint root, string path) => Describe(Assets.SaveScene(new Entity(root), path));

    public static string LoadInto(string path) => Describe(Assets.LoadSceneInto(path));

    public static string LoadIntoUnder(string path, uint parent) =>
        Describe(Assets.LoadSceneInto(path, new Entity(parent)));

    public static string Describe(SceneLoadResult result) =>
        $"{result.Status}: entities {result.Entities}, skipped {result.EntitiesSkipped}, components {result.Components}, " +
        $"unknown {result.UnknownComponentsKept}, dropped {result.FieldsDropped}, emptied {result.ReferencesEmptied}, " +
        $"resources skipped {result.ResourcesSkipped}";

    public static string Describe(SceneSaveResult result) =>
        $"{result.Status}: entities {result.EntitiesWritten}, components {result.ComponentsWritten}, " +
        $"entities skipped {result.EntitiesSkipped}, components skipped {result.ComponentsSkipped}, " +
        $"kept lost {result.KeptComponentsLost}, null references {result.NullReferences}";
}

// A game's system that merges a scene file into the active scene, once armed: on its next update it calls
// LoadSceneInto under the parent given, whose entities the change buffer adds after the system. The tests read what the
// call gave.
[System(Phase.Update)]
public sealed class SceneMerger : ISystem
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
        result = SceneDoors.Describe(Assets.LoadSceneInto(path, new Entity(parent)));
        path = null;
    }
}
