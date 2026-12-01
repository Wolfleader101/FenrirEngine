#include "FenrirAssets/Project.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "Envelope.hpp"
#include "FenrirLogger/ILogger.hpp"
#include "FenrirSerialisation/Bridge.hpp"
#include "FenrirSerialisation/ReadTree.hpp"
#include "FenrirSerialisation/Upgrade.hpp"
#include "FenrirSerialisation/Value.hpp"
#include "FenrirTypes/FieldInfo.hpp"
#include "FenrirTypes/FieldVisitor.hpp"
#include "FenrirTypes/Kind.hpp"
#include "FenrirTypes/TypeDescription.hpp"
#include "FenrirTypes/TypeRegistry.hpp"
#include "FenrirTypes/ValueRef.hpp"

namespace Fenrir
{
    namespace
    {
        namespace Ser = Serialisation;

        // A logger that drops everything: a later `Get<T>` reads the entry the first one already reported on.
        class SilentLogger final : public ILogger
        {
          public:
            void AddLogger(std::shared_ptr<ILogger>) override
            {
            }
            void RemoveLogger(std::shared_ptr<ILogger>) override
            {
            }

          protected:
            void LogImpl(std::string_view) override
            {
            }
            void InfoImpl(std::string_view) override
            {
            }
            void WarnImpl(std::string_view) override
            {
            }
            void ErrorImpl(std::string_view) override
            {
            }
            void FatalImpl(std::string_view) override
            {
            }
        };

        // The member of `object` a field named `field` reads from: its own name first, then each former name in the
        // order the field lists them, as `FromTree` claims them. Null when none is there.
        const Ser::Value* MemberFor(const Ser::Object& object, const FieldInfo& field)
        {
            if (const Ser::Value* found = object.Find(field.name))
            {
                return found;
            }
            for (const std::string_view former : field.formerly)
            {
                if (const Ser::Value* found = object.Find(former))
                {
                    return found;
                }
            }
            return nullptr;
        }

        // Resolves each relative `path` the tree at `node` set in the value `value` against `directory`, walking the
        // tree beside the value: a path the tree did not set is the caller's default, and is left alone.
        void ResolvePaths(ValueRef value, const Ser::Value& node, const std::filesystem::path& directory);

        // Resolves the paths of each field of a struct whose tree is `object`. Both must outlive it.
        class PathResolver final : public FieldVisitor
        {
          public:
            PathResolver(const Ser::Object& object, const std::filesystem::path& directory)
                : m_object(object), m_directory(directory)
            {
            }

            void Field(const FieldInfo& field, ValueRef value) override
            {
                if (field.transient)
                {
                    return;
                }
                if (const Ser::Value* node = MemberFor(m_object, field))
                {
                    ResolvePaths(value, *node, m_directory);
                }
            }

          private:
            const Ser::Object& m_object;
            const std::filesystem::path& m_directory;
        };

        void ResolvePaths(ValueRef value, const Ser::Value& node, const std::filesystem::path& directory)
        {
            switch (value.GetKind())
            {
            case Kind::Path: {
                if (node.Kind() != Ser::ValueKind::String)
                {
                    return;
                }
                const std::filesystem::path path(value.Text());
                if (!path.empty() && path.is_relative())
                {
                    value.SetText((directory / path).lexically_normal().generic_string());
                }
                return;
            }
            case Kind::Struct: {
                const TypeDescription* type = value.Description();
                // A tagged union's live alternative is its tree's to say; no settings type holds one.
                if (node.Kind() != Ser::ValueKind::Object || type == nullptr || !type->alternatives.empty())
                {
                    return;
                }
                PathResolver resolver(node.AsObject(), directory);
                value.Visit(resolver);
                return;
            }
            case Kind::Array:
            case Kind::List: {
                if (node.Kind() != Ser::ValueKind::Array)
                {
                    return;
                }
                const std::vector<Ser::Element>& elements = node.AsArray().elements;
                const std::size_t count = std::min(value.Size(), elements.size());
                for (std::size_t i = 0; i < count; ++i)
                {
                    ResolvePaths(value.Element(i), elements[i].value, directory);
                }
                return;
            }
            case Kind::Optional:
                if (node.Kind() != Ser::ValueKind::Null && value.HasValue())
                {
                    ResolvePaths(value.Value(), node, directory);
                }
                return;
            default:
                return;
            }
        }
    } // namespace

    struct Project::State
    {
        // What a type's entry came to on its first `Get<T>`: its tree at the type's version, or none when the type
        // keeps its defaults (no entry, or an upgrade that stopped short).
        struct Settled
        {
            std::optional<Ser::Value> tree;
        };

        // The registry reports what it refuses through the project's logger, as an error of the project's.
        explicit State(ILogger& logger)
            : logger(&logger), registry([this](std::string_view message) {
                  Detail::Record(Ser::Diagnostic{.severity = Ser::DiagnosticSeverity::Error,
                                                 .path = path,
                                                 .message = std::string(message)},
                                 *this->logger, diagnostics);
              })
        {
        }
        State(const State&) = delete;
        State& operator=(const State&) = delete;

        ILogger* logger;
        // The project file, absolute, and the name its diagnostics give it; both empty when it could not be read.
        std::filesystem::path file;
        std::string path;
        // The settings types' entries by type name, as the file has them.
        Ser::Object data;
        TypeRegistry registry;
        std::map<std::string, Settled, std::less<>> settled;
        std::vector<Ser::Diagnostic> diagnostics;

        // Logs a diagnostic of the project's own once and keeps it.
        void Report(Ser::DiagnosticSeverity severity, const Ser::Value* node, const Ser::Value& fallback,
                    std::string message)
        {
            Detail::Record(Detail::LocatedAt(severity, path, node, fallback, std::move(message)), *logger, diagnostics);
        }

        // The type registered as `type`, registering it first when it is new to the project; false when the registry
        // refused it, which it reported.
        bool Register(const TypeDescription& type)
        {
            return registry.Find(type.name) != nullptr || registry.Register(type);
        }

        // The entry of `type` in the file, under its canonical name or a former one; null when there is none.
        const Ser::Value* EntryOf(const TypeDescription& type) const
        {
            if (const Ser::Value* found = data.Find(type.name))
            {
                return found;
            }
            for (const std::string_view former : type.formerly)
            {
                if (const Ser::Value* found = data.Find(former))
                {
                    return found;
                }
            }
            return nullptr;
        }

        // Upgrades `type`'s entry to its version, once: what every `Get<T>` of the type then reads.
        Settled Settle(const TypeDescription& type)
        {
            const Ser::Value* entry = EntryOf(type);
            if (entry == nullptr)
            {
                return {};
            }
            Ser::Value tree = *entry;
            const Detail::EntryVersion version = Detail::TakeVersion(tree);
            if (!version.readable)
            {
                const Ser::Value* written = tree.AsObject().Find("version");
                Report(Ser::DiagnosticSeverity::Error, written, tree,
                       std::format("`{}`: expected `version`, a whole number from 1, found {}; the entry is read as "
                                   "version 1",
                                   type.name, Detail::Found(written)));
                std::erase_if(tree.AsObject().members,
                              [](const Ser::Member& member) { return member.key == "version"; });
            }
            Ser::UpgradeResult upgraded = Ser::Upgrade(registry, type.name, version.version, tree, path, *logger);
            Detail::Append(diagnostics, std::move(upgraded.diagnostics));
            if (upgraded.status == Ser::UpgradeStatus::MissingStep)
            {
                return {};
            }
            return {std::move(tree)};
        }
    };

    Project::Project(std::unique_ptr<State> state) : m_state(std::move(state))
    {
    }

    Project::~Project() = default;
    Project::Project(Project&&) noexcept = default;
    Project& Project::operator=(Project&&) noexcept = default;

    Project Project::Load(const std::filesystem::path& path, std::span<const std::string> overrides, ILogger& logger)
    {
        // The layers above the project file, the command line's among them, are the five layers' work.
        static_cast<void>(overrides);

        auto state = std::make_unique<State>(logger);
        std::error_code error;
        std::filesystem::path file = std::filesystem::absolute(path, error);
        if (error)
        {
            file = path;
        }
        const std::string name = file.generic_string();

        std::ifstream stream(file, std::ios::binary);
        if (!stream || std::filesystem::is_directory(file, error))
        {
            Detail::Record(Ser::Diagnostic{.severity = Ser::DiagnosticSeverity::Error,
                                           .path = name,
                                           .message = "the project file could not be read; every setting keeps its "
                                                      "default"},
                           logger, state->diagnostics);
            return Project(std::move(state));
        }
        const std::string text{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
        state->file = std::move(file);
        state->path = name;

        Ser::ReadTreeResult read = Ser::ReadTree(std::as_bytes(std::span(text)), name, logger);
        Detail::Append(state->diagnostics, std::move(read.diagnostics));
        if (!read.tree)
        {
            return Project(std::move(state));
        }
        Ser::Value& root = *read.tree;
        Ser::Value* data = nullptr;
        if (std::optional<Detail::EnvelopeProblem> problem = Detail::CheckProjectEnvelope(root, data))
        {
            state->Report(Ser::DiagnosticSeverity::Error, problem->node, root,
                          std::format("{}; the project file sets nothing", problem->message));
            return Project(std::move(state));
        }
        if (const Ser::Value* sub = root.AsObject().Find("sub"))
        {
            state->Report(Ser::DiagnosticSeverity::Warning, sub, root,
                          "a project envelope has no `sub`; it is ignored");
        }
        if (data == nullptr)
        {
            return Project(std::move(state));
        }
        for (Ser::Member& member : data->AsObject().members)
        {
            if (member.value.Kind() != Ser::ValueKind::Object)
            {
                state->Report(Ser::DiagnosticSeverity::Error, &member.value, *data,
                              std::format("`{}`: expected an object of the type's fields, found {}; it is skipped",
                                          member.key, Detail::Found(&member.value)));
                continue;
            }
            state->data.members.push_back(std::move(member));
        }
        return Project(std::move(state));
    }

    void Project::Fill(const TypeDescription& type, void* value)
    {
        State& state = *m_state;
        if (!state.Register(type))
        {
            return;
        }
        auto settled = state.settled.find(type.name);
        const bool first = settled == state.settled.end();
        if (first)
        {
            settled = state.settled.emplace(std::string(type.name), state.Settle(type)).first;
        }
        if (!settled->second.tree)
        {
            return;
        }
        const Ser::Value& tree = *settled->second.tree;
        SilentLogger silent;
        Ser::BridgeResult read =
            Ser::FromTree(tree, type, state.registry, {}, value, state.path, first ? *state.logger : silent);
        if (first)
        {
            Detail::Append(state.diagnostics, std::move(read.diagnostics));
        }
        if (tree.Kind() == Ser::ValueKind::Object)
        {
            const std::filesystem::path directory = state.file.parent_path();
            PathResolver resolver(tree.AsObject(), directory);
            type.Visit(value, resolver);
        }
    }

    bool Project::AddUpgrader(const TypeDescription& type, std::uint32_t fromVersion, Serialisation::Upgrader upgrader)
    {
        State& state = *m_state;
        return state.Register(type) &&
               Ser::RegisterUpgrader(state.registry, type.name, fromVersion, std::move(upgrader), *state.logger);
    }

    void Project::SettleAssetRoot(std::filesystem::path& root) const
    {
        if (root.empty() && !m_state->file.empty())
        {
            root = m_state->file.parent_path() / "assets";
        }
    }

    const Serialisation::Value* Project::Entry(std::string_view typeName) const noexcept
    {
        return m_state->data.Find(typeName);
    }

    const std::filesystem::path& Project::File() const noexcept
    {
        return m_state->file;
    }

    const std::vector<Serialisation::Diagnostic>& Project::Diagnostics() const noexcept
    {
        return m_state->diagnostics;
    }
} // namespace Fenrir
