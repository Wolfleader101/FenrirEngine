# 07: Sidecars watched beside their source

**What to build:** a developer edits a sidecar, and the running app reimports the asset it configures (ADR-0081, ADR-0084). See the spec's "Import sidecars".

- **The sidecar watch.** The store's `AssetWatcher` gains a watch on the sidecar path of every imported model and image, whether or not the sidecar exists.
  - The watch redirects to its source. A change reimports the source asset through its importer and `Replace`. It never loads a file at the sidecar's own key.
  - The watch is forgotten with its source.
- **On a change:**
  - Creating or editing a sidecar reimports with the new options.
  - Deleting one reimports with defaults. This differs from a deleted source, which warns and keeps its data.
  - The revision bumps, and `Reloaded()` lists the asset.
- **On failure:** a broken sidecar edit reimports with what parsed and logs its diagnostics once per change.

**Blocked by:** 06.

**Touches:** `packages/FenrirAssets/` (`src/AssetWatcher.*`, `src/AssetStore.cpp`, `src/ModelLoading.cpp`, `Tests/HotReload.cpp`)

**Status:** ready-for-agent

- [ ] Over a `TempRoot` with both reload intervals at zero, writing a sidecar beside a loaded model reimports it within two frames. The new scale is on the root, and the handle is in `Reloaded()`.
- [ ] Editing an image's sidecar to `mipmaps: false` reimports the image.
- [ ] Deleting a sidecar reimports with defaults.
- [ ] Unloading the source drops its sidecar watch.
