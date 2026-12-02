# 03: The five layers: platform, local and `--set`, merge, provenance and the start-up log

**What to build:** a developer overrides the project per platform, per machine and per run, and can see where each value came from (ADR-0084). See the spec's "`Project::Load` and the five layers".

- **The layers.** `Load` reads the project file first, then each of these above it:
  1. `<name>.project.<platform>.json5`, where the platform is `windows`, `linux` or `macos`;
  2. `<name>.project.local.json5`;
  3. the `overrides`, each `Type.field.path=value`, with a JSON5 value and a bare word read as a string.

  A missing platform or local file is simply absent.
- **Merging.** The layers merge field by field: nested structs merge, and a list replaces the list below. The caller's code defaults are the bottom layer, through `Get<T>`.
- **Paths.** A path resolves against the directory of the layer file that set it. A `--set` path resolves against the working directory.
- **Provenance.** `Project::Layer { Default, Project, Platform, Local, CommandLine }`, read through `project.Provenance(typeName, fieldPath)`.
- **The start-up log.** In a development build, `Load` logs the stack once at `Info`: each layer's file, found or absent, then each field set above its default, with its value and layer.
- **Repo files.** `.gitignore` gains `*.project.local.json5`. `README.md` gains a "Project file" subsection under "Building and testing", after the options table.

**Blocked by:** 02.

**Touches:** `packages/FenrirAssets/` (`include/FenrirAssets/Project.hpp`, `src/Project.cpp`, `Tests/Project.cpp`, `fixtures/project/`), `.gitignore`, `README.md`

**Status:** resolved

- [x] A stack of project, platform and local files plus `--set` gives the merged values, with a nested struct merged and a list replaced.
- [x] `Provenance` names each field's layer, and the logged stack lists each layer and each changed field.
- [x] A path in the local file resolves against that file's directory, and one in `--set` against the working directory.
- [x] `.gitignore` and the README section are in place.

## Comments

- **Each layer is read on its own, then applied in order.** `Get<T>` upgrades each layer's entry from its own `version` and reads it through `FromTree` over the value the layers below left. That gives the merge: a field a layer leaves out keeps the value below, a nested struct merges by field, and a list replaces the list below. Each diagnostic names its own layer's file and line. A value a layer cannot read keeps the value below it.
- **A missing step in any layer keeps every default.** The spec says such an entry "applies nothing for that type", so no layer of that type applies.
- **A `--set` is at the type's own version.** It has no `version`, and is written now for the type as it is, so it is never upgraded. A file's entry with no `version` is at 1, as before.
- **A bare word.** A `--set` value that does not read as JSON5, and does not open with `{`, `[` or a quote, reads as a string, so `--set Fenrir::ProjectConfig.firstScene=scenes/debug.scene.json5` needs no quotes. A malformed `--set` is one error, in a diagnostic named `--set`, and is skipped.
- **Provenance is by the files' spelling, then the type's.** Before a type's first `Get<T>`, `Provenance` and the start-up log read the files' merged trees as written. The first `Get<T>` re-records the type's fields from the upgraded trees with its description, so an upgrader's rename and a field's former name report under the current name. A nested struct's own path gives the highest layer that set a field inside it.
- **The sibling files are found by name.** `.json5` is taken off the project file's name, so `game.project.json5` has `game.project.windows.json5` and `game.project.local.json5`. A missing project file still reads no other layer and logs no stack: the project holds nothing.
- **Every build logs the stack.** No development or cooked switch exists yet (ADR-0085's cooking work), so the log is unconditional.
- **`Entry(typeName)`** now gives every layer's entries merged as written, before any upgrade.
- **The fixture stack** is `fixtures/project/stack.project.json5` with one identical file per platform, so the tests pass on each. The local file is written by the test.
- **Open for the user, from review:** a missing step in one layer (a stale local file, say) keeps the caller's defaults for every layer of that type, as the spec reads ("it applies nothing for that type, and the type falls back to the caller's defaults"). Skipping only the stale layer is the other reading.
- **Provenance names the layer whose entry names a field,** even when that layer's value failed to read and the value below was kept. The value's located error says so.
- **The logged stack is as the files spell it:** a field set to its default value is still listed, and one under a former name is logged under that name, since `Load` knows no descriptions.
