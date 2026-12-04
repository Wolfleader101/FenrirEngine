#pragma once

#include <chrono>
#include <filesystem>
#include <optional>

#include "FenrirCore/ReloadWatcher.hpp"

namespace Fenrir
{
    /**
     * @brief How long after a file's modification time another write may still be given that same time. Two writes of
     * one size inside a tick of the file system's clock share a time and a size, so a stamp taken this soon after the
     * file was written also carries a hash of its contents. Generous: NTFS and ext4 tick in milliseconds, FAT in two
     * seconds.
     */
    inline constexpr std::chrono::seconds SameTimeWindow{3};

    /**
     * @brief What the file looks like now, for a ReloadWatcher: its modification time and size, and a hash of its
     * contents when those two alone may not tell a later write from this one. None when the file cannot be looked at.
     *
     * The contents are hashed when the file was written less than SameTimeWindow ago, and when `loaded` carries a hash
     * and the file still has its time and size: a write may have landed in that tick after `loaded` was taken. Once
     * such a look finds the loaded contents outside the window, the stamp it returns carries no hash, and the watcher
     * keeps that one, so a file that is done changing is only stat-ed. A file that cannot be read for the hash keeps
     * `loaded`'s hash, to be looked at again.
     *
     * @param file the file on disk
     * @param loaded the stamp of what is loaded from the file, which the watcher passes to its look; none for a stamp
     * taken when loading
     */
    [[nodiscard]] std::optional<ReloadWatcher::Stamp> StampOf(const std::filesystem::path& file,
                                                              const std::optional<ReloadWatcher::Stamp>& loaded = {});
} // namespace Fenrir
