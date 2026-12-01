# 02: `Fenrir::Project`: the project envelope, `Load` of one file, a private registry, `Get<T>`, `ProjectConfig`, and upgraders

**What to build:** a game reads its configs from one `<name>.project.json5` before any `Install`, with no `App` (ADR-0084, ADR-0077). See the spec's "The project file" and "`Project::Load` and the five layers".

- **The project envelope reader.** It sits beside the scene envelope's in `src/Envelope.*` and shares `FormatProblem`.
  - The envelope is `type: "Fenrir::Project"` with a layout `version` constant, and no `sub`.
  - Its `data` maps canonical type names to fields.
  - `Fenrir::Project` is unregistered.
- **`Fenrir::Project::Load(path, overrides, logger) -> Project`.** In this ticket it reads only the project file. Ticket 03 adds the platform, local and `--set` layers, so take `overrides` in the signature now and apply them there.
  - A missing or unreadable file gives one error diagnostic and an empty `Project`.
- **`Project` owns a private `TypeRegistry`**, so it is move-only.
- **`project.Get<T>(T defaults = T{}) -> T`.**
  - It registers `Describe<T>::Description()` in the project's registry on first use.
  - It fills over `defaults` through `FromTree`.
  - An unknown field warns and is dropped.
  - A type the build doesn't know is kept opaque, with no diagnostic.
  - A path field resolves against the project file's directory, and an absolute path is kept.
- **Upgraders.** `project.RegisterUpgrader<T>(fromVersion, upgrader)` registers into the project's registry. An older tree with no upgrader is `MissingStep`, and the type keeps the caller's defaults.
- **`Fenrir::ProjectConfig { name, firstScene }`.** A settings type at `@version 1`, described in FenrirAssets' selection.
- **The asset root.** With a project file, an empty `AssetsConfig::root` is `assets/` beside it.
- **`Project::Diagnostics()`.** It returns the located diagnostics, and `Load` logs each once.

**Blocked by:** none.

**Touches:** `packages/FenrirAssets/` (a new `include/FenrirAssets/Project.hpp`, a new `src/Project.cpp`, `src/Envelope.*`, its `.api.toml` and generated outputs, `Tests/` (a new `Project.cpp`, `fixtures/project/`, a `@version 2` test settings type in `Tests/Package/`))

**Status:** resolved

- [x] A fixture project file fills `AssetsConfig` and `ProjectConfig` over code defaults, and a relative root resolves against the file's directory.
- [x] An unknown field warns once. An unknown type is kept with no diagnostic. A missing file gives one error.
- [x] An upgrader registered on the `Project` raises the `@version 2` test type, and an older tree with no upgrader keeps the defaults with `MissingStep`.

## Comments

- **The envelope check is shared.** `CheckProjectEnvelope` and `CheckSceneEnvelope` share one check of `format`, `type` and layout `version`, so the scene envelope's problem type is now `EnvelopeProblem`. `TakeVersion` moved from the scene reader to `Envelope.*`, since a project entry spells its `version` as a scene entry does.
- **A partial envelope may leave out `data`.** A project file with no `data` sets nothing, with no diagnostic. A `sub` is warned about and ignored. A `data` entry that is not an object is one error, and is skipped.
- **Only the paths a file sets resolve.** `Get<T>` walks the entry's tree beside the value, so a path the caller passed in `defaults` stays as the caller gave it. Paths in lists, optionals and nested structs resolve too.
- **Each diagnostic is logged once.** The first `Get<T>` upgrades the entry and logs what it finds. A later `Get<T>` reads the same upgraded tree through a silent logger, so an unknown field warns once, however often its type is asked for.
- **`Entry(typeName)`** gives the file's entry for any type, read or not, so a test sees an unknown type kept. `File()` gives the project file read, absolute.
- **An upgrader registered after the first `Get<T>` of its type is too late:** the entry was already upgraded. Callers register before, as the spec says.
