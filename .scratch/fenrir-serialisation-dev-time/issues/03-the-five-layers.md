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

**Status:** ready-for-agent

- [ ] A stack of project, platform and local files plus `--set` gives the merged values, with a nested struct merged and a list replaced.
- [ ] `Provenance` names each field's layer, and the logged stack lists each layer and each changed field.
- [ ] A path in the local file resolves against that file's directory, and one in `--set` against the working directory.
- [ ] `.gitignore` and the README section are in place.
