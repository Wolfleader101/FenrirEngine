using Fenrir.Scripting;

namespace Fenrir.Assets;

// The data asset doors (ADR-0083 §2, the serialisation csharp spec's "The tree natives and the facade"): generic methods
// over the tree natives (Scripting/src/AssetsScripting.cpp), which a description cannot say, so hand-written. The store
// keeps each data asset as its value tree; C# reads it as an instance its class's codecs (DataAssetCodecs) materialise,
// kept in the generation cache (DataAssetCache) under the handle with the tree's revision, and writes one back whole.
// Load<T> of a data asset class is Assets.cs's.

public static partial class Assets
{
    // The tree natives' buffers, one per thread, grown to the largest tree read: a cache hit copies nothing into them.
    [ThreadStatic]
    private static byte[]? t_tree;

    /// <summary>
    /// The data asset <paramref name="handle"/> names, as an instance of its class: of the class of the type it was loaded
    /// or added as when that is a <typeparamref name="T"/> (a <c>Sword</c> read through an <c>AssetHandle&lt;WeaponData&gt;</c>
    /// is a <c>Sword</c>), else a <typeparamref name="T"/>. Read from the store's tree when its revision moved, and kept
    /// until it moves again (a <see cref="Replace{T}"/>, a hot reload, or a C++ edit), so each call while it has not is one
    /// native call and no copy.
    /// </summary>
    /// <remarks>
    /// The instance is shared by every caller: changing it changes what each of them reads, and the store sees nothing
    /// until it is handed to <see cref="Replace{T}"/>. There is no <c>Edit</c>.
    /// </remarks>
    /// <returns>The asset; null for an empty or stale handle, or one whose asset is not a <typeparamref name="T"/>.</returns>
    public static T? TryGet<T>(AssetHandle<T> handle) where T : class, IDataAsset
    {
        NativeAssetHandle native = handle.ToNative();
        // A cached instance of another class (one a Replace<Base> handed over, or a TryGet<Base> materialised before the
        // record's own class loaded) is no answer for a T: the tree is read again, as on a miss.
        bool cached = DataAssetCache.TryGet(handle.Index, handle.Generation, out DataAssetCache.Entry entry) &&
                      entry.Value is T;
        uint known = cached ? entry.Revision : 0;
        byte[] tree = t_tree ??= new byte[1024];
        int length = AssetsNative.DataAssetTree(in native, known, tree, out uint revision);
        while (length > tree.Length)
        {
            tree = t_tree = new byte[length];
            length = AssetsNative.DataAssetTree(in native, known, tree, out revision);
        }
        if (revision == 0)
        {
            DataAssetCache.Remove(handle.Index, handle.Generation);
            return null;
        }
        if (length == 0)
            return cached ? (T)entry.Value : null;

        DataAssetCodec? codec = CodecOf<T>(in native);
        if (codec is null || !TreeReader.TryRead(tree.AsSpan(0, length), out TreeNode? read, out _) || read is null)
            return null;
        object value = codec.FromTreeUntyped(read);
        DataAssetCache.Set(handle.Index, handle.Generation, revision, value);
        return (T)value;
    }

    /// <summary>
    /// Swaps the data asset <paramref name="handle"/> names for <paramref name="instance"/>, written whole through its
    /// class's codecs, and bumps its revision, so every reader, C++'s included, sees it; <paramref name="instance"/> is
    /// what <see cref="TryGet{T}"/> gives from then on. The store reads it as the asset's own type: pass an instance of that
    /// type's class (what <see cref="TryGet{T}"/> gave), since the fields a base class lacks take their defaults.
    /// </summary>
    /// <returns>Whether it was swapped: false for an empty or stale handle, or a class with no codecs.</returns>
    public static bool Replace<T>(AssetHandle<T> handle, T instance) where T : class, IDataAsset
    {
        if (instance is null || DataAssetCodecs.Find(instance.GetType()) is not { } codec)
            return false;
        NativeAssetHandle native = handle.ToNative();
        if (!AssetsNative.ReplaceDataAsset(in native, TreeWriter.Write(codec.ToTreeUntyped(instance)), out uint revision))
            return false;
        DataAssetCache.Set(handle.Index, handle.Generation, revision, instance);
        return true;
    }

    /// <summary>
    /// Adds <paramref name="instance"/> as a new data asset of its class's type, owned by <paramref name="owner"/>, with no
    /// asset path: <see cref="Save{T}(AssetHandle{T}, ReadOnlySpan{char})"/> writes it to a file.
    /// </summary>
    /// <returns>The asset, or the empty handle if the store refused it (logged), or the class has no codecs.</returns>
    public static AssetHandle<T> Add<T>(T instance, AssetOwner owner = AssetOwner.Scene) where T : class, IDataAsset =>
        Add(instance, owner, []);

    /// <summary>
    /// Adds <paramref name="instance"/> as a new data asset of its class's type, owned by <paramref name="owner"/>, under the
    /// asset path <paramref name="name"/> (<c>items/sword.asset.json5</c>), which <see cref="Save{T}(AssetHandle{T})"/>
    /// writes to.
    /// </summary>
    /// <returns>
    /// The asset, or the empty handle if the store refused it (logged: a name already taken or outside the asset root), or
    /// the class has no codecs.
    /// </returns>
    public static AssetHandle<T> Add<T>(T instance, AssetOwner owner, ReadOnlySpan<char> name) where T : class, IDataAsset
    {
        if (instance is null || DataAssetCodecs.Find(instance.GetType()) is not { } codec)
            return AssetHandle<T>.None;
        AssetsNative.AddDataAsset(codec.Name, TreeWriter.Write(codec.ToTreeUntyped(instance)), owner, name,
            out NativeAssetHandle handle);
        return AssetHandle<T>.FromNative(handle);
    }

    /// <summary>Writes the data asset <paramref name="handle"/> names to its own file, as its type.</summary>
    /// <returns>
    /// Whether the file was written, wholly or with references written empty (logged); false for an empty or stale handle,
    /// or an asset added with no name.
    /// </returns>
    public static bool Save<T>(AssetHandle<T> handle) where T : class, IDataAsset
    {
        NativeAssetHandle native = handle.ToNative();
        return AssetsNative.SaveDataAsset(in native);
    }

    /// <summary>Writes the data asset <paramref name="handle"/> names to the asset path <paramref name="path"/>, as its type.</summary>
    /// <returns>Whether the file was written, wholly or with references written empty (logged); false for an empty or stale handle.</returns>
    public static bool Save<T>(AssetHandle<T> handle, ReadOnlySpan<char> path) where T : class, IDataAsset
    {
        NativeAssetHandle native = handle.ToNative();
        return AssetsNative.SaveDataAssetTo(in native, path);
    }

    // The codecs a data asset's tree is read with: those of the class of its own type when that is a T, those of T when no
    // class of its own type is loaded, and none when its type's class is not a T.
    private static DataAssetCodec? CodecOf<T>(in NativeAssetHandle native) where T : class
    {
        DataAssetCodec<T>? requested = DataAssetCodecs.Find<T>();
        Span<char> name = stackalloc char[256];
        int length = AssetsNative.DataAssetType(in native, name);
        if (length > name.Length)
        {
            name = new char[length];
            length = AssetsNative.DataAssetType(in native, name);
        }
        if (length == 0 || length > name.Length)
            return null;
        string typeName = new(name[..length]);
        if (requested?.Name == typeName)
            return requested;
        DataAssetCodec? own = DataAssetCodecs.Find(typeName);
        if (own is null)
            return requested;
        return typeof(T).IsAssignableFrom(own.Type) ? own : null;
    }
}
