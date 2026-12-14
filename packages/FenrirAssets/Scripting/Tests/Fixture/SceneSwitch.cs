using Fenrir.Scripting;

namespace AssetsScriptFixture;

// A scene made from C# after install (Scenes): created at once, and requested active for the end of the frame.
public static class SceneSwitch
{
    public static bool CreateAndActivate(string name)
    {
        bool made = Scenes.Create(name);
        Scenes.SetActive(name);
        return made;
    }

    // Requests `to` active and `from` destroyed, in that order, for the end of the frame.
    public static void SwitchAndDestroy(string to, string from)
    {
        Scenes.SetActive(to);
        Scenes.Destroy(from);
    }
}
