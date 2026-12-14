# Glossary

The terms this repository uses, and the words to avoid for them. When a name in code, an issue or a test describes one of these concepts, use the term defined here.

## Iris (.NET hosting)

Iris is the engine-independent C++ library in `packages/Iris` that hosts .NET. These terms are its vocabulary; FenrirEngine-specific terms such as *script* build on them.

**Host**
The native object (`Iris::Host`) that starts or joins the .NET runtime and connects to the bridge. Creating one does not start .NET; `Initialize` does. The runtime and bridge stay loaded for the rest of the process whatever happens to the host.
*Avoid:* runtime (the runtime is CoreCLR itself, which outlives every host), engine.

**Runtime**
CoreCLR, the .NET runtime, which Iris starts through hostfxr (found with nethost). There is one per process, and it is never unloaded.

**Bridge**
The managed assembly `Iris.Bridge`. It loads once into the default load context and stays resident for the life of the process. Native code reaches managed code only through it.
*Avoid:* managed host, interop layer.

**Bridge function table, handshake**
The bridge's single public entry point fills a versioned table of function pointers. That exchange is the *handshake*. A version or size mismatch fails `Initialize`. The table is private to Iris, and changing it bumps the bridge version: it is not part of the public API.

**Component**
A managed assembly loaded with `Host::LoadComponent` into its own collectible load context, together with its private dependencies. In code, `Iris::Component` is the *owner* of one loaded component. Where the engine's ECS sense of *component* could also be meant, say **Iris component**. The engine loads each *script assembly* as one Iris component.
*Avoid:* plugin, module.

**Load context**
The .NET `AssemblyLoadContext` a component lives in. It is collectible, so it can be unloaded once nothing roots it.

**Shared assembly, contract**
An assembly named in `HostConfiguration::sharedAssemblies`. It loads once into the default load context, and every component's reference to it binds to that copy, so its types have one identity across components. Typically this is an API that components compile against (a *contract*). Sharing is permanent for the process (ADR-0004).

**Owner**
A move-only C++ object that holds something alive in the bridge and releases it when destroyed. The owners are `Component`, `Object` and `Array`. They can't be copied. A moved-from owner is empty: its calls report `InvalidHandle`, and releasing it again succeeds.
*Avoid:* wrapper, reference.

**Handle**
A cheap, copyable C++ value that names something in a loaded component without keeping it alive. The handles are `Type`, `Method`, `InstanceMethod` and `Member`. A handle is validated on every call. It stops working (`InvalidHandle`) when its component is released and is never reused. Handles are opaque numbers, never CLR addresses or `GCHandle`s.
*Avoid:* pointer, reference, id (in API docs).

**Token**
The bridge's internal number for one loaded component, and the thing every handle is bound to. Never reused. Not part of the public API.

**Generation**
One load of a component, identified by its token. Loading the same assembly again, or a new build of it, is a new generation. Handles from one generation never resolve in another. The code says "component token"; tickets say "generation". During hot reload the engine keeps the data of script components and events whose layout is unchanged from one generation to the next.

**Signature**
The C++ function type that names a managed method, such as `std::int32_t(std::int32_t, std::int32_t)` for `int Add(int, int)`. Lookups match it exactly. The C++ types decide the managed types, and an unsupported type does not compile.

**Mapped struct**
A C++ struct with a `StructMapping` that mirrors a managed blittable struct field by field. The mapping is validated against the managed type the first time a component uses it. A mapping is written by hand, or generated from an *API description* together with the managed struct it mirrors.

**Object**
A managed object that native code owns through an `Iris::Object`. While the `Object` exists, the managed object is rooted and its component can't be released.

**Internal call**
A native function that managed component code calls, registered with `RegisterInternalCall`. Component code declares a public static unmanaged function pointer field, and the bridge binds the field to the registration by name when the component loads. This is called *binding*. A component with any unbound field fails to load. Its parameters and result are numbers, `bool`, `char16_t` and pointers; a parameter can also be a `std::string_view`, which the field declares as a UTF-8 byte pointer and a length.
*Avoid:* callback, P/Invoke, native export.

**Release**
Dropping the bridge's strong references to a component, object or array, which requests unloading (`Release()`, or destroying the owner). Release is explicit and immediate. `Component::Release` refuses with `InUse` while objects are alive, but destroying a `Component` always releases. That is a *forced release* (ADR-0005).
*Avoid:* unload (for the act of releasing), free, dispose.

**Collection**
The garbage collector actually freeing a released component's load context and assemblies. It happens later, only once nothing else roots the component. Iris observes it but never forces it.
*Avoid:* unload (ambiguous between release and collection).

**Unload status**
What `Component::GetUnloadState` observes:
- `NotRequested`: still loaded.
- `Pending`: released, not yet collected.
- `Collected`: gone.

**Root, retention**
A strong reference that keeps a released component from being collected, such as a live `Object`, a static field elsewhere, or a thread. Iris's own tables hold plain ids, never roots.

**Snapshot**
An owning copy of managed metadata returned to native code: a type list, base type, interfaces or attributes. A snapshot holds no reference to the component.

**Result, status, diagnostic**
Every Iris call returns a `CallResult<T>`. Its *status* (`CallStatus`) says what happened. Its value is present only on `Success`. Its *diagnostic* is owned UTF-8 text explaining a failure, which for `ManagedException` is the managed exception's `ToString()`. Iris reports failures as results, not C++ exceptions.

**Log sink**
The one process-wide native callback (`Host::SetLogSink`) that receives bridge events and exception reports with a `LogLevel`.

## FenrirEngine scripting

Scripting is ECS-first (ADR-0007): C# code adds components and systems to the same ECS as C++, not per-entity behaviour objects.

**Entity**
An ID in a scene's ECS, including a version, so an ID that is destroyed and reused is detected as stale, beside the entity list of the scene that owns it. C#'s `Entity` is the mirror of C++'s `Fenrir::Entity`: the same shape in both languages (the value, and the owner only C++ reads), with helper methods, not an object, so a component or event field holding an entity (a parent, a contact's body, a joint's bodies) is `Entity` on both sides. `Entity.None` is no entity, C++'s default `Entity`; `default(Entity)` names entity 0 with no scene and is never valid. A script gets every entity from C++ with its owner set (a native's `out Entity`, a field, a query row) and never sets one; a native takes an entity as `in Entity` and resolves it in the active scene, so one another scene owns is not alive there.
*Avoid:* game object, actor, node, entity link, entity reference, entity handle (a *handle* is Iris's term).

**Component**
Plain data attached to an entity, with no behaviour. A *native component* is a C++ struct, and a *C# component* is an `IComponent` struct. Both live in the ECS and are queried the same way. In engine code and docs, *component* always means this. Say *Iris component* for the other sense.

**Component watch**
A record, kept for whoever asked, of every time one component type was added to or removed from entities in one scene, in order, until it is drained. It reports adds and removes only, never edits.
*Avoid:* observer, listener, callback (a watch is read later, not called at the time).

**Tracked component set**
The entities in one scene that have one component type, as of its last drain, in entity order, kept from a component watch and a scan of what was there when it was made. Each drain also names the entities whose component came or went since the one before, each once, even if it came back. It holds no data of its own about them.
*Avoid:* query (a query is matched each time it runs), cache.

**Component type**
A value naming one kind of component, native or C#, that the ECS's runtime operations and queries take (`ComponentType` in FenrirECS). Code that knows a component only at run time, such as scripting or an editor, holds one instead of a C++ type. It carries no name: a described component's name is the type registry's, which `ComponentType::ForName` and `NameOf` ask (ADR-0074).
*Avoid:* selector, registration (a registration is scripting's record of what C# sees).

**System**
Logic that runs once per frame phase over the entities a query selects. Native systems are C++ functions, and C# systems are `ISystem` classes.
*Avoid:* script, behaviour, manager.

**System host**
The one managed object the generator writes per script assembly, found by its name when a generation loads and called once per phase: it makes the script's systems and runs them in order. In C++ it is the seam of the same name (`SystemHost`), behind which `ScriptSystems` keeps the engine's rules: which phases run, on which thread, and what a failure means.
*Avoid:* runner, scheduler.

**Event**
Plain data one system sends and others read. Each reader sees each event once, including events sent after it last ran, as long as it reads before its queue swaps twice; a queue swaps at the end of each frame that ran a tick, so reading once a frame is enough (ADR-0012). A new reader starts at the oldest event its queue still holds. C++ and C# events of the same name share one queue. A C# send waits until the sending system returns.

**Event reader**
What a system reads events through: it remembers which events of one kind it has already seen, so each reaches it once.
*Avoid:* listener, subscriber (nothing is called when an event is sent).

**Query**
A request for every entity that has all of a given set of components, native and C# alike. A C# query yields one row per entity: the `Entity` and a `Ref<T>` per component. The rows are valid until the system returns.

**Structural change**
Creating or destroying an entity, parenting one under another (from a native function), adding or removing a component, or inserting or removing a resource from C#. A structural change made from a C# system, or from a native function it calls (through the call context's change buffer), takes effect only when that system returns; an entity created that way is usable at once.

**Script assembly**
A user's C# assembly holding C# components and systems. The engine loads it as one Iris component, and it reloads as a new generation.
*Avoid:* script (as the name of a type or file), plugin.

**Script report**
What a script assembly says it defines when it loads: the C# components and events, each with its size and alignment, each component's public fields (kind, target and offset, measured at run time) and `new T()` bytes, the structs those components hold, and a fingerprint of its layout that the engine compares across builds. The engine checks a report before it keeps the assembly, and refuses the whole load if any part of it is wrong (see *admission*). In code it is `ScriptReport`, which the reporting natives fill while the assembly's generated tables run.
*Avoid:* manifest, schema.

**Script data**
The data of the script components and events a generation of the script assembly defines, alive in the ECS and the App, which the generation leaves behind for the next one together with the registry's entries for them (`ScriptData`). It outlives a generation: stopping one keeps the data for the next to admit against, and only shutting scripting down removes it.
*Avoid:* owned data, schema.

**Admission**
Keeping a generation's script report all or nothing: nothing of it is registered unless all of it is. In order, the report is discovered and checked, the native components, events, shared structs and resources are checked against their C# structs, the script's components and events are registered, its components described to the App's type registry (so scene files hold them by name) and its C# data asset types described there too, with their upgraders, then stale script data is dropped and the queues of new events made. A failed admission leaves the registry as a stop would, so the previous generation can be admitted again.
*Avoid:* reconcile (the old function's name), validation (only the first part of it).

**Scripting contract**
The shared assembly `Fenrir.Scripting` that every script assembly compiles against. It holds the stable engine API and never reloads.
*Avoid:* engine API assembly, SDK (that is the contract plus its source generator).

**Math contract**
The shared assembly `Fenrir.Math` (ADR-0029): FenrirMath's types for C# (`Vector2`, `Vector3`, `Vector4`, `Quaternion`, `Matrix4x4`, `Colour`, `Ray`, `Bounds`, `Frustum`), each laid out as its C++ counterpart, with no native functions. The built-in extension shares it before the scripting contract, which is built on it, so every package's contract can use it. The generated bindings name its `Vector3` and `Quaternion` for FenrirMath's vector and quaternion, which FenrirMath's API description records as bound types. Since ADR-0043, `Colour`, `Ray`, `Bounds` and `Frustum` are generated mirrors from that description, through the math binding, and the glm-backed five are bound types; `Bounds` is the one C# type for `Math::AABB`.
*Avoid:* math library (FenrirMath's functions stay in C++).

**Scripting extension**
What one engine package, or the app, gives scripting (`ScriptingExtension`, ADR-0009): its native functions, its native components, native resources, C++ events and shared structs, its extension state, the shared assemblies that are its C# contract, and the extension stages it hosts. FenrirScripting knows no package beyond its extension. The engine's own scripting API is the *built-in extension*, on the same seam. A package writes its native functions, its extension state and its hand-written registrations; the natives' declarations, the function that makes the extension, and its build come from Iris.Bindings and FenrirScripting's CMake module (ADR-0046). The built-in extension differs in one place only: `Scripting::Install` makes it by hand (its name, its `required` components and the two contracts it shares first), with no maker; its natives, registrations and binding are the generated ones, and other bindings `uses` its binding.
*Avoid:* plugin, module (*module* is the review vocabulary, and the Iris glossary avoids it for Iris components).

**Extension state**
What a scripting extension carries for its native functions to work on: one value of a type the extension names, handed to each of its native functions that asks for it. It is the only way a native function reaches anything of its package beyond the call context.
*Avoid:* owner, global, user data.

**Extension set**
Every scripting extension an Install was given, the built-in first, once its native functions have passed the naming, state and duplicate rules and been registered through the `NativeRegistrar` seam (`ExtensionSet`): it keeps the extension states alive for as long as the natives can be called and gives the contracts in extension order, so the contracts are shared only after the natives they bind are registered. The registrar is the seam's Iris adapter in `Scripting.cpp`; the rules tests' fake is the other.
*Avoid:* registry (that is the components', events', shared structs' and resources'), plugin list.

**Shared struct**
Plain data a native function takes or returns by pointer that is neither a component nor an event (a query filter, a hit). It is mirrored in C# like a component and checked against its mapping when a script assembly loads.
*Avoid:* query mirror, parameter struct.

**API description**
The language-neutral record of the plain-data types a package shares with any binding, generated from the package's C++ headers and committed beside them: each type's fields, their offsets, kinds, defaults and docs, its enums and tagged unions. A binding's generator reads the description, never the headers. The package's headers are the one place a shared type is described by hand.
*Avoid:* schema, IDL, manifest, interop definition.

**Bound type**
A type the API description records by its layout, and the scalars it holds when it is made of them (a vector's three floats), but never as fields, because every binding already has its own (a vector, a quaternion, a transform). A binding's own configuration says which of its types stands for it.
*Avoid:* primitive, built-in type.

**Binding**
Everything that lets one language use the engine: the generated mirrors of the engine's shared types, the glue that calls the engine, and the language's own runtime hosting. C# scripting (FenrirScripting and the packages' scripting extensions, over Iris) is the engine's first binding; the engine itself knows none of them.
*Avoid:* wrapper, scripting language (a binding may be no scripting at all).

**Tagged union**
A value that holds exactly one of several kinds, with a tag saying which one (a collision shape, a joint kind, a vehicle kind). In C# it is a struct with one view per kind, and the view throws if the value holds another kind. The author writes the tag and the storage; FenrirScripting's `[TaggedUnion]` generator writes the rest. FenrirTypes describes one by its tag and its *alternatives*, the union's members (the API description's `kinds`, each holding one kind): a visit pushes the tag, then the live alternative alone, and `TypeDescription::SelectAlternative` is the one door that changes the tag.
*Avoid:* variant, sum type, discriminated union (a proposed C# language feature, not this).

**Extension stage**
A named point inside a package's own C++ work where C# systems run, declared by full name in the package's scripting extension (`ScriptingExtension::stages`) and joined with `[StageSystem(name, Order = n)]` (ADR-0039). The pose stages are the first. When a script loads, the extension is given one *stage group* (`StageGroup`) per (stage, order) the script has, and places each as an item of its own work at that order, after its C++ work of the same order; it removes them when the script is released. A group's `Run` is one call into the script, running its systems in name order. Their structural changes wait until the hosting work returns and the extension calls `StageChanges::PlayBack`. A stage no extension declares fails the script's load; a stage that never runs is no error.
*Avoid:* phase (FenrirApp's), hook, callback.

**Native function**
A C++ function that C# calls, written once in C++ and named by the full name of the C# method that calls it (`Namespace.Type.Method`); in a generated binding its C# declaration and its registration are generated from it. In C++ its first parameter is the call context, optionally followed by its extension's state; the C# field Iris binds is named by the binding-name rule (`Namespace.Type.__native_Method`). Built on an Iris internal call.
*Avoid:* binding (that is the whole of what a language gets), internal call (the Iris-level term), engine API.

**Native resource**
A plain-data C++ resource, scene or app, that C# sees as a blittable struct marked `[NativeResource]` and reaches through `Resources.Get<T>()` (ADR-0029). Its package's API selection gives it the role `scene-resource` or `app-resource`, and the binding's `read-only` list says whether C# may write it (ADR-0043). A resource with methods (`Keyboard`, `DebugDraw`) is not one: C# gets a facade of native functions instead.
*Avoid:* singleton, global, resource mirror (informal).

**Facade**
A static C# class over a package's generated native functions, its generated part the pass-throughs each native's `@facade` names and its hand-written part what a description cannot say: overloads that are not renames, generic methods, properties over outputs, constants, defaults and conversions. It stands for a C++ resource with behaviour (`Keyboard`, `Mouse`, `Gamepads`, `Window`, `Assets`, `Materials`, `Renderer`, `DebugDraw`, physics's `PhysicsWorld`, text's `Fonts`, the painter's `Painter`): its answers come from C++, so C# never re-implements the rules (ADR-0029, ADR-0043). A generated facade method takes by value what its declaration takes `in`, and when its mark names one output (`returns`) gives that output as its value, the C++ default when the call did nothing.
*Avoid:* wrapper (that is a one-field struct), API class, service.

**Wrapper**
A struct of exactly one field, which a native function takes or returns by value as that field (`WindowId`, `GamepadId`, `CollisionMesh`), under Iris's wrapper trait on the C++ side and the SDK generator's rule on the C# side (ADR-0044). An `Entity` is not one: it is a mirror of two fields, and crosses by pointer.
*Avoid:* handle (an `AssetHandle<T>` has two fields and crosses by pointer, as a bound type), strong typedef, newtype.

**Crossing form**
The form in which a native function's parameter or result crosses to C#, decided once by the binding from the natives description and the binding's configuration: a value, `in T`, `out T`, a pointer (`T*`, `void*`), a span, a read-only span, or text. The registration zeroes each `out` before the native runs; a span or text folds the C++ count or length after it. Iris.Bindings carries it as a typed record (`BoundParameter`; the `.scratch/bound-parameter` spec, built and removed, is last held by commit ed1516a7), and the description stays raw: a pointee's C# name, a wrapper and a `[natives] types` alias are the binding's facts, not the C++ header's.
*Avoid:* parameter kind (the description's `kind` is the C++ type's), modifier (only `in` and `out` have one), marshalling.

**Call context**
What a native function receives first (`CallContext`): the App the running Scripting serves, through it the active scene's entities and the change buffer, and the name of the native function being called (its type-and-method part, `PhysicsNative.Raycast`), built for each call by the registration's thunk. A native function may read and write component and resource data through it, and makes structural changes only by recording them in the change buffer (ADR-0029). It carries nothing of any extension: that is the extension state.

**Native guard**
What a native function checks a call against before acting (`NativeGuard`): its extension's warn-once record and the call context, giving the entity-alive rule, a requirement check and a warning, each naming the native and warning once per place and message. `in` and `out` pointers are not checked and outputs are not zeroed by it: the generated declaration and the registration settle both (ADR-0045).
*Avoid:* checker, validator, precondition.

**Native call harness**
The test adapter at the registration seam (`NativeCallHarness`, in FenrirScripting's test support): given scripting extensions, it registers their native functions as `Scripting::Install` does and is the active Scripting while it lives, so a test calls a native by its registered name through the registration's own thunk, with no .NET, and reads what it returned, wrote and warned (`WarnedOnce`). What the registration settles (the context, the state, the zeroed outputs) is therefore under test, never re-spelled by the test.
*Avoid:* mock scripting, fake runtime, test context.

**Script**
Informal: user C# code in general. Not the name of any type or concept.

## FenrirEngine core

**Colour**
`Fenrir::Colour`: a colour as linear red, green, blue and alpha, however it was written (an sRGB hex value is converted when it is made).
*Avoid:* color (spelling), packed colour, RGBA (alone).

**World transform**
Where an entity is in the scene, as opposed to its `Transform`, which is relative to its parent. Always computed from the entity's ancestors, never stored. Its scale is approximate when a parent's non-uniform scale meets a child's rotation (the exact form is the world matrix).
*Avoid:* global transform, absolute transform.

**Scene resource**
State a package keeps in one scene, one value per type, ended with the scene (a scene's physics world is one).
*Avoid:* singleton, global, scene component (a *component* belongs to an entity).

**Scene file**
The file a scene is created from: its described scene resources, and its entities with their entity ids, parents, order and described components. Authoring data, read when the scene is made and never written by the running game; what a level editor edits and what a game calls a map or level (ADR-0078).
*Avoid:* map file, level file (the game's words), save file (a game's own), world.

**Entity id**
The readable random string a scene file gives an entity, held in its `EntityId` component, minted once when the entity is first saved and kept for its life, but for unpacking an instance, which gives the source's entities fresh ones. It is how a file names an entity, for a parent or a component's entity field; it is not the run-time `Entity`, which is reassigned on every load (ADR-0078). Inside a scene instance the ids are its source's, scoped by its root; a model's are fixed at spawn, its node index plus one (see *Slash path*, ADR-0080).
*Avoid:* entity handle, fileID, GUID, name (the display string).

**Transient**
Not written to a scene file: a component whose description says so, a field marked `@transient` (read-back state a step writes, such as `CharacterBody::state`, kept in its type's layout), or an entity tagged `Transient` with its children (a free-fly camera, a debug entity). Everything else described is written (ADR-0078). A field of a data asset or settings type marked `@transient` is code wiring no file holds (`ScriptingConfig::extensions`): it is left out of its type's description altogether (ADR-0084).
*Avoid:* runtime-only, editor-only (which is written but stripped when cooked), hidden, don't-save.

**Editor-only**
A described type an editor package defines for its own organisation (a layer, a group, a folded flag, a cordon): written to the scene file like any component or scene resource, ignored by run-time systems, kept opaque where the package is absent, and stripped by the cooker (ADR-0082).
*Avoid:* editor data section, visgroup (Hammer's), metadata, transient (which is never written).

**Scene instance**
The entities made in a scene from another scene file or a model file, under one root that carries the `Instance` component naming the source. The host's file writes the instance as that reference plus its overrides, so a change to the source reaches every instance that did not override it. *Prefab* is the informal word for a scene file meant to be instanced; there is no prefab asset kind (ADR-0080).
*Avoid:* prefab instance, nested scene, sub-scene, level instance, blueprint.

**Slash path**
How a scene file names an entity inside a scene instance: the instance root's entity id, `/`, then the entity's id in the source, chained through nested instances (`"t3am0/a1pha/m9x1p"`). Ids inside an instance are its source's, repeated in every instance and scoped by its root; a model's are its node index plus one, its meshes' numbered after (ADR-0080).
*Avoid:* entity path, node path (Godot's, by name), fileID chain.

**Model spawner**
The seam (`ModelSpawner`, FenrirAssets) a model source is spawned through when it is instanced. FenrirRenderer registers `SpawnModel` at install so an instanced model draws; with none registered the asset store's `SpawnNodes` spawns its node tree alone (ADR-0080, after ADR-0041's skinning source).
*Avoid:* model loader, importer (which reads the file), model factory.

**Override**
A per-placement difference an instance keeps from its source: a field's value, a component or entity added, a component or entity removed. Written in the host's file against the source entity's slash path from the instance's root (its id, or ids chained through nested instances); never in the source (ADR-0080).
*Avoid:* modification, delta, patch, property override (Unreal's).

**Variant**
A scene file whose single root is an instance of another scene file, so it is that scene with overrides and additions: Fenrir's scene inheritance (ADR-0080).
*Avoid:* inherited scene, derived scene, prefab variant, child blueprint.

**Scene patch**
What a changed scene file or instance source does to a running scene: entities matched by entity id have their written components, parent and order rewritten from the file, new ones are added, ones the file dropped are destroyed with their children, and run-time entities and unwritten components are left alone, but for a Name or Transform the block stops listing, which goes as on a load (ADR-0081).
*Avoid:* scene reload (destroying and recreating, which is the caller's), live sync, diff apply.

**Scene request**
A request to make a scene active or destroy it, by name, asked of the App and applied at the end of the frame, after its last phase, in the order made, so no system sees the active scene change or a scene vanish mid-frame (`App::RequestChangeActiveScene`, `RequestDestroyScene`). Each is checked at its turn: a name that does not exist then, or the active scene to destroy, is refused with a logged error. Creating a scene is not a request: `App::CreateScene` makes an inactive scene at once. C++'s immediate `ChangeActiveScene` and `DestroyScene` are not requests either.
*Avoid:* deferred scene change, scene command, scene transition (a game's fade or loading screen).

**Hot reload**
A file the running app loaded changing on disk and the app taking the change between frames: a data asset or imported asset replaced under its handle with its revision bumped, a scene or instance patched, a script assembly's generation swapped. A development feature, off in a cooked build (ADR-0081).
*Avoid:* live reload, watch mode, auto-refresh.

**App resource**
State a package keeps for the whole app rather than one scene, one value per type, ended with the App (the input devices and the asset store are ones).
*Avoid:* singleton, global, app-wide state (informal).

**Time scale**
How fast game time runs against real time: one value for the whole app, slowing or speeding everything that runs on game time together.
*Avoid:* game speed, slow motion (an effect a game makes with it), per-scene time scale.

**Pause**
The app's game time stopped, apart from the time scale, so resuming restores the scale that was set: no fixed ticks run and frame time reads zero, while unscaled time runs on.
*Avoid:* freeze, a time scale of 0 (pause is its own flag).

**Unscaled time**
Real frame time, ignoring the time scale and pause: what the UI, the renderer's temporal effects and any system that must keep running read.
*Avoid:* real time (alone), wall-clock time.

**FenrirTypes**
The package that holds the engine's type registry and the kinds a described type's fields may have. It knows no file format and no language (ADR-0074).
*Avoid:* reflection package, FenrirReflection, FenrirSerialisation (the tree and format are that package's).

**FenrirSerialisation**
The package that turns a described value into a value tree and back through the type registry, reads and writes that tree as JSON5, applies upgraders and reports located diagnostics. It knows no files, assets or scenes; a game's save files compose it alone (ADR-0079).
*Avoid:* FenrirJson, FenrirText, serialiser (informal), FenrirAssets (which owns the envelope and the doors).

**Value tree**
The in-memory form of a file's contents: objects, arrays, strings, numbers, booleans and nulls, with comments kept as trivia, between a described value and its JSON5 text (ADR-0079). For a C#-typed data asset it is the store's truth, with the managed instance a view of it (ADR-0083).
*Avoid:* DOM, document, AST, JSON object.

**Serialisation bridge**
FenrirSerialisation's `ToTree` and `FromTree` (`FenrirSerialisation/Bridge.hpp`), which turn a described value into a value tree and back through its description's visitor, leaving out every field at its default (ADR-0079). In FenrirSerialisation's code and specs "the bridge" means this. Elsewhere it means Iris's Bridge, the managed assembly.
*Avoid:* serialiser, mapper, reflection layer.

**Tree encoding**
FenrirSerialisation's compact binary form of a value tree, used in memory to hand a data asset between C++ and C#; never written to a text file (ADR-0083).
*Avoid:* wire format, binary JSON, BSON, MessagePack.

**Codec**
The generated pair that turns a data asset class into a value tree and back, emitted per C++ data asset type by the binding generator and per C# data asset type by the scripting source generator (ADR-0083).
*Avoid:* serializer, converter, marshaller, mapper.

**Tree-backed type**
A type in the type registry whose layout C++ does not know, such as a C# data asset type: its description has fields without offsets and a default value tree, and no size, construct, destroy or visitor, and its values are value trees. It may extend a C++ data asset type; a C++ type may neither extend nor hold one (ADR-0083). The asset store holds a data asset of one as its tree and, when it extends a C++ type, a materialised instance of that base, which C++ reads and edits and the tree is composed from.
*Avoid:* dynamic type, runtime struct, managed layout.

**Type registry**
The run-time table of every described type the running engine knows, by canonical name: its role, fields, kinds, defaults, docs and metadata, filled from each package's generated type registration at `Install` and from C# at admission, and emptied of a C# type again by `Unregister`. A file reader, writer or inspector reaches a type's fields only through it, and a component or a scene or app resource through what the registrations hang on it: a `ComponentType`, a resource's find, add and remove (ADR-0074).
*Avoid:* reflection, RTTI, ClassDB, type database.

**Type registration**
The generated C++ a package compiles in that registers its described types with the type registry, written from the package's API description by `tools/generate-type-registry` and committed beside it, as a binding's generated mirrors are (ADR-0074).
*Avoid:* reflection data, type table, registry entry.

**Canonical type name**
The one name a type has in files and in the type registry, in every language: the API description's spelling for a C++ type (`Fenrir::Transform`) and the full name for a C# one (`MyGame.WeaponData`). A renamed type keeps reading under its former names (ADR-0074).
*Avoid:* type id, GUID, class name (a C# spelling of a C++ type).

**Open slot**
A described field whose value may be of any registered type assignable to a named base, chosen per file rather than fixed by the C++ (a tagged union's kinds are fixed). The file writes the value's canonical type name beside it (ADR-0074).
*Avoid:* polymorphic field, variant, any.

**Type version**
The number a described type carries, written beside its name in every file holding a value of it and raised when the type's fields change meaning. A file at an older version is upgraded on load (ADR-0077).
*Avoid:* schema version, format version (the envelope's), revision (the store's count of edits).

**Upgrader**
A function a type registers with the type registry that rewrites a value's tree from one type version to the next, before the tree is read into the struct. Upgraders run in order; there is no downgrade (ADR-0077).
*Avoid:* migration, converter, version hook.

## FenrirEngine physics

**FenrirPhysics**
The engine's physics package: its public API, its components and its systems. An app may leave it out. Nothing in its public interface names, or needs at compile time, the library that simulates underneath.
*Avoid:* physics library, physics engine (both blur it with the physics backend).

**Physics backend**
The third-party library that does the simulation behind FenrirPhysics (Jolt today). Only FenrirPhysics's private code names it, so it can be replaced without changing FenrirPhysics's public interface.
*Avoid:* physics engine, physics library.

**Physics world**
One running simulation, holding the bodies of one scene. Each scene that uses physics has its own; it is paused while its scene is inactive and ends with its scene.
*Avoid:* physics scene, physics system (*system* is ECS logic).

**Rigid body**
An entity the physics world simulates as one solid object that does not deform. Its *motion type* is one of:
- *static*: never moves;
- *kinematic*: moved by game code, pushes dynamic bodies, is not pushed;
- *dynamic*: moved by the simulation.

*Avoid:* physics body, actor.

**Soft body**
An entity the physics world simulates as a deformable object (cloth, jelly).
*Avoid:* cloth (one kind of soft body).

**Character body**
An entity moved by game code through the physics world with character-style rules (walking, slopes, steps), rather than simulated as a rigid body. Game code, in C++ or C#, sets the velocity it should move at, and physics moves it by sliding along whatever is in its way. It has exactly one collider, its own, and other bodies, queries and triggers see that collider as they see a body's. An entity is either a character body or a rigid body, never both. Gravity and jumping are part of the velocity game code sets; physics adds the velocity of the ground it stands on, and of ground it has just left, without changing the velocity game code set. It pushes the loose bodies it walks into, with a limited force, and presses down on what it stands on; loose bodies never push it back, but moving fixed-path bodies (doors, platforms) shove it along. Character bodies block each other without pushing, and one standing on another rides it. A change to its shape (crouching, standing up) takes effect only once the new shape fits where it is; until then it keeps the old shape and reports that it is blocked.
*Avoid:* character controller (as the name of the thing), player body, kinematic character (it is not a kinematic rigid body).

**Carried velocity**
The velocity of the ground a character body last stood on, which it keeps moving with after walking off or jumping, until it lands again or is teleported.
*Avoid:* inherited velocity, momentum, platform velocity (the ground's own velocity while standing on it).

**Ground state**
What a character body was standing on at the end of its last move: walkable ground, steep ground, nothing underneath while touching something (a wall, a ledge), or nothing at all (in the air). With ground under it, it also names the ground's body and collider, where and at what angle it touches, and how the ground is moving. Physics reports it; landing and leaving the ground are changes in it that game code notices, not separate happenings.
*Avoid:* grounded (as a yes/no; there are four states), floor (ground covers any surface underneath).

**Walkable ground**
Ground under a character body no steeper than its slope limit, so it can stand and walk on it, and ride it if it moves.
*Avoid:* floor, flat ground.

**Steep ground**
Ground under a character body steeper than its slope limit: it is supported, but cannot walk up it and does not ride it.
*Avoid:* wall (a wall is touched from the side, with nothing underneath).

**Motion test**
A query that asks how a shape would fare if it were moved, without moving anything: how far it can go along a motion before it is blocked and still stay clear, or which way and how far it must move to stop overlapping what it is in. Game code uses motion tests to build its own movement and to check for room, such as a ledge or headroom.
*Avoid:* move (nothing moves), character query (any shape can be tested).

**Collider**
Geometry attached to a body: one collision shape, placed where its entity is, with a physics material, a collision layer, and optionally marked as a trigger. An entity has at most one; a collider with no rigid body or character body on its entity or above it is static.
*Avoid:* hitbox.

**Compound body**
A rigid body whose colliders sit on several entities: its own and those beneath it that have no rigid body of their own.
*Avoid:* compound shape (the backend's term for the merged geometry).

**Collision shape**
The geometry of a collider on its own, as a value: exactly one kind (box, sphere, capsule, convex hull or triangle mesh) and that kind's dimensions. Convex hull and triangle mesh kinds refer to a *collision mesh*, vertex data that FenrirPhysics prepares once and several colliders may share.
*Avoid:* mesh (for the shape in general), geometry.

**Physics material**
How a collider's surface responds to contact: its friction and restitution.

**Contact**
Two solid colliders of different bodies touching. It begins when they first touch and ends when they separate or one is removed; a body falling asleep does not end it.
*Avoid:* collision (as the name of the state), hit.

**Trigger**
A collider that reports what overlaps it but never pushes anything.
*Avoid:* sensor (the physics backend's word), area (unless a later decision names a trigger volume so).

**Joint**
A link between two rigid bodies, or between a rigid body and the world, that restricts how they move relative to each other. It has exactly one *kind* (hinge, slider, ...) and lives on its own entity, the *joint entity*, which names the bodies it joins; a body may take part in any number of joints. While a joint is enabled, the two bodies it joins do not collide with each other unless it says they may; bodies further along a chain still do.
*Avoid:* constraint (the physics backend's word), connection.

**Joint entity**
The entity a joint lives on. It may be one of the bodies it joins, or any other entity; where it sits does not move the joint.
*Avoid:* joint body, joint node.

**Joint kind**
Which way a joint lets its bodies move relative to each other. One of:
- *fixed*: not at all;
- *ball*: turn freely about a shared point;
- *distance*: keep two points between a shortest and a longest distance (a rod, a rope or a spring);
- *hinge*: turn about one axis (a door);
- *slider*: move along one axis (a drawer);
- *swing-twist*: swing within a cone and twist within a range about one axis (a shoulder).
*Avoid:* point joint (the physics backend's name for ball), joint type (for the idea; the code's enum may say type).

**Rest pose**
The pose of a joint's two bodies in which its anchor on each body coincides: a hinge's angle and a slider's position are zero there, and its limits and targets are measured from it. The rest pose always lies within a joint's limits.
*Avoid:* bind pose, zero pose.

**Breaking (a joint)**
A joint breaks when, in one step, the force or torque it transmits exceeds its *break force* or *break torque*: physics then disables it and announces that it broke. A broken joint is a disabled one, nothing more; enabling it again repairs it.
*Avoid:* snapping, destroying (nothing is removed).

**Joint state**
What a joint did in the last step: the force and torque it carried, and where its bodies sit relative to the rest pose. Game code asks for it when it wants it; it is never stored on the joint. An inactive joint, or one not yet stepped, reads as all zero.
*Avoid:* joint reading, joint feedback.

**Inactive joint**
A joint that does nothing because one of the things it names is not currently a rigid body it can join (gone, never a body, the same body twice, or in another scene). It is kept as it is and becomes active again by itself once both names are valid. Unlike a disabled joint, nobody switched it off; a joint whose bodies all cannot move is not inactive, only idle.
*Avoid:* dormant joint, dangling joint, invalid joint.

**Vehicle**
A rigid body that rolls over the ground on wheels or tracks, driven by driver input game code sets (or, for a *trailer*, towed). Its rigid body, the *chassis*, is the only part of it that collides; its wheels touch the ground without being bodies. It has exactly one *vehicle kind*. Switched off, it is a plain rigid body resting on its chassis.
*Avoid:* vehicle constraint, vehicle controller (the physics backend's words), car (one kind of vehicle).

**Chassis**
A vehicle's rigid body: the entity the vehicle lives on, and the only part of the vehicle that collides with anything.
*Avoid:* hull (the physics backend's word for its shape), vehicle body.

**Wheel**
Where a vehicle meets the ground: it finds the ground beneath it, carries the chassis on its suspension, and drives, brakes and steers. It is never a body, and nothing collides with it; it never stands on a character body. Each wheel lives on its own entity, the *wheel entity*, which names its vehicle and is posed by physics so the wheel can be drawn.
*Avoid:* tyre (only the part that grips), wheel collider.

**Track**
One of a tracked vehicle's two belts, left or right, driving every wheel that sits on it.
*Avoid:* tread.

**Vehicle kind**
How a vehicle is driven. One of:
- *wheeled*: steered by turning wheels (a car, a truck);
- *motorcycle*: two wheels, leaning into turns;
- *tracked*: steered by driving its two tracks at different speeds;
- *trailer*: no engine, only rolling, braking and steering (a trailer, a hand cart).
*Avoid:* tank (for the kind), vehicle type (for the idea; the code's enum may say type).

**Trailer**
A vehicle with no engine, which rolls, brakes and may steer but never drives itself. It is usually towed by a joint to another vehicle's chassis; its brakes are whatever game code sets on it.
*Avoid:* unpowered vehicle, towed vehicle.

**Driver input**
What game code sets on a vehicle to drive it: how hard to drive forward or back, which way to steer, how hard to brake and to pull the handbrake (for a tracked vehicle, each track's speed instead of steering), and, with a manual gearbox, which gear and how far the clutch is pressed. It stays as set until game code changes it; physics never writes it.
*Avoid:* controls, commands.

**Drivetrain**
Everything that turns driver input into turning wheels: the engine, the gearbox (automatic, or manual with gears game code picks), and the differentials or tracks that share the engine's torque out. Brakes and suspension are not part of it.
*Avoid:* powertrain, engine (one part of it).

**Differential**
What shares a vehicle's engine torque between two wheels (or gives one wheel its share), letting them turn at different speeds through a corner. A wheel in no differential is not driven: it only rolls and brakes. A vehicle with no differential at all drives every wheel.
*Avoid:* diff, axle (an axle is where two wheels sit, not what drives them).

**Anti-roll bar**
A link between two wheels' suspensions that resists the chassis leaning in a corner by pushing the less compressed side down.
*Avoid:* sway bar, stabiliser.

**Suspension travel**
How far a wheel can rise from full extension, where it hangs when the chassis is lifted, toward the chassis. A wheel's position is its centre at full extension.
*Avoid:* suspension length (the backend measures from the top of the suspension instead).

**Compression**
How far a wheel has risen from full extension at this moment, never more than its suspension travel. Physics reports it for each wheel.
*Avoid:* suspension length, ride height (the chassis's height, not one wheel's).

**Slip**
How much a tyre is sliding over the ground rather than rolling. Along the wheel, it is how much faster or slower the tyre spins than the ground passes under it. Across the wheel, it is the angle between where the wheel points and where it is going. A tyre grips best at a little slip and slides beyond that.
*Avoid:* skid (one range of slip, past the peak), drift.

**Collision layer**
One of 32 groups a body belongs to (it may belong to several). With its *collision mask*, the layers it collides with, it decides which bodies can touch: two touch only when each one's mask includes a layer of the other.
*Avoid:* channel, group (a *collision group*, bodies that ignore each other, is a separate idea).

**Collision group**
`CollisionGroup`: an optional component on a body entity holding one plain integer game code picks; bodies with the same non-zero group never touch each other, whatever their layers allow, and 0 is no group. A character body's applies to its move; a trigger's is its own entity's. Queries ignore it (physics map ticket "How do general collision groups work?").
*Avoid:* ignore list, exclusion, sub-group, collision exception (Godot's), layer (a *collision layer* decides who may touch; a group removes contact the layers allow).

## FenrirEngine rendering

**Graphics API**
An interface a GPU driver offers: OpenGL, Vulkan, D3D12, Metal.
*Avoid:* backend (a graphics backend is FenrirRenderer's code for one), renderer.

**Graphics backend**
FenrirRenderer's private adapter for one graphics API, or the null backend, which draws nothing. One is chosen when the renderer is installed, and nothing outside FenrirRenderer names it.
*Avoid:* renderer, RHI, driver.

**Graphics device**
The thin, private interface every graphics backend implements: GPU resources, passes and the commands recorded into them. The rest of FenrirRenderer draws only through it.
*Avoid:* RHI, GPU layer, render API.

**Shader container**
The one versioned file `FenrirShaderCompiler` writes per shader program: each stage's compiled output per graphics backend (SPIR-V for OpenGL today), every variant, and the reflection debug builds check layouts against. FenrirRenderer's own shaders are embedded as containers; users' are loaded as assets.
*Avoid:* shader binary, shader cache, effect.

**Shader variant**
One combination of a shader program's `#define` keys (lit or unlit, later skinned), compiled offline into its shader container.
*Avoid:* permutation, specialisation (specialisation constants are a different mechanism, not used yet).

**FenrirShaderCompiler**
FenrirRenderer's build-time executable that compiles GLSL to SPIR-V and writes shader containers, run by the CMake function `fenrir_add_shaders`. It is never linked into the engine.
*Avoid:* shaderc (a Google library), glslc.

**Renderer core**
The middle of FenrirRenderer's three layers: meshes, materials, the draw list, the render graph and its render features, over the graphics device. It knows nothing of the app, scenes or entities; the ECS facade above it reads the scene for it.
*Avoid:* render engine, render backend.

**Draw list**
The plain-data list of what a frame draws, rebuilt each frame from the active scene: one item per draw, with its mesh, material, world matrix and sort key.
*Avoid:* render queue, render world (a copy of the scene kept in sync, which FenrirRenderer does not have).

**Render graph**
The passes of one frame and the GPU resources they use, built and compiled every frame: ordered by render stage and dependencies, unused passes culled, transient targets pooled.
*Avoid:* frame graph, render pipeline.

**Render pass**
One step of the render graph: the resources it uses and how, a render stage, and a function that records its commands.
*Avoid:* pass (alone, when a graphics device pass could be meant), render node.

**Render stage**
Where in the frame a render pass runs, from a fixed list: `Cull`, `Prepare`, `Skinning`, `Shadow`, `DepthPrepass`, `Opaque`, `Background`, `Transparent`, `Debug`, `PostProcess`, `Output`, `Overlay` (ADR-0049, ADR-0050, ADR-0057).
*Avoid:* phase (a *phase* is FenrirApp's, such as `Render`), layer, queue.

**Render feature**
A part of the renderer core that adds render passes to each frame's render graph, such as the background or debug drawing.
*Avoid:* plugin, render module.

**View**
One camera's drawing of the scene in a frame: its chain of render passes, from its scene targets to its output (the window or a texture).
*Avoid:* viewport (the rectangle a view draws into), camera (the component a view comes from).

**Graphics surface**
What a window offers a graphics backend to draw into and present: the OpenGL context today, later a Vulkan surface, an `HWND` or a Metal layer. FenrirWindow creates it on the renderer's request; the backend owns what is built on it, such as a swapchain (ADR-0022).
*Avoid:* swapchain (the backend's, built on a surface), context (alone), canvas.

**Game pass**
A full-screen pass a game adds to the frame at one of the renderer's named points before the tonemap, reading the frame's colour, depth, normals and layer masks it asks for; the renderer runs it, the game writes it.
*Avoid:* render feature (Unity's, and the renderer's internal word), custom pass, post-process (the renderer's own effects after transparents).

**Render layer**
A numbered group of renderers that a game gives a meaning to (outlined, receives decals), so a game pass or a decal can choose the entities it affects.
*Avoid:* layer (alone, beside a UI root's layering), tag, culling layer (a camera's, not yet built).

**Layer mask**
The entities on a render layer drawn by the renderer into a target of a game pass's own, for the pass to read: how a pass chooses which objects it affects.
*Avoid:* stencil (there is none), selection mask, custom depth (Unreal's).

**Particle effect**
What a burst or an emitter plays: the game's description of how its particles are born, move, change and are drawn, run by the renderer on the CPU or the GPU.
*Avoid:* particle system (the whole feature), VFX, effect (alone, beside a game pass or a lens effect).

**Ribbon**
A particle effect's render mode joining one emitter's particles, in the order they spawned, into a camera-facing strip: a trail.
*Avoid:* trail renderer (Unity's), beam.

**Particle emitter**
The component that plays a particle effect from its entity, continuously or once, following the entity as it moves.
*Avoid:* spawner, emitter (alone, beside a light).

**Fog**
A scene's distance and height haze toward the sky, from its `Fog` scene resource: applied to opaque surfaces after the background and to transparents in their own shading, never to the sky.
*Avoid:* mist, haze (informal), atmosphere (the sky's scattering).

**Froxel volume**
A camera's 3D grid of cells along its view, finer near the camera, holding its fog's density and the light scattered in it, built each frame for volumetric fog and read with one lookup per pixel.
*Avoid:* froxel grid (alone, beside the light clusters), fog texture, volume (alone).

**Fog volume**
An entity's box or sphere of extra fog density, with its own albedo and falloff, that volumetric fog adds to the scene's own fog.
*Avoid:* density volume (HDRP's), local fog (alone).

**Decal**
A material projected into a box onto the surfaces inside it, on the render layers it names, during their shading.
*Avoid:* projector (Unity's old word), sticker.

**Main window**
The window FenrirWindow creates first and the foundation renderer draws to; closing it stops the app by default.
*Avoid:* primary window, root window.

**Window mode**
Whether a window is windowed or borderless fullscreen, set when it is made and changeable while it runs.
*Avoid:* display mode (a display's resolution and refresh rate), fullscreen (alone).

**Borderless fullscreen**
A window mode in which the window covers its whole display at the display's own desktop mode, with no border, as opposed to windowed; no display mode is changed.
*Avoid:* fullscreen windowed, exclusive fullscreen (which changes the display's mode).

**MeshRenderer**
The component that makes an entity drawn: one mesh, one material and whether it is visible, one draw. A mesh with several materials is several entities (ADR-0023).
*Avoid:* renderable, model (FenrirAssets' asset), mesh instance.

**Fallback material**
The built-in flat magenta unlit material a `MeshRenderer` draws with when its material is empty or stale, so the mistake shows on screen.
*Avoid:* error material, default material (a default suggests it is meant to be used).

**Material**
A shared `MaterialData` asset saying how a mesh is drawn: a shader, a blend mode, whether it is double-sided, and its material parameters. Many entities name one material by its asset handle (ADR-0024).
*Avoid:* material instance (there are no per-entity overrides), shader (a material names one), effect.

**Material parameter**
One named value in a material, set by name from C++ or C#: a scalar, vector, colour or texture with its sampler. The shader's material set gives each name its place. Its effective value is the material's parameter override, else the shader's parameter default.
*Avoid:* uniform, property.

**Parameter default**
The value a material parameter takes when the material does not set it: what the shader declares with `#pragma fenrir default`, else zero (for a texture: white). The shader compiler checks it and stores it in the shader container's reflection (ADR-0024).
*Avoid:* GLSL default (GLSL block members have none), initial value.

**Parameter override**
A value a material sets for one of its parameters, overriding the shader's parameter default. A material stores only its overrides, and `Reset` removes one. It is not a per-entity override, which would override a material and does not exist yet.
*Avoid:* set value, local value.

**Blend mode**
How a material's pixels combine with what is behind them: `Opaque`, `Masked` (alpha cutoff), `AlphaBlend` or `Additive`. It picks the render stage and whether depth is written.
*Avoid:* alpha mode (glTF's term, mapped onto it), render queue.

**Material set**
Binding set 2 of every material shader: its `MaterialParams` block and textures. Unlike the frame, view and draw sets, its layout is read from the shader container's build-time reflection.
*Avoid:* descriptor set (Vulkan's), material block (only the uniform block in it).

**Camera**
The component that makes a view: its entity's world transform is where it looks from, plus a projection, an order, a viewport, a render target and a background. Every enabled camera in the active scene draws (ADR-0026).
*Avoid:* active camera (there is none; every enabled camera draws), view (what a camera makes each frame), eye.

**Viewport**
The rectangle of its render target a view draws into, given as fractions of the target from its top-left corner.
*Avoid:* view (the drawing itself), screen rect, scissor.

**Render target**
Where a view's output goes: a window, or an image asset made with a size but no pixels, which materials and the overlay sample like any image (ADR-0026). An image 2D target draws into the same images, which may also be linear there (ADR-0060).
*Avoid:* render texture (no separate type), framebuffer, scene targets (a view's own intermediate colour and depth).

**Exposure**
A camera's brightness setting in EV stops, applied in its view's `Output` before the tonemapper: the linear colour times 2^exposure, so each +1 doubles it (ADR-0049).
*Avoid:* gain, brightness, EV (alone, as the setting's name).

**Look**
How a camera turns the scene's light into its picture, one plain value on it (`Camera::look`, a `CameraLook`, ADR-0059): its exposure, tonemapper, bloom, anamorphic streaks, lens flare and dirt, colour grade, chromatic aberration, vignette and film grain. Copying it gives another camera the same look.
*Avoid:* post-process settings, post-process profile, camera effects (the effects are its parts), environment (Godot's word, which also holds the sky and fog).

**Tonemapper**
How a view's `Output` maps its exposed HDR colour into the [0, 1] its render target stores: `AgX` (the default), `PbrNeutral`, `Aces`, or `None`, which clamps (ADR-0049).
*Avoid:* tone curve, colour grade (the grade set before it), tonemapping operator.

**Colour grade**
The part of a camera's look set in its view's `Output` on the exposed scene colour before the tonemapper (`CameraLook::colourGrading`, ADR-0059): white balance, contrast around mid grey, split toning, saturation and the ASC CDL, in that order. Identity by default.
*Avoid:* LUT (a baked look, not yet supported), colour correction, post-process volume (the settings live on `Camera::look`).

**Chromatic aberration**
Colour fringes towards a view's edges, as a lens bends each wavelength by its own amount: its `Output` reads each channel of SceneColor at its own point, red moved outwards and blue inwards by its camera's `look.chromaticAberration.intensity` of the half-diagonal at the corners, the centre as it is (ADR-0059).
*Avoid:* colour fringing (what it looks like, not the effect), lateral colour, RGB split.

**Vignette**
A view darkened towards its corners, as a lens's falloff darkens them: its `Output` multiplies the exposed linear colour by a falloff from its centre before the colour grade and the tonemapper, set by its camera's `look.vignette` (ADR-0059).
*Avoid:* lens shading, edge darkening.

**Film grain**
Noise its `Output` adds to a view after the tonemapper, in the range the viewer sees, weighted towards the mid-tones as film grain shows, and moving each frame: its camera's `look.filmGrain` (ADR-0059).
*Avoid:* noise (alone), dither (a different thing, for banding).

**Bloom**
Bright pixels bleeding light into their surroundings: a view's SceneColor blurred over ever wider areas and mixed back into it before `Output` by its camera's `look.bloom.intensity`, with no threshold, keeping the scene's energy (ADR-0049).
*Avoid:* glow (what bloom looks like, not the effect), bright pass or threshold (there is none), lens flare (a different effect).

**Anamorphic streaks**
Bright pixels drawn out into long, thin horizontal lines, as an anamorphic lens draws them: a horizontal-only blur chain from bloom's first level, mixed into SceneColor after the bloom by its camera's `look.anamorphicStreaks.intensity`, times a tint at unit luminance, with no threshold, keeping the scene's energy (ADR-0059).
*Avoid:* streak filter, star filter or starburst (a different, per-light effect), lens flare (ghosts and a halo, a different effect).

**Lens flare**
Ghosts of a view's bright parts mirrored through its centre along the line from them, and a halo ring, each colour fringed apart, as light reflecting between a lens's elements draws them: John Chapman's pseudo lens flare, read from bloom's second level and mixed into SceneColor after the streaks by its camera's `look.lensFlare.intensity`, with no threshold, keeping a flat view as it is (ADR-0059).
*Avoid:* starburst or sprite flare (per-light effects placed by a light's screen position, not built), glare (what a bright sky's flare looks like, not the effect).

**Lens dirt**
A greyscale image of the smudges and dust on a camera's lens, stretched over its view, which raises each pixel's share of the bloom and the lens flare where it is bright, so a bright light lights up the dirt: its camera's `look.lensFlare.dirt`, scaled by `lensFlare.dirtIntensity`, the share held at or below 1 so the mix stays a blend (ADR-0059).
*Avoid:* dirt mask, lens texture.

**Punctual light**
A `PointLight` or `SpotLight`: light from one point, falling with the square of the distance and windowed to zero at its `range`, any number per scene, written each frame into set 0's light buffer that `Fenrir/Lighting.glsl` loops over, by its pixel's light cluster (ADR-0048). The name is glTF's (`KHR_lights_punctual`).
*Avoid:* local light, dynamic light (the sun moves too), area light (a rect light, which has a size).

**Rect light**
A `RectLight`: a glowing rectangle centred on its entity, one- or two-sided, whose light is its radiance over its area, shaded with linearly transformed cosines so its highlights take its shape and blur with roughness, unshadowed, any number per scene, written into the same light buffer after the punctual lights (ADR-0048).
*Avoid:* area light (the general term: discs, tubes and spheres are left for later), quad light, emissive light (an emissive material lights nothing).

**Light cluster**
One cell of a view's frustum, a tile of its viewport (16 x 9 across it) by a slice of depth (24, spaced exponentially), and the list of punctual and rect lights whose range reaches it, which a compute pass makes each frame and each pixel in it lights by (ADR-0049).
*Avoid:* froxel (the volumetric term), tile (the 2D cell alone, as in tiled forward), light grid.

**Golden image**
A small PNG committed beside the GL tests, the frame a test scene should draw, which the test's frame is compared with under a perceptual tolerance. It changes only when the tests are run with `FENRIR_UPDATE_GOLDENS=1` (ADR-0049).
*Avoid:* snapshot, reference image, screenshot test.

**Tangent stream**
A mesh's optional per-vertex tangents, each a unit direction along its UVs' U with the bitangent's sign in `w`, kept from a model file that has them (glTF's are MikkTSpace) and never generated. `builtin:lit` lays its normal map in their frame, and in the derivative frame for a mesh without them (ADR-0048).
*Avoid:* tangent space (the frame they make, not the data), binormals (FBX's word for what the sign stands in for), TBN.

**Derivative frame**
The tangent frame `builtin:lit` builds per pixel from the screen-space derivatives of the position and UV0 (Schueler's cotangent frame) for a mesh without a tangent stream; it needs no mesh data, but follows the triangles' UVs rather than an artist's baked tangents.
*Avoid:* screen-space tangents, cotangent frame (alone), generated tangents (nothing is generated on the mesh).

**Sky**
The scene resource saying what is drawn behind everything and what light reaches every surface from all around: a solid colour, a skybox or a panorama. A camera can override what is drawn with a colour, but not the light.
*Avoid:* environment, ambient light (the sky is the scene's ambient light), clear colour (one of its forms), skydome.

**Sky light**
The optional scene resource (`SkyLight`) that lights the scene with a sky other than the one drawn behind it: a neutral colour, say, under a skybox chosen for its look. Without one the scene is lit by its Sky. One sky lights the scene either way.
*Avoid:* ambient light, ambient override, environment lighting.

**Sky image**
A cubemap or panorama a Sky can name, prepared into a cube texture that the Background pass draws and the sky's light is filtered from. A panorama's cube texture is drawn from it on the GPU; a cubemap's is the cubemap itself.
*Avoid:* environment map, skybox texture.

**Panorama**
An HDR image wrapping the whole sphere around the viewer, its width twice its height (equirectangular). A sky made from one is a *panorama sky*.
*Avoid:* HDRI, environment map, light probe, equirect.

**Light**
A component that lights the scene from its entity: a *directional light* (the sun; one per scene, shining along its entity's -Z), a *point light* (from its position in every direction), a *spot light* (from its position along its -Z, within a cone) or a *rect light* (from a rectangle facing its -Z, one-sided or two-sided). A scene can hold any number of point, spot and rect lights.
*Avoid:* lamp, area light (a rect light is one shape of it), light source.

**Instance list**
An asset holding the placements of many copies of one mesh, each a transform relative to the entity that draws them and an optional colour. An `InstancedMeshRenderer` draws one, with no entity per copy.
*Avoid:* instance buffer, multimesh, batch.

**Frustum**
The volume a view sees, as the planes that bound it in world space: `Math::Frustum` (FenrirMath, public, ADR-0057), built from a reversed-Z view-projection, five planes for a perspective view whose far plane is at infinity and six for an orthographic one, with a sphere test and a box test that moves a box's eight corners by a matrix and keeps the box unless every corner is outside one plane. `Renderer::GetFrustum` gives a camera's; the renderer leaves every item or instance list whose world bounds are outside it out of the view on the CPU, and the cull pass repeats its tests on the GPU over each remaining opaque or masked copy (`RendererConfig::gpuCulling` turns that half off).
*Avoid:* view volume, clip volume, culling planes.

**Indirect draw**
A draw whose arguments the GPU reads from a buffer of commands (`DrawIndexedIndirectCommand`: index count, instance count, first index, base vertex, base instance) rather than from the command list: `CmdDrawIndexedIndirect` names the buffer, an offset, how many commands and their stride, and a pass declares `IndirectRead` on the buffer. The cull pass writes the commands a view draws (ADR-0057).
*Avoid:* GPU draw, GPU-driven draw, draw call. A *multi-draw* is one indirect draw of many commands.

**Cull pass**
The compute pass, one per view and per *shadow view* and first in the frame (the `Cull` stage), that decides which of the view's *candidates*, its opaque and masked runs' items and instance list copies, are drawn (ADR-0057), run a second time after the prepass's first draws, in the `DepthPrepass` stage, for *occlusion culling*: it copies each run's *command template* (its indirect command with no instances) over the view's command buffer, then counts each candidate it keeps into the command of the *level of detail* it chooses for it (the coarsest whose error projects under `RendererConfig::lodErrorPixels` at the candidate's distance, one command per run and level) and writes the candidate's entry into the view's *indirection*, one `(record, copy)` per instance drawn, declared in `Fenrir/Draw.glsl` as `fenrirVisible` and read by its `CurrentDraw()` at the instance's index. A *group table* entry per 64 candidates names a work group's run, so one dispatch culls the view; a *level table* entry per command template holds its level's error, which level of its run's it is, which the pass chooses by, and how many instances a kept candidate draws as (six for a point light's instanced faces). At the frame's end the view's commands are copied into a *readback ring*, read `FramesInFlight` frames later into `RendererStats::instancesDrawn` and `drawnByLod`; `Renderer::SetCullingFrozen` keeps each camera's planes while its view follows it.
*Avoid:* culling shader, visibility buffer (that is another technique), compaction pass.

**Occlusion culling**
Dropping, per camera, the candidates wholly behind what the camera already sees (ADR-0057; `RendererConfig::occlusionCulling`, on by default; `Renderer::SetOcclusionCulling`), in two phases of the *cull pass*: the first keeps the candidates *visible* last frame (a word per candidate the second phase writes, kept while the camera's candidates keep their order, identity and count), the depth prepass draws them, the camera's *Hi-Z pyramid* is built from that depth, and the second tests every candidate inside the frustum by its box's screen rectangle against the pyramid level whose texels cover it in at most 2 x 2, drawing what shows and was not drawn. `RendererStats::drawnByPhase` counts each phase's draws. Shadow views never cull by occlusion.
*Avoid:* occlusion query, Hi-Z culling (the test is one part of it), visibility buffer, the GTAO sense of "occlusion" (ambient occlusion is a lighting term).

**Hi-Z pyramid**
A camera's pyramid of depth (ADR-0056, ADR-0057): an RG32F texture at the view's size with a full mip chain, red the nearest and green the farthest reversed-Z depth of each texel's footprint, level 0 the prepass's depth (the nearest and the farthest of each pixel's samples under MSAA) and each level below the largest nearest and the smallest farthest of the 2 x 2 texels above it, the third row or column folded into the last texel where a level's side is odd. Built by `HiZ` fragment passes, one a level: after the prepass's first phase for *occlusion culling*, and again from the complete depth for a reflecting camera's `ReflectionTrace`, which marches its nearest depth; a reflecting camera keeps two, swapping each frame, so last frame's survives.
*Avoid:* depth mipmap, HZB (write it out), Z-buffer pyramid.

**Shadow view**
One cascade of a camera's sun shadow, one shadowed spot light's atlas tile, or one shadowed point light's cube, as a view of the *cull pass* (ADR-0057): each gets a cull of its own over the *shadow candidates* (the opaque and masked runs whose renderer casts), against the light's volume rather than a camera's frustum (a cascade's box with its near plane left open, `Core/ShadowViews.hpp`'s `CascadeCullVolume`; a spot light's cone; a point light's range sphere, `WithinRange`), choosing each caster's *level of detail* by the camera the shadows are for, never by the light, and the shadow passes draw from its command buffer. A point light's six faces draw from its one cull. Shadow views never cull by occlusion.
*Avoid:* light view, shadow camera, light frustum (a point light has none).

**Shadow cascade**
One of the directional light's shadow maps for one camera: an orthographic view along the light round a slice of the camera's view, nearer slices smaller and so sharper, out to the light's shadow distance. Each is a sphere snapped to whole texels, so its shadows hold still as the camera moves and turns (ADR-0050).
*Avoid:* split (the depth where one cascade gives way to the next), CSM level, shadow LOD.

**Shadow atlas**
One depth texture holding several shadow maps side by side, each drawn into its own tile: a camera's cascades, or every shadowed spot light's (ADR-0050).
*Avoid:* shadow texture array, shadow page.

**Point shadow cubes**
One cube array of depth, a cube for each point light the budget lets cast, each face holding the distance from its light to the nearest caster over the light's range (ADR-0050).
*Avoid:* point shadow maps, omni shadow map, shadow cubemap atlas.

**Shadow pool**
The shadow maps one kind of light may cast into, kept across frames and sized by its budget (the spot shadow atlas, or the point shadow cubes), with each frame's choice of which lights of that kind get them: those nearest any camera, the rest unshadowed and warned about once (ADR-0050).
*Avoid:* shadow cache, shadow manager, shadow budget (the number the pool is sized by).

## FenrirEngine debug drawing

**FenrirDebugDraw**
The engine's debug-drawing package: the shapes and text game code and other packages ask to see, kept per scene as plain data with no GPU code. FenrirRenderer draws them; FenrirPhysics is one of the packages that draws into it (ADR-0025).
*Avoid:* gizmos (Bevy's name; an editor's gizmos are handles you drag), debug renderer, line batcher.

**Debug draw item**
One shape or piece of text in a scene's debug drawing, kept for its duration: once, some seconds, or until cleared.
*Avoid:* debug line (one kind of item), primitive, gizmo.

**Debug group**
A named set of debug draw items that is shown, hidden or cleared together, such as physics's.
*Avoid:* category (physics's categories choose what it generates), layer, channel.

**On-screen message**
Debug text stacked in a corner of the window, newest first, which a later message with the same key replaces.
*Avoid:* log (FenrirLogger's), toast, notification.

## FenrirEngine 2D drawing

**FenrirDraw2D**
The engine's package of 2D draw data: plain data with no GPU code, knowing no renderer or UI. UI libraries and FenrirPainter's painter produce it; FenrirRenderer draws it (ADR-0027).
*Avoid:* UI renderer, canvas (other engines' painter surface), UI backend.

**2D draw list**
`DrawList2D`: one batch of 2D drawing as plain data: vertex and index bytes, 2D pipeline descriptions, and commands (draws with textures, a scissor and an index range, and the begins and ends of offscreen groups), in local logical coordinates. The same list can be shown on screen, in a texture or in the world; the target decides where.
*Avoid:* draw list (alone: the frame's 3D one), draw data (other UI libraries'), display list.

**2D pipeline description**
A plain value saying how a 2D draw list's triangles are drawn: shader, vertex layout, index type, blend mode, input colour space and blend space. The renderer makes and caches a device pipeline from it.
*Avoid:* material (a 3D asset), pipeline handle (the device's).

**2D target**
Where FenrirRenderer's 2D render feature draws a 2D draw list, supplying the transform from local to clip space, depth and how a scissor is realised. The window overlay, the image 2D target (a list drawn into an image asset, ADR-0060) and the world-space 2D target are built.
*Avoid:* render target (a camera's image), canvas, layer.

**World-space 2D target**
A quad in the scene a 2D draw list is drawn on: an entity with `WorldQuad2D` (its size in world units and logical units per world unit), drawn among each view's transparent items with no hardware scissor, its clips the painter's per-pixel ones (ADR-0060). A UI root on one is a world root.
*Avoid:* world canvas, billboard (it turns only if the game turns it), screen (the image root's quad in UIDemo).

**Overlay layer**
The integer a 2D draw list is submitted to a window's overlay with: layers draw lowest first, and debug screen text draws above them all.
*Avoid:* z-order, render stage (`Overlay` is the stage they all draw in), sort key.

**Offscreen group**
A run of a 2D draw list's commands drawn into an image of their own and then composited back as one: with an opacity, a blend mode, a filter, or as a mask (ADR-0060). Groups nest.
*Avoid:* layer (an overlay layer is an ordering integer; Skia's and Vello's "layer" is this), render pass, surface.

## FenrirEngine painting and UI

**Painter**
The recording API of FenrirPainter: a value that takes paths, shapes, images and text with a paint, a transform and a clip, and appends them to one 2D draw list. It keeps nothing between frames.
*Avoid:* canvas, draw context, graphics (a `Graphics` in other engines draws straight to the GPU).

**Paint**
How a fill or a stroke is coloured: a solid colour, a gradient or an image, with its own transform.
*Avoid:* brush (XAML's word for the same), shader (an asset here), style (a stylesheet's).

**Element**
One node of FenrirUI's tree: it has a parent, children, classes, a resolved style and a laid-out rectangle, and it is what markup tags and stylesheet selectors name.
*Avoid:* panel (s&box's word, and a container here), widget, control (a built-in element with behaviour, such as a button), node (an ECS entity's scene word).

**UI root**
An element tree of its own with the 2D target it draws into and its scale rule. A window's overlay, an image and a quad in the world each hold their own.
*Avoid:* canvas, document (markup loads into a root, it is not the root), screen.

**Element id**
`ElementId`: an index and a version naming one element of a UI root, stale once the element is removed. It is not an entity.
*Avoid:* handle (Iris's term), node id, entity.

**Control**
A built-in element with behaviour of its own, such as a button, slider, scroll view or text entry, styled by the default stylesheet a game replaces.
*Avoid:* widget, component (an ECS term), element (the general node).

**Markup document**
A file of element tags, attributes and includes that loads into a UI root as elements. It carries structure and ids, never logic or bindings.
*Avoid:* layout file (layout is what Yoga computes), template (an include is a file, not a parameterised template), UXML, RML, XAML.

**Stylesheet**
A file of CSS rules, custom properties, keyframes and font faces that FenrirUI matches against elements to resolve their style.
*Avoid:* theme (Godot's resource; the default stylesheet is the engine's only theme opinion), SCSS, USS, skin.

**Scale rule**
How a UI root maps its UI units to its target's logical units: by default so that 1080 UI units span the target's pixel height, or one to one with the target's logical units.
*Avoid:* DPI scale (the window's content scale, one of its inputs), zoom, reference resolution.

**UI event**
`UIEvent`: the engine event a UI root sends once, at its target element, for each click, press, release, hover, scroll, key, text, focus, blur, change, submit or cancel (ADR-0065). Systems read it through an event reader.
*Avoid:* UI message, signal, DOM event.

**UI listener**
C++ attached to one element for one kind of UI event, called when the event happens to the element or bubbles up to it from an element under it, until one stops its propagation. Unlike an event reader, it is called at the time; C# reads the UI event instead.
*Avoid:* handler, callback, delegate.

**Paint stage**
The work `UIRoots` runs each frame after every UI root has laid out and before any paints (`UIRoots::AddPaintStage`), lowest order first: it paints into elements through `UIRoot::PaintInto`, whose painter draws under the element's transform and clips into a list of the element's own, which the root's paint appends after the element's boxes and before its children. C# systems join it as the extension stage `Fenrir.UI.Paint` (`UIStages.Paint`) and paint through the Painter facade (ADR-0039, ADR-0061).
*Avoid:* render stage (the renderer's), paint pass (the root's painting of its tree), draw callback.

**Focusable**
Of an element: a click on it or under it, Tab and Shift+Tab, a gamepad direction and code can give it the focus, which sends it keys and text. Elements are not focusable until made so; the controls make themselves focusable.
*Avoid:* tab stop, selectable (Unity's).

**Gamepad navigation**
Moving a UI root's focus with the D-pad or the left stick to the focusable element nearest in that direction, with A activating and B cancelling, while the root has the focus (ADR-0065).
*Avoid:* spatial navigation (the web's name), selection (Unity's).

**Pointer ray**
The ray, in world space, a game gives a world root each frame with its button's state (`UIRoot::SetPointerRay`): the root meets it with its quad and hit-tests there. Which camera and cursor, or controller, it comes from is the game's choice (ADR-0057's line).
*Avoid:* raycast (physics's), pick ray (the renderer's picking), cursor (the window's mouse, or the virtual cursor).

**Virtual cursor**
A per-root switch that turns the left stick into pointer motion and A into a left click, drawn as the root's `virtual-cursor` element.
*Avoid:* gamepad mouse, fake pointer.

**Razor component**
A C# class compiled from a `.razor` file, whose markup and `@code` describe the elements it keeps in a UI root. One managed object per mounted instance, holding UI-local state only (ADR-0067, ADR-0068). Always say *Razor component*: a bare *component* is the ECS's.
*Avoid:* panel (s&box's), view, widget, component (alone).

**Mount**
To place a Razor component into an element of a UI root, which builds it there and keeps it until it is unmounted, its host or root goes, or its script generation is released. (An asset root is never "mounted".)
*Avoid:* attach, spawn, instantiate.

**Razor dispatcher**
The shipped C# stage systems that run every mounted Razor component, one in `Fenrir.UI.Build` and one in `Fenrir.UI.Paint`: they run the Razor components' handlers for the frame's UI events, rebuild the ones that need it, and call their paint overrides (ADR-0068).
*Avoid:* renderer (Blazor's word, and the engine's renderer), UI manager.

**Build stage**
FenrirUI's hosted work at the start of each frame's styling, before transitions and the cascade, in which elements are made and changed for that frame's layout. C# systems join it as the extension stage `Fenrir.UI.Build`, and the Razor dispatcher runs there.
*Avoid:* update stage, render tree pass.

**Scope class**
The class every element a Razor component builds carries, its mounted host included, and which its scoped stylesheets require on every rule's last selector, so that a Razor component's styles reach only its own elements unless `::deep` says otherwise (ADR-0070).
*Avoid:* scope attribute (Blazor's), CSS module.

**FenrirAssets**
The engine's asset package: loads files into plain CPU-side data and owns it behind asset handles. It has no GPU code; FenrirRenderer and animation each turn its data into their own form (ADR-0021).
*Avoid:* resource manager, asset server, asset database (cooking and an editor database are out of scope).

**Asset**
One piece of plain data FenrirAssets holds: a mesh, image, material, skeleton, clip, font, shader container, model or data asset, loaded from a file or added from code.
*Avoid:* resource (Iris and physics use it otherwise), file.

**Data asset**
An asset of a type the game defines: a plain struct of described fields (numbers, text, lists, nested structs, handles to other assets) in a file of its own, shared by everything that names it by handle. A data asset type may extend one other, and a field typed by a base accepts a file of any type extending it (ADR-0075).
*Avoid:* resource, scriptable object, data table, blueprint, config, definition, archetype.

**Asset handle**
`AssetHandle<T>`: a typed index plus generation naming an asset. Plain data that keeps nothing alive; once its asset is freed, the generation no longer matches and users skip it. Each binding has its own (C#'s `AssetHandle<T>` is laid out the same), so it is a *bound type*, and a native function takes or gives one by pointer like any struct of two fields (ADR-0044, as amended by the asset-handles spec); a native that serves every kind at once takes the kind and a kind-neutral handle instead.
*Avoid:* reference, pointer, asset id, packed handle (the 64-bit form natives once took).

**Asset owner**
The app or a scene, named when an asset is loaded or added. An asset is freed when its last owner ends, or when it is unloaded explicitly.
*Avoid:* reference count, scope.

**Asset path**
An asset's one identity in files and in the store: its path relative to the asset root, with `#label` for a sub-asset or `builtin:` for an embedded one. A reference in a scene file or data asset is an asset path; moving a file means rewriting the paths that name it (ADR-0076).
*Avoid:* asset id, GUID, uid, resource path, key (the store's word for the same string).

**Asset root**
The directory relative asset paths resolve against, set in `AssetsConfig`; by default `assets/` beside the executable, or where the project file says.
*Avoid:* content directory, mount, virtual file system.

**Project file**
`<name>.project.json5` at the project root: each package's Install config by canonical type name, layered over code defaults by a platform file, a per-developer local file and the command line, read before any package is installed. Not an asset: no handle, no hot reload (ADR-0084).
*Avoid:* .feproj, project settings asset, ini, config file (informal).

**Import sidecar**
`<source>.import.json5` beside a model or image: an importer's described options (scale, axes, sub-assets to keep, colour space, mipmaps), nothing required, defaults when missing, never an identity (ADR-0084).
*Avoid:* .meta, .import (Godot's), import settings, asset metadata.

**Asset source**
The store's private seam that answers "the bytes at this asset path" and "does this path exist": a directory under the asset root in development, a pack beside or inside the executable when cooked. Everything above it loads by path and cannot tell which (ADR-0085).
*Avoid:* mount, virtual file system, pak reader, asset provider.

**Cooked form**
A shipped game's data: the same value trees in the binary tree encoding, imported assets pre-baked, transient, editor-only and per-developer data stripped, read through the same doors from a pack. Designed for by the serialisation map, specified by a later effort (ADR-0085).
*Avoid:* binary format (it is the tree encoding), export, build output, bundle.

**Model**
The asset a model file loads as: its whole node tree, bones included, pointing at its meshes, materials and skeletons, and its clips.
*Avoid:* scene (FenrirScene's), prefab.

**Sub-asset**
An asset inside another asset's file, loadable on its own by label: a model's `hero.fbx#Run`, or a data asset embedded in a data asset file.
*Avoid:* sub-resource, embedded asset.

**Envelope**
The one shape every text file the engine writes has: the file format's version, the value's canonical type name and type version, the value's fields, and its embedded sub-assets by name. A scene file and a settings file are envelopes like any data asset's (ADR-0077).
*Avoid:* header, wrapper, document.

**Format version**
The envelope's own version, raised only when the envelope's shape changes; a type's changes raise its type version instead (ADR-0077).
*Avoid:* file version, schema version.

**Level of detail**
One of a mesh's coarser triangle lists over its own vertex streams (`MeshLod`), with the greatest distance in local units by which it departs from full detail, its *error*. Level 0 is the mesh's own indices, with error 0; `MeshData::lods` holds the rest, coarser and with a larger error each. `GenerateLods` makes them through meshoptimizer; the renderer picks the coarsest whose error projects below a pixel threshold (ADR-0057).
*Avoid:* LOD mesh (a level is not a mesh of its own), LOD group, mip (for geometry).

## FenrirEngine animation

**FenrirSkeleton**
The engine's skeleton package: each skeleton's runtime pose, bone lookup, pose modifiers, finalisation and bone attachments. It works without animation. FenrirRenderer reads it only through the skinning source, knowing neither it nor FenrirAnimation (ADR-0028, ADR-0041).
*Avoid:* rig, armature (Blender's).

**FenrirAnimation**
The engine's animation package: plays and blends clips into a skeleton's base pose. It has no GPU code and needs no renderer (ADR-0028).
*Avoid:* animator (as the package's name), animation system.

**Bone**
One node of a skeleton, named by its stable index in the skeleton's parents-first order and found by name. Bones are entries in arrays, not entities.
*Avoid:* joint (a *joint* is a physics constraint between two bodies), node (a model's), socket.

**Engine name**
A bone's unique name in its skeleton: its source name, suffixed `#2`, `#3`… on a repeat (ADR-0031). `FindBone` looks it up exactly; gameplay code, which can see the suffixes, names bones by it.
*Avoid:* bone ID, unique name.

**Source name**
A bone's name as its file gives it, which may repeat or be empty. Lookups use the engine name; the source name only says whether a name is ambiguous.
*Avoid:* original name, file name.

**Bone name match**
How a clip channel or a bone mask entry, written against some other file, finds a bone by name: the bone with that engine name, unless its source name repeats in the skeleton, when the match is ambiguous and finds nothing (`SkeletonData::MatchBoneName`, ADR-0031).
*Avoid:* bone lookup (that is `FindBone`'s exact one), fuzzy match.

**Bone weight**
How much one bone moves one vertex of a skinned mesh; each vertex has at most four.
*Avoid:* joint weight, influence (alone), skin weight.

**Clip**
An asset of keyed bone transforms over time in seconds, plus timed clip events. It binds to skeletons from its own file by source identity and to others by bone name, so it plays on any skeleton whose bone names match (ADR-0031). Playback runs from 0 to its last key's time, its duration.
*Avoid:* animation (alone), take, sequence, action (Blender's).

**Skeleton entity**
The entity that carries a skeleton instance's `SkeletonPose`. Skinned meshes and bone attachments name it.
*Avoid:* rig entity, armature, root bone (a bone, not an entity).

**Skeleton pose**
`SkeletonPose`: the plain component naming one skeleton instance, whose mutable pose FenrirSkeleton holds as arrays indexed by bone: the base pose, the final pose, model-space matrices and the skinning palette. Model space is relative to the skeleton entity, never including its `Transform`; a bone's world matrix is the skeleton entity's world matrix times its model matrix. The skeleton asset it instances, `SkeletonData`, never changes (ADR-0031).
*Avoid:* skeleton instance (alone), rig state.

**Synthetic owner**
A node the importer adds to a model so that each skeleton has its own skeleton entity when several would otherwise share one node.
*Avoid:* dummy node, helper node (FBX's).

**Ordinary node**
A model node that is not a bone; it is spawned as an entity, and follows a bone through a bone attachment when it sits below one.
*Avoid:* non-bone (as a noun), empty.

**Rest pose**
A skeleton's local bone transforms as the file authored them; a new instance starts in it. It need not match the bind pose.
*Avoid:* default pose, T-pose, bind pose.

**Bind pose**
The pose a skeleton's meshes were skinned in, given by its inverse binds; at it, every skinning palette matrix is the identity.
*Avoid:* rest pose, reference pose.

**Skeleton bind space**
The space skinned vertices are stored in: the skeleton entity's model space with the skeleton in its bind pose. Every importer normalises into it (ADR-0031).
*Avoid:* mesh space (a mesh node's own), bind-shape space.

**Base pose**
A skeleton's local bone transforms as animation produced them, before any pose modifier. Powered ragdolls drive towards it.
*Avoid:* animated pose (ambiguous once modifiers exist), rest pose, bind pose.

**Final pose**
A skeleton's local bone transforms after every pose modifier; finalisation derives model-space matrices and the skinning palette from it.
*Avoid:* output pose, blended pose.

**Pose modifier**
Code that changes a skeleton's pose after animation, in order: IK, procedural posing, ragdoll blending, gameplay adjustments. It runs in the `Modify` pose stage and writes pose targets through a pose edit, each resolved into the final pose at once, so later modifiers see earlier ones' results (ADR-0033).
*Avoid:* override (the first modifier's kind, not the general term), post-process, constraint (physics's sense).

**Pose target**
`Target`: one write a pose modifier makes to a bone: a transform in local, model or world space, a mask of translation, rotation and scale, and a weight. It is met when written, not held against later moves of the bone's ancestors.
*Avoid:* goal, effector (IK's), constraint.

**Pose edit**
`PoseEdit`: a pose modifier's only access to one skeleton instance's final pose while it is built: reads of the base, local and model-space pose and writes of pose targets. Valid only during the modifier call that opened it.
*Avoid:* pose handle, pose context.

**Pose pipeline**
FenrirSkeleton's ordered pose work each frame, on the active scene: reconcile, `Animate`, prepare, `Modify`, finalise, attach, `Late`. Its order does not depend on which packages are installed first (ADR-0033). A tick-posed skeleton also runs reconcile, `Animate` and a base finalise in each `PreTick`, and its frame pipeline blends the last two tick poses in place of `Animate` (ADR-0040).
*Avoid:* animation update, pose graph.

**Pose stage**
One of the pose pipeline's public steps that others add work to, `Animate`, `Modify` or `Late`, each hosted in an app phase (all in `PostUpdate`, and `Animate` also in `PreTick` for tick-posed skeletons, ADR-0040) and ordered within by an order number.
*Avoid:* phase (FenrirApp's), render stage (the renderer's), pass.

**Skinning palette**
One matrix per bone (model-space × inverse bind) that skinned vertices are moved by; one per skeleton instance, shared by every mesh skinned to it, built lazily for the current pose generation. The renderer uploads it as rows of 3×4 affine matrices (ADR-0035).
*Avoid:* bone-matrix buffer (the renderer's upload of it), joint matrices.

**Compute skinning**
The renderer skinning each skinned mesh once a frame, in a compute pass before any view's, into a skinned vertex buffer that every pass then draws rigidly; with it off, each draw skins its mesh again in its vertex stage, under the shader's `SKINNED` variant (ADR-0050).
*Avoid:* GPU skinning (both kinds are), pre-skinning.

**Skinning source**
`SkinningSource`: the interface, declared in FenrirAssets, through which the renderer reads a skeleton instance's state, pose generation, skinning palette and model matrices, and spawns a model's skeletons. FenrirSkeleton registers its implementation at install; with none registered, rigid meshes still draw and skinned draws are skipped (ADR-0041).
*Avoid:* skeleton service, pose provider, animation backend.

**Pose generation**
A number FenrirSkeleton advances whenever a skeleton instance's final pose changes or the instance is rebuilt, never repeated within a scene; moving the skeleton entity does not advance it. Caches of a pose (the palette, the renderer's upload) are keyed by it (ADR-0035).
*Avoid:* pose revision (an asset's revision is another thing), frame number, dirty flag.

**Pose override**
`PoseOverride`: FenrirSkeleton's first pose modifier, at `ModifierOrder::Override`: persistent pose targets per bone, set and cleared from outside the pipeline and written each frame in bone order, scaled by override weights (ADR-0033, ADR-0038).
*Avoid:* modifier (the general term), ragdoll blend.

**Override weight**
A per-bone scale, default 1, that gameplay sets on a skeleton instance to say how much its pose override entries count, apart from the entries themselves; set per bone or over a subtree, latest assignment winning (ADR-0038).
*Avoid:* blend weight (pose blending's), physics weight, influence.

**Ragdoll**
`Ragdoll`: a component on a skeleton entity (one per skeleton) naming the collision group, root body and state of the ragdoll bodies that follow and drive its bones. The bodies and the joints between them are ordinary rigid bodies and joints (ADR-0053).
*Avoid:* rig, physics asset, physical skeleton.

**Ragdoll body**
`RagdollBody`: a component on a rigid body entity naming its ragdoll, the bone it follows and drives by name, and the body's offset from that bone. Kinematic while the ragdoll follows its skeleton, it is the character's hit box: a hit names the body entity, and game code reads the bone name from it (ADR-0053).
*Avoid:* part (Jolt's), physical bone (Godot's), hitbox component.

**Ragdoll description**
`RagdollDescription`: the plain-data value a ragdoll is built from: its *ragdoll parts* (each a bone name, a parent, a collision shape, an offset, a mass, a joint kind and a strength scale) and the ragdoll's defaults. Derived from a skeleton and a *humanoid bone map* by `DescribeHumanoid`, or filled by hand, then spawned by `BuildRagdoll` (physics map ticket "From what description is a ragdoll built, and with which bodies, joints, motors and strengths?").
*Avoid:* physics asset, rig definition, wizard.

**Humanoid bone map**
`HumanoidBones`: named slots (hips, spine, chest, head, and each side's upper arm, lower arm, hand, upper leg, lower leg, foot) that game code fills with a rig's bone names, any of them empty. The ragdoll derivation never guesses a slot from a name.
*Avoid:* avatar (Unity's), retarget map.

**Stature**
A skeleton's head-to-foot distance in its rest pose, which the ragdoll derivation sizes capsule radii and leaf parts from, because bone lengths (a short spine bone) do not scale a body's girth.
*Avoid:* height (an entity's), scale.

**Strength**
How hard a powered ragdoll's motors drive towards the base pose: one value in [0, 1] on the ragdoll, scaled per part, that the glue turns into each motor's maximum torque, frequency and damping, so it means the same on every rig.
*Avoid:* stiffness, blend weight (an *override weight* is how much the simulated pose shows, not how hard it is driven).

**Ragdoll mode**
`RagdollMode`: whether a ragdoll's bodies are *following* (kinematic, moved each tick to the simulation pose), *simulating* (dynamic, writing pose overrides) or *powered* (dynamic, motors driving towards the base pose); set on the ragdoll and overridable per body, and applied by the glue to motion types and motors (ADR-0054). A *partial ragdoll* is a simulating subtree under a following parent.
*Avoid:* kinematic ragdoll, active ragdoll, blend in/out, physics blend weight.

**Ragdoll glue**
FenrirRagdoll's systems, which join a ragdoll's bodies to its skeleton: each tick they move following bodies to the simulation pose, and each frame they write simulating bodies' poses in as pose overrides and read the base pose for motor targets, so neither physics nor FenrirSkeleton depends on the other (ADR-0028, ADR-0038, ADR-0040, ADR-0053).
*Avoid:* ragdoll system, physics animation.

**Skinned mesh**
A mesh whose vertices carry bone weights and are stored in skeleton bind space, drawn on an entity with a `SkinnedMesh` naming its skeleton entity. It is drawn with the skeleton entity's world matrix; its own entity's `Transform` is never applied (ADR-0035).
*Avoid:* skin (glTF's grouping of joints), skeletal mesh (Unreal's asset).

**Bind signature**
A deterministic hash of a skeleton's bones, parents, engine names and inverse binds. A skinned mesh records the signature it was baked against, and the renderer skips a mesh paired with a skeleton whose signature differs (ADR-0035).
*Avoid:* skeleton hash, skeleton id, compatibility key.

**Bone attachment**
`BoneAttachment`: a component that places its entity at a bone of a skeleton entity, by the bone's name, plus an offset. While it is present, FenrirSkeleton owns the entity's `Transform`: the object is moved through the offset, and its parent may be any entity. A named attachment point is an ordinary node that already has one (ADR-0037).
*Avoid:* socket, mount point, parent bone.

**Attachment state**
Whether a bone attachment was placed this frame, and if not why: attached, skeleton missing, skeleton unavailable, bone not found, transform missing, or unplaceable; `NotAttached` for an entity with no bone attachment, or none placed yet. An attachment that is not placed keeps its last `Transform` (ADR-0037).
*Avoid:* attachment status, resolved flag.

**Detach**
`Skeletons::Detach`: ending a bone attachment, keeping either the entity's local `Transform` and parent (`KeepLocal`, the component removed only) or its place in the world under a new parent (`KeepWorld`, transactional: on any failure nothing changes) (ADR-0037).
*Avoid:* unattach, drop (for the call; a game may call its use dropping).

**Pose timing**
`PoseTiming`, a field of `SkeletonPose`: whether a skeleton's base pose is animated once a frame (`Frame`, the default) or once per fixed tick at tick time (`Tick`, a *tick-posed* skeleton), for bodies that must follow its bones during the physics step (ADR-0040).
*Avoid:* update mode, animate physics (Unity's), fixed animation.

**Simulation pose**
A tick-posed skeleton's base pose as the last fixed tick evaluated it, with no pose modifiers: what tick code and the glue moving bone-following bodies read, through `PoseKind::Simulation`. On a frame-posed skeleton it is the render pose (ADR-0040).
*Avoid:* physics pose, tick pose, fixed pose.

**Render pose**
A skeleton's final pose for this frame, what is drawn and what attachments follow. On a tick-posed skeleton it is built from the blend of the last two tick poses at physics's interpolation fraction, then modified as usual (ADR-0040).
*Avoid:* display pose, interpolated pose, visual pose.

**Pose kind**
`PoseKind`, an argument of FenrirSkeleton's base-pose and world reads: `Render` (the default) for the render pose, or `Simulation` for the simulation pose. On a frame-posed skeleton both give the render pose (ADR-0040).
*Avoid:* pose mode, pose source, pose timing (which says when a pose is evaluated, not which is read).

**Tick pass**
The pose pipeline's run in a fixed tick's `PreTick`, only while the active scene has a tick-posed skeleton: reconcile, `Animate` over the tick-posed instances stepping by `Time::tickRate`, then their base finalise, giving each its simulation pose. The pipeline's once-a-frame run in `PostUpdate` is the *frame pass*. Every `Animate` item runs in both, told which by its context (ADR-0040).
*Avoid:* fixed update, physics pass, tick stage (a pass hosts stages; it is not one).

**Hosted work**
Pose stage work placed through the App rather than the `Skeletons` owner (`Skeletons::HostAnimate`, `HostModifier`, `HostLate`, and `HostPassEnd` for work run when each pass returns), by a package that reaches FenrirSkeleton only through the App: FenrirSkeletonScripting, placing a script's stage groups. At an equal order it runs after the owner's work, however the two were added (ADR-0039).
*Avoid:* script modifier (hosted work need not be C#'s), plugin stage.

**Edit token**
The number a C# `PoseEdit` carries from `Skeletons.Edit` (ADR-0039): the running `Modify` group's, advanced as each group starts and ends, so an edit kept past its group, or opened outside `Modify`, reads and writes nothing and warns once.
*Avoid:* edit handle (an edit is no asset), session.

**Animator**
`Animator`: the plain component on a skeleton entity naming the clip to play, its speed, its loop mode (`Loop` or `Once`) and whether it plays. Game code writes it and FenrirAnimation never does; it holds no time. While it names a clip, FenrirAnimation owns the skeleton's whole base pose (ADR-0034). It is the skeleton's base animation layer, and crossfades on a clip change (ADR-0036).
*Avoid:* animation player, animation component, FenrirAnimation (the package).

**Playback cursor**
Where an `Animator`'s or animation layer's clip is, in seconds, owned by FenrirAnimation (a crossfade's outgoing clip has one of its own): it advances by frame time × speed, wraps or clamps by loop mode, and moves otherwise only by an explicit seek, a clip change's restart, or the clamp or wrap into a changed clip's duration, none of which crosses events.
*Avoid:* playhead, animation time, clip time (a key's authored time).

**Animation event**
`AnimationEvent`: the ECS event sent when a playback cursor crosses one of its clip's timed events, identified by the event's index and the clip's revision. Delivery is best-effort per frame: at most a budget per skeleton per frame, the rest counted as dropped.
*Avoid:* notify (Unreal's), animation callback, marker.

**Animation layer**
`AnimationLayer`: a plain component on its own entity that plays a clip onto a named skeleton entity over the layers below it, with a weight, an optional bone mask and a mode (override or additive). The skeleton's `Animator` is the base layer beneath them all; layers compose in order into the base pose (ADR-0036).
*Avoid:* animation track, slot, blend node.

**Crossfade**
A layer's fade from its outgoing clip (or a snapshot of an interrupted fade) to its new clip over the layer's `fadeSeconds`, started by changing its clip; both clips keep their own playback cursors meanwhile.
*Avoid:* transition (a state machine's), blend (the general operation).

**Bone mask**
`BoneMask`: a shared asset of per-bone weights, listed by engine bone name for a single bone or a subtree, that limits a layer to part of a skeleton; resolved per skeleton by name.
*Avoid:* avatar mask (Unity's), bone filter, blend mask.

**Additive layer**
An animation layer whose clip adds its difference from a reference pose onto the pose beneath, scaled by the layer's weight, instead of replacing it.
*Avoid:* additive clip (the clip is ordinary; the layer is additive), delta animation.

**Reference pose**
The complete local pose an additive layer's deltas are measured from: its clip at time 0 by default, or the skeleton's rest pose.
*Avoid:* base pose (FenrirSkeleton's, another thing), bind pose, zero pose.

## FenrirEngine input

**Key code**
Which key was pressed as the keyboard layout names it: the key that types Z on an AZERTY keyboard is `Key::W` on QWERTY and `Key::Z` on AZERTY. Use it for shortcuts named by letter.
*Avoid:* keycode, virtual key, key (alone, when the difference matters).

**Scancode**
Where a key sits on the keyboard, whatever the layout: the same physical key on every layout. Use it for movement keys placed by position, such as WASD.
*Avoid:* physical key, raw key.

**Input feed**
FenrirInput's public entry point, through which raw input comes in during `PreUpdate`: FenrirWindow passes on what its windowing library delivers, and tests or headless apps feed input by hand (ADR-0017).
*Avoid:* input backend, input driver.

**Input edge**
A press or release since the reader last looked: "just pressed" or "just released". Read from `PreTick`, `Tick` or `PostTick`, the edges are those since the last tick; from any other phase, those since the last frame. So each press reaches each phase once.
*Avoid:* trigger, down/up (they mean held or not held).

**Input router**
A callback registered on FenrirInput with a priority, such as a UI, that sees each input event before game code and may consume it. Consumed input never reaches the `Keyboard`, `Mouse` or `Gamepads` resources or game event readers (ADR-0027).
*Avoid:* input handler, input layer, listener.

**Input claim**
What a router says it is doing with input in a window: the pointer is over it, it has captured the pointer, it has keyboard focus, or it wants text; plus an app-wide gamepad claim. Claims describe the interaction and drive text input; routers decide what is consumed.
*Avoid:* capture flag, want-capture, focus (alone).

**Control owner**
Whoever took a key's, button's or pointer's press: the router that consumed it, or the game. Its repeats and its release go to the same owner, and a cancelled control's release goes to no one.
*Avoid:* device owner (ownership is per control), grab.

## FenrirEngine demo apps

**Demo app**
One executable under `examples/` per feature area (RendererDemo, ScriptingDemo, PhysicsDemo, AnimationDemo, LightingDemo, UIDemo), built on the demo scaffold, with an ordered list of scenes; a C++ scene and its C# twin are separate entries. An app may be split further when it outgrows one list. Not a reference for engine code beyond what it shows.
*Avoid:* DemoApp (the legacy single app, which the demo apps replaced), sample, example (alone).

**Demo scaffold**
What every demo app is built on: the `FenrirDemoScaffold` library (`examples/DemoScaffold/`), its `fenrir_add_demo_app` CMake function and its `Fenrir.Demo` C# assembly. It installs the engine packages, FenrirUI among them, and holds the demo UI kit, the free-fly camera, the scene list, the scene-click event, the help and the smoke-run switches.
*Avoid:* demo framework, demo base, harness.

**Demo UI kit**
The demo scaffold's UI over FenrirUI that every demo app shares (ADR-0071): the demo panel, the help, the demo tutorial and the hint line, in one theme. Demo code, not an engine package.
*Avoid:* debug UI, dev UI, demo HUD, overlay (alone: the renderer's).

**Demo panel**
The demo UI kit's side panel: the scene switcher, the readouts, the switches and any demo slots of the active scene and the app.
*Avoid:* debug window, tweak panel, inspector.

**Readout**
A row of the demo panel showing a name and a live value, which the scene or app pushes or the kit pulls once a frame.
*Avoid:* stat, debug text (the renderer's screen text).

**Switch row**
A row of the demo panel bound to a value it changes: a toggle, range, choice, colour, button or text entry.
*Avoid:* widget, tweakable.

**Key row**
One line of the help: the keys and what they do, for the scaffold, the app or a scene. Separate from the keys a smoke run presses.
*Avoid:* key help (the single line it replaces), binding (a game's remappable input).

**Demo tutorial**
A scene's ordered steps, shown in a card the first time the scene is entered in a run, never in a smoke run.
*Avoid:* onboarding, walkthrough.

**Demo slot**
An element of the demo panel with a known id, given to a scene that asks for it, where C# mounts a Razor component (ADR-0072).
*Avoid:* mount point (alone), placeholder.
