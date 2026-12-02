# 01: `UISettings` in FenrirUI's selection in the `settings` role

**What to build:** FenrirUI's Install config becomes describable like the other six, so a project file can set it (ADR-0084, ADR-0074). The user chose to cover it on 2026-12-01; see the spec's "The settings types".

- **Selection.** Add `UISettings`, the flat set of bools that `UIConfig` carries, to FenrirUI's `.api.toml` selection in the `settings` role at `@version 1`. Field docs come from the header.
- **Regenerate** FenrirUI's description, its registration, and any bindings that change. CI's descriptions check fails on a dirty tree.
- **Test.** Add a FenrirUI test that `Describe<UISettings>` gives a description, and that a tree read through `FromTree`, with a local registry, fills the fields.

**Blocked by:** none.

**Touches:** `packages/FenrirUI/` (`include/FenrirUI/UI.hpp` docs if needed, `api/FenrirUI.api.toml` or its scripting `.api.toml`, generated outputs, `Tests/`). FenrirUI had no package selection of its own, so it gained `api/FenrirUI.api.toml` with a `[registration]`, and `UI::Install` registers FenrirUI's types first, as the other six packages' Installs do (ADR-0074).

**Status:** resolved

- [x] `UISettings` is described in the `settings` role, and every generated output regenerates clean.
- [x] A tree setting each field fills a `UISettings` through `FromTree`.
