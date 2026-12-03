# FenrirEngine

A modular C++20 game engine: every system is its own package, and you build only the ones you use.

> **Status: work in progress.** The engine is built in the open, package by package. APIs change without notice and there are no releases yet.

## What is in it

| Package | What it gives you |
| --- | --- |
| `FenrirECS`, `FenrirApp`, `FenrirScene`, `FenrirScheduler`, `FenrirTime` | The entity-component-system core, the app that hosts it, scenes, scheduling and time |
| `FenrirRenderer` | An ECS-facing renderer: `MeshRenderer`, `Camera` and lights, drawn through an OpenGL 4.6 backend (or a null backend for tests) with build-time compiled GLSL shaders |
| `FenrirWindow`, `FenrirInput` | An SDL3 window and graphics surface; keyboard, mouse and gamepad input as polled resources and events |
| `FenrirAssets`, `FenrirDraw2D` | Plain-data assets behind generational handles (PNG, JPEG, HDR, glTF/GLB, FBX, OBJ); 2D draw data for UIs |
| `FenrirSkeleton`, `FenrirAnimation` | Skeleton poses and the pose pipeline with no renderer; clip playback, blending, bone masks, pose overrides and bone attachments, skinned on the GPU by the renderer |
| `FenrirPhysics` | Rigid bodies, joints, character bodies and vehicles over JoltPhysics, hidden behind the engine's own components |
| `FenrirDebugDraw` | Debug shapes and text, recorded per scene and drawn by the renderer |
| `FenrirText`, `FenrirPainter`, `FenrirUI` | Fonts, shaping, paragraph layout and glyph atlases; a painter of analytic shapes, paths and text into `DrawList2D`; retained UI roots of elements styled by stylesheets and laid out by flexbox, on the window, in images or on world quads |
| `FenrirScripting`, `Iris` | C# scripting: Iris hosts .NET (CoreCLR) with collectible, reloadable components; the engine exposes its packages to C# as `Fenrir.*` contracts |
| `FenrirMath`, `FenrirCore`, `FenrirLogger` | Math, core utilities and logging |
| `FenrirTypes` | The type registry: run-time descriptions of described types (kinds, fields, versions, former names, editor metadata), one field visitor over an instance, is-a over data asset base chains, and attachments other packages hang on a type; below every other package, linking nothing but the standard library |
| `FenrirSerialisation` | The value tree (objects, arrays, strings, numbers in their own width, bools and nulls, with comments kept as trivia); its JSON5 reader and writer; the bridge between described values and trees (`ToTree`, `FromTree`, with the caller's resolvers for references and entities); per-type upgraders; the compact tree encoding; and `ReadTree`, which reads either form. On `FenrirTypes` and `FenrirLogger` alone, knowing no files, assets or scenes (`packages/FenrirSerialisation/README.md`) |

Design choices that shape the engine:

- **Modular by construction.** Each package is a CMake feature flag, so a headless physics sandbox does not pull in a renderer, and nothing looks for .NET unless scripting is on.
- **ECS first.** Game code draws a mesh by putting a `MeshRenderer` on an entity. C# scripts work on the same components.
- **Plain data between packages.** Shared types are described once in C++ headers, then `tools/describe-api`, the Iris binding generator and `tools/generate-type-registry` produce the C# mirrors, the extensions' registration lists and the run-time type registrations, and CI fails when they are stale.
- **Decisions are written down.** Over forty [architecture decision records](docs/adr) explain why things are the way they are, and [GLOSSARY.md](GLOSSARY.md) fixes the vocabulary.

## Quick start

You need CMake, a C++20 compiler (Clang or MSVC on Windows, GCC or Clang on Linux), and, only for scripting, the .NET 10 SDK.

```sh
git clone --recurse-submodules https://github.com/Wolfleader101/FenrirEngine.git
cd FenrirEngine
cmake --preset clang-x64-debug
cmake --build out/build/clang-x64-debug
ctest --test-dir out/build/clang-x64-debug
```

Already cloned without submodules? Run `git submodule update --init --recursive`. The presets are in [CMakePresets.json](CMakePresets.json); the options that switch packages on and off are in the table below.

## Demo apps

The [examples](examples) are the quickest way to see what the engine does, and the way scene changes are checked by hand:

| App | Shows | Needs |
| --- | --- | --- |
| [RendererDemo](examples/RendererDemo/README.md) | One scene per renderer feature | renderer |
| [PhysicsDemo](examples/PhysicsDemo/README.md) | Bodies, joints, characters, vehicles; C# scenes with scripting | renderer, physics |
| [ScriptingDemo](examples/ScriptingDemo/README.md) | C# scripts driving a scene | renderer, scripting |
| [AnimationDemo](examples/AnimationDemo/README.md) | Playback, skeletons, skinning, blending, attachments, going limp and a crowd; C# scenes with scripting | renderer |
| [LightingDemo](examples/LightingDemo/README.md) | Image-based lighting, tonemapping and bloom: a material grid and showcase models (fetched, `FENRIR_FETCH_DEMO_ASSETS`) | renderer |
| [UIDemo](examples/UIDemo/README.md) | FenrirUI: a HUD from a markup document and a hot-reloading stylesheet over a lit room | renderer, UI |

All six sit on the [demo scaffold](examples/DemoScaffold/README.md), which documents the shared keys and the smoke-run switches.

## Documentation

- Each package has its own README next to its code: [FenrirRenderer](packages/FenrirRenderer/README.md), [FenrirInput](packages/FenrirInput/README.md), [FenrirWindow](packages/FenrirWindow/README.md), [FenrirScripting](packages/FenrirScripting/README.md), [FenrirDebugDraw](packages/FenrirDebugDraw/README.md), [FenrirDraw2D](packages/FenrirDraw2D/README.md), [FenrirSkeleton](packages/FenrirSkeleton/README.md), [FenrirAnimation](packages/FenrirAnimation/README.md) and [Iris](packages/Iris/README.md).
- [tools/move-asset](tools/move-asset/README.md) moves or renames an asset file and rewrites every reference to it across the asset root (`fenrir-move-asset <root> <from> <to> [--dry-run]`).
- [docs/adr](docs/adr) holds the architecture decisions; [GLOSSARY.md](GLOSSARY.md) the terms.
- [CODING_STANDARDS.md](CODING_STANDARDS.md) is what review checks against.

## Contributing

Run `git config core.hooksPath .githooks` once per clone to turn on the pre-commit hook (clang-format, and ticket headers in `.scratch`). Work is planned as markdown specs and tickets under `.scratch/<feature>/`. Before opening a PR, follow the build-and-test routine below.

## License

[MIT](LICENSE). Bundled third-party libraries keep their own licenses; the debug font is JetBrains Mono under the SIL Open Font License.

## Building and testing

Third-party libraries are git submodules: after cloning, run `git submodule update --init --recursive`.

```sh
cmake --preset clang-x64-debug            # Windows; the presets turn scripting and the tests on
cmake --build out/build/clang-x64-debug
ctest --test-dir out/build/clang-x64-debug
```

The MSVC presets need Visual Studio's build environment: run their commands through `scripts\msvc.ps1` from PowerShell
or `scripts\msvc.cmd` from cmd, as in `scripts\msvc.ps1 cmake --preset msvc-x64-debug`. MSVC's `cl.exe` fails on a path past
260 characters even with Windows' long paths on, and the deepest build path (glslang's objects) is about 180 characters
below the checkout, so keep a checkout's path under about 80 characters (built clean at 78). A path an `#include`
spells, `..` and all, counts too: the generated mappings include each other's headers through include directories for
that reason (Iris.Bindings' `[cpp] include`).

CI (`.github/workflows/build-and-test.yml`) runs these steps with the demo apps on pull requests only, for `msvc-x64-release`; changes to docs and tickets alone build nothing. The `linux-debug` job is commented out in the workflow to spare the Actions budget; when on, it also runs the GL tests (CTest label `gl`: the renderer's GL tests and the demo apps' OpenGL smoke runs) on Mesa's llvmpipe, through SDL's offscreen video driver over EGL; the Windows jobs run the null tests only, the demo apps' null smoke runs among them.

Before opening a PR, build and test `clang-x64-debug` (its CTest run includes each demo app's smoke runs, see
`examples/DemoScaffold/README.md`, and PhysicsDemo's per-scene log checks), and run each scene the change touches in
its demo app, RendererDemo, ScriptingDemo, PhysicsDemo, AnimationDemo, LightingDemo or UIDemo, through its keys (`FENRIR_DEMO_SCENE=<scene>` with
`FENRIR_DEMO_KEYS=1`), checking it as that app's README's hand checks say. CI checks the other presets on the PR;
build one locally only to chase a failure CI reports there.

| Option | Default | Effect |
| --- | --- | --- |
| `FENRIR_ENABLE_SCRIPTING` | `OFF` | Adds Iris and the C# scripting package (needs the .NET SDK), FenrirInputScripting with the `Fenrir.Input` C# contract (input from C#), and FenrirDebugDrawScripting with the `Fenrir.DebugDraw` contract (debug shapes and text from C#). With `FENRIR_ENABLE_RENDERER` on as well, it also builds FenrirWindowScripting and the `Fenrir.Window` contract (the window from C#). With `FENRIR_ENABLE_ASSETS` on as well, it builds FenrirAssetsScripting and the `Fenrir.Assets` contract (loading assets and editing materials from C#), and with the renderer on too, FenrirRendererScripting and the `Fenrir.Renderer` contract (drawing, picking and spawning models from C#) and the demo apps' C# scripts. With `FENRIR_ENABLE_TEXT` on as well, it builds FenrirTextScripting and the `Fenrir.Text` contract (fonts and paragraphs from C#), and with the renderer on too, FenrirPainterScripting and the `Fenrir.Painter` contract (painting on the window overlay from C#), and with the UI on too, FenrirUIScripting and the `Fenrir.UI` contract (UI roots, elements, UI events and the build and paint stages from C#). With it off, nothing looks for .NET and no extension target exists. |
| `FENRIR_ENABLE_PHYSICS` | `ON` | Adds FenrirPhysics and its physics backend, JoltPhysics (the `packages/FenrirPhysics/libs/JoltPhysics` submodule, built as a static library), and, with the examples, PhysicsDemo. With `FENRIR_ENABLE_SCRIPTING` on as well, it also builds FenrirPhysicsScripting and the `Fenrir.Physics` C# contract (physics from C#), and PhysicsDemo's C# scenes. Jolt supports the Debug and Release configurations; `RelWithDebInfo` and `MinSizeRel` build it without its debug-only checks. Jolt needs a CPU with AVX2. |
| `FENRIR_ENABLE_ASSETS` | `ON` | Adds FenrirAssets, the asset store, FenrirDraw2D, 2D draw data as plain data for UIs (`packages/FenrirDraw2D`, header-only), and FenrirSkeleton, skeleton poses and the pose pipeline with no renderer (`packages/FenrirSkeleton`, linking no library), with its importers as static libraries from submodules under `packages/FenrirAssets/libs/`: stb (a pinned commit; its `stb_image`) for PNG, JPEG and HDR images, cgltf (v1.15) for glTF and GLB models, and ufbx (v0.23.1) for FBX and OBJ models, and meshoptimizer (v1.3, MIT) for `GenerateLods`, a mesh's levels of detail (ADR-0057; `packages/FenrirAssets/README.md`). The renderer needs it: `FENRIR_ENABLE_RENDERER` on with it off fails at configure. |
| `FENRIR_ENABLE_TEXT` | `ON` | Adds FenrirText, fonts, shaping, paragraph layout and glyph atlases (`packages/FenrirText/README.md`), with its text libraries as static libraries from submodules under `packages/FenrirText/libs/`: FreeType (2.15.0), HarfBuzz (15.1.0, with its FreeType integration), SheenBidi (2.9.0) and libunibreak (8.0). It needs `FENRIR_ENABLE_ASSETS`: on with assets off fails at configure. With `FENRIR_ENABLE_SCRIPTING` on as well, it also builds FenrirTextScripting and the `Fenrir.Text` C# contract. |
| `FENRIR_ENABLE_RENDERER` | `ON` | Adds FenrirWindow and SDL3 (the `packages/FenrirWindow/libs/SDL` submodule, built as a static library), and FenrirRenderer's build-time `FenrirShaderCompiler` with glslang and SPIRV-Reflect (the `packages/FenrirRenderer/Tools/ShaderCompiler/libs` submodules, static, linked by the tool only) and `fenrir_add_shaders` (`cmake/FenrirShaders.cmake`), which builds GLSL programs into shader containers, and the renderer core with its private graphics device, its null backend and its OpenGL 4.6 backend (`FenrirRendererCore`, `FenrirRendererDevice`, `FenrirRendererOpenGL`, headers not installed), the last with the glad 2 GL loader checked in under `packages/FenrirRenderer/libs/glad` (`FenrirGlad`, static, linked by the OpenGL backend only; its README holds the command that generated it, and the build runs no Python), and the debug font (`packages/FenrirRenderer/Resources/Fonts`, JetBrains Mono under the SIL Open Font License, embedded at build time) rasterised with stb_truetype from FenrirAssets's stb submodule (`FenrirStbTruetype`, static, linked by the renderer core only), and over them FenrirRenderer itself, the ECS facade (`Renderer::Install`, `MeshRenderer`, `Camera`, the lights; see `packages/FenrirRenderer/README.md`), the only renderer target with public headers, and FenrirPainter, the painter that records analytic shapes, paints and clips into a `DrawList2D` with its own shader `builtin:painter` (`packages/FenrirPainter`, a static library), which needs `FENRIR_ENABLE_TEXT`: the renderer on with text off fails at configure. With it off, no window target exists. On Linux, SDL3's video needs the X11 and Wayland development packages (the CI workflow lists them). |
| `FENRIR_ENABLE_UI` | `ON` | Adds FenrirUI, UI roots of elements laid out by flexbox and painted through FenrirPainter (`packages/FenrirUI/README.md`), with Yoga (3.2.2) as a static library from the `packages/FenrirUI/libs/yoga` submodule. It needs `FENRIR_ENABLE_RENDERER`: with the renderer off it is not built. |
| `FENRIR_BUILD_TESTS` | `OFF` | Builds the package tests with Catch2 (the `libs/catch2` submodule, or an installed Catch2 v3): FenrirTypes, FenrirSerialisation, FenrirMath, FenrirECS, FenrirApp, FenrirInput and FenrirDebugDraw always, FenrirAssets, FenrirDraw2D and FenrirSkeleton when assets are on, FenrirText when text is on, FenrirWindow, FenrirShaderCompiler, FenrirRenderer and FenrirPainter when the renderer is on, FenrirUI when the UI is on (the window tests report skipped without a display; the renderer's GL tests, CTest label `gl`, report skipped without a display or an OpenGL 4.6 core context, so run them on your own GPU before a PR that touches the OpenGL backend), FenrirPhysics when physics is on, FenrirScripting when scripting is on, physics from C# (FenrirPhysicsScripting) when both are, and text, the painter and the UI from C# (FenrirTextScripting, FenrirPainterScripting and FenrirUIScripting) when scripting and their packages are; and, when assets are on, `tools/move-asset`'s smoke run (`MoveAssetSmoke`, `tools/move-asset/README.md`). |
| `FENRIR_BUILD_EXAMPLES` | `ON` | Builds the demo apps on the demo scaffold (`examples/DemoScaffold/README.md`): `FenrirDemoScaffold`, `fenrir_add_demo_app`, RendererDemo (`examples/RendererDemo/README.md`), AnimationDemo (`examples/AnimationDemo/README.md`) and LightingDemo (`examples/LightingDemo/README.md`), UIDemo (`examples/UIDemo/README.md`), and, with `FENRIR_ENABLE_SCRIPTING`, ScriptingDemo (`examples/ScriptingDemo/README.md`), and, with `FENRIR_ENABLE_PHYSICS`, PhysicsDemo (`examples/PhysicsDemo/README.md`), with their tests and CTest smoke runs when `FENRIR_BUILD_TESTS` is on. They draw, and the scaffold's demo UI kit is FenrirUI's, so they exist only with `FENRIR_ENABLE_RENDERER` and `FENRIR_ENABLE_UI`. |
| `FENRIR_FETCH_DEMO_ASSETS` | `OFF` | Downloads the demo apps' large assets at configure time (ADR-0052): every file in `examples/LightingDemo/fetched-assets.json`, about 100 MB of Khronos models, Poly Haven panoramas and textures and an ambientCG map (taken out of its zip), each checked against its SHA-256 (a mismatch fails configure, naming the file), into `FENRIR_DEMO_ASSET_CACHE`, outside the build directory (by default `%LOCALAPPDATA%/FenrirEngine/demo-assets` on Windows, else `$XDG_CACHE_HOME` or `~/.cache`, under `FenrirEngine/demo-assets`), so a clean build does not download again. Without it the scenes that need them say so on screen. Tests and smoke runs never use them. |

### Project file

A game's settings live in its project file, `<name>.project.json5`, beside its asset root (ADR-0084): each package's
config by its canonical type name, read by `Fenrir::Project::Load` before any `Install` and filled over the code
defaults by `project.Get<T>()` (`packages/FenrirAssets/include/FenrirAssets/Project.hpp`). Four layers stack above the
code defaults, each above the one before, and merge field by field (a nested struct by its fields, a list whole):

1. `<name>.project.json5`, committed;
2. `<name>.project.<platform>.json5`, where the platform is `windows`, `linux` or `macos`, committed;
3. `<name>.project.local.json5`, your own overrides, such as an asset root elsewhere or a debug flag: never committed,
   and never written by the engine. The repository's `.gitignore` holds `*.project.local.json5`; a game's own
   repository needs the same line;
4. the command line's `--set Type.field.path=value`, such as `--set Fenrir::RendererConfig.vsync=false`: the value is
   JSON5, and a bare word reads as a string.

A platform or local file that is missing is skipped. A relative path resolves against the directory of the file that
set it, and a `--set` path against the working directory. At start-up the project logs the stack once: each layer's
file, found or absent, and each field set, with its value and the layer that set it.

### Generated artefacts

Described packages commit three generated artefacts, which the ordinary build never regenerates:

- an **API description** (`packages/<Package>/api/<Package>.api.json`, ADR-0042), generated from the package's headers by
  `tools/describe-api` (the `fenrir-describe-api` target; see `tools/describe-api/README.md`);
- the **bindings** generated from the descriptions by `packages/Iris/Tools/Iris.Bindings` (the `fenrir-generate-bindings`
  target, below);
- a **type registration** (ADR-0074), generated from the package's description by `tools/generate-type-registry` (the
  `fenrir-generate-type-registry` target; see `tools/generate-type-registry/README.md`):
  `include/<Package>/Generated/<Package>Types.hpp`, `src/Generated/<Package>Types.cpp` and a defaults test in
  `Tests/Generated/`. The package compiles it and links FenrirTypes, so the App's `TypeRegistry` app resource knows the
  package's types by name once its `Install` has run (FenrirMath's, FenrirECS's and FenrirApp's from the App's constructor).

After changing a described header, regenerate all three, in this order, and commit the result. It needs the .NET SDK and
a build directory configured with scripting on, as the clang-x64 and msvc-x64 presets are; with the renderer on, its
default, FenrirWindow's and FenrirRenderer's are among them.

```sh
cmake --build out/build/clang-x64-debug --target fenrir-describe-api && cmake --build out/build/clang-x64-debug --target fenrir-generate-bindings && cmake --build out/build/clang-x64-debug --target fenrir-generate-type-registry
```

Each target reads what the one before it writes, so they run one after another rather than as one `--target` list, whose
targets a build tool may run at once. CI's `.github/workflows/api-descriptions.yml` runs the same three, configured with
the renderer on, and fails a pull request that leaves the tree dirty.

A C# binding is generated from those descriptions and committed too: FenrirPhysics's components, events and shared
structs are written once, in its headers, and `packages/Iris/Tools/Iris.Bindings` generates their C# mirrors
(`packages/FenrirPhysics/Managed/Fenrir.Physics/Generated`), their Iris mappings and the extension's registration lists
(`packages/FenrirPhysics/Scripting/src/Generated`) and a defaults test (`packages/FenrirPhysics/Scripting/Tests/Generated`)
from `packages/FenrirPhysics/Scripting/api/FenrirPhysics.binding.toml`. Its native functions are written once too, as their
C++ definitions in `packages/FenrirPhysics/Scripting/src/PhysicsScripting.cpp`: `fenrir-describe-api` describes them into
`FenrirPhysics.natives.json` beside the binding's configuration, and the binding generates their C# declarations
(`PhysicsNative`), their registration and a test of their outputs. FenrirScripting's built-in extension is bound the same
way, from FenrirECS's description (the engine's Transform, Name, Relationship and Entity) and its natives in
`packages/FenrirScripting/src/Bindings.cpp`, by `packages/FenrirScripting/api/FenrirScripting.binding.toml`, and so is
every other engine extension: FenrirInput's, FenrirWindow's, FenrirAssets's, FenrirSkeleton's, FenrirAnimation's,
FenrirRenderer's, FenrirDebugDraw's, FenrirText's, FenrirPainter's and FenrirUI's, each by
its `packages/<Package>/Scripting/api/<Package>.binding.toml`. The Fenrir.Math contract's colour, ray and box are generated
by `packages/FenrirScripting/api/FenrirMath.binding.toml`, and every other binding names them through `uses` rather than
mirroring them again (ADR-0043).
After changing a shared type or a native, run
the three targets above and commit the result; CI fails on a stale binding as on a stale description or type
registration. What each contract still holds by hand is its facades (the static
classes scripts call, such as `Keyboard` or `Renderer`) and the behaviour of its mirrors, as `partial` parts beside the
generated ones.

The Iris checks are built from Iris itself with `IRIS_BUILD_TESTS`, see `packages/Iris/README.md`.
