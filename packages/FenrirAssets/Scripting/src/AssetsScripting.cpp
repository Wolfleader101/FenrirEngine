#include "FenrirAssetsScripting/AssetsScripting.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <source_location>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "AssetsScriptingState.hpp"
#include "FenrirAssetsScripting/AssetResolve.hpp"
#include "FenrirAssetsScripting/ScriptAssets.hpp"
#include "FenrirECS/Entity.hpp"
#include "FenrirECS/EntityId.hpp"
#include "FenrirECS/EntityList.hpp"
#include "FenrirECS/SceneComponents.hpp"
#include "FenrirMath/Colour.hpp"
#include "FenrirScene/Scene.hpp"
#include "FenrirScripting/Enumerator.hpp"
#include "FenrirScripting/NativeGuard.hpp"
#include "FenrirScripting/NativeMarshalling.hpp"
#include "Generated/FenrirAssetsNatives.hpp"

// Everything C# sees of assets but the handles is generated (api/FenrirAssets.binding.toml): the shared structs' and
// enums' mappings, checked against the Fenrir.Assets contract whenever a script assembly loads, and from the native
// functions below (described into api/FenrirAssets.natives.json) their C# declarations, AssetsNative, and this
// registration of them all.
namespace Fenrir::Generated
{
    void RegisterAssets(ScriptingExtension& extension);
} // namespace Fenrir::Generated

namespace Fenrir
{
    namespace
    {
        // A mesh from C#'s spans (each empty when C# passed none), drawn with one material: one submesh over every
        // index.
        MeshData MeshFrom(const Math::Vec3* positions, std::int32_t positionCount, const Math::Vec3* normals,
                          std::int32_t normalCount, const Math::Vec2* uvs, std::int32_t uvCount,
                          const std::uint32_t* indices, std::int32_t indexCount)
        {
            const std::span<const Math::Vec3> positionValues = SpanOf(positions, positionCount);
            const std::span<const Math::Vec3> normalValues = SpanOf(normals, normalCount);
            const std::span<const Math::Vec2> uvValues = SpanOf(uvs, uvCount);
            const std::span<const std::uint32_t> indexValues = SpanOf(indices, indexCount);
            MeshData mesh;
            mesh.positions.assign(positionValues.begin(), positionValues.end());
            mesh.normals.assign(normalValues.begin(), normalValues.end());
            mesh.uv0.assign(uvValues.begin(), uvValues.end());
            mesh.indices.assign(indexValues.begin(), indexValues.end());
            mesh.submeshes = {{0, static_cast<std::uint32_t>(mesh.indices.size()), 0}};
            return mesh;
        }

        // An instance list from C#'s spans (each empty when C# passed none). Whether the colours fit the transforms is
        // the store's check.
        InstanceListData InstanceListFrom(const Math::Mat4* transforms, std::int32_t transformCount,
                                          const Colour* colours, std::int32_t colourCount)
        {
            const std::span<const Math::Mat4> transformValues = SpanOf(transforms, transformCount);
            const std::span<const Colour> colourValues = SpanOf(colours, colourCount);
            InstanceListData list;
            list.transforms.assign(transformValues.begin(), transformValues.end());
            list.colours.assign(colourValues.begin(), colourValues.end());
            return list;
        }

        // Copies as many of `values` as fit into C#'s span of `capacity`, and gives how many there are.
        template <typename T>
        std::int32_t CopyInto(const std::vector<T>& values, T* out, std::int32_t capacity)
        {
            const std::span<T> room = SpanOf(out, capacity);
            std::copy_n(values.begin(), std::min(room.size(), values.size()), room.begin());
            return static_cast<std::int32_t>(values.size());
        }

        // An RGBA8 sRGB image of this size with `rgba8`'s bytes, or none as a render target; nothing (with a warning)
        // for a side under one pixel. Whether the bytes fit the size is the store's check.
        std::optional<ImageData> ImageFrom(const NativeGuard& guard, std::int32_t width, std::int32_t height,
                                           const std::uint8_t* rgba8, std::int32_t byteCount,
                                           std::source_location where = std::source_location::current())
        {
            if (width < 1 || height < 1)
            {
                guard.Warn(std::string(AssetsScripting::NoPixels), where);
                return std::nullopt;
            }
            const std::span<const std::uint8_t> bytes = SpanOf(rgba8, byteCount);
            ImageData image;
            image.width = static_cast<std::uint32_t>(width);
            image.height = static_cast<std::uint32_t>(height);
            image.format = ImageFormat::RGBA8;
            image.colourSpace = ColourSpace::Srgb;
            image.pixels.resize(bytes.size());
            std::transform(bytes.begin(), bytes.end(), image.pixels.begin(),
                           [](std::uint8_t value) { return std::byte{value}; });
            return image;
        }

        // Calls `action` with the asset kind C# names (an AssetKind<T>.Value), or warns once and gives `otherwise`.
        template <typename Result, typename Action>
        Result ForKind(const NativeGuard& guard, Detail::AssetKind kind, Result otherwise, Action&& action,
                       std::source_location where = std::source_location::current())
        {
            // Not a switch: `kind` comes from C#, so it may be none of the enumerators.
            if (kind == Detail::AssetKind::Mesh)
            {
                return action(AssetHandle<Mesh>{});
            }
            if (kind == Detail::AssetKind::Image)
            {
                return action(AssetHandle<Image>{});
            }
            if (kind == Detail::AssetKind::Material)
            {
                return action(AssetHandle<Material>{});
            }
            if (kind == Detail::AssetKind::Shader)
            {
                return action(AssetHandle<Shader>{});
            }
            if (kind == Detail::AssetKind::Model)
            {
                return action(AssetHandle<Model>{});
            }
            if (kind == Detail::AssetKind::Skeleton)
            {
                return action(AssetHandle<Skeleton>{});
            }
            if (kind == Detail::AssetKind::Clip)
            {
                return action(AssetHandle<Clip>{});
            }
            if (kind == Detail::AssetKind::BoneMask)
            {
                return action(AssetHandle<BoneMask>{});
            }
            if (kind == Detail::AssetKind::InstanceList)
            {
                return action(AssetHandle<InstanceList>{});
            }
            guard.Warn(std::string(AssetsScripting::NoKind), where);
            return otherwise;
        }

        // Writes the handle the store made to `out` and says so; false, leaving `out` the empty handle the
        // registration zeroed it to (ADR-0045), when the store refused it (the empty handle).
        template <typename T>
        bool Give(AssetHandle<T> made, AssetHandle<T>* out)
        {
            if (made.IsEmpty())
            {
                return false;
            }
            *out = made;
            return true;
        }

        // One material read: writes what `read` gives for a live material to `out`, if it gives anything, and says
        // whether it did. Warns once per call site for a stale material; `out` holds its default until written (the
        // registration zeroes it, ADR-0045).
        template <typename Out, typename Read>
        bool ReadInto(const NativeGuard& guard, const AssetHandle<Material>& material, Out* out, Read&& read,
                      std::source_location where = std::source_location::current())
        {
            AssetStore* store = Resolve<Material>(guard, material, where);
            if (store == nullptr)
            {
                return false;
            }
            const std::optional<Out> value = read(*store, material);
            if (!value)
            {
                return false;
            }
            *out = *value;
            return true;
        }

        // The word log messages use for a data asset, as Detail::AssetTraits<T>::name is for the other kinds.
        constexpr std::string_view DataAssetWord = "data asset";

        // `handle`, as the data asset natives take it, as the store's untyped handle.
        DataAssetHandle DataHandleOf(const ScriptAssetHandle& handle)
        {
            return {handle.index, handle.generation};
        }

        // The asset store, if `handle` names a live data asset in it; null with a warning once if the app has no store
        // or the handle is empty or stale, as Resolve<T> is for the other kinds.
        AssetStore* ResolveData(const NativeGuard& guard, const ScriptAssetHandle& handle,
                                std::source_location where = std::source_location::current())
        {
            AssetStore* store = StoreFor(guard, where);
            if (store == nullptr || store->Revision(DataHandleOf(handle)) != 0)
            {
                return store;
            }
            guard.Warn(AssetResolve::StaleHandle(DataAssetWord), where);
            return nullptr;
        }

        // C#'s span of tree-encoding bytes as the store takes them; empty, with a warning once, for an empty span.
        std::span<const std::byte> TreeOf(const NativeGuard& guard, const std::uint8_t* tree, std::int32_t size,
                                          std::source_location where = std::source_location::current())
        {
            const std::span<const std::uint8_t> bytes = SpanOf(tree, size);
            if (bytes.empty())
            {
                guard.Warn(std::string(AssetsScripting::NoTree), where);
            }
            return std::as_bytes(bytes);
        }

        // Writes the handle the store gave to `out` and says so; false, leaving `out` the empty handle the
        // registration zeroed it to, when the store refused (the empty handle).
        bool GiveData(DataAssetHandle made, ScriptAssetHandle* out)
        {
            if (made.IsEmpty())
            {
                return false;
            }
            *out = {made.index, made.generation};
            return true;
        }

        // A count as C# reads it.
        std::int32_t CountOf(std::size_t count)
        {
            return static_cast<std::int32_t>(std::min<std::size_t>(count, std::numeric_limits<std::int32_t>::max()));
        }

        // A scene load's result as C# reads it: its status and counts, without the scene, roots or diagnostics.
        ScriptSceneLoadResult ScriptResultOf(const SceneLoadResult& loaded)
        {
            return {.status = loaded.status,
                    .entities = CountOf(loaded.entities),
                    .entitiesSkipped = CountOf(loaded.entitiesSkipped),
                    .components = CountOf(loaded.components),
                    .unknownComponentsKept = CountOf(loaded.unknownComponentsKept),
                    .fieldsDropped = CountOf(loaded.fieldsDropped),
                    .referencesEmptied = CountOf(loaded.referencesEmptied),
                    .resourcesSkipped = CountOf(loaded.resourcesSkipped)};
        }

        // A scene save's result as C# reads it: its status and counts, without the diagnostics.
        ScriptSceneSaveResult ScriptResultOf(const SceneSaveResult& saved)
        {
            return {.status = saved.status,
                    .entitiesWritten = CountOf(saved.entitiesWritten),
                    .componentsWritten = CountOf(saved.componentsWritten),
                    .entitiesSkipped = CountOf(saved.entitiesSkipped),
                    .componentsSkipped = CountOf(saved.componentsSkipped),
                    .keptComponentsLost = CountOf(saved.keptComponentsLost),
                    .nullReferences = CountOf(saved.nullReferences)};
        }

        // An instance's result as C# reads it: its load's status and counts, with no root, which is the caller's to
        // give.
        ScriptInstanceResult ScriptResultOf(const InstanceResult& instanced)
        {
            const ScriptSceneLoadResult load = ScriptResultOf(instanced.load);
            return {.status = load.status,
                    .entities = load.entities,
                    .entitiesSkipped = load.entitiesSkipped,
                    .components = load.components,
                    .unknownComponentsKept = load.unknownComponentsKept,
                    .fieldsDropped = load.fieldsDropped,
                    .referencesEmptied = load.referencesEmptied,
                    .resourcesSkipped = load.resourcesSkipped};
        }

        // Whether `name` may name a new scene, as Scenes.Create asks: false, with an error naming `door`, for no name
        // or one a scene already has, since App::CreateScene would make a second scene of a taken name.
        bool FreeSceneName(App& app, std::string_view door, std::string_view name)
        {
            if (name.empty())
            {
                app.Logger()->Error("{}: a scene needs a name", door);
                return false;
            }
            if (app.HasScene(name))
            {
                app.Logger()->Error("{}: a scene called {} already exists", door, name);
                return false;
            }
            return true;
        }

        // Where a save or a copy of the active scene puts the ids it mints: the change buffer, since a native may not
        // add a component to the active scene now (ADR-0029). The entity has its id once the buffer plays back.
        PlaceEntityId PlaceThrough(const ChangeBuffer& changes)
        {
            return [changes](Entity entity, EntityId id) { (void)changes.AddComponent<EntityId>(entity.GetId(), id); };
        }
    } // namespace

    // The native functions behind Fenrir.Assets's Assets, Materials and Shaders, each named as C# calls it.
    // tools/describe-api reads them from this file, in this order, and Iris.Bindings generates their C# declarations
    // (Fenrir.Assets.AssetsNative), their registration and, from their @facade marks, the generated parts of the three
    // facades from that. A handle crosses as the bound type it is: taken as `const AssetHandle<T>*` (C#'s `in
    // AssetHandle<T>`), given through an `AssetHandle<T>*` output (ADR-0044); the three kind-generic natives take the
    // kind-neutral ScriptAssetHandle beside FenrirAssets's Detail::AssetKind, since no one kind is theirs. Text crosses
    // as a view; spans as a pointer and a count. Each returns doing nothing (false or zero) with no asset store, a
    // stale or empty handle, or an unusable argument, warning once per place under its own name through its guard; its
    // outputs hold their defaults because the registration zeroed them (ADR-0045), so a native that gives a handle and
    // fails leaves the empty one. Not in an anonymous namespace: the generated natives header declares them.
    namespace AssetsNatives
    {
        /**
         * @brief Loads the asset of `kind` at `path` for `owner` (AssetStore::Load).
         * @param[out] handle The asset's handle, of no stated kind (C#'s AssetHandle<T>.FromNative); the empty handle
         * if the load failed (the store logs why).
         * @return Whether it loaded.
         */
        bool Load(const CallContext& context, AssetsScripting& assets, Detail::AssetKind kind, std::string_view path,
                  ScriptAssetOwner owner, ScriptAssetHandle* handle)
        {
            const NativeGuard guard(context, assets.warnings);
            const std::optional<AssetsScripting::StoreAndOwner> placed = assets.StoreAndOwnerFor(guard, owner);
            if (!placed)
            {
                return false;
            }
            return ForKind(guard, kind, false, [&]<typename T>(AssetHandle<T>) {
                const AssetHandle<T> loaded = placed->store.Load<T>(path, placed->owner).handle;
                if (loaded.IsEmpty())
                {
                    return false;
                }
                *handle = {loaded.index, loaded.generation};
                return true;
            });
        }

        /**
         * @brief Frees the asset of `kind` now, whoever owns it.
         * @param handle The asset's handle, of no stated kind (C#'s AssetHandle<T>.ToNative).
         * @return Whether the handle named a live asset.
         */
        bool Unload(const CallContext& context, AssetsScripting& assets, Detail::AssetKind kind,
                    const ScriptAssetHandle* handle)
        {
            const NativeGuard guard(context, assets.warnings);
            return ForKind(guard, kind, false, [&]<typename T>(AssetHandle<T>) {
                const AssetHandle<T> typed{handle->index, handle->generation};
                AssetStore* store = Resolve<T>(guard, typed);
                return store != nullptr && store->Unload(typed);
            });
        }

        /**
         * @brief Whether `handle` names a live asset of `kind`.
         * @param handle The asset's handle, of no stated kind (C#'s AssetHandle<T>.ToNative).
         */
        bool IsValid(const CallContext& context, AssetsScripting& assets, Detail::AssetKind kind,
                     const ScriptAssetHandle* handle)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = StoreFor(guard);
            return store != nullptr && ForKind(guard, kind, false, [&]<typename T>(AssetHandle<T>) {
                       return store->IsValid(AssetHandle<T>{handle->index, handle->generation});
                   });
        }

        /**
         * @brief Adds a mesh made of these vertex streams and triangles (three indices each, counter-clockwise seen
         * from the front) for `owner`, drawn with one material. `normals` and `uvs` may be empty; otherwise each holds
         * one value per position. The data is copied, and the mesh's bounds are computed from the positions.
         * @param[out] mesh The mesh; the empty handle (and an error logged) if the streams or indices break those
         * rules.
         * @return Whether the store accepted it.
         * @facade Assets.AddMesh returns mesh
         */
        bool AddMesh(const CallContext& context, AssetsScripting& assets, const Math::Vec3* positions,
                     std::int32_t positionCount, const Math::Vec3* normals, std::int32_t normalCount,
                     const Math::Vec2* uvs, std::int32_t uvCount, const std::uint32_t* indices, std::int32_t indexCount,
                     ScriptAssetOwner owner, AssetHandle<Mesh>* mesh)
        {
            const NativeGuard guard(context, assets.warnings);
            const std::optional<AssetsScripting::StoreAndOwner> placed = assets.StoreAndOwnerFor(guard, owner);
            if (!placed)
            {
                return false;
            }
            return Give(placed->store.Add<Mesh>(
                            MeshFrom(positions, positionCount, normals, normalCount, uvs, uvCount, indices, indexCount),
                            placed->owner),
                        mesh);
        }

        /**
         * @brief Swaps `mesh`'s data for these streams and triangles, as AddMesh takes them, and bumps its revision so
         * every user sees the change. Its bounds are computed again.
         * @return Whether it was replaced: false for a stale handle or data that breaks the rules, which leave it
         * unchanged.
         * @facade Assets.ReplaceMesh
         */
        bool ReplaceMesh(const CallContext& context, AssetsScripting& assets, const AssetHandle<Mesh>* mesh,
                         const Math::Vec3* positions, std::int32_t positionCount, const Math::Vec3* normals,
                         std::int32_t normalCount, const Math::Vec2* uvs, std::int32_t uvCount,
                         const std::uint32_t* indices, std::int32_t indexCount)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = Resolve<Mesh>(guard, *mesh);
            return store != nullptr && store->Replace(*mesh, MeshFrom(positions, positionCount, normals, normalCount,
                                                                      uvs, uvCount, indices, indexCount));
        }

        /**
         * @brief Gives `mesh` levels of detail made by meshoptimizer, as C++'s GenerateLods does (ADR-0057): its data
         * is replaced by GenerateLods(data, settings), levels it already had included, and its revision bumped so every
         * user sees the change. A mesh GenerateLods leaves as it is (no whole triangles, more than one submesh) comes
         * back with no levels.
         * @param[in] settings What the chain aims for: C#'s `new LodSettings()` is C++'s default.
         * @return Whether it was done: false for a stale handle.
         * @facade Assets.GenerateLods
         */
        bool GenerateLods(const CallContext& context, AssetsScripting& assets, const AssetHandle<Mesh>* mesh,
                          const LodSettings* settings)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = Resolve<Mesh>(guard, *mesh);
            return store != nullptr && store->Replace(*mesh, Fenrir::GenerateLods(*store->TryGet(*mesh), *settings));
        }

        /**
         * @brief Appends a level of detail to `mesh` by hand (ADR-0057): `indices` into its vertex streams, three per
         * triangle, with `error` the greatest distance, in the mesh's units, by which the level departs from full
         * detail, greater than the previous level's (0 for the mesh's own triangles). Its revision is bumped.
         * ReplaceMesh drops every level.
         * @return Whether the store accepted it: false for a stale handle, or a level that breaks the store's rules
         * (not whole triangles, an index past the positions, an error not greater than the previous level's, or a mesh
         * of more than one submesh), logged, which leaves the mesh unchanged.
         * @facade Assets.AddMeshLod
         */
        bool AddMeshLod(const CallContext& context, AssetsScripting& assets, const AssetHandle<Mesh>* mesh,
                        const std::uint32_t* indices, std::int32_t indexCount, float error)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = Resolve<Mesh>(guard, *mesh);
            if (store == nullptr)
            {
                return false;
            }
            MeshData data = *store->TryGet(*mesh);
            const std::span<const std::uint32_t> indexValues = SpanOf(indices, indexCount);
            data.lods.push_back({{indexValues.begin(), indexValues.end()}, error});
            return store->Replace(*mesh, std::move(data));
        }

        /**
         * @brief Copies the error of each of `mesh`'s levels of detail into `errors`, coarsest last, as many as fit:
         * level `i + 1`'s at entry `i` (level 0, the mesh's own triangles, has error 0 and no entry).
         * @return How many levels the mesh has beyond its own triangles, so a result larger than the span says how
         * large a span would hold them all; zero for a mesh drawn at full detail only, or a stale handle.
         * @facade Assets.GetMeshLodErrors
         */
        std::int32_t GetMeshLodErrors(const CallContext& context, AssetsScripting& assets,
                                      const AssetHandle<Mesh>* mesh, float* errors, std::int32_t capacity)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = Resolve<Mesh>(guard, *mesh);
            if (store == nullptr)
            {
                return 0;
            }
            const std::vector<MeshLod>& lods = store->TryGet(*mesh)->lods;
            const std::span<float> room = SpanOf(errors, capacity);
            for (std::size_t level = 0; level < lods.size() && level < room.size(); ++level)
            {
                room[level] = lods[level].error;
            }
            return static_cast<std::int32_t>(lods.size());
        }

        /**
         * @brief Copies the indices of `mesh`'s level of detail `level` into `indices`, as many as fit: level 0 is the
         * mesh's own triangles, level `i` its `i`th coarser level.
         * @param[in] mesh One handle, not a span of them, though `level` follows it.
         * @return How many indices the level holds, so a result larger than the span says how large a span would hold
         * them all; zero for a level the mesh does not have, or a stale handle.
         * @facade Assets.GetMeshLodIndices
         */
        std::int32_t GetMeshLodIndices(const CallContext& context, AssetsScripting& assets,
                                       const AssetHandle<Mesh>* mesh, std::int32_t level, std::uint32_t* indices,
                                       std::int32_t capacity)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = Resolve<Mesh>(guard, *mesh);
            if (store == nullptr || level < 0)
            {
                return 0;
            }
            const MeshData& data = *store->TryGet(*mesh);
            if (level == 0)
            {
                return CopyInto(data.indices, indices, capacity);
            }
            const std::size_t coarser = static_cast<std::size_t>(level) - 1;
            return coarser < data.lods.size() ? CopyInto(data.lods[coarser].indices, indices, capacity) : 0;
        }

        /**
         * @brief Adds a render target for `owner`: an RGBA8 sRGB image of this size with no pixels, which a camera
         * draws into and materials sample (ADR-0026).
         * @param[out] image The image; the empty handle if either side is under one pixel.
         * @return Whether the store accepted it.
         * @facade Assets.AddRenderTarget returns image
         */
        bool AddRenderTarget(const CallContext& context, AssetsScripting& assets, std::int32_t width,
                             std::int32_t height, ScriptAssetOwner owner, AssetHandle<Image>* image)
        {
            const NativeGuard guard(context, assets.warnings);
            const std::optional<AssetsScripting::StoreAndOwner> placed = assets.StoreAndOwnerFor(guard, owner);
            if (!placed)
            {
                return false;
            }
            std::optional<ImageData> data = ImageFrom(guard, width, height, nullptr, 0);
            return data && Give(placed->store.Add<Image>(std::move(*data), placed->owner), image);
        }

        /**
         * @brief Gives the render target `image` a new size, bumping its revision.
         * @param[in] image One handle, not a span of them, though `width` follows it.
         * @return Whether it was resized: false for a stale handle, an image with pixels (which is not a render
         * target), or a side under one pixel.
         * @facade Assets.ResizeRenderTarget
         */
        bool ResizeRenderTarget(const CallContext& context, AssetsScripting& assets, const AssetHandle<Image>* image,
                                std::int32_t width, std::int32_t height)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = Resolve<Image>(guard, *image);
            if (store == nullptr)
            {
                return false;
            }
            if (!store->TryGet(*image)->pixels.empty())
            {
                guard.Warn(std::string(AssetsScripting::NotRenderTarget));
                return false;
            }
            std::optional<ImageData> data = ImageFrom(guard, width, height, nullptr, 0);
            return data && store->Replace(*image, std::move(*data));
        }

        /**
         * @brief Adds an RGBA8 sRGB image of this size from `rgba8` for `owner`: four bytes per pixel (red, green,
         * blue, alpha), rows top to bottom. The pixels are copied.
         * @param[out] image The image; the empty handle (and an error logged) if the pixels are not `width * height *
         * 4` bytes.
         * @return Whether the store accepted it.
         * @facade Assets.AddImage returns image
         */
        bool AddImage(const CallContext& context, AssetsScripting& assets, std::int32_t width, std::int32_t height,
                      const std::uint8_t* rgba8, std::int32_t byteCount, ScriptAssetOwner owner,
                      AssetHandle<Image>* image)
        {
            const NativeGuard guard(context, assets.warnings);
            const std::optional<AssetsScripting::StoreAndOwner> placed = assets.StoreAndOwnerFor(guard, owner);
            if (!placed)
            {
                return false;
            }
            std::optional<ImageData> data = ImageFrom(guard, width, height, rgba8, byteCount);
            return data && Give(placed->store.Add<Image>(std::move(*data), placed->owner), image);
        }

        /**
         * @brief Swaps `image`'s data for an RGBA8 sRGB image of this size from `rgba8`, as AddImage takes it, and
         * bumps its revision.
         * @param[in] image One handle, not a span of them, though `width` follows it.
         * @return Whether it was replaced: false for a stale handle or the wrong number of bytes, which leave it
         * unchanged.
         * @facade Assets.ReplaceImage
         */
        bool ReplaceImage(const CallContext& context, AssetsScripting& assets, const AssetHandle<Image>* image,
                          std::int32_t width, std::int32_t height, const std::uint8_t* rgba8, std::int32_t byteCount)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = Resolve<Image>(guard, *image);
            if (store == nullptr)
            {
                return false;
            }
            std::optional<ImageData> data = ImageFrom(guard, width, height, rgba8, byteCount);
            return data && store->Replace(*image, std::move(*data));
        }

        /**
         * @brief Adds an instance list for `owner` (ADR-0051): one copy per transform, each relative to the entity
         * whose InstancedMeshRenderer draws it, coloured by `colours`, which is empty (every copy white) or holds one
         * colour per transform, linear. The data is copied.
         * @param[out] list The list; the empty handle (and an error logged) if there are colours but not one per
         * transform.
         * @return Whether the store accepted it.
         * @facade Assets.AddInstanceList returns list
         */
        bool AddInstanceList(const CallContext& context, AssetsScripting& assets, const Math::Mat4* transforms,
                             std::int32_t transformCount, const Colour* colours, std::int32_t colourCount,
                             ScriptAssetOwner owner, AssetHandle<InstanceList>* list)
        {
            const NativeGuard guard(context, assets.warnings);
            const std::optional<AssetsScripting::StoreAndOwner> placed = assets.StoreAndOwnerFor(guard, owner);
            if (!placed)
            {
                return false;
            }
            return Give(placed->store.Add<InstanceList>(
                            InstanceListFrom(transforms, transformCount, colours, colourCount), placed->owner),
                        list);
        }

        /**
         * @brief Swaps `list`'s copies for these transforms and colours, as AddInstanceList takes them, and bumps its
         * revision, so the renderer uploads it again before its next draw.
         * @return Whether it was replaced: false for a stale handle, or colours but not one per transform, which leave
         * it unchanged.
         * @facade Assets.ReplaceInstanceList
         */
        bool ReplaceInstanceList(const CallContext& context, AssetsScripting& assets,
                                 const AssetHandle<InstanceList>* list, const Math::Mat4* transforms,
                                 std::int32_t transformCount, const Colour* colours, std::int32_t colourCount)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = Resolve<InstanceList>(guard, *list);
            return store != nullptr &&
                   store->Replace(*list, InstanceListFrom(transforms, transformCount, colours, colourCount));
        }

        /**
         * @brief Copies `list`'s transforms into `transforms`, as many as fit.
         * @return How many copies the list holds, so a result larger than the span says how large a span would hold
         * them all; zero for a stale handle.
         * @facade Assets.GetInstanceTransforms
         */
        std::int32_t GetInstanceTransforms(const CallContext& context, AssetsScripting& assets,
                                           const AssetHandle<InstanceList>* list, Math::Mat4* transforms,
                                           std::int32_t capacity)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = Resolve<InstanceList>(guard, *list);
            return store == nullptr ? 0 : CopyInto(store->TryGet(*list)->transforms, transforms, capacity);
        }

        /**
         * @brief Copies `list`'s colours into `colours`, as many as fit.
         * @return How many colours the list holds: as many as its transforms, or zero when every copy is white; zero
         * for a stale handle.
         * @facade Assets.GetInstanceColours
         */
        std::int32_t GetInstanceColours(const CallContext& context, AssetsScripting& assets,
                                        const AssetHandle<InstanceList>* list, Colour* colours, std::int32_t capacity)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = Resolve<InstanceList>(guard, *list);
            return store == nullptr ? 0 : CopyInto(store->TryGet(*list)->colours, colours, capacity);
        }

        /**
         * @brief A new material drawing with `shader`, for `owner` (AssetStore::CreateMaterial): opaque, single-sided,
         * with no overrides.
         * @param[out] material The material; the empty handle if the shader handle does not resolve.
         * @return Whether it was made.
         * @facade Materials.Create returns material
         */
        bool CreateMaterial(const CallContext& context, AssetsScripting& assets, const AssetHandle<Shader>* shader,
                            ScriptAssetOwner owner, AssetHandle<Material>* material)
        {
            const NativeGuard guard(context, assets.warnings);
            const std::optional<AssetsScripting::StoreAndOwner> placed =
                assets.StoreAndOwnerFor<Shader>(guard, *shader, owner);
            return placed && Give(placed->store.CreateMaterial(*shader, placed->owner), material);
        }

        /**
         * @brief A new material for `owner` copying `material`'s shader, blend mode, alpha cutoff, double-sidedness and
         * parameter overrides (AssetStore::CloneMaterial). Only overrides are copied, so the clone's unset parameters
         * still follow the shader's defaults.
         * @param[out] clone The clone; the empty handle if `material` does not resolve.
         * @return Whether it was made.
         * @facade Materials.Clone returns clone
         */
        bool CloneMaterial(const CallContext& context, AssetsScripting& assets, const AssetHandle<Material>* material,
                           ScriptAssetOwner owner, AssetHandle<Material>* clone)
        {
            const NativeGuard guard(context, assets.warnings);
            const std::optional<AssetsScripting::StoreAndOwner> placed =
                assets.StoreAndOwnerFor<Material>(guard, *material, owner);
            return placed && Give(placed->store.CloneMaterial(*material, placed->owner), clone);
        }

        /**
         * @brief Sets a `float` parameter (AssetStore::SetFloat).
         * @facade Materials.SetFloat
         */
        bool SetFloat(const CallContext& context, AssetsScripting& assets, const AssetHandle<Material>* material,
                      std::string_view name, float value)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = Resolve<Material>(guard, *material);
            return store != nullptr && store->SetFloat(*material, name, value);
        }

        /**
         * @brief Sets a `vec2` parameter (AssetStore::SetVector2).
         * @facade Materials.SetVector2
         */
        bool SetVector2(const CallContext& context, AssetsScripting& assets, const AssetHandle<Material>* material,
                        std::string_view name, const Math::Vec2* value)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = Resolve<Material>(guard, *material);
            return store != nullptr && store->SetVector2(*material, name, *value);
        }

        /**
         * @brief Sets a `vec3` parameter (AssetStore::SetVector3).
         * @facade Materials.SetVector3
         */
        bool SetVector3(const CallContext& context, AssetsScripting& assets, const AssetHandle<Material>* material,
                        std::string_view name, const Math::Vec3* value)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = Resolve<Material>(guard, *material);
            return store != nullptr && store->SetVector3(*material, name, *value);
        }

        /**
         * @brief Sets a `vec4` parameter (AssetStore::SetVector4).
         * @facade Materials.SetVector4
         */
        bool SetVector4(const CallContext& context, AssetsScripting& assets, const AssetHandle<Material>* material,
                        std::string_view name, const Math::Vec4* value)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = Resolve<Material>(guard, *material);
            return store != nullptr && store->SetVector4(*material, name, *value);
        }

        /**
         * @brief Sets a `vec4` parameter to a colour's linear red, green, blue and alpha (AssetStore::SetColour).
         * @facade Materials.SetColour
         */
        bool SetColour(const CallContext& context, AssetsScripting& assets, const AssetHandle<Material>* material,
                       std::string_view name, const Colour* value)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = Resolve<Material>(guard, *material);
            return store != nullptr && store->SetColour(*material, name, *value);
        }

        /**
         * @brief Sets a texture parameter to `image`, read with `sampler` (AssetStore::SetTexture).
         * @facade Materials.SetTexture
         */
        bool SetTexture(const CallContext& context, AssetsScripting& assets, const AssetHandle<Material>* material,
                        std::string_view name, const AssetHandle<Image>* image, const SamplerDescription* sampler)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = Resolve<Material>(guard, *material);
            return store != nullptr && store->SetTexture(*material, name, *image, *sampler);
        }

        /**
         * @brief Sets how the material's pixels combine with what is behind them (AssetStore::SetBlendMode).
         * @facade Materials.SetBlendMode
         */
        bool SetBlendMode(const CallContext& context, AssetsScripting& assets, const AssetHandle<Material>* material,
                          BlendMode blendMode)
        {
            const NativeGuard guard(context, assets.warnings);
            if (!IsEnumerator<BlendMode::Additive>(blendMode))
            {
                guard.Warn(std::string(AssetsScripting::NoBlendMode));
                return false;
            }
            AssetStore* store = Resolve<Material>(guard, *material);
            return store != nullptr && store->SetBlendMode(*material, blendMode);
        }

        /**
         * @brief Sets the alpha below which a masked material discards a pixel (AssetStore::SetAlphaCutoff).
         * @facade Materials.SetAlphaCutoff
         */
        bool SetAlphaCutoff(const CallContext& context, AssetsScripting& assets, const AssetHandle<Material>* material,
                            float alphaCutoff)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = Resolve<Material>(guard, *material);
            return store != nullptr && store->SetAlphaCutoff(*material, alphaCutoff);
        }

        /**
         * @brief Sets whether both faces of the material are drawn (AssetStore::SetDoubleSided).
         * @facade Materials.SetDoubleSided
         */
        bool SetDoubleSided(const CallContext& context, AssetsScripting& assets, const AssetHandle<Material>* material,
                            bool doubleSided)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = Resolve<Material>(guard, *material);
            return store != nullptr && store->SetDoubleSided(*material, doubleSided);
        }

        /**
         * @brief Reads a `float` parameter's effective value: the material's override, else the shader's parameter
         * default (AssetStore::TryGetFloat).
         * @param[out] value The value; the default when there is none.
         * @return Whether there was one: false only if the material does not resolve, its shader lacks the name, or
         * the parameter is another type.
         * @facade Materials.TryGetFloat
         */
        bool TryGetFloat(const CallContext& context, AssetsScripting& assets, const AssetHandle<Material>* material,
                         std::string_view name, float* value)
        {
            return ReadInto(NativeGuard(context, assets.warnings), *material, value,
                            [name](const AssetStore& store, AssetHandle<Material> handle) {
                                return store.TryGetFloat(handle, name);
                            });
        }

        /**
         * @brief Reads a `vec2` parameter's effective value (AssetStore::TryGetVector2).
         * @param[out] value The value; the default when there is none.
         * @return Whether there was one.
         * @facade Materials.TryGetVector2
         */
        bool TryGetVector2(const CallContext& context, AssetsScripting& assets, const AssetHandle<Material>* material,
                           std::string_view name, Math::Vec2* value)
        {
            return ReadInto(NativeGuard(context, assets.warnings), *material, value,
                            [name](const AssetStore& store, AssetHandle<Material> handle) {
                                return store.TryGetVector2(handle, name);
                            });
        }

        /**
         * @brief Reads a `vec3` parameter's effective value (AssetStore::TryGetVector3).
         * @param[out] value The value; the default when there is none.
         * @return Whether there was one.
         * @facade Materials.TryGetVector3
         */
        bool TryGetVector3(const CallContext& context, AssetsScripting& assets, const AssetHandle<Material>* material,
                           std::string_view name, Math::Vec3* value)
        {
            return ReadInto(NativeGuard(context, assets.warnings), *material, value,
                            [name](const AssetStore& store, AssetHandle<Material> handle) {
                                return store.TryGetVector3(handle, name);
                            });
        }

        /**
         * @brief Reads a `vec4` parameter's effective value (AssetStore::TryGetVector4).
         * @param[out] value The value; the default when there is none.
         * @return Whether there was one.
         * @facade Materials.TryGetVector4
         */
        bool TryGetVector4(const CallContext& context, AssetsScripting& assets, const AssetHandle<Material>* material,
                           std::string_view name, Math::Vec4* value)
        {
            return ReadInto(NativeGuard(context, assets.warnings), *material, value,
                            [name](const AssetStore& store, AssetHandle<Material> handle) {
                                return store.TryGetVector4(handle, name);
                            });
        }

        /**
         * @brief Reads a `vec4` parameter's effective value as a colour (AssetStore::TryGetColour).
         * @param[out] value The value; the default (white) when there is none.
         * @return Whether there was one.
         * @facade Materials.TryGetColour
         */
        bool TryGetColour(const CallContext& context, AssetsScripting& assets, const AssetHandle<Material>* material,
                          std::string_view name, Colour* value)
        {
            return ReadInto(NativeGuard(context, assets.warnings), *material, value,
                            [name](const AssetStore& store, AssetHandle<Material> handle) {
                                return store.TryGetColour(handle, name);
                            });
        }

        /**
         * @brief Reads a texture parameter's effective value (AssetStore::TryGetTexture). Left unset, it reads the
         * empty image (the shader's default texture) with the default sampler.
         * @param[out] value The value; the default when there is none.
         * @return Whether there was one: false only if the material does not resolve, its shader lacks the name, or
         * the parameter is another type.
         * @facade Materials.TryGetTexture
         */
        bool TryGetTexture(const CallContext& context, AssetsScripting& assets, const AssetHandle<Material>* material,
                           std::string_view name, MaterialTexture* value)
        {
            return ReadInto(NativeGuard(context, assets.warnings), *material, value,
                            [name](const AssetStore& store, AssetHandle<Material> handle) {
                                return store.TryGetTexture(handle, name);
                            });
        }

        /**
         * @brief Reads the material's own `float` override, if it sets one of this type
         * (AssetStore::TryGetOverrideFloat). It does not consult the shader, so it also reads an override the shader
         * no longer has.
         * @param[out] value The override; the default when there is none.
         * @return Whether there was one.
         * @facade Materials.TryGetOverrideFloat
         */
        bool TryGetOverrideFloat(const CallContext& context, AssetsScripting& assets,
                                 const AssetHandle<Material>* material, std::string_view name, float* value)
        {
            return ReadInto(NativeGuard(context, assets.warnings), *material, value,
                            [name](const AssetStore& store, AssetHandle<Material> handle) {
                                return store.TryGetOverrideFloat(handle, name);
                            });
        }

        /**
         * @brief Reads the material's own `vec2` override (AssetStore::TryGetOverrideVector2).
         * @param[out] value The override; the default when there is none.
         * @return Whether there was one.
         * @facade Materials.TryGetOverrideVector2
         */
        bool TryGetOverrideVector2(const CallContext& context, AssetsScripting& assets,
                                   const AssetHandle<Material>* material, std::string_view name, Math::Vec2* value)
        {
            return ReadInto(NativeGuard(context, assets.warnings), *material, value,
                            [name](const AssetStore& store, AssetHandle<Material> handle) {
                                return store.TryGetOverrideVector2(handle, name);
                            });
        }

        /**
         * @brief Reads the material's own `vec3` override (AssetStore::TryGetOverrideVector3).
         * @param[out] value The override; the default when there is none.
         * @return Whether there was one.
         * @facade Materials.TryGetOverrideVector3
         */
        bool TryGetOverrideVector3(const CallContext& context, AssetsScripting& assets,
                                   const AssetHandle<Material>* material, std::string_view name, Math::Vec3* value)
        {
            return ReadInto(NativeGuard(context, assets.warnings), *material, value,
                            [name](const AssetStore& store, AssetHandle<Material> handle) {
                                return store.TryGetOverrideVector3(handle, name);
                            });
        }

        /**
         * @brief Reads the material's own `vec4` override (AssetStore::TryGetOverrideVector4).
         * @param[out] value The override; the default when there is none.
         * @return Whether there was one.
         * @facade Materials.TryGetOverrideVector4
         */
        bool TryGetOverrideVector4(const CallContext& context, AssetsScripting& assets,
                                   const AssetHandle<Material>* material, std::string_view name, Math::Vec4* value)
        {
            return ReadInto(NativeGuard(context, assets.warnings), *material, value,
                            [name](const AssetStore& store, AssetHandle<Material> handle) {
                                return store.TryGetOverrideVector4(handle, name);
                            });
        }

        /**
         * @brief Reads the material's own `vec4` override as a colour (AssetStore::TryGetOverrideColour).
         * @param[out] value The override; the default (white) when there is none.
         * @return Whether there was one.
         * @facade Materials.TryGetOverrideColour
         */
        bool TryGetOverrideColour(const CallContext& context, AssetsScripting& assets,
                                  const AssetHandle<Material>* material, std::string_view name, Colour* value)
        {
            return ReadInto(NativeGuard(context, assets.warnings), *material, value,
                            [name](const AssetStore& store, AssetHandle<Material> handle) {
                                return store.TryGetOverrideColour(handle, name);
                            });
        }

        /**
         * @brief Reads the material's own texture override (AssetStore::TryGetOverrideTexture).
         * @param[out] value The override; the default when there is none.
         * @return Whether there was one.
         * @facade Materials.TryGetOverrideTexture
         */
        bool TryGetOverrideTexture(const CallContext& context, AssetsScripting& assets,
                                   const AssetHandle<Material>* material, std::string_view name, MaterialTexture* value)
        {
            return ReadInto(NativeGuard(context, assets.warnings), *material, value,
                            [name](const AssetStore& store, AssetHandle<Material> handle) {
                                return store.TryGetOverrideTexture(handle, name);
                            });
        }

        /**
         * @brief Whether the material has an override of the parameter (AssetStore::IsSet).
         * @facade Materials.IsSet
         */
        bool IsSet(const CallContext& context, AssetsScripting& assets, const AssetHandle<Material>* material,
                   std::string_view name)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = Resolve<Material>(guard, *material);
            return store != nullptr && store->IsSet(*material, name);
        }

        /**
         * @brief Removes the material's override of the parameter, so it reads the shader's default again
         * (AssetStore::Reset).
         * @return True, and the revision bumped, only if there was an override to remove.
         * @facade Materials.Reset
         */
        bool Reset(const CallContext& context, AssetsScripting& assets, const AssetHandle<Material>* material,
                   std::string_view name)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = Resolve<Material>(guard, *material);
            return store != nullptr && store->Reset(*material, name);
        }

        /**
         * @brief How many material parameters `shader` has (AssetStore::GetShaderParameters).
         * @facade Shaders.GetParameterCount
         */
        std::int32_t GetShaderParameterCount(const CallContext& context, AssetsScripting& assets,
                                             const AssetHandle<Shader>* shader)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = Resolve<Shader>(guard, *shader);
            return store != nullptr ? static_cast<std::int32_t>(store->GetShaderParameters(*shader).size()) : 0;
        }

        /**
         * @brief Reads parameter `index` of `shader`: its type and default into `parameter`, and its name into `name`,
         * as much as fits.
         * @param[in] shader One handle, not a span of them, though `index` follows it.
         * @param[out] parameter The parameter without its name; the default when there is none.
         * @return The name's whole length in chars, so a result larger than the span says how large a span would hold
         * it; zero, with `parameter` zeroed, if there is no such parameter.
         * @facade Shaders.GetParameter
         */
        std::int32_t GetShaderParameter(const CallContext& context, AssetsScripting& assets,
                                        const AssetHandle<Shader>* shader, std::int32_t index,
                                        ScriptShaderParameter* parameter, char16_t* name, std::int32_t capacity)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = Resolve<Shader>(guard, *shader);
            if (store == nullptr)
            {
                return 0;
            }
            const std::span<const ShaderParameter> parameters = store->GetShaderParameters(*shader);
            if (index < 0 || static_cast<std::size_t>(index) >= parameters.size())
            {
                guard.Warn(std::string(AssetsScripting::NoParameter));
                return 0;
            }
            const ShaderParameter& found = parameters[static_cast<std::size_t>(index)];
            *parameter = {found.type, {found.value[0], found.value[1], found.value[2], found.value[3]}, found.texture};
            return WriteText(name, capacity, Utf8ToUtf16(found.name));
        }

        // The data asset natives (ADR-0083 §2), over the store's by-name doors: C# names a type by its canonical name
        // (DataAssetCodecs'), and a value crosses as its tree in the tree encoding, which C#'s codecs read and write. A
        // handle crosses as the kind-neutral ScriptAssetHandle, since no one C# type is a data asset's; the facade's
        // generic Load<T>, TryGet<T>, Replace<T>, Add<T> and Save<T> (Fenrir.Assets' Assets.cs) are written over them.

        /**
         * @brief Loads the data asset at `path` for `owner` as the type named `typeName` (AssetStore::LoadDataAsset):
         * the file's type must be it or one extending it.
         * @param[out] handle The asset's handle, of no stated type (C#'s AssetHandle<T>.FromNative); the empty handle
         * if the load failed (the store logs why: no such data asset type, a file of another type, or no such file).
         * @return Whether it loaded, wholly or in part.
         */
        bool LoadDataAsset(const CallContext& context, AssetsScripting& assets, std::string_view path,
                           std::string_view typeName, ScriptAssetOwner owner, ScriptAssetHandle* handle)
        {
            const NativeGuard guard(context, assets.warnings);
            const std::optional<AssetsScripting::StoreAndOwner> placed = assets.StoreAndOwnerFor(guard, owner);
            if (!placed)
            {
                return false;
            }
            return GiveData(placed->store.LoadDataAsset(path, typeName, placed->owner).handle, handle);
        }

        /**
         * @brief Copies the value tree of the data asset `handle` names, in the tree encoding
         * (AssetStore::DataAssetTree), into `tree`, as much as fits, but only when its revision is not `knownRevision`:
         * the generation cache's one call per check, which copies nothing while the asset is unchanged.
         * @param[in] handle One handle, not a span of them, though `knownRevision` follows it.
         * @param[out] revision The asset's revision now; zero for an empty or stale handle.
         * @return The tree's whole length in bytes, so a result larger than the span says how large a span would hold
         * it; zero when the revision is `knownRevision` (nothing copied) or the handle is empty or stale.
         */
        std::int32_t DataAssetTree(const CallContext& context, AssetsScripting& assets, const ScriptAssetHandle* handle,
                                   std::uint32_t knownRevision, std::uint8_t* tree, std::int32_t capacity,
                                   std::uint32_t* revision)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = ResolveData(guard, *handle);
            if (store == nullptr)
            {
                return 0;
            }
            const std::uint32_t current = store->Revision(DataHandleOf(*handle));
            *revision = current;
            if (current == knownRevision)
            {
                return 0;
            }
            const std::optional<DataTree> found = store->DataAssetTree(DataHandleOf(*handle));
            if (!found)
            {
                // A record that has a revision but no value yet (still loading) has no tree to give.
                *revision = 0;
                return 0;
            }
            const std::span<std::uint8_t> room = SpanOf(tree, capacity);
            const std::span<const std::uint8_t> bytes{reinterpret_cast<const std::uint8_t*>(found->bytes.data()),
                                                      found->bytes.size()};
            std::copy_n(bytes.begin(), std::min(room.size(), bytes.size()), room.begin());
            return static_cast<std::int32_t>(bytes.size());
        }

        /**
         * @brief Writes the canonical name of the type of the data asset `handle` names, the type it was loaded as or
         * one extending it, into `name`, as much as fits: what C# materialises the tree as.
         * @return The name's whole length in chars, so a result larger than the span says how large a span would hold
         * it; zero for an empty or stale handle.
         */
        std::int32_t DataAssetType(const CallContext& context, AssetsScripting& assets, const ScriptAssetHandle* handle,
                                   char16_t* name, std::int32_t capacity)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = ResolveData(guard, *handle);
            if (store == nullptr)
            {
                return 0;
            }
            const std::optional<DataTree> found = store->DataAssetTree(DataHandleOf(*handle));
            return found ? WriteText(name, capacity, Utf8ToUtf16(found->type)) : 0;
        }

        /**
         * @brief Swaps the value of the data asset `handle` names for `tree`, a value of its own type in the tree
         * encoding, and bumps its revision (AssetStore::ReplaceDataAsset): every user, C++'s TryGet included, sees it.
         * @param[out] revision The asset's revision after the swap; zero when nothing was swapped.
         * @return Whether it was swapped: false for a stale handle, an empty tree, or bytes that are not the tree
         * encoding (logged), which leave the asset unchanged.
         */
        bool ReplaceDataAsset(const CallContext& context, AssetsScripting& assets, const ScriptAssetHandle* handle,
                              const std::uint8_t* tree, std::int32_t size, std::uint32_t* revision)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = ResolveData(guard, *handle);
            if (store == nullptr)
            {
                return false;
            }
            const std::span<const std::byte> bytes = TreeOf(guard, tree, size);
            if (bytes.empty() || !store->ReplaceDataAsset(DataHandleOf(*handle), bytes))
            {
                return false;
            }
            *revision = store->Revision(DataHandleOf(*handle));
            return true;
        }

        /**
         * @brief Adds `tree`, a value of the data asset type named `typeName` in the tree encoding, as a new asset
         * owned by `owner` (AssetStore::AddDataAsset), under the asset path `name` unless it is empty.
         * @param[out] handle The asset's handle; the empty handle if the store refused it (logged: no such data asset
         * type, bytes that are not the tree encoding, or a name already taken or outside the asset root).
         * @return Whether the store accepted it.
         */
        bool AddDataAsset(const CallContext& context, AssetsScripting& assets, std::string_view typeName,
                          const std::uint8_t* tree, std::int32_t size, ScriptAssetOwner owner, std::string_view name,
                          ScriptAssetHandle* handle)
        {
            const NativeGuard guard(context, assets.warnings);
            const std::optional<AssetsScripting::StoreAndOwner> placed = assets.StoreAndOwnerFor(guard, owner);
            if (!placed)
            {
                return false;
            }
            const std::span<const std::byte> bytes = TreeOf(guard, tree, size);
            if (bytes.empty())
            {
                return false;
            }
            return GiveData(name.empty() ? placed->store.AddDataAsset(typeName, bytes, placed->owner)
                                         : placed->store.AddDataAsset(typeName, bytes, placed->owner, name),
                            handle);
        }

        /**
         * @brief Writes the data asset `handle` names to its own file, as its record's type
         * (AssetStore::SaveDataAsset).
         * @return Whether the file was written, wholly or with references written empty (logged); false for a stale
         * handle, or an asset with no file (added with no name), which writes nothing.
         */
        bool SaveDataAsset(const CallContext& context, AssetsScripting& assets, const ScriptAssetHandle* handle)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = ResolveData(guard, *handle);
            return store != nullptr && store->SaveDataAsset(DataHandleOf(*handle)).status != SaveStatus::Failed;
        }

        /**
         * @brief Writes the data asset `handle` names to `path`, an asset path, as its record's type
         * (AssetStore::SaveDataAsset to a path).
         * @return Whether the file was written, wholly or with references written empty (logged); false for a stale
         * handle or a path the store refuses.
         */
        bool SaveDataAssetTo(const CallContext& context, AssetsScripting& assets, const ScriptAssetHandle* handle,
                             std::string_view path)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = ResolveData(guard, *handle);
            return store != nullptr && store->SaveDataAsset(DataHandleOf(*handle), path).status != SaveStatus::Failed;
        }

        // The reference natives, behind Fenrir.Assets' tree reference resolver (StoreReferences.cs): how C#'s codecs
        // write an AssetHandle<T> field as the asset path a tree holds, and read it back (ADR-0076, ADR-0083). A
        // reference names its target by canonical name, an asset kind's (`Fenrir::Image`) or a data asset type's. An
        // empty, stale or unknown reference is a tree's `null`, not a mistake, so neither native warns of one.

        /**
         * @brief Writes the asset path a tree holds for a reference to `target` holding `handle`
         * (AssetStore::ReferencePath) into `path`, as much as fits.
         * @return The path's whole length in chars, so a result larger than the span says how large a span would hold
         * it; zero for an empty or stale handle, or an asset with no path (added with no name).
         */
        std::int32_t ReferencePath(const CallContext& context, AssetsScripting& assets, std::string_view target,
                                   const ScriptAssetHandle* handle, char16_t* path, std::int32_t capacity)
        {
            const NativeGuard guard(context, assets.warnings);
            const AssetStore* store = StoreFor(guard);
            if (store == nullptr)
            {
                return 0;
            }
            const std::optional<std::string> found = store->ReferencePath(target, {handle->index, handle->generation});
            return found ? WriteText(path, capacity, Utf8ToUtf16(*found)) : 0;
        }

        /**
         * @brief Finds the loaded asset a reference to `target` holding the asset path `path` names
         * (AssetStore::FindReference), loading nothing and adding no owner.
         * @param[out] handle The asset's handle, of no stated kind; the empty handle when none is loaded.
         * @return Whether the store has it loaded.
         */
        bool FindReference(const CallContext& context, AssetsScripting& assets, std::string_view target,
                           std::string_view path, ScriptAssetHandle* handle)
        {
            const NativeGuard guard(context, assets.warnings);
            const AssetStore* store = StoreFor(guard);
            if (store == nullptr)
            {
                return false;
            }
            const std::optional<ReferenceValue> found = store->FindReference(target, path);
            if (!found)
            {
                return false;
            }
            *handle = {found->index, found->generation};
            return true;
        }

        // The scene doors (the serialisation csharp spec's "Scenes from C#"), named as C++'s (ADR-0079, ADR-0082) and
        // beside FenrirScripting's Scenes facade. LoadScene and CopyScene make a scene at once, inactive, as
        // Scenes.Create does: no system runs on it, so it is safe mid-frame, and the caller activates it with
        // Scenes.SetActive. The others read or change the active scene, which a native may not change structurally
        // (ADR-0029): a save's minted ids are added through the change buffer, LoadSceneInto reads the file into a
        // scratch scene now and merges that into the active scene when the buffer plays back, Instantiate reads its
        // source into a scratch scene now and places the instance at a root the buffer reserved when it plays back,
        // and Unpack unlinks then. FindInInstance only reads.

        /**
         * @brief Reads the scene file `path`, an asset path, into a new scene called `name`, at once and inactive
         * (AssetStore::LoadScene); activate it with `Scenes.SetActive(name)`. A file that changes on disk patches the
         * scene, as it does one C++ loaded.
         * @param[out] result How the load went, and what it read and could not; Failed when no scene was made.
         * @return Whether a scene was made: false, with an error logged, for no name, a name a scene already has, or a
         * file that is missing or is no scene.
         * @facade Assets.LoadScene returns result
         */
        bool LoadScene(const CallContext& context, AssetsScripting& assets, std::string_view path,
                       std::string_view name, ScriptSceneLoadResult* result)
        {
            result->status = LoadStatus::Failed;
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = StoreFor(guard);
            if (store == nullptr || !FreeSceneName(context.GetApp(), "Assets.LoadScene", name))
            {
                return false;
            }
            const SceneLoadResult loaded = store->LoadScene(context.GetApp(), path, name);
            *result = ScriptResultOf(loaded);
            return loaded.scene != nullptr;
        }

        /**
         * @brief Copies the active scene into a new scene called `name`, at once and inactive, with no disk
         * (AssetStore::CopyScene): what saving it and loading the file would give. The active scene's entities that
         * have no id are given the ones the copy mints when the change buffer plays back.
         * @return Whether the copy was made: false, with an error logged, for no name or a name a scene already has.
         * @facade Assets.CopyScene
         */
        bool CopyScene(const CallContext& context, AssetsScripting& assets, std::string_view name)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = StoreFor(guard);
            if (store == nullptr || !FreeSceneName(context.GetApp(), "Assets.CopyScene", name))
            {
                return false;
            }
            App& app = context.GetApp();
            (void)store->CopyScene(app, app.GetActiveScene(), name, PlaceThrough(context.Changes()));
            return true;
        }

        /**
         * @brief Writes the active scene to the scene file `path`, an asset path (AssetStore::SaveScene). Each entity
         * with no id is given the one the save mints when the change buffer plays back, so a later save keeps it.
         * @param[out] result How the save went, and what it wrote and left out; Failed when nothing was written.
         * @return Whether the file was written, wholly or in part.
         * @facade Assets.SaveScene returns result
         */
        bool SaveScene(const CallContext& context, AssetsScripting& assets, std::string_view path,
                       ScriptSceneSaveResult* result)
        {
            result->status = SaveStatus::Failed;
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = StoreFor(guard);
            if (store == nullptr)
            {
                return false;
            }
            const SceneSaveResult saved =
                store->SaveScene(context.GetApp().GetActiveScene(), path, PlaceThrough(context.Changes()));
            *result = ScriptResultOf(saved);
            return saved.status != SaveStatus::Failed;
        }

        /**
         * @brief Writes the subtree `root` tops in the active scene to the scene file `path` as a scene of its own
         * (AssetStore::SaveScene of a subtree): a prefab from a selection. Ids are minted and given as the whole
         * scene's save gives them.
         * @param[out] result How the save went, and what it wrote and left out; Failed when nothing was written.
         * @return Whether the file was written, wholly or in part: false for a root that is not alive, or is tagged
         * Transient.
         * @facade Assets.SaveScene returns result
         */
        bool SaveSubtree(const CallContext& context, AssetsScripting& assets, const Entity* root, std::string_view path,
                         ScriptSceneSaveResult* result)
        {
            result->status = SaveStatus::Failed;
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = StoreFor(guard);
            const std::optional<Entity> top = store != nullptr ? guard.Alive(*root) : std::nullopt;
            if (!top)
            {
                return false;
            }
            const SceneSaveResult saved =
                store->SaveScene(context.GetApp().GetActiveScene(), *top, path, PlaceThrough(context.Changes()));
            *result = ScriptResultOf(saved);
            return saved.status != SaveStatus::Failed;
        }

        /**
         * @brief Merges the scene file `path`, an asset path, into the active scene, its top-level entities appended
         * under `parent`, or at the top for no entity (AssetStore::LoadSceneInto). The file is read now, and its
         * entities are added when the change buffer plays back, after the calling system; they go at the top if
         * `parent` has died by then. The file's resources are not applied: the scene's own stand.
         * @param[out] result How the read went, and what it read and could not; Failed when nothing will be added.
         * @return Whether the entities will be added: false for a parent that is not alive, or a file that is missing
         * or is no scene.
         * @facade Assets.LoadSceneInto returns result
         */
        bool LoadSceneInto(const CallContext& context, AssetsScripting& assets, std::string_view path,
                           const Entity* parent, ScriptSceneLoadResult* result)
        {
            result->status = LoadStatus::Failed;
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = StoreFor(guard);
            if (store == nullptr)
            {
                return false;
            }
            const bool parented = parent->GetId() != Entity::Null;
            const std::optional<Entity> under = parented ? guard.Alive(*parent) : std::nullopt;
            if (parented && !under)
            {
                return false;
            }
            // C++'s LoadSceneInto reads the file, into a scene of the native's own, which it may change now; the store
            // merges that into the active scene at playback, as C++'s SpawnModel's tree is recorded into it.
            auto scratch = std::make_shared<Scene>(std::string(path));
            const SceneLoadResult read = store->LoadSceneInto(*scratch, path);
            *result = ScriptResultOf(read);
            if (read.status == LoadStatus::Failed)
            {
                return false;
            }
            const std::optional<std::uint32_t> parentId =
                under ? std::optional<std::uint32_t>(under->GetId()) : std::nullopt;
            context.Changes().RecordCall([scratch, parentId](App& app) {
                AssetStore* playing = app.TryGetResource<AssetStore>();
                if (playing == nullptr)
                {
                    return;
                }
                Scene& scene = app.GetActiveScene();
                EntityList& entities = scene.GetEntityList();
                Entity merged;
                if (parentId && entities.HasEntity(*parentId))
                {
                    merged = entities.GetEntity(*parentId);
                }
                else if (parentId)
                {
                    app.Logger()->Warn("Assets.LoadSceneInto: the parent of {} was destroyed before the merge, so its "
                                       "roots go at the top",
                                       scratch->GetName());
                }
                (void)playing->MergeScene(scene, *scratch, merged);
            });
            return true;
        }

        /**
         * @brief Places the scene or model file `path`, an asset path, into the active scene as one instance under
         * `parent`, or at the top for no entity (AssetStore::Instantiate). The source is read now, for its counts, and
         * the instance's root is reserved now: alive at once, so it can be given components or parented in the same
         * call, it becomes the instance's root when the change buffer plays back, after the calling system, as the
         * source is read again into it. Changes to the root recorded after this call play back after it is placed. The
         * instance goes at the top if `parent` has died by then; if the source no longer loads then, the root is
         * destroyed.
         * @param[out] result How the source read, what it read and could not, and the instance's root; Failed, with no
         * root, when nothing will be placed.
         * @return Whether the instance will be placed: false for a parent that is not alive, or a source that is
         * missing or is no scene or model.
         * @facade Assets.Instantiate returns result
         */
        bool Instantiate(const CallContext& context, AssetsScripting& assets, std::string_view path,
                         const Entity* parent, ScriptInstanceResult* result)
        {
            result->status = LoadStatus::Failed;
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = StoreFor(guard);
            if (store == nullptr)
            {
                return false;
            }
            const bool parented = parent->GetId() != Entity::Null;
            const std::optional<Entity> under = parented ? guard.Alive(*parent) : std::nullopt;
            if (parented && !under)
            {
                return false;
            }
            // C++'s Instantiate reads the source, into a scene of the native's own, which it may change now. That scene
            // lives until playback, so a model it loaded stays loaded for the instance placed then.
            auto scratch = std::make_shared<Scene>(std::string(path));
            const InstanceResult read = store->Instantiate(*scratch, path);
            *result = ScriptResultOf(read);
            if (read.load.status == LoadStatus::Failed)
            {
                return false;
            }
            const ChangeBuffer changes = context.Changes();
            const std::uint32_t root = changes.CreateEntity();
            result->root = context.Entities().HandleOf(root);
            const std::optional<std::uint32_t> parentId =
                under ? std::optional<std::uint32_t>(under->GetId()) : std::nullopt;
            changes.RecordCall([scratch, source = std::string(path), root, parentId](App& app) {
                AssetStore* playing = app.TryGetResource<AssetStore>();
                if (playing == nullptr)
                {
                    return;
                }
                Scene& scene = app.GetActiveScene();
                EntityList& entities = scene.GetEntityList();
                if (!entities.HasEntity(root))
                {
                    app.Logger()->Warn("Assets.Instantiate: the root reserved for {} was destroyed before the instance "
                                       "was placed, so nothing is placed",
                                       source);
                    return;
                }
                Entity under;
                if (parentId && entities.HasEntity(*parentId))
                {
                    under = entities.GetEntity(*parentId);
                }
                else if (parentId)
                {
                    app.Logger()->Warn("Assets.Instantiate: the parent of {} was destroyed before the instance was "
                                       "placed, so it goes at the top",
                                       source);
                }
                const Entity reserved = entities.GetEntity(root);
                const InstanceResult placed = playing->Instantiate(scene, source, under, reserved);
                if (!placed.root.IsValid())
                {
                    // The source stopped loading since the call (the store logged why): the reserved root goes, as
                    // nothing was placed.
                    entities.DestroyEntity(reserved);
                }
                else if (placed.root != reserved)
                {
                    app.Logger()->Warn("Assets.Instantiate: a block of {} names a parent it lacks, so the root given "
                                       "holds its root block, not the instance",
                                       source);
                }
            });
            return true;
        }

        /**
         * @brief Unlinks the instance `root` tops in the active scene from its source, one level (AssetStore::Unpack),
         * when the change buffer plays back, after the calling system: each entity of the instance's own scope is
         * given a fresh id then, and a later save writes the subtree verbatim, a block per entity. A root Instantiate
         * reserved in the same system tops no instance until then, so it is unpacked in a later one.
         * @return Whether the unpack will be made: false for a root that is not alive, or, with an error logged, one
         * that tops no instance now.
         * @facade Assets.Unpack
         */
        bool Unpack(const CallContext& context, AssetsScripting& assets, const Entity* root)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = StoreFor(guard);
            const std::optional<Entity> top = store != nullptr ? guard.Alive(*root) : std::nullopt;
            if (!top)
            {
                return false;
            }
            if (!top->HasComponent<Instance>())
            {
                context.GetApp().Logger()->Error("Assets.Unpack: entity {} tops no instance", top->GetId());
                return false;
            }
            context.Changes().RecordCall([unpacked = top->GetId()](App& app) {
                if (AssetStore* playing = app.TryGetResource<AssetStore>())
                {
                    // One destroyed or unpacked since is refused there, with its error.
                    Scene& scene = app.GetActiveScene();
                    (void)playing->Unpack(scene, scene.GetEntityList().HandleOf(unpacked));
                }
            });
            return true;
        }

        /**
         * @brief The entity of the instance `root` tops in the active scene whose id in the instance's source is
         * `sourceId`, spelled as the source file spells it (`m9x1p`) (AssetStore::FindInInstance): one below the root,
         * down to and including each nested instance's root. An entity inside a nested instance is found through that
         * instance's root.
         * @param[out] found The entity; no entity (C#'s Entity.None) when none of the instance's scope holds the id,
         * when `root` tops no instance, or when `sourceId` is no entity id (warned).
         * @return Whether an entity was found: false for a root that is not alive too.
         * @facade Assets.FindInInstance returns found
         */
        bool FindInInstance(const CallContext& context, AssetsScripting& assets, const Entity* root,
                            std::string_view sourceId, Entity* found)
        {
            const NativeGuard guard(context, assets.warnings);
            AssetStore* store = StoreFor(guard);
            const std::optional<Entity> top = store != nullptr ? guard.Alive(*root) : std::nullopt;
            if (!top)
            {
                return false;
            }
            const std::optional<EntityId> id = ParseEntityId(sourceId);
            if (!id)
            {
                guard.Warn("the source id given is no entity id: one to twelve lower-case Crockford base32 characters");
                return false;
            }
            const Entity entity = store->FindInInstance(context.GetApp().GetActiveScene(), *top, *id);
            if (!entity.IsValid())
            {
                return false;
            }
            *found = entity;
            return true;
        }
    } // namespace AssetsNatives

    Fenrir::ScriptingExtension Assets::ScriptingExtension()
    {
        Fenrir::ScriptingExtension extension = Generated::MakeAssetsExtension(std::make_shared<AssetsScripting>());
        // What admission asks of the store for a script's C# data asset types (ADR-0083): which reference targets name
        // an asset kind (the target a description names each kind's handle by), and whether a live record still holds
        // a type a generation's end would unregister.
        const std::span<const std::string_view> kinds = AssetStore::AssetKindTargets();
        extension.assetKinds.assign(kinds.begin(), kinds.end());
        extension.typeHeld = [](App& app, std::string_view typeName) -> std::optional<std::string> {
            const AssetStore* store = app.TryGetResource<AssetStore>();
            return store != nullptr ? store->TypeHeld(typeName) : std::nullopt;
        };
        // And when a reload changes a kept type's shape, the store reads its kept trees again as the new type, so the
        // next TryGet from C# materialises them in the new shape.
        extension.typesReplaced = [](App& app, std::span<const std::string> typeNames) {
            if (AssetStore* store = app.TryGetResource<AssetStore>())
            {
                for (const std::string& typeName : typeNames)
                {
                    (void)store->RebindType(typeName);
                }
            }
        };
        return extension;
    }
} // namespace Fenrir
