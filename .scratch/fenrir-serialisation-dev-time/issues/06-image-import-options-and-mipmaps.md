# 06: `ImageImportOptions` and the image sidecar, with `mipmaps` through to `ImageUpload`

**What to build:** a file beside an image sets its colour space, and whether it gets mipmaps (ADR-0084). See the spec's "Import sidecars".

- **`Fenrir::ImageImportOptions`.** A `settings` type at `@version 1` in FenrirAssets, with two fields:
  - `colourSpace`, an `ImportColourSpace { FromUse, Srgb, Linear }`. `FromUse` is today's rule.
  - `mipmaps`, `true` by default.
- **`Detail::ImportImage(bytes, options)`** takes the options. The image sidecar is read at load, as ticket 05 reads the model sidecar.
- **`ImageData` gains `mipmaps`.** FenrirRenderer's `ImageUpload` honours it: when `mipmaps` is false, it uploads one level and does not call `WriteWithMips`.
- **Sampler defaults** stay on the material.

**Blocked by:** 05.

**Touches:** `packages/FenrirAssets/` (`include/FenrirAssets/ImageData.hpp`, the options header, `src/Importers/ImageImporter.*`, `src/AssetStore.cpp`, `.api.toml` and generated outputs, `Tests/Images.cpp`), `packages/FenrirRenderer/src/` (`ImageUpload`), its tests

**Status:** ready-for-agent

- [ ] With a sidecar, a PNG is forced linear and an HDR forced sRGB.
- [ ] `mipmaps: false` gives `ImageData::mipmaps` false, and `ImageUpload` uploads one level.
- [ ] No sidecar gives today's colour spaces with mipmaps.
