#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "AssetSource.hpp"
#include "FenrirAssets/AssetStore.hpp"
#include "FenrirAssets/ImportOptions.hpp"
#include "FenrirSerialisation/Bridge.hpp"
#include "FenrirSerialisation/Diagnostic.hpp"
#include "FenrirSerialisation/Value.hpp"
#include "FenrirTypes/TypeDescription.hpp"

namespace Fenrir::Detail
{
    /** @brief Who owns an asset, as the store records it: the app, or one scene's number. */
    using OwnerId = std::uint32_t;

    /** @brief The app's owner number. Scenes are numbered from one, in the order they first own an asset. */
    inline constexpr OwnerId AppOwnerId = 0;

    /**
     * @brief The owner a reload reads a changed file for: what the read reserves and loads is held for it until the
     * read is known good, then given the reloaded asset's owners, and it is released either way, so a failed reload
     * leaves nothing behind. No scene is ever numbered it.
     */
    inline constexpr OwnerId ReloadOwnerId = std::numeric_limits<OwnerId>::max();

    class AssetWatcher;
    struct SceneFileRecord;

    /**
     * @brief What one instance's expansion read from its source (ADR-0081 §4), which the instance re-patch matches the
     * source's next read against: the source, and the ids its read gave out. Kept for every instance a recorded scene
     * expanded, nested ones too, by its root's entity id.
     */
    struct InstanceScope
    {
        /** @brief The source's asset path, as its Instance names it. */
        std::string source;
        /** @brief The source's key, the absolute path its watch is under. */
        std::string sourceKey;
        /** @brief Whether the source is a model, which re-spawns, rather than a scene file, which is patched. */
        bool model = false;
        /**
         * @brief The ids of the source's blocks at its last read, or of a model spawn's entities: an entity below the
         * root holding one is the source's, and any other (a run-time child, or one a host added) is left alone.
         */
        std::unordered_set<std::uint64_t> ids;
        /**
         * @brief The id of the source file's single root block, whose entity is the instance's root; none for a
         * synthetic root. A re-patch refuses a source whose root changed between the two, which only a load expands.
         */
        std::optional<std::uint64_t> rootId;
        /** @brief For a model, the revision of the import spawned: an unchanged one is not spawned again. */
        std::uint32_t revision = 0;
        /**
         * @brief What a scene source looked like before it was read (its modification time, size, and the hash of its
         * contents when it had just been written), which its watch starts from; none when it could not be looked at.
         * Spelled apart from ReloadWatcher's stamp, since FenrirCore is private to FenrirAssets and its tests include
         * this header.
         */
        std::optional<std::tuple<std::filesystem::file_time_type, std::uintmax_t, std::optional<std::uint64_t>>> stamp;
    };

    /** @brief The instances a recorded scene expanded, by their roots' entity ids. */
    using InstanceScopes = std::unordered_map<std::uint32_t, InstanceScope>;

    /**
     * @brief The scene sources one re-patch has read, by key, each read once however many instances it has: its tree,
     * or none when it did not read as a scene, which was said once.
     */
    using SourceTrees = std::unordered_map<std::string, std::optional<Serialisation::Value>>;

    /**
     * @brief Points `current` at `value` while it lives, and puts back what it pointed at before: the store's scope
     * sink, or its source trees, for one read or one run.
     */
    template <typename T>
    struct PointedAt
    {
        T*& current;
        T* const before;

        PointedAt(T*& pointer, T& value) : current(pointer), before(pointer)
        {
            current = &value;
        }
        PointedAt(const PointedAt&) = delete;
        PointedAt& operator=(const PointedAt&) = delete;
        ~PointedAt()
        {
            current = before;
        }
    };

    /**
     * @brief The source trees of one patch run: its own, unless a run is going already, whose trees it shares, so a
     * source read in either is read, and its failure said, once.
     */
    struct SourceTreesRun
    {
        SourceTrees own;
        std::optional<PointedAt<SourceTrees>> pointed;

        explicit SourceTreesRun(SourceTrees*& current)
        {
            if (current == nullptr)
            {
                pointed.emplace(current, own);
            }
        }
    };

    /**
     * @brief A data asset's instance (ADR-0075): of its file's type, which may extend the type it was loaded as, so it
     * is made, and destroyed, through that type's description.
     */
    struct DataValue
    {
        const TypeDescription* type = nullptr;
        void* value = nullptr;

        /** @brief A value-initialised instance of `description`'s type. */
        explicit DataValue(const TypeDescription& description)
            : type(&description), value(::operator new(description.size, std::align_val_t{description.alignment}))
        {
            description.Construct(value);
        }
        DataValue(const DataValue&) = delete;
        DataValue& operator=(const DataValue&) = delete;
        ~DataValue()
        {
            type->Destroy(value);
            ::operator delete(value, std::align_val_t{type->alignment});
        }
    };

    /** @brief One asset's place in its kind's table. Free slots keep their generation for the next asset. */
    struct AssetRecord
    {
        // Starts at one, so the empty handle (generation zero) never resolves; bumped each time the slot is freed.
        std::uint32_t generation = 1;
        // Zero while the slot is free.
        std::uint32_t revision = 0;
        AssetBox data{nullptr, nullptr};
        std::vector<OwnerId> owners;
        // The loaded path and label, as deduplication keys it; empty for an added asset.
        std::string key;
        // For a data asset, the canonical name of its value's type (its description's, so it outlives the record).
        std::string_view typeName;
        // For a data asset, what its file's read reported, which every later load of its path reports again, as a
        // model's left-out units are: the located diagnostics, and whether the bridge read its fields in part.
        std::vector<Serialisation::Diagnostic> loadDiagnostics;
        bool loadIncomplete = false;
        // For a data asset, each asset its references named when it loaded, by kind and slot: a later owner of the
        // data asset owns them too, as a model's later owner owns its sub-assets.
        std::vector<std::pair<AssetKind, AssetSlot>> references;
        // The problems already logged for this asset (a material's unknown parameter names, a data asset read as a
        // type it is not), so each is logged once. Cleared when the slot is freed, so the next asset starts afresh.
        std::unordered_set<std::string> logged;
        // An image's last region updates (AssetStore::UpdateImage), each with the revision it made, oldest first.
        // Cleared whenever the whole image changes, so a revision before the first is one a copy cannot catch up from.
        std::deque<std::pair<std::uint32_t, ImageRegion>> imageUpdates;
    };

    /** @brief What a model or image file's import sidecar gave its last import (ADR-0084). */
    struct ImportSidecar
    {
        /** @brief The located diagnostics of its read, each logged once; the load is `Partial` when there are any. */
        std::vector<Serialisation::Diagnostic> diagnostics;
        /**
         * @brief A model file's: the kinds of sub-asset it kept, which name why a dropped kind's label does not load.
         * An image file's keeps everything, and is never asked.
         */
        ModelImportKeep keep;
    };

    /** @brief Every asset of one kind, and the loaded ones by path. */
    struct AssetTable
    {
        std::vector<AssetRecord> records;
        std::vector<std::uint32_t> freeIndices;
        std::unordered_map<std::string, std::uint32_t> byKey;
    };

    struct AssetStoreState
    {
        AssetStoreState();
        AssetStoreState(const AssetStoreState&) = delete;
        AssetStoreState& operator=(const AssetStoreState&) = delete;
        ~AssetStoreState();

        ILogger* logger = nullptr;
        /** @brief The app's type registry, which data asset types are found and checked in. */
        const TypeRegistry* types = nullptr;
        std::filesystem::path root;
        /** @brief Where data asset envelopes are read from: the directory source over `root`, unless a test swapped it.
         */
        std::unique_ptr<AssetSource> source;
        std::array<AssetTable, AssetKindCount> tables;
        OwnerId nextSceneOwner = 1;
        /**
         * @brief By data asset file key, the file's tree as the store last read or wrote it, its `data` upgraded: what
         * a save keeps the file's comments, and the sub-assets it holds no record of, from. Dropped with the last
         * record of its file.
         */
        std::unordered_map<std::string, Serialisation::Value> fileTrees;
        /** @brief By model file key, the units its last import left out, for the files that left any out. */
        std::unordered_map<std::string, std::vector<std::string>> modelFailures;
        /** @brief By model or image file key, what its sidecar gave its last import. */
        std::unordered_map<std::string, ImportSidecar> sidecars;
        /**
         * @brief Guards a data asset record's `logged` while TryGet notes a read as a type the record is not: TryGet is
         * a read, which may run alongside others.
         */
        std::mutex readLogMutex;
        /**
         * @brief Set by a data asset's reference resolver for the one load it makes, which then logs no failure of its
         * own: the referencing file's located diagnostic says why the reference resolved to nothing, once.
         */
        bool quietNextLoad = false;
        /** @brief The watch over every file the store loaded (ADR-0081); null with AssetsConfig::hotReload off. */
        std::unique_ptr<AssetWatcher> watcher;
        /** @brief What the last reload poll replaced, in order: AssetStore::Reloaded. */
        std::vector<ReloadedAsset> reloaded;
        /** @brief The registered ModelSpawner, or null for SpawnNodes alone (AssetStore::RegisterModelSpawner). */
        ModelSpawner* modelSpawner = nullptr;
        /**
         * @brief The asset paths of the scene files being read, outermost first: a read pushes its file and pops it
         * when done, and an instance block naming one of them would instance itself (ADR-0080 §5).
         */
        std::vector<std::string> scenesReading;
        /**
         * @brief The record of each scene a LoadScene filled from a file, which the scene patch finds the scenes of a
         * changed file by (ADR-0081 §3). A record is a resource of its scene and takes itself off when the scene ends,
         * so the patch never meets a destroyed scene.
         */
        std::vector<SceneFileRecord*> sceneFiles;
        /**
         * @brief While a recorded scene is read or re-patched, where each instance an expansion makes is recorded: the
         * scene's record's scopes. Null otherwise, so Instantiate and the writer's baselines record nothing.
         */
        InstanceScopes* scopeSink = nullptr;
        /** @brief While a scene patch or instance re-patch runs, the scene sources it has read. */
        SourceTrees* sourceTrees = nullptr;

        /**
         * @brief Whether a live record names the file `key`: as the file it filled its scene from, or as a scene
         * source one of its instances expanded. Its watch stays while one does.
         */
        [[nodiscard]] bool RecordNames(const std::string& key) const;

        /** @brief The live record `slot` names in `kind`'s table, or null. */
        [[nodiscard]] AssetRecord* Find(AssetKind kind, AssetSlot slot);
        /** @brief The live record `slot` names in `kind`'s table, or null, read-only. */
        [[nodiscard]] const AssetRecord* Find(AssetKind kind, AssetSlot slot) const;

        /** @brief Frees the asset in `index` of `kind`'s table: its data, its path, and every handle to it. */
        void Free(AssetKind kind, std::uint32_t index);

        /** @brief Takes `owner` off every asset, freeing those it was the last owner of. */
        void ReleaseOwner(OwnerId owner);

        /**
         * @brief Takes `record`, a scene's that is ending, off `sceneFiles`, and stops watching its file when no other
         * scene was filled from it.
         */
        void ForgetSceneFile(const SceneFileRecord& record);
    };

    /**
     * @brief Puts `data` in a free slot of `table` (or a new one) with `owner` as its only owner, at revision 1, and
     * files it under `key` unless the key is empty.
     */
    AssetSlot InsertAsset(AssetTable& table, AssetBox data, OwnerId owner, std::string key);

    /**
     * @brief Whether the store watches the import sidecar of the file `key` names; never with hot reload off. Declared
     * here rather than beside AssetWatcher, whose header reaches FenrirCore, so AssetsProbe can ask.
     */
    [[nodiscard]] bool WatchesSidecarOf(const AssetStoreState& state, const std::string& key);

    /** @brief The prefix of a built-in asset's name, which is its key rather than a path. */
    inline constexpr std::string_view BuiltinPrefix = "builtin:";

    /** @brief The path UTF-8 `text` spells. */
    [[nodiscard]] std::filesystem::path Utf8Path(std::string_view text);

    /** @brief `path` as UTF-8 text, with forward slashes. */
    [[nodiscard]] std::string Utf8Text(const std::filesystem::path& path);

    /**
     * @brief `file`, absolute and normal, relative to `root` with forward slashes: its asset path (ADR-0076). None when
     * it is not under the root.
     */
    [[nodiscard]] std::optional<std::string> RootRelative(const std::filesystem::path& root,
                                                          const std::filesystem::path& file);

    /**
     * @brief Writes `text` to `file` atomically (ADR-0079 §4), making its directory: to a file beside it, named as it
     * with `.saving` added, then renamed over it, so a write that fails before the rename leaves the old file whole.
     * Why it failed, or none.
     */
    [[nodiscard]] std::optional<std::string> WriteAtomically(const std::filesystem::path& file, std::string_view text);

    /**
     * @brief The writer's path check (ADR-0085 §1), which a save to a path given makes: why `path` is refused, or none,
     * with the file it names, resolved against `root` and normal, in `file`. An asset path is relative, names a whole
     * file rather than a sub-asset (`#`), and stays under the root.
     */
    [[nodiscard]] std::optional<std::string> SavePathProblem(const std::filesystem::path& root, std::string_view path,
                                                             std::filesystem::path& file);

    /**
     * @brief The reader's path check for a file read whole, as a scene file is: why `path` is refused, or none. It is
     * resolved against `root` (relative, or absolute under it), its normal absolute form put in `fileKey` either way,
     * and its asset path, relative to the root, in `assetPath`. A path naming a sub-asset (`#`), or outside the root,
     * is refused.
     */
    [[nodiscard]] std::optional<std::string> WholeFileLoadProblem(const std::filesystem::path& root,
                                                                  std::string_view path, std::string& assetPath,
                                                                  std::string& fileKey);

    /**
     * @brief The engine kind a `reference` field's target names, as a description writes `AssetHandle<Image>`'s
     * (`Fenrir::Image`); none for any other name, which is a data asset type's.
     */
    [[nodiscard]] std::optional<AssetKind> KindOfTarget(std::string_view target);

    /**
     * @brief The asset path of the asset `slot` names in `kind`'s table (ADR-0076): root-relative for a loaded asset
     * under the root, absolute outside it, then `#` and its label for a sub-asset, or a built-in's name. None for an
     * added, stale or empty one, or one still loading.
     */
    [[nodiscard]] std::optional<std::string> PathOf(const AssetStoreState& state, AssetKind kind, AssetSlot slot);

    /**
     * @brief The resolvers a data asset's references are written through (ADR-0076): `writeReference` names the asset
     * a handle holds by its asset path, a sub-asset in full as `path#name`, and an empty, stale or unnamed handle as
     * no path, which the bridge writes as `null`. It reads `state` when called, so `state` must outlive it.
     */
    [[nodiscard]] Serialisation::Resolvers WritingResolvers(const AssetStoreState& state);

    /** @brief Reads the whole file into `bytes`; false if it could not be read. */
    bool ReadAssetFile(const std::filesystem::path& file, std::vector<std::byte>& bytes);

    /** @brief Adds `owner` to the record's owners, if it is not one already. */
    void AddOwner(AssetRecord& record, OwnerId owner);

    /** @brief The owner number of `owner` in the store `state`, making the scene an asset owner if it is not yet. */
    OwnerId OwnerIdOf(const std::shared_ptr<AssetStoreState>& state, AssetOwner owner);

    /**
     * @brief The scene resource that makes a scene an asset owner. Made the first time the scene owns an asset; when
     * the scene ends, it releases what the scene owned, if the store is still there.
     */
    struct SceneAssetOwner
    {
        std::weak_ptr<AssetStoreState> store;
        OwnerId id = 0;

        SceneAssetOwner(std::weak_ptr<AssetStoreState> owningStore, OwnerId ownerId)
            : store(std::move(owningStore)), id(ownerId)
        {
        }
        SceneAssetOwner(const SceneAssetOwner&) = delete;
        SceneAssetOwner& operator=(const SceneAssetOwner&) = delete;
        ~SceneAssetOwner()
        {
            if (const std::shared_ptr<AssetStoreState> state = store.lock())
            {
                state->ReleaseOwner(id);
            }
        }
    };

    /**
     * @brief The scene resource that records which file LoadScene filled its scene from (ADR-0081 §3), beside the
     * scene's SceneAssetOwner: a change to the file patches the scene. It is on the store's `sceneFiles` while it
     * lives, and dies with its scene, so a destroyed scene is never patched. LoadSceneInto and CopyScene record
     * nothing.
     */
    struct SceneFileRecord
    {
        std::weak_ptr<AssetStoreState> store;
        /** @brief The scene the record is a resource of. */
        Scene* scene = nullptr;
        /** @brief The file's key, the absolute path its watch is under. */
        std::string fileKey;
        /** @brief The file's asset path, which the patch reads it by. */
        std::string assetPath;
        /**
         * @brief The ids the file's blocks held when it last filled the scene: a patch destroys an entity whose id is
         * one of them but is not in the file any more, and leaves an entity whose id the file never held (a merge's, or
         * one a save minted into a run-time entity) alone.
         */
        std::unordered_set<std::uint64_t> fileIds;
        /**
         * @brief Every instance the scene's file expanded, nested ones too, and those a patch added since: a change to
         * one's source re-patches it (ADR-0081 §4).
         */
        InstanceScopes scopes;

        SceneFileRecord(std::weak_ptr<AssetStoreState> owningStore, Scene& filled, std::string key, std::string path)
            : store(std::move(owningStore)), scene(&filled), fileKey(std::move(key)), assetPath(std::move(path))
        {
        }
        SceneFileRecord(const SceneFileRecord&) = delete;
        SceneFileRecord& operator=(const SceneFileRecord&) = delete;
        ~SceneFileRecord()
        {
            if (const std::shared_ptr<AssetStoreState> state = store.lock())
            {
                state->ForgetSceneFile(*this);
            }
        }
    };
} // namespace Fenrir::Detail
