# 09: The C# scene doors: `LoadScene`, `CopyScene`, both `SaveScene`s, and a deferred `LoadSceneInto`

**What to build:** C# loads, copies, saves and merges scene files through the `Assets` facade, beside ticket 13's `Scenes` facade (ADR-0079, ADR-0082, ADR-0029). See the spec's "Scenes from C#".

- **`@facade Assets` natives**, each reaching the App through the native guard's context:
  - `LoadScene(path, name) -> ScriptSceneLoadResult` creates and fills the named scene at once, inactive, as `Scenes.Create` does. The caller activates it with `Scenes.SetActive`.
  - `CopyScene(name) -> bool` copies the active scene under `name`, at once, inactive.
  - `SaveScene(path)` and `SaveScene(root, path)` return `ScriptSceneSaveResult`. Ids are minted through the change buffer.
  - `LoadSceneInto(path, parent = Entity.None) -> ScriptSceneLoadResult` builds in a scratch scene and replays through the change buffer (`RecordCall`), as `Renderer.SpawnModel` does.
- **Result structs.** `ScriptSceneLoadResult` and `ScriptSceneSaveResult` are flat, described shared structs in `ScriptAssets.hpp`. They hold:
  - the status, as `LoadStatus` or `SaveStatus`, described in `FenrirAssetsScripting.api.toml`;
  - the counts.

  Diagnostics and roots are not crossed.

**Blocked by:** 03, 08, 13.

**Touches:** `packages/FenrirAssets/Scripting/` (`include/FenrirAssetsScripting/ScriptAssets.hpp`, `src/AssetsScripting.cpp`, its `.api.toml` and binding configuration, the fixture, `Tests/`); as built, also `packages/FenrirAssets/` (`include/FenrirAssets/AssetStore.hpp`, `src/SceneWriter.cpp`, `src/SceneReader.cpp`, `Tests/Scenes.cpp`) for `MergeScene` and `PlaceEntityId`, and `Fenrir.Scripting.csproj`'s fixture list

**Status:** ready-for-agent

- [x] `LoadScene` from C#, then `Scenes.SetActive`, gives the same entities and counts as C++ over FenrirAssets' scene fixtures.
- [x] `SaveScene` from C# writes the same bytes C++ does, with a C# component written by canonical name.
- [x] `LoadSceneInto` from inside a system applies after the change buffer replays, and gives its counts.
- [x] `CopyScene` makes a named copy.
