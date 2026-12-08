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
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "AssetStoreState.hpp"
#include "Envelope.hpp"
#include "FenrirLogger/ILogger.hpp"
#include "FenrirSerialisation/Bridge.hpp"
#include "FenrirSerialisation/ReadTree.hpp"
#include "FenrirSerialisation/Text.hpp"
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
        using Layer = Project::Layer;

        // The layer each field of one type was set by, by its dotted path: only the fields a layer set, each at the
        // highest layer that did. A nested struct's fields are each its own path; a list is one.
        using FieldLayers = std::map<std::string, Layer, std::less<>>;

        // The platform file's suffix: the platform the build runs on.
#if defined(_WIN32)
        constexpr std::string_view Platform = "windows";
#elif defined(__APPLE__)
        constexpr std::string_view Platform = "macos";
#else
        constexpr std::string_view Platform = "linux";
#endif

        // The name diagnostics give a `--set`, which has no file.
        constexpr std::string_view CommandLineName = "--set";

        // How the start-up log names a layer.
        std::string_view LayerName(Layer layer)
        {
            switch (layer)
            {
            case Layer::Project:
                return "project";
            case Layer::Platform:
                return "platform";
            case Layer::Local:
                return "local";
            case Layer::CommandLine:
                return "command line";
            case Layer::Default:
                break;
            }
            return "default";
        }

        // `parent` and `name` joined as a field path, `parent.name`; `name` alone when `parent` is empty.
        std::string FieldPath(std::string_view parent, std::string_view name)
        {
            return parent.empty() ? std::string(name) : std::format("{}.{}", parent, name);
        }

        // The first field of `layers` inside the struct at `path`, and the end of them: those whose path starts
        // `path.`.
        std::pair<FieldLayers::const_iterator, FieldLayers::const_iterator> Inside(const FieldLayers& layers,
                                                                                   std::string_view path)
        {
            const std::string inside = std::format("{}.", path);
            const auto first = layers.lower_bound(inside);
            auto last = first;
            while (last != layers.end() && last->first.starts_with(inside))
            {
                ++last;
            }
            return {first, last};
        }

        // Forgets every field at `path` or inside it: a layer setting `path` whole replaced what lower layers set
        // there.
        void ForgetInside(FieldLayers& layers, const std::string& path)
        {
            layers.erase(path);
            const auto [first, last] = Inside(layers, path);
            layers.erase(first, last);
        }

        // Records `layer` as the setter of the field at `path`, whole: what lower layers set inside it is replaced.
        void SetWhole(FieldLayers& layers, const std::string& path, Layer layer)
        {
            ForgetInside(layers, path);
            layers[path] = layer;
        }

        // The object at `key` in `object`, added empty when there is none and made empty when it is no object.
        Ser::Object& ObjectAt(Ser::Object& object, const std::string& key)
        {
            Ser::Value* found = object.Find(key);
            if (found == nullptr)
            {
                return object.Add(key, Ser::Object{}).value.AsObject();
            }
            if (found->Kind() != Ser::ValueKind::Object)
            {
                *found = Ser::Object{};
            }
            return found->AsObject();
        }

        // Records `layer` as the setter of `path`, a field holding `node`: each of its fields when `node` is an object,
        // since an object is a nested struct's, which merges by field.
        void RecordSet(FieldLayers& layers, const std::string& path, const Ser::Value& node, Layer layer)
        {
            if (node.Kind() != Ser::ValueKind::Object)
            {
                SetWhole(layers, path, layer);
                return;
            }
            for (const Ser::Member& member : node.AsObject().members)
            {
                RecordSet(layers, FieldPath(path, member.key), member.value, layer);
            }
        }

        // Merges `above`, a layer's entry or an object inside it, over `below`, field by field as the files spell them:
        // an object over an object merges, and anything else replaces what is below. Records each field `above` set in
        // `layers`, under `prefix`; an entry's own `version` is merged but is no field.
        void MergeAsWritten(Ser::Object& below, const Ser::Object& above, Layer layer, std::string_view prefix,
                            FieldLayers& layers)
        {
            for (const Ser::Member& member : above.members)
            {
                const std::string path = FieldPath(prefix, member.key);
                Ser::Value* existing = below.Find(member.key);
                if (existing != nullptr && existing->Kind() == Ser::ValueKind::Object &&
                    member.value.Kind() == Ser::ValueKind::Object)
                {
                    MergeAsWritten(existing->AsObject(), member.value.AsObject(), layer, path, layers);
                    continue;
                }
                if (existing != nullptr)
                {
                    *existing = member.value;
                }
                else
                {
                    below.Add(member.key, member.value);
                }
                if (!(prefix.empty() && member.key == "version"))
                {
                    RecordSet(layers, path, member.value, layer);
                }
            }
        }

        // `node` as the start-up log shows it: its JSON5 on one line, each scalar as WriteText writes it and each key
        // quoted.
        std::string OneLine(const Ser::Value& node)
        {
            if (node.Kind() == Ser::ValueKind::Object || node.Kind() == Ser::ValueKind::Array)
            {
                const bool object = node.Kind() == Ser::ValueKind::Object;
                std::string line(1, object ? '{' : '[');
                const auto add = [&line](std::string text) {
                    if (line.size() > 1)
                    {
                        line += ", ";
                    }
                    line += text;
                };
                if (object)
                {
                    for (const Ser::Member& member : node.AsObject().members)
                    {
                        add(std::format("{}: {}", OneLine(Ser::Value(member.key)), OneLine(member.value)));
                    }
                }
                else
                {
                    for (const Ser::Element& element : node.AsArray().elements)
                    {
                        add(OneLine(element.value));
                    }
                }
                line.push_back(object ? '}' : ']');
                return line;
            }
            std::string text = Ser::WriteText(node);
            while (!text.empty() && text.back() == '\n')
            {
                text.pop_back();
            }
            return text;
        }

        // Appends a line to `log` for each field set under `node` at `path`, the merged tree's, with its value and the
        // layer `layers` says set it.
        void LogFields(std::string& log, std::string_view type, const std::string& path, const Ser::Value& node,
                       const FieldLayers& layers)
        {
            if (node.Kind() == Ser::ValueKind::Object)
            {
                for (const Ser::Member& member : node.AsObject().members)
                {
                    LogFields(log, type, FieldPath(path, member.key), member.value, layers);
                }
                return;
            }
            const auto set = layers.find(path);
            log += std::format("\n  {}.{} = {} ({})", type, path, OneLine(node),
                               LayerName(set == layers.end() ? Layer::Default : set->second));
        }

        // The member of `object` under `name`, or else under each of its `formerly` names in order; null when none is
        // there. A field's member, as `FromTree` claims it when no other field of the type has that name now, and a
        // type's entry in a layer's `data`.
        const Ser::Value* FindNamed(const Ser::Object& object, std::string_view name,
                                    std::span<const std::string_view> formerly)
        {
            if (const Ser::Value* found = object.Find(name))
            {
                return found;
            }
            for (const std::string_view former : formerly)
            {
                if (const Ser::Value* found = object.Find(former))
                {
                    return found;
                }
            }
            return nullptr;
        }

        // Whether `value` is a struct whose tree merges by field: a plain struct, not a tagged union.
        bool MergesByField(ValueRef value)
        {
            if (value.GetKind() != Kind::Struct)
            {
                return false;
            }
            const TypeDescription* type = value.Description();
            return type != nullptr && type->alternatives.empty();
        }

        // Records the layer that set each field of a struct whose layer's tree is `object`, as the struct names its
        // fields now: a nested struct field by field, and anything else whole. Both must outlive it.
        class ProvenanceRecorder final : public FieldVisitor
        {
          public:
            ProvenanceRecorder(const Ser::Object& object, Layer layer, std::string prefix, FieldLayers& layers)
                : m_object(object), m_layer(layer), m_prefix(std::move(prefix)), m_layers(layers)
            {
            }

            void Field(const FieldInfo& field, ValueRef value) override
            {
                if (field.transient)
                {
                    return;
                }
                const Ser::Value* node = FindNamed(m_object, field.name, field.formerly);
                if (node == nullptr)
                {
                    return;
                }
                std::string path = FieldPath(m_prefix, field.name);
                if (MergesByField(value) && node->Kind() == Ser::ValueKind::Object)
                {
                    ProvenanceRecorder inner(node->AsObject(), m_layer, std::move(path), m_layers);
                    value.Visit(inner);
                    return;
                }
                SetWhole(m_layers, path, m_layer);
            }

          private:
            const Ser::Object& m_object;
            Layer m_layer;
            std::string m_prefix;
            FieldLayers& m_layers;
        };

        // Resolves each relative `path` the tree at `node` set in the value `value` against `directory`, walking the
        // tree beside the value: a path the tree did not set is the caller's default or a lower layer's, and is left
        // alone.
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
                if (const Ser::Value* node = FindNamed(m_object, field.name, field.formerly))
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
                const std::filesystem::path path = Detail::Utf8Path(value.Text());
                if (!path.empty() && path.is_relative())
                {
                    value.SetText(Detail::Utf8Text((directory / path).lexically_normal()));
                }
                return;
            }
            case Kind::Struct: {
                // A tagged union's live alternative is its tree's to say; no settings type holds one.
                if (node.Kind() != Ser::ValueKind::Object || !MergesByField(value))
                {
                    return;
                }
                PathResolver resolver(node.AsObject(), directory);
                value.Visit(resolver);
                return;
            }
            case Kind::Array:
            case Kind::List: {
                // FromTree refuses a fixed array of the wrong length whole, so it still holds the value below.
                if (node.Kind() != Ser::ValueKind::Array ||
                    (value.GetKind() == Kind::Array && node.AsArray().elements.size() != value.Size()))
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

        // What a `--set` gives, `Type.field.path=value`: the type, the field's path and the value; or why it gives
        // none.
        struct CommandLineSet
        {
            std::string type;
            std::vector<std::string> fields;
            Ser::Value value;
        };

        // Whether `text`, a `--set`'s value that did not read as JSON5, is a bare word, read as a string: anything not
        // opening as an object, an array or a quoted string, which are JSON5 gone wrong.
        bool IsBareWord(std::string_view text)
        {
            const std::size_t first = text.find_first_not_of(" \t");
            return first == std::string_view::npos ||
                   std::string_view("{[\"'").find(text[first]) == std::string_view::npos;
        }
    } // namespace

    struct Project::State
    {
        // One file of the stack, or the command line, and what it holds.
        struct LayerData
        {
            Layer layer = Layer::Project;
            // The file, absolute; empty for the command line.
            std::filesystem::path file;
            // The name its diagnostics give it.
            std::string path;
            // The directory a relative path it sets resolves against.
            std::filesystem::path directory;
            // Whether it was there and read; a file that was not sets nothing.
            bool found = false;
            // For the command line: how many `--set`s it was given.
            std::size_t overrides = 0;
            // The settings types' entries by type name, as the layer has them: each an object.
            Ser::Object data;
        };

        // What a type's entries came to on its first `Get<T>`: each layer's tree at the type's version, bottom first,
        // by its index in `layers`; a layer with no entry, or whose upgrade stopped short, has none.
        struct Settled
        {
            std::vector<std::pair<std::size_t, Ser::Value>> trees;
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
        // The stack, bottom first: the project file, the platform and local files, and the command line.
        std::vector<LayerData> layers;
        // Every layer's entries merged as read, by type name.
        Ser::Object merged;
        // Each type's fields by the layer that set them: as the files spell them until the type's first `Get<T>`, and
        // as the type names them from then.
        std::map<std::string, FieldLayers, std::less<>> provenance;
        TypeRegistry registry;
        std::map<std::string, Settled, std::less<>> settled;
        // The types the registry refused, each reported once.
        std::set<std::string, std::less<>> refused;
        std::vector<Ser::Diagnostic> diagnostics;

        // Logs a diagnostic of the file `name` once and keeps it.
        void Report(Ser::DiagnosticSeverity severity, std::string_view name, const Ser::Value* node,
                    const Ser::Value& fallback, std::string message)
        {
            Detail::Record(Detail::LocatedAt(severity, name, node, fallback, std::move(message)), *logger, diagnostics);
        }

        // Logs an error of `name` with no place in it once, and keeps it.
        void Fail(std::string_view name, std::string message)
        {
            Detail::Record(Ser::Diagnostic{.severity = Ser::DiagnosticSeverity::Error,
                                           .path = std::string(name),
                                           .message = std::move(message)},
                           *logger, diagnostics);
        }

        // What reading a layer file came to.
        enum class FileRead
        {
            // It could not be opened; nothing is reported, so the caller says what that means.
            Unopened,
            // It opened but is no tree or no project envelope: one located error is reported, and it sets nothing.
            Unreadable,
            // It read, perhaps in part, with a located diagnostic for each part that did not.
            Read,
        };

        // Reads the envelope in `layer.file` into `layer.data`.
        FileRead ReadFile(LayerData& layer)
        {
            std::error_code error;
            std::ifstream stream(layer.file, std::ios::binary);
            if (!stream || std::filesystem::is_directory(layer.file, error))
            {
                return FileRead::Unopened;
            }
            const std::string text{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
            layer.found = true;

            Ser::ReadTreeResult read = Ser::ReadTree(std::as_bytes(std::span(text)), layer.path, *logger);
            Detail::Append(diagnostics, std::move(read.diagnostics));
            if (!read.tree)
            {
                return FileRead::Unreadable;
            }
            Ser::Value& root = *read.tree;
            Ser::Value* data = nullptr;
            if (std::optional<Detail::EnvelopeProblem> problem = Detail::CheckProjectEnvelope(root, data))
            {
                Report(Ser::DiagnosticSeverity::Error, layer.path, problem->node, root,
                       std::format("{}; the file sets nothing", problem->message));
                return FileRead::Unreadable;
            }
            if (const Ser::Value* sub = root.AsObject().Find("sub"))
            {
                Report(Ser::DiagnosticSeverity::Warning, layer.path, sub, root,
                       "a project envelope has no `sub`; it is ignored");
            }
            if (data == nullptr)
            {
                return FileRead::Read;
            }
            for (Ser::Member& member : data->AsObject().members)
            {
                if (member.value.Kind() != Ser::ValueKind::Object)
                {
                    Report(Ser::DiagnosticSeverity::Error, layer.path, &member.value, *data,
                           std::format("`{}`: expected an object of the type's fields, found {}; it is skipped",
                                       member.key, Detail::Found(&member.value)));
                    continue;
                }
                layer.data.members.push_back(std::move(member));
            }
            return FileRead::Read;
        }

        // The layer of the file `file` above the ones before, not yet read.
        LayerData& AddFileLayer(Layer layer, std::filesystem::path file)
        {
            LayerData& added = layers.emplace_back();
            added.layer = layer;
            added.path = Detail::Utf8Text(file);
            added.directory = file.parent_path();
            added.file = std::move(file);
            return added;
        }

        // The layer file `file` above the ones before, when it exists: one that does not is absent, with no diagnostic.
        void AddOptionalFile(Layer layer, std::filesystem::path file)
        {
            LayerData& added = AddFileLayer(layer, std::move(file));
            std::error_code error;
            if (std::filesystem::exists(added.file, error) && ReadFile(added) == FileRead::Unopened)
            {
                Fail(added.path, "the file could not be read; it sets nothing");
            }
        }

        // One `--set`, `Type.field.path=value`, read; none when it is no such thing, with one error.
        std::optional<CommandLineSet> ReadSet(std::string_view text)
        {
            const std::size_t equals = text.find('=');
            const std::string_view target = text.substr(0, equals);
            const std::size_t dot = target.find('.');
            const auto refuse = [&] {
                Fail(CommandLineName,
                     std::format("`{}`: expected `Type.field=value`, such as `Fenrir::RendererConfig.vsync=false`; it "
                                 "is ignored",
                                 text));
                return std::nullopt;
            };
            if (equals == std::string_view::npos || dot == std::string_view::npos || dot == 0)
            {
                return refuse();
            }
            CommandLineSet read{.type = std::string(target.substr(0, dot))};
            std::string_view rest = target.substr(dot + 1);
            while (true)
            {
                const std::size_t next = rest.find('.');
                const std::string_view field = rest.substr(0, next);
                if (field.empty())
                {
                    return refuse();
                }
                read.fields.emplace_back(field);
                if (next == std::string_view::npos)
                {
                    break;
                }
                rest = rest.substr(next + 1);
            }

            const std::string_view written = text.substr(equals + 1);
            Detail::NullLogger silent;
            Ser::ReadTreeResult value = Ser::ReadText(written, CommandLineName, silent);
            if (value.tree)
            {
                // Its warnings, such as a duplicate key, were kept from the silent read: logged here.
                for (Ser::Diagnostic& diagnostic : value.diagnostics)
                {
                    Detail::Record(std::move(diagnostic), *logger, diagnostics);
                }
                read.value = std::move(*value.tree);
                return read;
            }
            if (IsBareWord(written))
            {
                read.value = Ser::Value(written);
                return read;
            }
            for (Ser::Diagnostic& diagnostic : value.diagnostics)
            {
                diagnostic.message = std::format("`{}`: {}; it is ignored", text, diagnostic.message);
                Detail::Record(std::move(diagnostic), *logger, diagnostics);
            }
            return std::nullopt;
        }

        // The command line's layer, above the files: each `--set` in order, a later one replacing an earlier at the
        // same field.
        void AddCommandLine(std::span<const std::string> overrides)
        {
            LayerData& added = layers.emplace_back();
            added.layer = Layer::CommandLine;
            added.path = std::string(CommandLineName);
            std::error_code error;
            added.directory = std::filesystem::current_path(error);
            added.found = !overrides.empty();
            added.overrides = overrides.size();
            for (const std::string& text : overrides)
            {
                std::optional<CommandLineSet> read = ReadSet(text);
                if (!read)
                {
                    continue;
                }
                Ser::Object* object = &ObjectAt(added.data, read->type);
                for (std::size_t i = 0; i + 1 < read->fields.size(); ++i)
                {
                    object = &ObjectAt(*object, read->fields[i]);
                }
                if (Ser::Value* existing = object->Find(read->fields.back()))
                {
                    *existing = std::move(read->value);
                }
                else
                {
                    object->Add(read->fields.back(), std::move(read->value));
                }
            }
        }

        // Merges every layer's entries into `merged`, recording which layer set each field as the files spell it.
        void Merge()
        {
            for (const LayerData& layer : layers)
            {
                for (const Ser::Member& entry : layer.data.members)
                {
                    FieldLayers& fields = provenance[entry.key];
                    MergeAsWritten(ObjectAt(merged, entry.key), entry.value.AsObject(), layer.layer, {}, fields);
                }
            }
        }

        // The stack as the start-up log shows it: each layer, then each field set, with its value and layer.
        std::string Stack() const
        {
            std::string log = "project layers, each above the one before:";
            for (const LayerData& layer : layers)
            {
                if (layer.layer == Layer::CommandLine)
                {
                    log += std::format("\n  {}: {} `--set`", LayerName(layer.layer), layer.overrides);
                    continue;
                }
                log += std::format("\n  {}: {} ({})", LayerName(layer.layer), layer.path,
                                   layer.found ? "found" : "absent");
            }
            log += "\nfields they set:";
            if (merged.members.empty())
            {
                log += " none";
            }
            for (const Ser::Member& entry : merged.members)
            {
                const auto fields = provenance.find(entry.key);
                static const FieldLayers none;
                for (const Ser::Member& member : entry.value.AsObject().members)
                {
                    if (member.key != "version")
                    {
                        LogFields(log, entry.key, member.key, member.value,
                                  fields == provenance.end() ? none : fields->second);
                    }
                }
            }
            return log;
        }

        // Upgrades each layer's entry of `type` to its version, once: what every `Get<T>` of the type then reads.
        Settled Settle(const TypeDescription& type)
        {
            Settled settled;
            for (std::size_t index = 0; index < layers.size(); ++index)
            {
                const LayerData& layer = layers[index];
                const Ser::Value* entry = FindNamed(layer.data, type.name, type.formerly);
                if (entry == nullptr)
                {
                    continue;
                }
                Ser::Value tree = *entry;
                // A `--set` is written now, for the type as it is.
                if (layer.layer == Layer::CommandLine)
                {
                    settled.trees.emplace_back(index, std::move(tree));
                    continue;
                }
                const Detail::EntryVersion version = Detail::TakeVersion(tree);
                if (!version.readable)
                {
                    const Ser::Value* written = tree.AsObject().Find("version");
                    Report(Ser::DiagnosticSeverity::Error, layer.path, written, tree,
                           std::format("`{}`: expected `version`, a whole number from 1, found {}; the entry is read "
                                       "as version 1",
                                       type.name, Detail::Found(written)));
                    std::erase_if(tree.AsObject().members,
                                  [](const Ser::Member& member) { return member.key == "version"; });
                }
                Ser::UpgradeResult upgraded =
                    Ser::Upgrade(registry, type.name, version.version, tree, layer.path, *logger);
                Detail::Append(diagnostics, std::move(upgraded.diagnostics));
                // A layer whose entry cannot reach the type's version is skipped; the layers around it still apply.
                if (upgraded.status == Ser::UpgradeStatus::MissingStep)
                {
                    continue;
                }
                settled.trees.emplace_back(index, std::move(tree));
            }
            return settled;
        }

        // The type registered as `type`, registering it first when it is new to the project; false when the registry
        // refused it, which it reported the first time only.
        bool Register(const TypeDescription& type)
        {
            if (registry.Find(type.name) != nullptr)
            {
                return true;
            }
            if (refused.contains(type.name))
            {
                return false;
            }
            if (registry.Register(type))
            {
                return true;
            }
            refused.emplace(type.name);
            return false;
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
        auto state = std::make_unique<State>(logger);
        std::error_code error;
        std::filesystem::path file = std::filesystem::absolute(path, error);
        if (error)
        {
            file = path;
        }

        State::LayerData& project = state->AddFileLayer(Layer::Project, file);
        const State::FileRead read = state->ReadFile(project);
        if (read != State::FileRead::Read)
        {
            if (read == State::FileRead::Unopened)
            {
                state->Fail(project.path, "the project file could not be read; every setting keeps its default");
            }
            state->layers.clear();
            return Project(std::move(state));
        }
        state->file = file;
        state->path = project.path;

        // `game.project.json5` has `game.project.windows.json5` and `game.project.local.json5` beside it.
        std::u8string stem = file.filename().u8string();
        const std::u8string_view extension = u8".json5";
        if (stem.ends_with(extension))
        {
            stem.resize(stem.size() - extension.size());
        }
        const std::filesystem::path directory = file.parent_path();
        const std::string platform(Platform);
        state->AddOptionalFile(
            Layer::Platform,
            directory / (stem + u8"." + std::u8string(platform.begin(), platform.end()) + std::u8string(extension)));
        state->AddOptionalFile(Layer::Local, directory / (stem + u8".local" + std::u8string(extension)));
        state->AddCommandLine(overrides);

        state->Merge();
        logger.Info("{}", state->Stack());
        return Project(std::move(state));
    }

    Project Project::Empty(ILogger& logger)
    {
        return Project(std::make_unique<State>(logger));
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
        FieldLayers* provenance = nullptr;
        if (first)
        {
            settled = state.settled.emplace(std::string(type.name), state.Settle(type)).first;
            // From here the type's fields are named as it names them, from what each layer's entry read as.
            provenance = &state.provenance[std::string(type.name)];
            provenance->clear();
        }
        Detail::NullLogger silent;
        for (const auto& [index, tree] : settled->second.trees)
        {
            const State::LayerData& layer = state.layers[index];
            Ser::BridgeResult read =
                Ser::FromTree(tree, type, state.registry, {}, value, layer.path, first ? *state.logger : silent);
            if (first)
            {
                Detail::Append(state.diagnostics, std::move(read.diagnostics));
            }
            if (tree.Kind() != Ser::ValueKind::Object)
            {
                continue;
            }
            PathResolver resolver(tree.AsObject(), layer.directory);
            type.Visit(value, resolver);
            if (provenance != nullptr)
            {
                ProvenanceRecorder recorder(tree.AsObject(), layer.layer, {}, *provenance);
                type.Visit(value, recorder);
            }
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
        return m_state->merged.Find(typeName);
    }

    Project::Layer Project::Provenance(std::string_view typeName, std::string_view fieldPath) const
    {
        const auto type = m_state->provenance.find(typeName);
        if (type == m_state->provenance.end())
        {
            return Layer::Default;
        }
        const FieldLayers& fields = type->second;
        if (const auto exact = fields.find(fieldPath); exact != fields.end())
        {
            return exact->second;
        }
        // A nested struct's path: the highest layer that set a field inside it.
        Layer highest = Layer::Default;
        const auto [first, last] = Inside(fields, fieldPath);
        for (auto it = first; it != last; ++it)
        {
            highest = std::max(highest, it->second);
        }
        return highest;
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
