#include "FenrirCore/FileStamp.hpp"

#include <array>
#include <cstdint>
#include <fstream>
#include <system_error>

namespace Fenrir
{
    namespace
    {
        // FNV-1a over the file's bytes: only ever compared with another hash of the same file, so speed matters more
        // than spread. None when the file cannot be read.
        std::optional<std::uint64_t> HashContents(const std::filesystem::path& file)
        {
            std::ifstream stream(file, std::ios::binary);
            if (!stream.is_open())
            {
                return std::nullopt;
            }
            std::uint64_t hash = 14695981039346656037ULL;
            std::array<char, 64 * 1024> buffer{};
            while (stream)
            {
                stream.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
                const auto count = static_cast<std::size_t>(stream.gcount());
                for (std::size_t index = 0; index < count; ++index)
                {
                    hash ^= static_cast<unsigned char>(buffer[index]);
                    hash *= 1099511628211ULL;
                }
            }
            if (stream.bad())
            {
                return std::nullopt;
            }
            return hash;
        }
    } // namespace

    std::optional<ReloadWatcher::Stamp> StampOf(const std::filesystem::path& file,
                                                const std::optional<ReloadWatcher::Stamp>& loaded)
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
        ReloadWatcher::Stamp stamp{modified, size};
        // A clock set back makes a file look newly written, which only costs a hash.
        const bool recent = std::filesystem::file_time_type::clock::now() - modified < SameTimeWindow;
        const bool loadedUnsure =
            loaded.has_value() && loaded->contents.has_value() && loaded->modified == modified && loaded->size == size;
        if (!recent && !loadedUnsure)
        {
            return stamp;
        }
        stamp.contents = HashContents(file);
        if (!stamp.contents.has_value())
        {
            // Being written, most likely: an unreadable look neither settles the loaded stamp nor counts as a change.
            stamp.contents = loadedUnsure ? loaded->contents : std::nullopt;
            return stamp;
        }
        if (!recent && stamp.contents == loaded->contents)
        {
            // No write can share this time any longer, and none did: time and size are enough from here on.
            stamp.contents.reset();
        }
        return stamp;
    }
} // namespace Fenrir
