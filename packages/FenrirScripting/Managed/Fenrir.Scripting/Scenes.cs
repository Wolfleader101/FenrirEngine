namespace Fenrir.Scripting;

// Create, SetActive and Destroy are generated (Generated/Scenes.cs, from the natives' @facade marks in src/Bindings.cpp).
// This part holds the class doc and Active, a property over the native that writes the name into a span.

/// <summary>
/// The app's scenes by name, as <c>App</c>'s <c>CreateScene</c>, <c>RequestChangeActiveScene</c> and
/// <c>RequestDestroyScene</c> are in C++.
/// </summary>
/// <remarks>
/// <see cref="Create"/> makes an inactive scene at once, so it can be filled and requested active in the same frame.
/// <see cref="SetActive"/> and <see cref="Destroy"/> are scene requests: they wait until the end of the frame, after
/// every phase, and are applied in the order made, so no system sees the scenes change mid-frame. A restart makes a
/// scene under a fresh name, requests it active, then requests the old one destroyed: the activate lands first, so the
/// destroy is allowed. Script systems run against the active scene. Every installed package sets up its state for a
/// scene made here as for one made at start.
/// </remarks>
public static partial class Scenes
{
    /// <summary>The active scene's name: the scene every system, query and structural change works on.</summary>
    public static string Active
    {
        get
        {
            Span<char> name = stackalloc char[128];
            int length = Native.ScenesActive(name);
            if (length > name.Length)
            {
                name = new char[length];
                length = Native.ScenesActive(name);
            }
            return length > name.Length ? string.Empty : new string(name[..length]);
        }
    }
}
