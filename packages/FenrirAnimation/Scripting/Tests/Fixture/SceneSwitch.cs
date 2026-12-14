using Fenrir.Scripting;

namespace Fenrir.AnimationScriptFixture;

// A scene made from C# after install (Scenes): created at once, and requested active for the end of the frame.
public static class SceneSwitch
{
    public static bool CreateAndActivate(string name)
    {
        bool made = Scenes.Create(name);
        Scenes.SetActive(name);
        return made;
    }
}
