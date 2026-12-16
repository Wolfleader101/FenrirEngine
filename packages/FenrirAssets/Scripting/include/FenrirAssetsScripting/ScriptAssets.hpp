#pragma once

// The plain data the assets natives take and give in C#'s form, which FenrirAssets's own types do not say: described
// from this binding's selection (api/FenrirAssetsScripting.api.toml), so their C# mirrors and mappings are generated
// (api/FenrirAssets.binding.toml). A typed handle is not here: a native takes and gives an AssetHandle<T> through a
// pointer, as the bound type the binding already names (ADR-0044, amended by the asset-handles spec); only the three
// kind-generic natives, which know their kind at run time, take the kind-neutral ScriptAssetHandle below. Public,
// because another package's binding that uses this one (FenrirRenderer's) includes the generated mappings, which
// include this header.

#include <cstdint>

#include "FenrirAssets/AssetStore.hpp"
#include "FenrirAssets/ShaderContainer.hpp"
#include "FenrirECS/Entity.hpp"
#include "FenrirMath/Math.hpp"

namespace Fenrir
{
    // C#'s NativeAssetHandle (named so in the binding's [names], mirrored internal through its internal-structs):
    // the kind-generic natives' handle (Load, Unload, IsValid), which take FenrirAssets's Detail::AssetKind beside it
    // and convert it to and from AssetHandle<T> once the kind is known. Every other native takes the typed handle.
    /**
     * @brief An asset handle of no stated kind, laid out as AssetHandle<T> is: C#'s AssetHandle<T>.ToNative() and
     * FromNative(). Default is the empty handle.
     */
    struct ScriptAssetHandle
    {
        /** @brief The slot in the store's table of the kind. */
        std::uint32_t index = 0;
        /** @brief The slot's generation when the asset was made; zero only in the empty handle. */
        std::uint32_t generation = 0;
    };

    // C#'s AssetOwner (named so in the binding's [names]): the natives turn it into FenrirAssets's AssetOwner, which
    // holds the scene itself.
    /**
     * @brief Who an asset is loaded or added for. It lives until its last owner ends, or until it is unloaded; naming
     * an owner twice is the same as naming it once.
     */
    enum class ScriptAssetOwner : std::uint8_t
    {
        /** @brief The active scene: the asset is released when that scene is destroyed. */
        Scene,
        /** @brief The app: the asset lives as long as the asset store. */
        App,
    };

    // C#'s ShaderParameter (named so in the binding's [names]).
    /**
     * @brief One material parameter of a shader, with its parameter default: FenrirAssets's ShaderParameter without its
     * name, which `Shaders.GetParameter` writes to a span.
     */
    struct ScriptShaderParameter
    {
        ShaderParameterType type = ShaderParameterType::Float;
        /** @brief A number parameter's default: one value per component, the rest zero. Unused for a texture. */
        Math::Vec4 value{0.0f};
        /** @brief A texture parameter's default. Unused for a number. */
        DefaultTexture texture = DefaultTexture::White;
    };

    // C#'s SceneLoadResult (named so in the binding's [names]): FenrirAssets's SceneLoadResult without the scene, the
    // roots and the diagnostics, which the store has logged. A caller that needs the roots loads under an entity it
    // made.
    /**
     * @brief What `Assets.LoadScene` and `Assets.LoadSceneInto` give back: how the load went, and what it read and
     * could not. Each count is FenrirAssets's SceneLoadResult's.
     */
    struct ScriptSceneLoadResult
    {
        /**
         * @brief Succeeded when the whole file loaded; Partial when it loaded with something to report (logged);
         * Failed when nothing was made or merged.
         */
        LoadStatus status = LoadStatus::Succeeded;
        /** @brief The entities made: a block apiece, and every entity an instance block expanded to. */
        std::int32_t entities = 0;
        /** @brief The instance blocks left out with an error, for instancing the file being read. */
        std::int32_t entitiesSkipped = 0;
        /** @brief The components added and filled. */
        std::int32_t components = 0;
        /** @brief The components of a type the app lacks, kept opaque so a save writes them back. */
        std::int32_t unknownComponentsKept = 0;
        /** @brief The values left at their defaults: keys naming no field, and values that could not be read. */
        std::int32_t fieldsDropped = 0;
        /** @brief The entity and asset handle values left empty, for naming nothing. */
        std::int32_t referencesEmptied = 0;
        /** @brief The file's resources left unapplied: of a type the app lacks, or every one on a merge. */
        std::int32_t resourcesSkipped = 0;
    };

    // C#'s SceneSaveResult (named so in the binding's [names]): FenrirAssets's SceneSaveResult without the
    // diagnostics, which the store has logged.
    /**
     * @brief What `Assets.SaveScene` gives back: how the save went, and what it wrote and left out. Each count is
     * FenrirAssets's SceneSaveResult's.
     */
    struct ScriptSceneSaveResult
    {
        /**
         * @brief Succeeded when the file was written whole; Partial when it was written with references written null
         * or a kept component left out (logged); Failed when nothing was written.
         */
        SaveStatus status = SaveStatus::Succeeded;
        /** @brief The entities written, one block apiece. */
        std::int32_t entitiesWritten = 0;
        /** @brief The components written. */
        std::int32_t componentsWritten = 0;
        /** @brief The entities left out: each tagged Transient, and every entity below one. */
        std::int32_t entitiesSkipped = 0;
        /** @brief The components of written entities left out: undescribed and transient ones, and those a block
         * spells. */
        std::int32_t componentsSkipped = 0;
        /** @brief The components a load kept opaque that could not be written back. */
        std::int32_t keptComponentsLost = 0;
        /** @brief The references written null for want of a target the file can name. */
        std::int32_t nullReferences = 0;
    };

    // C#'s InstanceResult (named so in the binding's [names]): FenrirAssets's InstanceResult without the scene, the
    // roots, the diagnostics, which the store has logged, and the entities by their source ids, which
    // Assets.FindInInstance finds one at a time.
    /**
     * @brief What `Assets.Instantiate` gives back: how the source read, what it read and could not, and the root the
     * instance will have. Each count is FenrirAssets's InstanceResult's `load`'s.
     */
    struct ScriptInstanceResult
    {
        /**
         * @brief Succeeded when the whole source read; Partial when it read with something to report (logged); Failed
         * when nothing will be placed.
         */
        LoadStatus status = LoadStatus::Succeeded;
        /** @brief The entities the instance holds, its root among them. */
        std::int32_t entities = 0;
        /** @brief The instance blocks left out with an error, for instancing the file being read. */
        std::int32_t entitiesSkipped = 0;
        /** @brief The components added and filled. */
        std::int32_t components = 0;
        /** @brief The components of a type the app lacks, kept opaque so a save writes them back. */
        std::int32_t unknownComponentsKept = 0;
        /** @brief The values left at their defaults: keys naming no field, and values that could not be read. */
        std::int32_t fieldsDropped = 0;
        /** @brief The entity and asset handle values left empty, for naming nothing. */
        std::int32_t referencesEmptied = 0;
        /** @brief The source's resources left unapplied: an instance applies none. */
        std::int32_t resourcesSkipped = 0;
        /**
         * @brief The instance's root: alive at once, and the root of the placed instance once the change buffer plays
         * back. No entity when the instance failed.
         */
        Entity root;
    };
} // namespace Fenrir
