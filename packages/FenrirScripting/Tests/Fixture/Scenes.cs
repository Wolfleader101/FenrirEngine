using Fenrir.Scripting;

namespace Fenrir.ScriptFixture;

// The Scenes facade from C#: the doors the scene tests call, and a system that restarts a level from inside a frame and
// records which scene each Update ran against. The system does nothing until a test sets RestartTo or calls Watch.
public static class SceneCalls
{
    public static string? RestartFrom;
    public static string? RestartTo;
    public static bool Watching;

    private static readonly List<string> Seen = new();

    public static bool Create(string name) => Scenes.Create(name);

    public static void SetActive(string name) => Scenes.SetActive(name);

    public static void Destroy(string name) => Scenes.Destroy(name);

    public static string Active() => Scenes.Active;

    // A long name, so Active has to ask again with more room.
    public static string LongName() => new('s', 300);

    public static void Restart(string from, string to)
    {
        RestartFrom = from;
        RestartTo = to;
    }

    public static void Watch() => Watching = true;

    public static string SeenDump() => string.Join(",", Seen);

    internal static void Record(string text)
    {
        if (Watching)
            Seen.Add(text);
    }

    // A Velocity entity in the active scene, made as a system's changes are.
    public static void MakeVelocity() => Entity.Create().Add<Velocity>();
}

// Each Update: records the active scene's name and how many Velocity entities the query sees there, then, when asked,
// makes a fresh scene, requests it active and requests the old one destroyed, and makes a Velocity entity, which lands
// in the scene still active.
[System(Phase.Update, Order = 40)]
public sealed class SceneRestartSystem : ISystem
{
    public void OnUpdate(in SystemContext context)
    {
        int velocities = 0;
        foreach (var (entity, velocity) in context.Query<Velocity>())
            velocities++;
        SceneCalls.Record(Scenes.Active + "=" + velocities);

        if (SceneCalls.RestartTo is not { } to || SceneCalls.RestartFrom is not { } from)
            return;
        SceneCalls.RestartTo = null;
        SceneCalls.RestartFrom = null;
        SceneCalls.Record("created=" + Scenes.Create(to));
        Scenes.SetActive(to);
        Scenes.Destroy(from);
        context.CreateEntity().Add<Velocity>();
        SceneCalls.Record("still=" + Scenes.Active);
    }
}
