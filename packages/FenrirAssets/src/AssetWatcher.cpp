#include "AssetWatcher.hpp"

#include <algorithm>
#include <fstream>
#include <system_error>
#include <utility>

#include "AssetStoreState.hpp"
#include "Envelope.hpp"
#include "FenrirLogger/ILogger.hpp"

namespace Fenrir::Detail
{
    namespace
    {
        // How many parts the interval is cut into for spreading files' looks: files watched in a row look in turn.
        constexpr std::uint32_t SpreadParts = 16;
    } // namespace

    std::optional<ReloadWatcher::Stamp> StampOf(const std::filesystem::path& file)
    {
        std::error_code error;
        const auto modified = std::filesystem::last_write_time(file, error);
        if (error)
        {
            return std::nullopt;
        }
        const auto size = std::filesystem::file_size(file, error);
        if (error)
        {
            return std::nullopt;
        }
        return ReloadWatcher::Stamp{modified, size};
    }

    std::filesystem::path SidecarFileOf(const std::string& key)
    {
        return Utf8Path(key + std::string(SidecarSuffix));
    }

    bool WatchesSidecarOf(const AssetStoreState& state, const std::string& key)
    {
        return state.watcher && state.watcher->WatchesSidecarOf(key);
    }

    void AssetWatcher::Track(const std::string& key, std::string name, AssetKind kind,
                             std::optional<ReloadWatcher::Stamp> stamp, ReloadWatcher::Clock::time_point now)
    {
        Start(m_files, key, Utf8Path(key), std::move(name), kind, stamp, now);
    }

    void AssetWatcher::TrackSidecar(const std::string& key, AssetKind kind, std::optional<ReloadWatcher::Stamp> stamp,
                                    ReloadWatcher::Clock::time_point now)
    {
        Start(m_sidecars, key, SidecarFileOf(key), key + std::string(SidecarSuffix), kind, stamp, now);
    }

    void AssetWatcher::Forget(const std::string& key)
    {
        m_files.erase(key);
        m_sidecars.erase(key);
    }

    void AssetWatcher::TrackScene(const std::string& key, std::string name, std::optional<ReloadWatcher::Stamp> stamp,
                                  ReloadWatcher::Clock::time_point now)
    {
        Start(m_scenes, key, Utf8Path(key), std::move(name), AssetKind::Data, stamp, now);
    }

    void AssetWatcher::ForgetScene(const std::string& key)
    {
        m_scenes.erase(key);
    }

    void AssetWatcher::Start(std::map<std::string, WatchedFile>& files, const std::string& key,
                             std::filesystem::path path, std::string name, AssetKind kind,
                             std::optional<ReloadWatcher::Stamp> stamp, ReloadWatcher::Clock::time_point now)
    {
        if (const auto watched = files.find(key); watched != files.end())
        {
            watched->second.watcher.MarkLoaded(stamp);
            watched->second.missing = !stamp.has_value();
            return;
        }
        WatchedFile file{std::move(path), std::move(name), kind, ReloadWatcher(m_settings), !stamp.has_value()};
        file.watcher.MarkLoaded(stamp);
        // A first look now, as though made a part of the interval ago, at the stamp just read rather than the disk: the
        // file's next look is that part sooner than a whole interval, so files loaded together do not all look on the
        // same frame (ADR-0081 §1).
        const auto part = m_settings.interval * (m_watched++ % SpreadParts) / SpreadParts;
        (void)file.watcher.Poll(now - part, [&] { return stamp; }, [] { return true; });
        files.emplace(key, std::move(file));
    }

    bool AssetWatcher::Look(WatchedFile& file, ReloadWatcher::Clock::time_point now, ILogger& logger,
                            std::optional<std::chrono::milliseconds> goneSettles)
    {
        bool looked = false;
        bool found = false;
        const auto lookAtFile = [&] {
            looked = true;
            std::optional<ReloadWatcher::Stamp> stamp = StampOf(file.path);
            found = stamp.has_value();
            return stamp;
        };
        const auto canBeOpened = [&] { return std::ifstream(file.path, std::ios::binary).is_open(); };
        const ReloadWatcher::Watch watch = file.watcher.Poll(now, lookAtFile, canBeOpened);
        if (goneSettles && looked && !found && !file.missing)
        {
            // A deleted sidecar leaves its file the default options, which it reimports with (ADR-0084), once it has
            // stayed gone for the debounce: an editor that saves by deleting and renaming puts it back sooner.
            const ReloadWatcher::Clock::time_point since = file.goneSince.value_or(now);
            file.goneSince = since;
            if (now - since < *goneSettles)
            {
                return false;
            }
            file.goneSince.reset();
            file.missing = true;
            file.watcher.MarkLoaded(std::nullopt);
            return true;
        }
        if (looked && found)
        {
            file.goneSince.reset();
        }
        if (looked && !found && !file.missing)
        {
            // A deleted file keeps what it loaded (ADR-0081 §1); whatever is written there next is a change.
            file.missing = true;
            file.watcher.MarkLoaded(std::nullopt);
            logger.Warn("The file '{}' is gone: what it loaded is kept, and it reloads if the file comes back",
                        file.name);
        }
        else if (looked && found)
        {
            file.missing = false;
        }
        if (watch != ReloadWatcher::Watch::Ready)
        {
            return false;
        }
        // Taken as loaded whether or not the reload succeeds, so a broken file is reported once per change.
        file.watcher.MarkLoaded(StampOf(file.path));
        return true;
    }

    void AssetWatcher::Poll(ReloadWatcher::Clock::time_point now, ILogger& logger,
                            const std::function<void(const std::string& key, AssetKind kind)>& reload,
                            const std::function<void(const std::string& key)>& patch)
    {
        std::vector<std::pair<std::string, AssetKind>> changed;
        for (auto& [key, file] : m_files)
        {
            if (Look(file, now, logger))
            {
                changed.emplace_back(key, file.kind);
            }
        }
        for (auto& [key, file] : m_sidecars)
        {
            // A sidecar's change reimports the file it configures, once though both changed.
            if (Look(file, now, logger, m_settings.debounce) &&
                std::ranges::find(changed, key, &std::pair<std::string, AssetKind>::first) == changed.end())
            {
                changed.emplace_back(key, file.kind);
            }
        }
        std::vector<std::string> changedScenes;
        for (auto& [key, file] : m_scenes)
        {
            if (Look(file, now, logger))
            {
                changedScenes.push_back(key);
            }
        }
        for (const auto& [key, kind] : changed)
        {
            reload(key, kind);
        }
        for (const std::string& key : changedScenes)
        {
            patch(key);
        }
    }
} // namespace Fenrir::Detail
