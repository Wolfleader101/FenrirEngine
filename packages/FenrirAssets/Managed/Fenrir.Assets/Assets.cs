using Fenrir.Math;
using Fenrir.Scripting;

namespace Fenrir.Assets;

// AddMesh, ReplaceMesh, the mesh levels of detail (GenerateLods, AddMeshLod, GetMeshLodErrors, GetMeshLodIndices),
// AddRenderTarget, ResizeRenderTarget, AddImage, ReplaceImage and the instance lists' add, replace and reads are
// generated (Generated/Assets.cs, from the natives' @facade marks in Scripting/src/AssetsScripting.cpp), each taking the
// owner the native takes, and so are the scene doors, LoadScene, CopyScene, both SaveScenes, LoadSceneInto,
// Instantiate, Unpack and FindInInstance. This part holds what a description cannot say: the class doc, the generic
// methods over the kind-generic natives (Load<T> routing a data asset class to LoadDataAsset), and the overloads that
// default the owner to the active scene, an instance list's colours to none, the level-of-detail settings to C++'s and
// LoadSceneInto's and Instantiate's parent to none. The data
// asset doors over the tree natives, TryGet<T>, Replace<T>, Add<T> and Save<T>, are DataAssets.cs's.

/// <summary>
/// The asset store from C#: loading, adding, replacing and unloading assets, as FenrirAssets' <c>AssetStore</c> does in C++
/// (whose documentation says what each does). Materials are edited through <see cref="Materials"/>, and shaders read
/// through <see cref="Shaders"/>.
/// </summary>
/// <remarks>
/// Inside a <c>Fenrir.*</c> namespace, <c>Assets</c> names this namespace: write <c>Fenrir.Assets.Assets</c> there, or use
/// an alias.
/// <para>
/// Nothing here throws. With no asset store in the app (FenrirAssets not installed), a stale or empty handle, or an
/// argument C++ refuses, a function does nothing and returns <c>false</c> or the empty handle. A load that fails returns the
/// empty handle, and the store logs why. In a debug build of the engine a warning is logged once per scripting install for
/// each place in the engine's native code that noticed (not once per C# call site).
/// </para>
/// <para>
/// Scenes load, copy and save here, beside <see cref="Scenes"/>. <c>LoadScene</c> and <c>CopyScene</c> make a new scene at
/// once, not active; switch to it with <c>Scenes.SetActive</c>. <c>SaveScene</c> writes the active scene now, and the
/// ids it mints for entities that had none are added after the calling system. <c>LoadSceneInto</c> reads its file now,
/// so it can give its counts, and adds the entities to the active scene after the calling system. <c>Instantiate</c> reads
/// its source now too, and gives the instance's root at once: the instance is placed at that root after the calling
/// system, when <c>FindInInstance</c> finds its entities by their ids in the source. <c>Unpack</c> unlinks an instance
/// after the calling system. A failed scene door gives a result whose status is <c>Failed</c>.
/// </para>
/// </remarks>
public static partial class Assets
{
    /// <summary>
    /// Loads the asset at <paramref name="path"/> for <paramref name="owner"/>: a path relative to the asset root (or
    /// absolute), <c>file#Label</c> for a model's mesh, material, image, skeleton or clip (<c>rig.glb#Clip0</c>), or a
    /// <c>builtin:</c> name. A path already loaded gives back the same handle, with <paramref name="owner"/> added.
    /// <para>
    /// <typeparamref name="T"/> may be a data asset class (<see cref="IDataAsset"/>, C#'s own or one generated for a C++
    /// type): the file at <paramref name="path"/> is a <c>.asset.json5</c> of that type or one extending it, which the store
    /// loads and keeps as its tree. Read it with <see cref="TryGet{T}"/>.
    /// </para>
    /// </summary>
    /// <returns>The asset, or the empty handle if the load failed (logged with its reason).</returns>
    public static AssetHandle<T> Load<T>(ReadOnlySpan<char> path, AssetOwner owner = AssetOwner.Scene) where T : class
    {
        NativeAssetHandle handle;
        if (DataAssetCodecs.Find(typeof(T)) is { } codec)
            AssetsNative.LoadDataAsset(path, codec.Name, owner, out handle);
        else
            AssetsNative.Load(AssetKind<T>.Value, path, owner, out handle);
        return AssetHandle<T>.FromNative(handle);
    }

    /// <summary>Frees the asset now, whoever owns it: every handle to it becomes stale.</summary>
    /// <returns>Whether the handle named a live asset.</returns>
    public static bool Unload<T>(AssetHandle<T> handle) where T : class
    {
        NativeAssetHandle native = handle.ToNative();
        return AssetsNative.Unload(AssetKind<T>.Value, in native);
    }

    /// <summary>Whether <paramref name="handle"/> names a live asset: false for an empty or stale handle.</summary>
    public static bool IsValid<T>(AssetHandle<T> handle) where T : class
    {
        NativeAssetHandle native = handle.ToNative();
        return AssetsNative.IsValid(AssetKind<T>.Value, in native);
    }

    /// <summary><see cref="AddMesh(ReadOnlySpan{Vector3}, ReadOnlySpan{Vector3}, ReadOnlySpan{Vector2}, ReadOnlySpan{uint}, AssetOwner)"/> for the active scene.</summary>
    public static AssetHandle<Mesh> AddMesh(ReadOnlySpan<Vector3> positions, ReadOnlySpan<Vector3> normals,
                                            ReadOnlySpan<Vector2> uvs, ReadOnlySpan<uint> indices) =>
        AddMesh(positions, normals, uvs, indices, AssetOwner.Scene);

    /// <summary>
    /// <see cref="LoadSceneInto(ReadOnlySpan{char}, Entity)"/> with no parent: the file's top-level entities go at the top
    /// of the active scene.
    /// </summary>
    public static SceneLoadResult LoadSceneInto(ReadOnlySpan<char> path) => LoadSceneInto(path, Entity.None);

    /// <summary>
    /// <see cref="Instantiate(ReadOnlySpan{char}, Entity)"/> with no parent: the instance's root goes at the top of the
    /// active scene.
    /// </summary>
    public static InstanceResult Instantiate(ReadOnlySpan<char> path) => Instantiate(path, Entity.None);

    /// <summary><see cref="GenerateLods(AssetHandle{Mesh}, LodSettings)"/> with C++'s default <see cref="LodSettings"/>.</summary>
    public static bool GenerateLods(AssetHandle<Mesh> mesh) => GenerateLods(mesh, new LodSettings());

    /// <summary><see cref="AddRenderTarget(int, int, AssetOwner)"/> for the active scene.</summary>
    public static AssetHandle<Image> AddRenderTarget(int width, int height) => AddRenderTarget(width, height, AssetOwner.Scene);

    /// <summary><see cref="AddImage(int, int, ReadOnlySpan{byte}, AssetOwner)"/> for the active scene.</summary>
    public static AssetHandle<Image> AddImage(int width, int height, ReadOnlySpan<byte> rgba8) =>
        AddImage(width, height, rgba8, AssetOwner.Scene);

    /// <summary><see cref="AddInstanceList(ReadOnlySpan{Matrix4x4}, ReadOnlySpan{Colour}, AssetOwner)"/> for the active scene.</summary>
    public static AssetHandle<InstanceList> AddInstanceList(ReadOnlySpan<Matrix4x4> transforms, ReadOnlySpan<Colour> colours) =>
        AddInstanceList(transforms, colours, AssetOwner.Scene);

    /// <summary>An instance list of white copies for the active scene: <see cref="AddInstanceList(ReadOnlySpan{Matrix4x4}, ReadOnlySpan{Colour}, AssetOwner)"/> with no colours.</summary>
    public static AssetHandle<InstanceList> AddInstanceList(ReadOnlySpan<Matrix4x4> transforms) =>
        AddInstanceList(transforms, [], AssetOwner.Scene);

    /// <summary><see cref="ReplaceInstanceList(AssetHandle{InstanceList}, ReadOnlySpan{Matrix4x4}, ReadOnlySpan{Colour})"/> with no colours: every copy white.</summary>
    public static bool ReplaceInstanceList(AssetHandle<InstanceList> list, ReadOnlySpan<Matrix4x4> transforms) =>
        ReplaceInstanceList(list, transforms, []);
}
