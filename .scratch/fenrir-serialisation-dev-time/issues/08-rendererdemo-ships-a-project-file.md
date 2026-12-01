# 08: RendererDemo ships `RendererDemo.project.json5`, and its smoke runs pass `--project`

**What to build:** one demo shows a real project file end to end (ADR-0084). See the spec's "The demo scaffold".

- **The project file.** RendererDemo gains `RendererDemo.project.json5`. It sets:
  - its window title;
  - a renderer quality field, such as `msaa`;
  - `ProjectConfig.name`.
- **`fenrir_add_demo_app`:**
  - It copies an app's `<App>.project.json5` beside the executable, when the app has one.
  - Its smoke-run `add_test` passes `--project` when the file exists.
- **Merge risk.** The unbuilt game-build spec rewrites this CMake file's asset copying into `fenrir_copy_assets`. Keep the change small, so whichever lands second merges easily.

**Blocked by:** 04, 07.

**Touches:** `examples/RendererDemo/` (the project file), `examples/DemoScaffold/cmake/FenrirDemoApp.cmake`

**Status:** ready-for-agent

- [ ] RendererDemo's executable directory holds its project file after a build.
- [ ] Its smoke runs load the project, and the logged stack shows the file's fields.
- [ ] A demo without a project file still runs its smoke runs without `--project`.
