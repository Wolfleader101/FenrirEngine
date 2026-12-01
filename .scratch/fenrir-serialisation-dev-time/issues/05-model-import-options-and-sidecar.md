# 05: `ModelImportOptions` and the model sidecar

**What to build:** a file beside a model changes how it imports, with defaults when the file is missing (ADR-0084, ADR-0076). See the spec's "Import sidecars".

- **`Fenrir::ModelImportOptions`.** A `settings` type at `@version 1` in FenrirAssets. Its fields:
  - `scale`, 1.0 by default. It multiplies into the root nodes' transforms.
  - `axes`, an `ImportAxes { FromFile, YUp, ZUp }`.
  - `keep { meshes, materials, images, skins, clips }`, all true by default.
  - `clips`, an empty list by default, meaning all clips.
  - `skeletonRoot`.
- **`Detail::ImportModel(file, options)`** applies each option:
  - A dropped kind leaves its labels unloaded.
  - A mesh with no material, or a material with no image, takes the store's white defaults.
  - `skeletonRoot` overrides `skin.skeleton` and the nearest-non-bone rule.
- **The sidecar.** `<source>.import.json5` is read at load through the `AssetSource` seam, using the project envelope's sibling reader or a shared one.
  - A missing sidecar means defaults.
  - A broken one applies what parsed and defaults the rest, and makes the load `Partial` with located diagnostics.
  - An embedded image has no sidecar.

**Blocked by:** 03.

**Touches:** `packages/FenrirAssets/` (`include/FenrirAssets/` options header, `src/Importers/ModelImporter.*`, `src/ModelLoading.cpp`, `src/AssetStore.cpp`, `src/Envelope.*`, its `.api.toml` and generated outputs, `Tests/Models.cpp`)

**Status:** ready-for-agent

- [ ] A sidecar scales `scene.glb`'s root, reads `scene.obj` Z-up, keeps only the named clips of `skinned.gltf`, and moves its skeleton root.
- [ ] A dropped kind's label fails to load, with a diagnostic.
- [ ] No sidecar gives today's import. A broken one gives `Partial`, a located diagnostic and the defaults.
