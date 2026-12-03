Status: ready-for-agent

# FenrirAssets dev-time data: the project file and its layers, `Project::Load` and `Get<T>`, import sidecars and their options types, and `--project`

Origin: the serialisation map (`.scratch/fenrir-serialisation/map.md`). This spec gathers the map's tickets 07 (how engines hold dev-time data) and 18 (what dev-time data the engine holds), with ticket 08 for the as-is and ticket 12 for the envelope. They were settled in grilling sessions on 2026-11-19.

It is the sixth of the map's six specs. It builds on the types (#427), format (#444) and data-assets (#461) work, all built and on main, and cites it rather than restating it. Those specs' files are removed. On 2026-12-01 this spec was brought in line with the built code, and the calls made with the user then are in "Gaps settled here".

| ADR | Decision |
|---|---|
| 0084 | A project file layers each package's config by type name, and import sidecars hold options only |
| 0074 | Types read from and written to files are described by the API description and registered with FenrirTypes from generated code |
| 0077 | Files are JSON5 in one envelope, read and written by an engine-owned parser, and migrated by per-type upgraders |
| 0079 | FenrirSerialisation bridges described values and JSON5 trees, and FenrirAssets loads and saves scenes and data assets |
| 0081 | The asset store watches every loaded file, replaces data assets in place, and patches running scenes and instances by entity id |
| 0085 | The development formats promise a cooked form path identity, compiled-in descriptions, the tree encoding and one asset source seam |

## Prerequisite

What is already built:

- **FenrirTypes:**
  - the `settings` role, which allows `string`, `list`, `optional`, `path` and nested structs;
  - `@transient` and `@units`;
  - `Describe<T>`, whose `Description()` holds the generated `visit`;
  - `TypeRegistry`, which is move-only.
- **FenrirSerialisation:**
  - the value tree, `ReadText` and located diagnostics;
  - `FromTree`, which takes a `TypeRegistry&` and gives `UnknownType` for a type the registry lacks;
  - `Upgrade` and `RegisterUpgrader`, which work through the registry's `UpgradersTag` and refuse a `fromVersion` of 0 or at or above the type's version.
- **FenrirAssets:**
  - the data-asset envelope reader (`ReadDataEnvelope`, for data-asset types only);
  - the scene envelope's own reader beside it (`CheckSceneEnvelope`, sharing `FormatProblem`);
  - the private `AssetSource` seam;
  - `Detail::AssetWatcher`, which keys each watched file with one `AssetKind`; its `Poll` reloads that key, and a deleted file is warned about and keeps its data;
  - hot reload of imported models and images, `Reloaded()` and `LoadStatus::Partial`.

Nothing here needs the scenes or C# specs.

## Problem Statement

**The configs are described but never read from a file.** Seven packages take an `Install(App&, Config)` struct:
- `WindowConfig` (FenrirWindow);
- `RendererConfig` (FenrirRenderer);
- `PhysicsConfig` (FenrirPhysics);
- `AnimationConfig` (FenrirAnimation);
- `AssetsConfig` (FenrirAssets);
- `ScriptingConfig` (FenrirScripting);
- `UIConfig { UISettings }` (FenrirUI).

The first six are already in their packages' selections in the `settings` role at `@version 1`:
- `ScriptingConfig::extensions` is `@transient`.
- Durations are `std::int64_t` with `@units ms`.
- `ScriptingConfig::scriptAssembly`'s comment already names `Fenrir::ScriptingConfig.scriptAssembly`.

`UISettings` is not described. Nothing reads any of them from a file.

**The demos fill every config in code.**
- `DemoScaffold::Install` builds a `WindowConfig` (title, visible unless smoke, text input off) and a `RendererConfig` from `DemoConfig::msaa` and `FENRIR_DEMO_BACKEND`.
- It installs `Assets` with no config, so the asset root is always `assets/` beside the executable.
- It sets `ScriptingConfig::scriptAssembly` to the asset root's parent joined with `DemoConfig::scriptAssembly`.
- It never installs Physics or Animation. PhysicsDemo and AnimationDemo call `Physics::Install(app)` themselves.
- Every demo's `main()` takes no arguments. The scaffold's switches are the `FENRIR_DEMO_*` environment variables, and nothing parses a command line.

**Imports run at load with no options.**
- `Detail::ImportModel(path)` uses cgltf for glTF and GLB, and ufbx for FBX and OBJ. It hard-codes the engine's space: ufbx adjusts the root transforms to right-handed Y-up metres (ADR-0031), glTF is taken as is, and OBJ is assumed Y-up.
- Every sub-asset a file holds is imported. A skin's skeleton root is glTF's `skin.skeleton`, or else the nearest non-bone ancestor.
- `Detail::ImportImage(bytes)` marks PNG and JPEG as sRGB and HDR as linear. Only a model texture's first use corrects that.
- `ImageData` has no mips, and `ImageUpload`'s `WriteWithMips` always makes them.
- No file beside a source changes any of this.

## Solution

Everything is in FenrirAssets, except:
- `UISettings` described in FenrirUI;
- `ImageUpload` honouring `mipmaps` in FenrirRenderer;
- the command line in the demo scaffold (ADR-0084).

### The settings types

- **`UISettings` joins FenrirUI's selection** in the `settings` role at `@version 1`, so all seven configs are described. The other six are unchanged.
- **The `path` kind is relative to the file that set it.** `Get<T>` resolves a relative path against the directory of the layer file that set it, and a command-line path against the working directory. An absolute path is kept as is. This applies to `AssetsConfig::root` and `ScriptingConfig`'s `scriptAssembly`, `bridgeDirectory`, `dotnetRoot` and `reloadDirectory`.

### The project file

- **`<name>.project.json5`, at the project root beside the asset root** (ADR-0084).
  - It is one envelope: `format`, `type: "Fenrir::Project"`, `version`, `data`, and no `sub`.
  - Its `data` maps each canonical type name (`Fenrir::RendererConfig`) to that config's fields, in the shape of a scene's `resources`.
  - Every file in the stack is a partial envelope: a type or a field left out is left to the layer below.
  - FenrirAssets reads it with a project envelope reader of its own, beside the scene envelope's, sharing `FormatProblem`.
  - `Fenrir::Project` is unregistered. Its layout version is a FenrirAssets constant, starting at 1.
- **`Fenrir::ProjectConfig { name, firstScene }`** in FenrirAssets is the one settings type that is not a package's Install config. It holds the project's name, and its first scene as an asset path string the game hands to `LoadScene`. The engine reads neither.
- **Project versus scene** (ADR-0084).
  - The project holds:
    - window, backend and quality;
    - physics limits and defaults;
    - the asset root and the script assembly;
    - the project name and the first scene;
    - references to data assets by asset path, never inlined values.
  - A scene's `resources` hold the per-scene environment (sky, sky light).
  - Device choice is never in the project file.
- **The asset root follows the project file.** With a project file, an empty `AssetsConfig::root` is `assets/` beside it. Without one, it is `assets/` beside the executable, as today.

### `Project::Load` and the five layers

- **`Fenrir::Project::Load(path, overrides, logger) -> Project`** in FenrirAssets. It runs before any `Install`, with no `App`. It reads four layers, each above the one before:
  1. `<name>.project.json5`;
  2. `<name>.project.<platform>.json5`, where the platform is `windows`, `linux` or `macos`, whichever the build runs on;
  3. `<name>.project.local.json5`;
  4. the `overrides`, such as `--set Fenrir::RendererConfig.vsync=false`. Each is a dotted field path after the type name, then a JSON5 value; a bare word is read as a string.

  Merging and failures:
  - The layers merge field by field into one tree: a nested struct merges by field, and a list replaces the list below it.
  - Code defaults are the fifth layer, below all of them, and belong to the caller.
  - Environment variables are never a layer (ADR-0084).
  - A platform or local file that does not exist is simply absent.
  - A named project file that is missing or unreadable gives one error diagnostic and a `Project` holding nothing.
- **`Project` owns a private `TypeRegistry`**, so it is move-only.
- **`project.Get<T>(T defaults = T{}) -> T`** fills a config over the caller's code defaults.
  - It registers `Describe<T>::Description()` in the project's registry on first use, then fills the value through `FromTree`.
  - Install signatures stay as they are, and the app's own defaults are the bottom layer.
  - An unknown field warns and is dropped.
  - A type the build does not know is kept opaque, with no diagnostic, so one project file serves apps that install different packages (ADR-0077).
- **Versions and upgraders.**
  - Every settings type here starts at `@version 1`.
  - When a type moves its version, the caller registers its upgraders on the `Project` before `Get<T>`: `project.RegisterUpgrader<T>(fromVersion, upgrader)`, in the format work's upgrader shape, into the project's registry.
  - A tree at an older version with no upgrader is one error, `Upgrade`'s `MissingStep`, naming its layer's file. That layer's entry is skipped, and the other layers still apply.
- **Provenance per field.**
  - `Project` records which layer set each field: `Project::Layer { Default, Project, Platform, Local, CommandLine }`, read through `project.Provenance(typeName, fieldPath)`.
  - In a development build, `Load` logs the stack once at `Info` through its logger: each layer's file, found or absent, then each field set above its default, with its value and layer.
  - A cooked build logs nothing. That switch is the cooking effort's (ADR-0085).
- **Located diagnostics** (ADR-0077).
  - A syntax or type error names its file, line and column.
  - A partly broken layer still applies what reads.
  - `Project::Diagnostics()` returns them, and `Load` logs each once.
- **The local file is the per-developer override** (ADR-0084).
  - It can set any config's fields, an asset root elsewhere, debug flags or the device index.
  - It sits above platform and below the command line.
  - It is never committed, and never written by the engine.
  - `.gitignore` gains `*.project.local.json5`. `README.md` gains a "Project file" subsection under "Building and testing", after the options table, naming the stack, the ignore line and `--set`.

### The demo scaffold

- **The command line.** `DemoRunOptions` gains `project` and `overrides`, read by `DemoRunOptions::FromCommandLine(argc, argv, problems)`.
  - The switches are `--project <path>` and `--set Type.field=value`, which repeats. An unknown argument is a problem, logged once.
  - The command line merges over `FromEnvironment`.
  - Each demo's `main(argc, argv)` passes both through `DemoConfig::run`.
  - `FENRIR_DEMO_*` stay the smoke-run switches. They belong to the demo scaffold, not to the project layers, and apply over the project: a smoke run still hides the window, turns vsync off and turns validation on.
- **One project load.** `DemoScaffold::Install` calls `Project::Load` once.
  - It fills its own configs (Window, Renderer, Assets, Scripting, UI) through `project.Get<T>(defaults)`, with the values it builds today as `defaults`.
  - It hands `Project&` to `installPackages`, so a demo that installs Physics or Animation fills those configs the same way.
  - A demo without `--project` runs on code defaults, exactly as now.
  - A `--project` naming a missing file is an error, and `Run` returns non-zero.
- **The script assembly resolves beside the executable.** By default, `scriptAssembly` resolves against the executable's directory, not the asset root, so a project that moves the asset root does not move the scripts. A path set in a project layer resolves against that layer's file.
- **`fenrir_add_demo_app`** copies an app's `<App>.project.json5` beside the executable, when the app has one. Its smoke-run `add_test` passes `--project` when the file exists.

### Import sidecars

- **`<source>.import.json5` beside a model or image** (`hero.glb.import.json5`, `wall.png.import.json5`).
  - It is the envelope of a described options type. It holds options only, with no identity (ADR-0076). Nothing in it is required, and defaults apply when it is missing (ADR-0084).
  - The store reads it at load, before the importer runs, through the `AssetSource` seam ("does this path exist", "the bytes at this path"). The importers themselves keep reading their source by filesystem path.
  - A sidecar that fails to read applies the fields that parsed and defaults the rest. The asset's `LoadResult` is then `Partial`, with the located diagnostics.
  - An image embedded in a model has no sidecar, and takes defaults.
- **`Fenrir::ModelImportOptions`**, a `settings` type at `@version 1` in FenrirAssets. `Detail::ImportModel(file, options)` takes it. Its fields:
  - `scale`, default 1.0. It is multiplied into the root nodes' transforms, where ufbx's unit conversion already sits.
  - `axes`, an `ImportAxes { FromFile, YUp, ZUp }`. It gives the up axis the file's data is in, for when the file's header is absent or wrong; OBJ has none.
  - `keep { meshes, materials, images, skins, clips }`, all true by default. A dropped kind leaves its labels unloaded. A mesh left with no material, or a material left with no image, takes the store's white defaults.
  - `clips`, a list of clip names to keep. Empty keeps all.
  - `skeletonRoot`, a node name that overrides `skin.skeleton` and the nearest-non-bone rule.
- **`Fenrir::ImageImportOptions`**, a `settings` type at `@version 1` in FenrirAssets. `Detail::ImportImage(bytes, options)` takes it. Its fields:
  - `colourSpace`, an `ImportColourSpace { FromUse, Srgb, Linear }`. `FromUse` is today's rule.
  - `mipmaps`, default true.

  `ImageData` gains `mipmaps`. FenrirRenderer's `ImageUpload` honours it, and uploads one level when it is false. Sampler defaults stay on the material.
- **The sidecar is watched beside its source** (ADR-0081).
  - The store's `AssetWatcher` keeps a watch on the sidecar path of every imported model and image, whether or not the file exists. The watch redirects to its source: a change reimports the source asset, not a file at the sidecar's own key.
  - Creating, editing or deleting a sidecar reimports the asset through its importer and `Replace`. Deleting one reimports with defaults, unlike a deleted source, which keeps its data. The reimport bumps the revision, and the asset is listed in `Reloaded()`.
  - The sidecar watch is forgotten with its source.
- **No import cache.** Imports run at load. The cache stays in the map's fog, with its graduation condition.

### Not assets

Project and import files are described types in the one envelope, with the format version, type versions and upgraders of ADR-0077. But they are not assets:
- They have no `AssetHandle`, no owner, no store slot, and no hot reload of their own.
- `Project` is a move-only value.
- A config change takes a restart. An import option change reaches the running app only through the asset it configures.
- The engine writes neither kind of file, so neither reaches the writer or the move tool.
- A cooked build has no sidecars, since imports are baked (ADR-0085), and the local layer is never cooked. The project file's cooked twin is the cooking effort's.

### Testing

- **`Project`, headless, with no `App`.**
  - Fixture stacks live under `packages/FenrirAssets/Tests/fixtures/project/`: a project file and one per platform, each a partial envelope.
  - They are copied to a temporary directory. The test writes the local file there, since it cannot be committed under its own ignore line, and passes `--set` strings.
  - The tests check:
    - field-by-field merge, and list replacement;
    - each field's provenance;
    - path resolution against the layer's directory;
    - an unknown field's warning, through the `RecordingLogger` of `AssetsTest.hpp`;
    - an unknown type kept opaque;
    - a missing platform file ignored, and a missing project file's one diagnostic;
    - an older tree's `MissingStep` error with the defaults kept;
    - an upgrader registered on the `Project` that raises a test-local settings type at `@version 2`, described through the real generator in FenrirAssets' test package `.api.toml`;
    - the logged stack.
  - `Get<AssetsConfig>` is the engine type under test here. FenrirWindow, FenrirRenderer, FenrirPhysics, FenrirScripting and FenrirUI each add one `Get<T>` round trip, over a fixture file, to their own suite.
- **Sidecars.**
  - The prior art is `packages/FenrirAssets/Tests/Models.cpp` and `Images.cpp`, on the headless `App`, over `fixtures/models/scene.{gltf,glb,fbx,obj}`, `units.fbx` and `skinned.gltf`, and `fixtures/fourbytwo.png` and `twobytwo.hdr`.
  - A test copies a model or image to a `TempRoot`, with and without a sidecar, and checks each option's effect:
    - a scaled root;
    - OBJ read Z-up;
    - a dropped kind's label failing with a diagnostic;
    - a kept clip list;
    - a moved skeleton root;
    - a PNG forced linear;
    - `mipmaps` false on the image.
  - A broken sidecar gives `Partial`, a located diagnostic and the defaults.
- **The watcher.** Over a `TempRoot`, with `reloadInterval` and `reloadDebounce` at zero and `RunFrames`, as `Tests/HotReload.cpp` does:
  - a sidecar written beside an already loaded model reimports it, with the handle in `Reloaded()` and the new scale on the root;
  - deleting the sidecar reimports with defaults.
- **The scaffold.** `examples/DemoScaffold/Tests/` gains:
  - `FromCommandLine` cases: each switch, repeats, and an unknown argument's problem;
  - a null-backend smoke run through `--project`, over a fixture that sets an observable field without a window: `AssetsConfig`'s root, or `ProjectConfig.name`.

## Tickets

| # | Ticket | Blocked by |
|---|---|---|
| 01 | `UISettings` in FenrirUI's selection in the `settings` role, with a `Get<T>`-ready description | — |
| 02 | `Fenrir::Project`: the project envelope, `Load` of one file, a private registry, `Get<T>` over code defaults, `ProjectConfig`, unknown fields and types, upgraders on the `Project` | — |
| 03 | The five layers: platform, local and `--set`, field-by-field merge, provenance and the start-up log; `.gitignore` and the README section | 02 |
| 04 | `--project` and `--set` in the demo scaffold: `FromCommandLine`, `main(argc, argv)`, `Install` through `Get<T>`, `Project&` to `installPackages`, `scriptAssembly` beside the executable | 01, 03 |
| 05 | `ModelImportOptions` and the model sidecar: scale, axes, keep, clips, skeleton root, read at load, defaults when missing | 03 |
| 06 | `ImageImportOptions` and the image sidecar: colour space, `mipmaps` through `ImageData` to `ImageUpload` | 05 |
| 07 | Sidecars watched beside their source: create, edit and delete reimport through a redirecting watch | 06 |
| 08 | RendererDemo ships `RendererDemo.project.json5` beside its executable, and its smoke runs pass `--project` | 04, 07 |

How the tickets stack:
- **01** touches only FenrirUI's header, `.api.toml` and generated outputs, so it runs beside 02 off the base.
- **02, 03, 05, 06 and 07** all touch `packages/FenrirAssets/src/`, its CMake and its tests, so they stack in that order. 06 also touches `packages/FenrirRenderer/src/` for `ImageUpload`.
- **04** touches `examples/DemoScaffold/` and each demo's `main.cpp`. It is cut from 03's branch once 01 is in.
- **08** touches RendererDemo and `FenrirDemoApp.cmake`, after 04 and 07. The unbuilt game-build spec also rewrites that CMake file's asset copying, so whichever lands second merges with the other.

## Out of scope

- **Owned by the other five specs:**
  - the description, roles, kinds and `Describe<T>` (types);
  - the tree, reader, writer, upgraders and diagnostics (format);
  - the data-asset envelope reader, `AssetSource`, the watcher, `Replace` and `Reloaded()` (data assets);
  - scene `resources` and the per-scene environment (scenes);
  - any C# view of the project or options (C#: the project is read before scripting starts, and the configs never cross).
- **From the map's fog and out-of-scope lists:**
  - the import cache;
  - the cooked twin of the project file, and the baking of imported results (Fenrir cooking);
  - editor UI for settings;
  - the demo apps' scene lists, which stay code.
- **Also out of scope:**
  - environment variables as a layer;
  - settings as data assets in the store;
  - an input map or packaging settings, since no package reads one;
  - sampler defaults at import;
  - a `duration` kind;
  - the engine writing any project or import file;
  - project-file support for a game outside the demo scaffold. A game calls `Project::Load` and `Get<T>` itself.

## Gaps settled here

- **Code defaults.** `Get<T>(T defaults = T{})` takes the caller's code defaults as the bottom layer, so an app's own defaults (`DemoConfig::msaa`) sit below the files without a second mechanism. `Provenance` reports them as `Default`.
- **Lists.** A list in a higher layer replaces the whole list below it (`PhysicsConfig::collisionLayers`). Only nested structs merge by field.
- **`ProjectConfig`.** `Fenrir::ProjectConfig { name, firstScene }` is where ADR-0084's project name and first scene live, since no package's config holds them. `firstScene` is a plain asset path string, not a `reference`, so loading it is the game's call.
- **Paths.** With a project file present, an empty `AssetsConfig::root` means `assets/` beside the project file, since ADR-0084 puts the file "beside the asset root". A `--set` path resolves against the working directory, and a layer file's path against that file's directory.
- **The registry** (the user, 2026-12-01). `Project` owns a private `TypeRegistry`, filled by `Get<T>` from `Describe<T>`, because `FromTree` and the upgraders need a registry and `Load` runs before any `App`. So `Project` is move-only.
- **Version gaps.** Settings types start at `@version 1`. An older tree with no upgrader is `Upgrade`'s `MissingStep` error, and only that layer's entry is skipped (the user, 2026-12-02): the other layers still apply, and with only one layer the caller's defaults stay. Upgraders are registered on the `Project` by the caller before `Get<T>`, and the upgrader test uses a test type at `@version 2`.
- **`UISettings`** (the user, 2026-12-01) is described as the seventh config, in ticket 01.
- **Demo apps** (the user, 2026-12-01). The scaffold hands `Project&` to `installPackages`, so demos that install Physics or Animation fill those configs from the project too.
- **The script assembly** (the user, 2026-12-01). It resolves by default against the executable's directory, not the asset root.
- **`--set` without `--project`** (the user, 2026-12-03). It is logged and ignored: with no project file there is no project for it to sit on, so a demo with neither runs on its code defaults.
- **The scaffold's smoke check.** It observes a field with no window (`AssetsConfig`'s root or `ProjectConfig.name`), since a null-backend run installs no window.
- **The project envelope** has its own reader beside the scene envelope's. `Fenrir::Project` is unregistered, with a layout version constant.
- **Sidecar watches.**
  - A sidecar's watch exists whether or not the sidecar does, and redirects to its source, so creating one reimports the asset.
  - Deleting a sidecar reimports with defaults, unlike a deleted source.
  - A broken sidecar makes the asset's load `Partial` rather than failing it.
  - An embedded image has no sidecar.
- **Reading sidecars.** They are read through the `AssetSource` seam, while the importers keep reading their source by path.
- **The one change in FenrirRenderer.** `ImageImportOptions::mipmaps` needs `ImageData::mipmaps` for the renderer to read, the one change outside FenrirAssets, FenrirUI and the demo scaffold. Ticket 08's demo project file lives beside the executable, copied by `fenrir_add_demo_app`.
