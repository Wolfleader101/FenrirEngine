#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "FenrirAssets/AssetHandle.hpp"
#include "FenrirCore/ReloadWatcher.hpp"

namespace Fenrir
{
    class ILogger;
    class Scene;
} // namespace Fenrir

namespace Fenrir::Detail
{
    struct AssetStoreState;
    struct InstanceScope;
    struct SceneFileRecord;
    /** @brief The instances a recorded scene expanded, by their roots' entity ids (AssetStoreState.hpp). */
    using InstanceScopes = std::unordered_map<std::uint32_t, InstanceScope>;

    /** @brief What a file on disk looks like now (its modification time and size); none when it cannot be looked at. */
    [[nodiscard]] std::optional<ReloadWatcher::Stamp> StampOf(const std::filesystem::path& file);

    /**
     * @brief The path of the import sidecar beside the file `key` names, `<key>.import.json5` (ADR-0084), whether or
     * not one is there.
     */
    [[nodiscard]] std::filesystem::path SidecarFileOf(const std::string& key);

    /**
     * @brief The store's watch over the files it loaded (ADR-0081 §1): one ReloadWatcher per file, polled between
     * frames, their looks spread across the interval. It decides when a file changed and has settled; the store reloads
     * it. A file is watched under its key, the absolute path the store keys its assets by, with the kind of asset it
     * holds, so each kind reloads its own way: a data asset through its envelope, an imported file through its
     * importer. An imported model or image file's import sidecar is watched beside it, under the file's key, whether
     * or not the sidecar is there: its writing, rewriting or deleting is a change to the file it configures, which
     * reimports through its importer (ADR-0084). A scene file LoadScene filled a scene from, or one an instance in such
     * a scene expanded, is watched apart, under its key alone, outside the asset kinds: it holds no asset, and a change
     * to it patches the scenes filled from it (ADR-0081 §3) and re-patches its instances (ADR-0081 §4).
     */
    class AssetWatcher
    {
      public:
        explicit AssetWatcher(ReloadWatcher::Settings settings) : m_settings(settings)
        {
        }

        /**
         * @brief Watches the file `key` names as `stamp` (what it looked like when it was read) at `now`, or, for a
         * file watched already (one the store just saved), takes `stamp` as what is loaded, so the store's own write is
         * no change. `name` is the file's asset path, which the deleted-file warning names it by.
         */
        void Track(const std::string& key, std::string name, AssetKind kind, std::optional<ReloadWatcher::Stamp> stamp,
                   ReloadWatcher::Clock::time_point now);

        /**
         * @brief Watches the import sidecar of the model or image file `key` names (SidecarFileOf) as `stamp`, what it
         * looked like before it was read (none when it is not there), at `now`; or, for a sidecar watched already,
         * takes `stamp` as what is loaded. A change to it is named to Poll's `reload` by `key` and `kind`, the file it
         * configures, never by the sidecar's own path.
         */
        void TrackSidecar(const std::string& key, AssetKind kind, std::optional<ReloadWatcher::Stamp> stamp,
                          ReloadWatcher::Clock::time_point now);

        /** @brief Whether the import sidecar of the file `key` names is watched. */
        [[nodiscard]] bool WatchesSidecarOf(const std::string& key) const
        {
            return m_sidecars.contains(key);
        }

        /**
         * @brief Stops watching the file `key` names, and its import sidecar: the store holds nothing from it any more.
         */
        void Forget(const std::string& key);

        /** @brief Whether the file `key` names is watched. */
        [[nodiscard]] bool Watches(const std::string& key) const
        {
            return m_files.contains(key);
        }

        /**
         * @brief Watches the scene file `key` names, as Track watches an asset's file: `stamp` is what it looked like
         * when it was read, and a scene file watched already takes `stamp` as what is loaded. `name` is its asset path.
         */
        void TrackScene(const std::string& key, std::string name, std::optional<ReloadWatcher::Stamp> stamp,
                        ReloadWatcher::Clock::time_point now);

        /** @brief Stops watching the scene file `key` names: no scene is filled from it, nor instances it, any more. */
        void ForgetScene(const std::string& key);

        /** @brief Whether the scene file `key` names is watched. */
        [[nodiscard]] bool WatchesScene(const std::string& key) const
        {
            return m_scenes.contains(key);
        }

        /**
         * @brief Looks at the files due a look at `now`. A file that has gone is warned about once and keeps its data;
         * the next file there is a change. Each changed, settled file is taken as loaded as it is now (so a reload that
         * fails is tried again only when the file changes again) and named to `reload`, once this poll has looked at
         * every file, by its key and kind. `reload` may load files, which are watched, or free them, which are not.
         * A changed, settled sidecar is named to `reload` by its file's key and kind, once however many of the two
         * changed; a deleted sidecar is a change too once it has stayed gone for the debounce, which reimports with
         * the default options, and is not warned about. Then each changed, settled scene file is named to `patch` by
         * its key, after every asset file's reload, so a scene patched reads the assets just reloaded.
         */
        void Poll(ReloadWatcher::Clock::time_point now, ILogger& logger,
                  const std::function<void(const std::string& key, AssetKind kind)>& reload,
                  const std::function<void(const std::string& key)>& patch);

      private:
        struct WatchedFile
        {
            std::filesystem::path path;
            std::string name;
            // The kind of asset it holds; unused for a scene file.
            AssetKind kind = AssetKind::Data;
            ReloadWatcher watcher;
            // Set while the file cannot be looked at, so its going is warned about once.
            bool missing = false;
            // For an import sidecar seen gone, when it was first seen so: its going is a change once it stays gone.
            std::optional<ReloadWatcher::Clock::time_point> goneSince;
        };

        // Starts watching the file at `path` under `key` in `files` as Track describes, or marks a watched one loaded
        // at `stamp`.
        void Start(std::map<std::string, WatchedFile>& files, const std::string& key, std::filesystem::path path,
                   std::string name, AssetKind kind, std::optional<ReloadWatcher::Stamp> stamp,
                   ReloadWatcher::Clock::time_point now);

        // Looks at `file` if it is due a look at `now`, warning once when it has gone; whether it changed and settled.
        // With `goneSettles`, a sidecar's, its going is no warning but a change, once it has stayed gone that long.
        [[nodiscard]] static bool Look(WatchedFile& file, ReloadWatcher::Clock::time_point now, ILogger& logger,
                                       std::optional<std::chrono::milliseconds> goneSettles = std::nullopt);

        ReloadWatcher::Settings m_settings;
        // Ordered by key, so each poll looks at the files, and reloads them, in the same order.
        std::map<std::string, WatchedFile> m_files;
        // The scene files, by key, ordered so as the asset files are.
        std::map<std::string, WatchedFile> m_scenes;
        // The import sidecars, by the key of the file each configures, ordered so as the asset files are.
        std::map<std::string, WatchedFile> m_sidecars;
        // How many files have been watched, which spreads each new file's looks across the interval.
        std::uint32_t m_watched = 0;
    };

    /**
     * @brief Records that LoadScene filled `scene` from the scene file `fileKey` (its asset path `assetPath`, its
     * blocks' ids `fileIds`), with a SceneFileRecord on the scene, and, with the store's watch on, watches the file as
     * it was at `stamp`, looked at before it was read (ADR-0081 §3). `scopes` are the instances the read expanded,
     * whose scene sources are watched too (ADR-0081 §4).
     */
    void RecordSceneFile(const std::shared_ptr<AssetStoreState>& state, Scene& scene, const std::string& fileKey,
                         const std::string& assetPath, std::unordered_set<std::uint64_t> fileIds, InstanceScopes scopes,
                         std::optional<ReloadWatcher::Stamp> stamp);

    /**
     * @brief After a patch or re-patch of `record`'s scene: forgets the instances whose roots are gone, watches each
     * scene source an instance expanded that is not watched yet, and stops watching each of `before`, the scene
     * sources watched for the record before, that no record names any more.
     */
    void SyncSceneWatches(AssetStoreState& state, SceneFileRecord& record, const std::vector<std::string>& before);

    /** @brief The keys of the scene sources `record`'s instances expanded. */
    [[nodiscard]] std::vector<std::string> SceneSourceKeys(const SceneFileRecord& record);
} // namespace Fenrir::Detail
