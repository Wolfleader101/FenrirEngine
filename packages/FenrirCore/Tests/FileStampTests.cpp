// Stamps of a real file, as the hot-reload watches take them. Two writes of one size can share a modification time on a
// fast disk; each test sets the time by hand, so the disk's speed does not decide the outcome.
#include <catch2/catch_test_macros.hpp>

#include "FenrirCore/FileStamp.hpp"
#include "FenrirCore/ReloadWatcher.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <string>
#include <string_view>

namespace
{
    using Fenrir::ReloadWatcher;
    using Stamp = ReloadWatcher::Stamp;
    using Watch = ReloadWatcher::Watch;
    using namespace std::chrono_literals;

    // A file in a folder of its own under the temporary directory, removed with the folder at the end of the test.
    struct TempFile
    {
        std::filesystem::path folder =
            std::filesystem::temp_directory_path() / ("FenrirCoreTests-" + std::to_string(std::random_device{}()));
        std::filesystem::path path = folder / "watched.txt";

        TempFile()
        {
            std::filesystem::create_directories(folder);
        }
        ~TempFile()
        {
            std::error_code ignored;
            std::filesystem::remove_all(folder, ignored);
        }
        TempFile(const TempFile&) = delete;
        TempFile& operator=(const TempFile&) = delete;
        TempFile(TempFile&&) = delete;
        TempFile& operator=(TempFile&&) = delete;

        void Write(std::string_view text) const
        {
            std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
        }

        // Writes the text and gives the file the modification time it had: a rewrite inside one tick of the clock.
        void RewriteInSameTick(std::string_view text) const
        {
            const auto modified = std::filesystem::last_write_time(path);
            Write(text);
            std::filesystem::last_write_time(path, modified);
        }

        void SetWrittenAgo(std::chrono::seconds age) const
        {
            std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now() - age);
        }
    };

    ReloadWatcher::Clock::time_point At(int milliseconds)
    {
        return ReloadWatcher::Clock::time_point{} + std::chrono::milliseconds(milliseconds);
    }

    // Polls as the engine's watches do: the look stamps the file on disk, given what is loaded.
    Watch Poll(ReloadWatcher& watcher, const TempFile& file, int milliseconds)
    {
        return watcher.Poll(
            At(milliseconds), [&](const std::optional<Stamp>& loaded) { return Fenrir::StampOf(file.path, loaded); },
            [] { return true; });
    }

    // The defaults the engine uses: look every 250 ms, and a change must stay the same for 400 ms.
    ReloadWatcher Watcher()
    {
        return ReloadWatcher({.hotReload = true, .interval = 250ms, .debounce = 400ms});
    }
} // namespace

TEST_CASE("two same-size rewrites inside one modification time are both seen", "[file-stamp]")
{
    TempFile file;
    file.Write("3");
    auto watcher = Watcher();
    watcher.MarkLoaded(Fenrir::StampOf(file.path));

    file.RewriteInSameTick("4");
    INFO("the first rewrite has the loaded file's time and size, and should still be a change");
    REQUIRE(Poll(watcher, file, 1000) == Watch::Settling);
    INFO("unchanged for the debounce, the first rewrite should be ready");
    REQUIRE(Poll(watcher, file, 1400) == Watch::Ready);
    watcher.MarkLoaded(Fenrir::StampOf(file.path));

    file.RewriteInSameTick("5");
    INFO("the second rewrite, back to back with the first, should be a change too");
    REQUIRE(Poll(watcher, file, 1650) == Watch::Settling);
    INFO("unchanged for the debounce, the second rewrite should be ready");
    REQUIRE(Poll(watcher, file, 2050) == Watch::Ready);
}

TEST_CASE("a file written long ago is stamped by its time and size alone", "[file-stamp]")
{
    TempFile file;
    file.Write("old");
    file.SetWrittenAgo(1h);

    const std::optional<Stamp> stamp = Fenrir::StampOf(file.path);
    INFO("a file that can be looked at should have a stamp");
    REQUIRE(stamp.has_value());
    INFO("no later write can share an hour-old time, so the contents should not be read");
    REQUIRE_FALSE(stamp->contents.has_value());
}

TEST_CASE("a file stamped just after it was written is stamped with its contents", "[file-stamp]")
{
    TempFile file;
    file.Write("new");

    const std::optional<Stamp> stamp = Fenrir::StampOf(file.path);
    INFO("a file that can be looked at should have a stamp");
    REQUIRE(stamp.has_value());
    INFO("a write in the same tick could follow, so the contents should be hashed");
    REQUIRE(stamp->contents.has_value());
}

TEST_CASE("a same-size rewrite in the loaded stamp's tick is seen however late the look", "[file-stamp]")
{
    TempFile file;
    file.Write("4");
    std::optional<Stamp> loaded = Fenrir::StampOf(file.path);
    REQUIRE(loaded->contents.has_value());

    // The file was loaded just after a write and rewritten in that tick; the watch looks only once the tick is long
    // past (a frame held up by a debugger, say).
    file.Write("5");
    file.SetWrittenAgo(1h);
    loaded->modified = std::filesystem::last_write_time(file.path);
    auto watcher = Watcher();
    watcher.MarkLoaded(loaded);

    INFO("the loaded stamp carries a hash, so the late look should read the contents and see the rewrite");
    REQUIRE(Poll(watcher, file, 1000) == Watch::Settling);
}

TEST_CASE("a late look that finds the loaded contents ends the reading of them", "[file-stamp]")
{
    TempFile file;
    file.Write("4");
    std::optional<Stamp> loaded = Fenrir::StampOf(file.path);
    REQUIRE(loaded->contents.has_value());
    file.SetWrittenAgo(1h);
    loaded->modified = std::filesystem::last_write_time(file.path);
    auto watcher = Watcher();
    watcher.MarkLoaded(loaded);

    std::optional<Stamp> lastLoaded;
    const auto look = [&](int milliseconds) {
        return watcher.Poll(
            At(milliseconds),
            [&](const std::optional<Stamp>& given) {
                lastLoaded = given;
                return Fenrir::StampOf(file.path, given);
            },
            [] { return true; });
    };
    INFO("the file still holds what was loaded, so it is no change");
    REQUIRE(look(1000) == Watch::Idle);
    REQUIRE(look(1250) == Watch::Idle);
    INFO("after a look that confirmed the contents, the watcher's loaded stamp should no longer carry a hash");
    REQUIRE(lastLoaded.has_value());
    REQUIRE_FALSE(lastLoaded->contents.has_value());
}
