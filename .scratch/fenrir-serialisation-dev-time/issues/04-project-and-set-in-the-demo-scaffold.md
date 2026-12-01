# 04: `--project` and `--set` in the demo scaffold

**What to build:** every demo runs from a project file and command-line overrides, and falls back to its code defaults with neither (ADR-0084). See the spec's "The demo scaffold".

- **Parsing.** `DemoRunOptions` gains `project` and `overrides`, read by `DemoRunOptions::FromCommandLine(argc, argv, problems)`.
  - `--project <path>` takes a path.
  - `--set Type.field=value` can repeat.
  - An unknown argument is a problem, logged once.
- **Running.** Each demo's `main(argc, argv)` passes the options through `DemoConfig::run`.
  - The command line merges over `FromEnvironment`.
  - `FENRIR_DEMO_*` still apply over the project.
- **Installing.** `DemoScaffold::Install` calls `Project::Load` once.
  - It fills Window, Renderer, Assets, Scripting and UI through `project.Get<T>(defaults)`, with today's values as `defaults`.
  - It hands `Project&` to `installPackages`.
  - PhysicsDemo and AnimationDemo fill `PhysicsConfig` and `AnimationConfig` through it.
  - A missing `--project` file makes `Run` return non-zero.
- **The script assembly.** `scriptAssembly`'s default resolves against the executable's directory, not the asset root's parent. The user decided this on 2026-12-01.
- **Tests.** `examples/DemoScaffold/Tests/` gains `FromCommandLine` cases, and a null-backend smoke run through `--project` that sets `AssetsConfig`'s root or `ProjectConfig.name` and observes it.

**Blocked by:** 01, 03.

**Touches:** `examples/DemoScaffold/` (`src/`, its headers, `Tests/`), each demo's `src/main.cpp`, PhysicsDemo's and AnimationDemo's install code

**Status:** ready-for-agent

- [ ] Each switch, repeats and an unknown argument parse as specified.
- [ ] A demo with no `--project` runs exactly as before. One with `--project` takes its configs from the file and `--set`.
- [ ] PhysicsDemo's `PhysicsConfig` comes from the project through `installPackages`.
- [ ] The script assembly is found beside the executable when the project moves the asset root.
