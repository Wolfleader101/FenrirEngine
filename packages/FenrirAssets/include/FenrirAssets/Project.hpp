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
     * The project file is the bottom of a stack of layers, each above the one before: the project file, then
     * `<name>.project.<platform>.json5` (`windows`, `linux` or `macos`, whichever the build runs on), then
     * `<name>.project.local.json5`, the developer's own and never committed, then the command line's `--set`s. The
     * caller's code defaults are below them all. Each file is a partial envelope, and the layers merge field by field:
     * a nested struct by its fields, and a list whole, replacing the list below it. The project records which layer set
     * each field (`Provenance`).
     *
     * It owns a private type registry, which `Get<T>` fills from `Describe<T>` and the upgraders a caller registers
     * hang on, so it is move-only. It is a value, not an asset: it has no handle and no hot reload, and a changed file
     * takes a restart.
     */
    class Project
    {
      public:
        /** @brief Where a field's value came from: the layers, bottom first, each above the one before. */
        enum class Layer
        {
            /** @brief No layer set it: it is the caller's code default. */
            Default,
            /** @brief `<name>.project.json5`, the project file. */
            Project,
            /** @brief `<name>.project.<platform>.json5`, the build's platform's file. */
            Platform,
            /** @brief `<name>.project.local.json5`, the developer's own file. */
            Local,
            /** @brief A `--set` of the command line. */
            CommandLine,
        };

        /**
         * @brief Reads the project file at `path`, a `Fenrir::Project` envelope whose `data` holds each settings
         * type's fields by its canonical name, and the layers above it.
         *
         * The platform and local files are found beside `path` by its name, `.json5` taken off: `game.project.json5`
         * has `game.project.windows.json5` and `game.project.local.json5`. A layer file that does not exist is absent,
         * with no diagnostic. A missing or unreadable project file is one error diagnostic, and the project holds
         * nothing, its other layers unread, so every `Get<T>` gives its defaults. A file that reads in part keeps what
         * read, with located diagnostics. Each diagnostic is logged once through `logger`, which must outlive the
         * project: `Get<T>` logs through it too.
         *
         * Then it logs the stack once at `Info`: each layer's file, found or absent, then each field the layers set,
         * with its value and the layer that set it. Every build is a development build until the cooking work's switch
         * (ADR-0085), so every build logs it.
         *
         * @param overrides The command line's `--set`s, the top layer: each `Type.field.path=value`, the canonical type
         *        name, the field's dotted path through nested structs, then the value in JSON5 (`false`, `3`,
         *        `"text"`, `[1, 2]`). A value that does not read as JSON5 and does not open as an object, array or
         *        quoted string is read as a string, so `--set Fenrir::ProjectConfig.name=Demo` needs no quotes. One
         *        that is no `Type.field=value` is an error, and is skipped.
         */
        [[nodiscard]] static Project Load(const std::filesystem::path& path, std::span<const std::string> overrides,
                                          ILogger& logger);

        /**
         * @brief A project with no file and no layer, so every `Get<T>` gives the caller's defaults: what an app with
         * no project file runs on. Nothing is logged; `logger`, which must outlive the project, is for `Get<T>`.
         */
        [[nodiscard]] static Project Empty(ILogger& logger);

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
         * Each layer's entry for `T` is read over the one below, so a field a layer leaves out keeps the value below
         * it, a nested struct merges by its fields, and a list replaces the list below.
         *
         * The first call for `T` registers its description in the project's registry, upgrades each layer's entry to
         * `T`'s version and reads it, logging what it finds; a later call reads the same entries again without
         * logging. A file's entry is at the `version` it spells, or 1, as every envelope's is; a `--set` is at `T`'s
         * own version. Then:
         * - an unknown field warns and is dropped;
         * - a value that cannot be read keeps its default, with a located error;
         * - an entry at an older version with no upgrader is one error, `MissingStep`, naming its layer's file, and
         *   that layer's entry is skipped: the layers below and above it still apply;
         * - a relative `path` a layer file sets resolves against that file's directory, and one a `--set` sets against
         *   the working directory when `Load` ran; an absolute one is kept as it is;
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
         * @brief The entry the layers hold for the type named `typeName`, merged as read, field by field: its fields
         * and any `version` (the highest layer's spelling it), before any upgrade; null when no layer holds one. A type
         * no `Get<T>` asked for is here as the files have it.
         */
        [[nodiscard]] const Serialisation::Value* Entry(std::string_view typeName) const noexcept;

        /**
         * @brief The layer that set the field at `fieldPath` (`"vsync"`, `"grading.lut"`) of the type named
         * `typeName`: the highest whose entry names it, or `Default` when none does. For a nested struct's path, the
         * highest layer that set any field inside it.
         *
         * Before the type's first `Get<T>`, the path is as the files spell it. From then, it is as `T` names its fields
         * now, after the upgraders and a field's former names, from what each layer's entry read as.
         */
        [[nodiscard]] Layer Provenance(std::string_view typeName, std::string_view fieldPath) const;

        /** @brief The project file read, absolute; empty when it could not be read. */
        [[nodiscard]] const std::filesystem::path& File() const noexcept;

        /**
         * @brief Every diagnostic `Load` and each first `Get<T>` gave, located in its file (a `--set`'s in `--set`),
         * each logged once.
         */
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
