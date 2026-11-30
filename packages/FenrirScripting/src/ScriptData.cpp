#include "ScriptData.hpp"

#include "ScriptComponents.hpp"

#include "FenrirLogger/ILogger.hpp"
#include "FenrirTypes/TypeRegistry.hpp"

#include <algorithm>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Fenrir::Detail
{
    namespace
    {
        using Description = ScriptComponentDescription;
        using Result = Iris::CallResult<void>;

        Result Succeeded()
        {
            return Result{Iris::CallStatus::Success, {}, false};
        }

        Result Failed(std::string diagnostic)
        {
            return Result{Iris::CallStatus::InvalidArgument, std::move(diagnostic), false};
        }

        // Removes every component of a script component type from every scene, and says how many there were.
        std::size_t ClearComponentData(App& app, const std::string& name, const OwnedLayout& layout)
        {
            const auto type = ComponentType::Dynamic(DynamicComponentType(name, layout.size, layout.alignment));
            std::size_t removed = 0;
            app.ForEachScene([&](Scene& scene) { removed += scene.GetEntityList().Clear(type); });
            return removed;
        }

        // What differs between the kinds of thing a script assembly defines. Everything else (refusing a name twice,
        // comparing with what the previous generation left, and keeping all-or-nothing) is the same for every kind and
        // lives in SchemaPass.
        struct SchemaKind
        {
            // Its name as it appears in messages, and which part of the script report it is.
            const char* noun;
            std::vector<Description> ScriptReport::* reported;
            // The rules this kind adds to "a name appears once": usable layouts, and names nobody else holds.
            std::function<Result(const std::vector<Description>&)> check;
            // Registers every definition or none. Undone by ComponentRegistry::RemoveScriptDefined.
            std::function<Result(const std::vector<Description>&)> registerAll;
            // Removes what the ECS or the App still holds for a definition that is gone (`gone`) or changed layout,
            // and says so.
            std::function<void(const std::string& name, const OwnedLayout& layout, bool gone)> dropStale;
            // Makes the storage a definition needs that is not yet owned, naming it in `owned` and `made` as soon as
            // it exists, so a failure further on can give it back. Null for a kind whose storage makes itself.
            std::function<Result(const Description&, OwnedLayouts& owned, std::vector<std::string>& made)> makeStorage;
            // Gives back storage `makeStorage` made. Null with it.
            std::function<void(const std::string& name)> removeStorage;
        };

        // One kind's definitions through one admission: discovered and checked, registered, compared with what is
        // still owned, given their storage, then recorded as owned.
        class SchemaPass
        {
          public:
            SchemaPass(SchemaKind kind, OwnedLayouts& owned) : m_kind(std::move(kind)), m_owned(owned)
            {
            }

            // Takes this kind's part of the script report. Then the checks, which change nothing.
            Result Discover(const ScriptReport& report)
            {
                const std::string noun = m_kind.noun;
                m_found = report.*(m_kind.reported);
                std::unordered_set<std::string> names;
                for (const auto& description : m_found)
                {
                    if (!names.insert(description.name).second)
                    {
                        return Failed("The script reported the " + noun + " '" + description.name +
                                      "' more than once.");
                    }
                }
                return m_kind.check(m_found);
            }

            // Registers the definitions, all or none.
            Result Register()
            {
                return m_kind.registerAll(m_found);
            }

            // Compares the definitions with what the previous generation left: data whose layout is unchanged stays,
            // anything else goes, with a warning, so no system ever reads old bytes as a new layout.
            void DropStale(ScriptAssembly& assembly)
            {
                for (const auto& description : m_found)
                {
                    m_next[description.name] = {assembly.Fingerprint(description), description.size,
                                                description.alignment};
                }
                for (auto at = m_owned.begin(); at != m_owned.end();)
                {
                    const auto next = m_next.find(at->first);
                    if (next != m_next.end() && next->second.fingerprint == at->second.fingerprint)
                    {
                        ++at;
                        continue;
                    }
                    m_kind.dropStale(at->first, at->second, next == m_next.end());
                    at = m_owned.erase(at);
                }
            }

            // Makes the storage of the definitions that have none yet.
            Result MakeStorage()
            {
                if (!m_kind.makeStorage)
                {
                    return Succeeded();
                }
                for (const auto& description : m_found)
                {
                    if (auto made = m_kind.makeStorage(description, m_owned, m_made); !made.Succeeded())
                    {
                        return made;
                    }
                }
                return Succeeded();
            }

            // Gives back the storage this admission made, so a refusal leaves none behind.
            void RemoveStorage()
            {
                for (const auto& name : m_made)
                {
                    m_kind.removeStorage(name);
                    m_owned.erase(name);
                }
                m_made.clear();
            }

            // Records the definitions as owned, with their fingerprints.
            void Commit()
            {
                for (auto& [name, layout] : m_next)
                {
                    m_owned[name] = std::move(layout);
                }
            }

          private:
            SchemaKind m_kind;
            OwnedLayouts& m_owned;
            std::vector<Description> m_found;
            OwnedLayouts m_next;
            std::vector<std::string> m_made;
        };

        SchemaKind ComponentKind(ComponentRegistry& registry, App& app)
        {
            SchemaKind kind;
            kind.noun = "component";
            kind.reported = &ScriptReport::components;
            kind.check = [&registry](const std::vector<Description>& found) {
                std::unordered_map<std::uint32_t, std::string> storageIds;
                for (const auto& description : found)
                {
                    if (!ToDynamicType(description).IsValid())
                    {
                        return Failed("The script component '" + description.name + "' reported a size of " +
                                      std::to_string(description.size) + " and an alignment of " +
                                      std::to_string(description.alignment) + ", which no C# struct has.");
                    }
                    if (registry.Components().Find(description.name) >= 0)
                    {
                        return Failed("The script defines a component '" + description.name +
                                      "', but the engine already has a component of that name.");
                    }
                    const auto [at, added] = storageIds.emplace(ToDynamicType(description).Id(), description.name);
                    if (!added)
                    {
                        return Failed("The script components '" + at->second + "' and '" + description.name +
                                      "' map to the same storage; rename one.");
                    }
                }
                return Succeeded();
            };
            kind.registerAll = [&registry](const std::vector<Description>& found) {
                std::vector<ComponentRegistration> registrations;
                registrations.reserve(found.size());
                for (const auto& description : found)
                {
                    // Its C# struct is the definition: there is no mapping to check it against, so `validate` stays
                    // empty.
                    registrations.push_back(ComponentRegistration{
                        MirrorRegistration{.name = description.name,
                                           .typeName = description.name,
                                           .size = description.size,
                                           .alignment = description.alignment,
                                           .scriptDefined = true},
                        ComponentType::Dynamic(ToDynamicType(description)),
                    });
                }
                // All or none: the checks make a refusal impossible, but if one happens nothing is half-registered.
                return registry.Components().AddAll(std::move(registrations))
                           ? Succeeded()
                           : Failed("The script's components could not be registered together.");
            };
            kind.dropStale = [&app](const std::string& name, const OwnedLayout& layout, bool gone) {
                const std::size_t removed = ClearComponentData(app, name, layout);
                app.Logger()->Warn(
                    "Scripting: the script component '{}' {}; {} component(s) were removed so nothing reads the old "
                    "bytes as the new layout.",
                    name, gone ? "no longer exists" : "changed its layout", removed);
            };
            // A component's storage is made by the ECS when the first one is added, so there is none to make here.
            return kind;
        }

        SchemaKind EventKind(ComponentRegistry& registry, App& app, const OwnedLayouts& ownedEvents)
        {
            SchemaKind kind;
            kind.noun = "event";
            kind.reported = &ScriptReport::events;
            kind.check = [&registry, &app, &ownedEvents](const std::vector<Description>& found) {
                constexpr std::size_t maxAlignment = 16;
                for (const auto& description : found)
                {
                    const bool usable = description.size > 0 && description.alignment > 0 &&
                                        description.alignment <= maxAlignment &&
                                        (description.alignment & (description.alignment - 1)) == 0 &&
                                        description.size % description.alignment == 0;
                    if (!usable)
                    {
                        return Failed("The script event '" + description.name + "' reported a size of " +
                                      std::to_string(description.size) + " and an alignment of " +
                                      std::to_string(description.alignment) + ", which the engine cannot store.");
                    }
                    if (registry.Events().Find(description.name) >= 0 ||
                        (app.FindEventQueue(description.name) != nullptr && !ownedEvents.contains(description.name)))
                    {
                        return Failed("The script defines an event '" + description.name +
                                      "', but the engine already has an event of that name.");
                    }
                }
                return Succeeded();
            };
            kind.registerAll = [&registry](const std::vector<Description>& found) {
                std::vector<EventRegistration> registrations;
                for (const auto& description : found)
                {
                    EventRegistration registration;
                    registration.name = description.name;
                    registration.typeName = description.name;
                    registration.size = description.size;
                    registration.alignment = description.alignment;
                    registration.scriptDefined = true;
                    registrations.push_back(std::move(registration));
                }
                return registry.Events().AddAll(std::move(registrations))
                           ? Succeeded()
                           : Failed("The script's events could not be registered together.");
            };
            kind.dropStale = [&app](const std::string& name, const OwnedLayout&, bool gone) {
                (void)app.RemoveEventQueue(name);
                app.Logger()->Warn("Scripting: the script event '{}' {}; its queue and the events in it were dropped.",
                                   name, gone ? "no longer exists" : "changed its layout");
            };
            kind.makeStorage = [&app](const Description& description, OwnedLayouts& owned,
                                      std::vector<std::string>& made) {
                // A queue whose layout is unchanged is kept, with the events in it.
                if (owned.contains(description.name))
                {
                    return Succeeded();
                }
                if (app.CreateEventQueue(description.name, description.size, description.alignment) == nullptr)
                {
                    return Failed("The queue for the script event '" + description.name + "' could not be made.");
                }
                owned[description.name] = {{}, description.size, description.alignment};
                made.push_back(description.name);
                return Succeeded();
            };
            kind.removeStorage = [&app](const std::string& name) { (void)app.RemoveEventQueue(name); };
            return kind;
        }
    } // namespace

    // Admission, in an order that puts the one irreversible step as late as it can go and undoes everything after it:
    //   1. discover what the script defines, kind by kind, and check it, with the descriptions of its components and
    //      its data asset types, and find its upgrade step if they have upgraders;
    //   2. check every native component's, event's, shared struct's and resource's mapping against its C# struct;
    //   3. register what the script defines, and describe its components, then its data asset types, to the type
    //      registry (undone by Forget);
    //   4. drop what the previous generation left that no longer matches (irreversible);
    //   5. make the queues of new events (undone by removing them);
    //   6. record the definitions as owned.
    // So a refusal leaves the registry as Forget would, and the data either untouched or as the drop left it: the
    // state a restore of the previous generation admits against.
    Result ScriptData::Admit(App& app, ScriptAssembly& assembly)
    {
        ScriptReport report;
        const auto reported = assembly.Report(report);
        // The data asset table registered the script's codecs as it reported, so they go again unless the generation
        // is kept: nothing in DataAssetCodecs may keep a refused assembly alive.
        DataAssetTableCalls table;
        if (auto found = assembly.FindDataAssetTable(); found.Succeeded() && found.value)
        {
            table = std::move(*found.value);
        }
        auto admitted = reported.Succeeded() ? AdmitReport(app, assembly, report, table) : reported;
        if (!admitted.Succeeded())
        {
            if (table.forget)
            {
                table.forget();
            }
            return admitted;
        }
        m_forgetCodecs = std::move(table.forget);
        return admitted;
    }

    Result ScriptData::AdmitReport(App& app, ScriptAssembly& assembly, const ScriptReport& report,
                                   const DataAssetTableCalls& table)
    {
        std::vector<SchemaPass> passes;
        passes.emplace_back(ComponentKind(m_registry, app), m_components);
        passes.emplace_back(EventKind(m_registry, app, m_events), m_events);

        for (auto& pass : passes)
        {
            if (auto discovered = pass.Discover(report); !discovered.Succeeded())
            {
                return discovered;
            }
        }
        auto& types = app.GetResource<TypeRegistry>();
        auto scriptTypes = std::make_unique<ScriptTypes>();
        if (auto described = scriptTypes->Build(report, types); !described.Succeeded())
        {
            return described;
        }
        auto dataAssets = std::make_unique<ScriptDataAssets>();
        // A type an earlier generation kept, since live data held it, gives its name to this generation's type of that
        // name, as a reload that changes a type's shape must (ADR-0083).
        const ScriptDataAssets::Replaceable replaceable = [this](const TypeDescription& registered) {
            return std::ranges::any_of(m_strandedDataAssets, [&](const std::unique_ptr<ScriptDataAssets>& kept) {
                return kept->Find(registered.name) == &registered;
            });
        };
        if (auto described = dataAssets->Build(report, types, m_store, replaceable); !described.Succeeded())
        {
            return described;
        }
        if (dataAssets->HasUpgraders() && !table.upgrade)
        {
            return Failed("The script's data asset types have upgraders, but its data asset table has no Upgrade.");
        }
        if (auto validated = assembly.CheckNativeAgainstCSharp(m_registry); !validated.Succeeded())
        {
            return validated;
        }
        for (auto& pass : passes)
        {
            if (auto registered = pass.Register(); !registered.Succeeded())
            {
                Forget();
                return registered;
            }
        }
        // The stop path forgets a generation before the next is admitted; this keeps a missed one from being dropped
        // while the registry still points at its descriptions.
        ForgetTypes();
        m_app = &app;
        m_types = &types;
        m_scriptTypes = std::move(scriptTypes);
        m_dataAssets = std::move(dataAssets);
        const auto componentTypeOf = [this](std::string_view name) -> std::optional<ComponentType> {
            const auto* component = m_registry.Components().Get(m_registry.Components().Find(name));
            return component != nullptr ? std::optional<ComponentType>(component->type) : std::nullopt;
        };
        if (auto described = m_scriptTypes->Register(types, componentTypeOf); !described.Succeeded())
        {
            Forget();
            return described;
        }
        // After the components: a data asset's field may hold one. The kept types it takes the place of go first.
        std::vector<std::string> replaced;
        if (auto released = ReleaseKept(types, replaced); !released.Succeeded())
        {
            Forget();
            return released;
        }
        if (auto described = m_dataAssets->Register(types, app, table.upgrade); !described.Succeeded())
        {
            RestoreKept(types);
            Forget();
            return described;
        }
        // Their data moves onto the new descriptions, so the old ones are free to go with their arenas.
        const bool releasedAny = !m_released.empty();
        m_released.clear();
        if (!replaced.empty())
        {
            app.Logger()->Info("Scripting: the C# data asset type(s) {} changed; their kept data is read again as the "
                               "new type(s).",
                               [&] {
                                   std::string names;
                                   for (const std::string& name : replaced)
                                   {
                                       names += (names.empty() ? "'" : ", '") + name + "'";
                                   }
                                   return names;
                               }());
            m_store.Replaced(app, replaced);
        }
        if (releasedAny)
        {
            const ScriptDataAssets::Held held = [this](std::string_view name) { return m_store.Held(*m_app, name); };
            std::erase_if(m_strandedDataAssets, [&](const std::unique_ptr<ScriptDataAssets>& kept) {
                return kept->Unregister(types, app, held);
            });
        }
        // Everything checks out and is registered, so from here the new generation is kept.
        for (auto& pass : passes)
        {
            pass.DropStale(assembly);
        }
        for (auto& pass : passes)
        {
            if (auto made = pass.MakeStorage(); !made.Succeeded())
            {
                Forget();
                for (auto& undo : passes)
                {
                    undo.RemoveStorage();
                }
                return made;
            }
        }
        for (auto& pass : passes)
        {
            pass.Commit();
        }
        return Succeeded();
    }

    Result ScriptData::ReleaseKept(TypeRegistry& types, std::vector<std::string>& replaced)
    {
        // Each kept arena's types the new generation defines, holders before what they hold in that arena's own order:
        // the order the registry lets them go in, which the new generation's may not be (a struct a field no longer
        // holds may register after its old holder).
        const std::vector<std::string_view> defined = m_dataAssets->Names();
        const std::unordered_set<std::string_view> redefined(defined.begin(), defined.end());
        for (const auto& kept : m_strandedDataAssets)
        {
            const std::vector<std::string_view> names = kept->Names();
            for (auto name = names.rbegin(); name != names.rend(); ++name)
            {
                const TypeDescription* old = redefined.contains(*name) ? kept->Find(*name) : nullptr;
                if (old == nullptr)
                {
                    continue;
                }
                const bool dataAsset = old->role == Role::DataAsset;
                if (!kept->Release(types, *name))
                {
                    RestoreKept(types);
                    return Failed("The script defines '" + std::string(*name) +
                                  "', but the engine keeps a type of that name from an earlier script generation, "
                                  "which another kept type still extends or holds.");
                }
                m_released.push_back({kept.get(), std::string(*name)});
                if (dataAsset)
                {
                    replaced.emplace_back(*name);
                }
            }
        }
        return Succeeded();
    }

    void ScriptData::RestoreKept(TypeRegistry& types)
    {
        for (auto at = m_released.rbegin(); at != m_released.rend(); ++at)
        {
            at->arena->Restore(types, at->name);
        }
        m_released.clear();
    }

    ScriptData::~ScriptData()
    {
        ForgetTypes();
    }

    void ScriptData::ForgetTypes()
    {
        if (m_types == nullptr)
        {
            return;
        }
        // Holders go before what they hold, which ScriptTypes and ScriptDataAssets keep to, and data asset types before
        // components, which their fields may hold; what the registry still refuses, or the store holds, stays alive
        // here.
        const ScriptDataAssets::Held held = [this](std::string_view name) { return m_store.Held(*m_app, name); };
        std::erase_if(m_strandedDataAssets, [&](const std::unique_ptr<ScriptDataAssets>& stranded) {
            return stranded->Unregister(*m_types, *m_app, held);
        });
        if (m_dataAssets != nullptr && !m_dataAssets->Unregister(*m_types, *m_app, held))
        {
            m_strandedDataAssets.push_back(std::move(m_dataAssets));
        }
        m_dataAssets.reset();
        std::erase_if(m_stranded,
                      [this](const std::unique_ptr<ScriptTypes>& stranded) { return stranded->Unregister(*m_types); });
        if (m_scriptTypes != nullptr && !m_scriptTypes->Unregister(*m_types))
        {
            m_stranded.push_back(std::move(m_scriptTypes));
        }
        m_scriptTypes.reset();
    }

    void ScriptData::Forget()
    {
        if (m_forgetCodecs)
        {
            const auto forget = std::move(m_forgetCodecs);
            m_forgetCodecs = nullptr;
            forget();
        }
        ForgetTypes();
        m_registry.RemoveScriptDefined();
    }

    void ScriptData::Drop(App& app)
    {
        for (const auto& [name, layout] : m_components)
        {
            (void)ClearComponentData(app, name, layout);
        }
        for (const auto& [name, layout] : m_events)
        {
            (void)app.RemoveEventQueue(name);
        }
        m_components.clear();
        m_events.clear();
        Forget();
    }
} // namespace Fenrir::Detail
