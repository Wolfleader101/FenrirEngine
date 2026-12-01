using System.Runtime.CompilerServices;
using Fenrir.Scripting;

namespace Fenrir.Assets;

// The asset store's tree reference resolver (ADR-0076, ADR-0083): how every data asset codec writes an AssetHandle<T>
// field as the asset path a tree holds and reads it back, through the reference natives (Scripting/src/
// AssetsScripting.cpp). Installed as Fenrir.Assets loads, before any of its types is used: every codec that writes a
// handle names AssetHandle<T>, so it has loaded Fenrir.Assets first. Without it, a codec writes each handle `null`.
internal sealed class StoreReferences : ITreeReferenceResolver
{
    [ModuleInitializer]
    internal static void Install() => TreeReferences.Resolver = new StoreReferences();

    public string? PathOf(uint index, uint generation, string target)
    {
        var native = new NativeAssetHandle { Index = index, Generation = generation };
        Span<char> path = stackalloc char[256];
        int length = AssetsNative.ReferencePath(target, in native, path);
        if (length > path.Length)
        {
            path = new char[length];
            length = AssetsNative.ReferencePath(target, in native, path);
        }
        return length == 0 || length > path.Length ? null : new string(path[..length]);
    }

    public bool TryResolve(string path, string target, out uint index, out uint generation)
    {
        bool found = AssetsNative.FindReference(target, path, out NativeAssetHandle native);
        index = native.Index;
        generation = native.Generation;
        return found;
    }
}
