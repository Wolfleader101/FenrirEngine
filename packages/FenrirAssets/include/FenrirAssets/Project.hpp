#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "FenrirSerialisation/Diagnostic.hpp"
#include "FenrirSerialisation/Upgrade.hpp"
#include "FenrirSerialisation/Value.hpp"
#include "FenrirTypes/Describe.hpp"
#include "FenrirTypes/Kind.hpp"

namespace Fenrir
{
    class ILogger;
    struct AssetsConfig;
    struct TypeDescription;

    /**
     * @brief The project's own settings (ADR-0084): the one settings type a project file holds that is no package's
     * Install config. The engine reads neither field; the game does.
     *
     * @version 1
     */
    struct ProjectConfig
    {
        /** @brief The project's name. */
        std::string name;

        /** @brief The scene the game starts in, as an asset path the game hands to `LoadScene`. */
        std::string firstScene;
    };

    /**
     * @brief A game's settings read from its project file, `<name>.project.json5`, before any Install and with no App
     * (ADR-0084): each package's config by its canonical type name, filled over the caller's code defaults.
     *
     * It owns a private type registry, which `Get<T>` fills from `Describe<T>` and the upgraders a caller registers
     * hang on, so it is move-only. It is a value, not an asset: it has no handle and no hot reload, and a changed file
     * takes a restart.
     */
    class Project
    {
      public:
        /**
         * @brief Reads the project file at `path`, a `Fenrir::Project` envelope whose `data` holds each settings
         * type's fields by its canonical name.
         *
         * A missing or unreadable file is one error diagnostic, and the project holds nothing, so every `Get<T>` gives
         * its defaults. A file that reads in part keeps what read, with located diagnostics. Each diagnostic is logged
         * once through `logger`, which must outlive the project: `Get<T>` logs through it too.
         *
         * @param overrides The command line's `--set Type.field=value` strings, the layer above every file. Not
         *        applied yet: the layers above the project file come with the platform and local files.
         */
        [[nodiscard]] static Project Load(const std::filesystem::path& path, std::span<const std::string> overrides,
                                          ILogger& logger);

        /** @brief A moved-from project holds nothing, and may only be assigned to or destroyed. */
        ~Project();
        Project(const Project&) = delete;
        Project& operator=(const Project&) = delete;
        Project(Project&&) noexcept;
        Project& operator=(Project&&) noexcept;

        /**
         * @brief `T` filled from the project over `defaults`, the caller's code defaults: the fields the project sets
         * replace theirs, and every other field keeps its default.
         *
         * The first call for `T` registers its description in the project's registry, upgrades its entry to `T`'s
         * version and reads it, logging what it finds; a later call reads the same entry again without logging. Then:
         * - an unknown field warns and is dropped;
         * - a value that cannot be read keeps its default, with a located error;
         * - an entry at an older version with no upgrader is one error, `MissingStep`, and `T` keeps every default;
         * - a relative `path` the project sets resolves against the project file's directory, and an absolute one is
         *   kept as it is;
         * - for `AssetsConfig`, a `root` still empty is `assets/` beside the project file, when there is one.
         *
         * A type the project file holds that no `Get<T>` asks for is kept as it is, with no diagnostic, so one project
         * file serves apps that install different packages.
         */
        template <Described T>
            requires(Describe<T>::role == Role::Settings)
        [[nodiscard]] T Get(T defaults = T{})
        {
            Fill(Describe<T>::Description(), &defaults);
            if constexpr (std::is_same_v<T, AssetsConfig>)
            {
                SettleAssetRoot(defaults.root);
            }
            return defaults;
        }

        /**
         * @brief Adds `upgrader` as `T`'s step from `fromVersion` to the next, in the project's registry: registered
         * before the first `Get<T>`, it runs on `T`'s entry when that is older than `T`.
         *
         * Refused with one error, as `Serialisation::RegisterUpgrader` refuses, for a `fromVersion` of 0 or at or above
         * `T`'s version, or a second upgrader from the same version. The error is logged through the project's logger
         * but kept out of `Diagnostics()`, since it is the caller's code at fault, not the project file.
         *
         * @return Whether it was added.
         */
        template <Described T>
            requires(Describe<T>::role == Role::Settings)
        bool RegisterUpgrader(std::uint32_t fromVersion, Serialisation::Upgrader upgrader)
        {
            return AddUpgrader(Describe<T>::Description(), fromVersion, std::move(upgrader));
        }

        /**
         * @brief The entry the project file holds for the type named `typeName`, its fields and any `version`, as read;
         * null when it holds none. A type no `Get<T>` asked for is here as the file has it.
         */
        [[nodiscard]] const Serialisation::Value* Entry(std::string_view typeName) const noexcept;

        /** @brief The project file read, absolute; empty when it could not be read. */
        [[nodiscard]] const std::filesystem::path& File() const noexcept;

        /** @brief Every diagnostic `Load` and each first `Get<T>` gave, located in its file, each logged once. */
        [[nodiscard]] const std::vector<Serialisation::Diagnostic>& Diagnostics() const noexcept;

      private:
        struct State;

        explicit Project(std::unique_ptr<State> state);

        // Fills `value`, an instance of `type` holding the caller's defaults, from the type's entry.
        void Fill(const TypeDescription& type, void* value);
        bool AddUpgrader(const TypeDescription& type, std::uint32_t fromVersion, Serialisation::Upgrader upgrader);
        // `assets/` beside the project file when `root` is empty and there is a project file.
        void SettleAssetRoot(std::filesystem::path& root) const;

        std::unique_ptr<State> m_state;
    };
} // namespace Fenrir
