#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Fenrir
{
    /** @brief The up axis a model file's data is in, for when its header is absent (OBJ has none) or wrong. */
    enum class ImportAxes : std::uint8_t
    {
        /** @brief As the file says: an FBX file's header; +Y for glTF, which is always Y-up, and for OBJ. */
        FromFile,
        /** @brief +Y is up. */
        YUp,
        /** @brief +Z is up, as Blender and most CAD tools write. */
        ZUp,
    };

    /** @brief Which kinds of sub-asset a model file's import keeps. A kind dropped leaves its labels unloaded. */
    struct ModelImportKeep
    {
        /** @brief The meshes (`#Mesh0`...). Dropped, the model's nodes hold no meshes. */
        bool meshes = true;
        /** @brief The materials (`#Material0`...). Dropped, every mesh draws with the store's `builtin:white`. */
        bool materials = true;
        /**
         * @brief The images (`#Image0`...). Dropped, each material's textures are left to its shader's defaults
         * (white, black or a flat normal).
         */
        bool images = true;
        /**
         * @brief The skins, and the skeletons they and the file's marked bones make (`#Skeleton0`...). Dropped, a
         * skinned mesh imports rigid under its node, with its vertices as the file has them.
         */
        bool skins = true;
        /** @brief The animation clips (`#Clip0`...). */
        bool clips = true;
    };

    /**
     * @brief How a model file imports (ADR-0084): the options its sidecar, `<file>.import.json5` beside it, holds. The
     * sidecar is the envelope of this type, with no identity (ADR-0076); nothing in it is required, and a missing one
     * means these defaults, today's import.
     *
     * @version 1
     */
    struct ModelImportOptions
    {
        /**
         * @brief Multiplied into the root nodes' transforms, where ufbx's unit conversion already sits, so the whole
         * model, its skeletons and its clips scale with it. A positive number.
         */
        float scale = 1.0f;
        /** @brief The up axis the file's data is in; rotated to +Y on the root nodes when it is not the file's own. */
        ImportAxes axes = ImportAxes::FromFile;
        /** @brief The kinds of sub-asset kept. */
        ModelImportKeep keep;
        /** @brief The names of the clips kept, in the file's order; empty keeps every clip. */
        std::vector<std::string> clips;
        /**
         * @brief The name of the node every skeleton's owner is, over glTF's `skin.skeleton` and the nearest non-bone
         * ancestor (ADR-0031); empty for those rules. It must be no bone and above the skeleton's root bones.
         */
        std::string skeletonRoot;
    };

    /** @brief The colour space an image file's import gives it. */
    enum class ImportColourSpace : std::uint8_t
    {
        /**
         * @brief By the file and its use: an HDR file is linear and any other sRGB, until a model's material first
         * uses the image (ADR-0024).
         */
        FromUse,
        /** @brief Encoded through the sRGB curve, whatever the file or its use. */
        Srgb,
        /** @brief Stored as they are, whatever the file or its use. */
        Linear,
    };

    /**
     * @brief How an image file imports (ADR-0084): the options its sidecar, `<file>.import.json5` beside it, holds. The
     * sidecar is the envelope of this type, with no identity (ADR-0076); nothing in it is required, and a missing one
     * means these defaults, today's import. An image a model file embeds has no sidecar, and takes these defaults.
     * Sampler defaults stay on the material.
     *
     * @version 1
     */
    struct ImageImportOptions
    {
        /** @brief The colour space the image is marked with. */
        ImportColourSpace colourSpace = ImportColourSpace::FromUse;
        /** @brief Whether the renderer makes the image's mip levels at upload; without them it uploads one level. */
        bool mipmaps = true;
    };
} // namespace Fenrir
