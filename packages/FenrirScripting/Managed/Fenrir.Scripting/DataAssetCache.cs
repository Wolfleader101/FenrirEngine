using System.ComponentModel;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

namespace Fenrir.Scripting;

/// <summary>
/// The generation cache (ADR-0083 §2): each data asset C# has read, by its handle's numbers, as the one instance its codec
/// materialised from the store's tree, with the revision that tree had. The asset store's facade (Fenrir.Assets'
/// <c>Assets.TryGet</c>) asks the store whether the revision moved and keeps the instance while it has not, so a reader
/// each frame costs one native call and no copy. The instance is a shared view: a holder that changes it changes every
/// holder's, and the store sees nothing until <c>Assets.Replace</c>.
/// </summary>
/// <remarks>
/// Emptied whenever a script generation stops, so no instance of a script's class keeps its collectible assembly alive,
/// and the next read materialises from the store's kept tree: by <see cref="DataAssetCodecs.Forget"/>, which a script's
/// generated <c>DataAssetTable</c> calls, and as the collectible load context of any cached instance's class unloads,
/// for a script whose only data asset classes are generated ones of C++ types and so has no table.
/// </remarks>
[EditorBrowsable(EditorBrowsableState.Never)]
public static class DataAssetCache
{
    private static readonly object s_lock = new();
    private static readonly Dictionary<(uint Index, uint Generation), Entry> s_entries = new();
    // The collectible load contexts whose unloading empties the cache, held weakly so the cache keeps none alive.
    private static readonly ConditionalWeakTable<AssemblyLoadContext, object> s_watched = new();

    /// <summary>A cached instance and the revision of the tree it was read from, or written as.</summary>
    public readonly record struct Entry(uint Revision, object Value);

    /// <summary>The instance cached for the handle with these numbers; false when there is none.</summary>
    public static bool TryGet(uint index, uint generation, out Entry entry)
    {
        lock (s_lock)
            return s_entries.TryGetValue((index, generation), out entry);
    }

    /// <summary>Caches <paramref name="value"/> for the handle with these numbers at <paramref name="revision"/>, in place of what it had.</summary>
    public static void Set(uint index, uint generation, uint revision, object value)
    {
        ArgumentNullException.ThrowIfNull(value);
        if (AssemblyLoadContext.GetLoadContext(value.GetType().Assembly) is { IsCollectible: true } context &&
            s_watched.TryAdd(context, s_lock))
            context.Unloading += static _ => Clear();
        lock (s_lock)
            s_entries[(index, generation)] = new Entry(revision, value);
    }

    /// <summary>Drops what is cached for the handle with these numbers.</summary>
    public static void Remove(uint index, uint generation)
    {
        lock (s_lock)
            s_entries.Remove((index, generation));
    }

    /// <summary>How many instances are cached.</summary>
    public static int Count
    {
        get
        {
            lock (s_lock)
                return s_entries.Count;
        }
    }

    /// <summary>Drops every cached instance.</summary>
    public static void Clear()
    {
        lock (s_lock)
            s_entries.Clear();
    }
}
