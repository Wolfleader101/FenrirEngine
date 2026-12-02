#include "Importers/ModelImporter.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <string>
#include <vector>

namespace Fenrir::Detail
{
    namespace
    {
        std::string LowerExtension(const std::filesystem::path& file)
        {
            std::string extension = file.extension().string();
            std::transform(extension.begin(), extension.end(), extension.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return extension;
        }

        bool IsGltf(const std::string& extension)
        {
            return extension == ".gltf" || extension == ".glb";
        }

        // Smooth normals, each the area-weighted sum of the faces that share the vertex (a triangle's cross product
        // is twice its area). A vertex no triangle uses, or whose faces cancel out, faces +Z.
        void GenerateNormals(MeshData& mesh)
        {
            mesh.normals.assign(mesh.positions.size(), Math::Vec3(0.0f));
            for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
            {
                const std::uint32_t a = mesh.indices[i];
                const std::uint32_t b = mesh.indices[i + 1];
                const std::uint32_t c = mesh.indices[i + 2];
                const Math::Vec3 face =
                    glm::cross(mesh.positions[b] - mesh.positions[a], mesh.positions[c] - mesh.positions[a]);
                mesh.normals[a] += face;
                mesh.normals[b] += face;
                mesh.normals[c] += face;
            }
            for (Math::Vec3& normal : mesh.normals)
            {
                const float length = glm::length(normal);
                normal = length > 0.0f ? normal / length : Math::Vec3(0.0f, 0.0f, 1.0f);
            }
        }

        void Normalise(ModelImport& model)
        {
            for (ImportedNode& node : model.nodes)
            {
                const float length = glm::length(node.rest.rot);
                if (!(length > 0.0f) || !std::isfinite(length))
                {
                    model.warnings.push_back(
                        std::format("node '{}' has a rotation of no length; it is read as no rotation", node.name));
                    node.rest.rot = Math::Quat(1.0f, 0.0f, 0.0f, 0.0f);
                    continue;
                }
                node.rest.rot = node.rest.rot / length;
            }
            for (ImportedMesh& mesh : model.meshes)
            {
                if (mesh.data.normals.empty() && !mesh.data.positions.empty())
                {
                    GenerateNormals(mesh.data);
                }
            }
        }

        // The turn taking `up`, unit length, to +Y: the shortest arc, or a half turn about +X for -Y. +Z up turns a
        // quarter about -X, as ufbx and Blender's exporters turn it.
        Math::Quat TurnToYUp(const Math::Vec3& up)
        {
            const Math::Vec3 y(0.0f, 1.0f, 0.0f);
            const float cosine = glm::dot(up, y);
            if (cosine < -0.9999f)
            {
                return Math::Quat(0.0f, 1.0f, 0.0f, 0.0f);
            }
            const Math::Vec3 axis = glm::cross(up, y);
            return glm::normalize(Math::Quat(1.0f + cosine, axis.x, axis.y, axis.z));
        }

        // `scale` and `turn` put above a root node's local transform, as if a parent held them.
        void PutAbove(Transform& rest, float scale, const Math::Quat& turn)
        {
            rest.pos = turn * (rest.pos * scale);
            rest.rot = glm::normalize(turn * rest.rot);
            rest.scale *= scale;
        }

        // The same for a clip's keys on a root node, and their cubic tangents, which are linear in the keys.
        void PutAbove(ClipChannel& channel, float scale, const Math::Quat& turn)
        {
            const auto move = [&](Math::Vec4& value) {
                switch (channel.path)
                {
                case ClipPath::Translation: {
                    const Math::Vec3 moved = turn * (Math::Vec3(value) * scale);
                    value = Math::Vec4(moved, value.w);
                    break;
                }
                case ClipPath::Rotation: {
                    // Stored (x, y, z, w), glTF's order; glm's constructor takes w first.
                    const Math::Quat turned = turn * Math::Quat(value.w, value.x, value.y, value.z);
                    value = Math::Vec4(turned.x, turned.y, turned.z, turned.w);
                    break;
                }
                case ClipPath::Scale:
                    value = Math::Vec4(Math::Vec3(value) * scale, value.w);
                    break;
                }
            };
            std::ranges::for_each(channel.values, move);
            std::ranges::for_each(channel.inTangents, move);
            std::ranges::for_each(channel.outTangents, move);
        }

        void DropKinds(ModelImport& model, const ModelImportKeep& keep)
        {
            if (!keep.meshes)
            {
                model.meshes.clear();
                for (ImportedNode& node : model.nodes)
                {
                    node.meshes.clear();
                }
            }
            if (!keep.images)
            {
                model.images.clear();
                for (ImportedMaterial& material : model.materials)
                {
                    material.textures.clear();
                }
            }
            // The meshes keep their material indices; the store puts its white material in place of every one.
            if (!keep.materials)
            {
                model.materials.clear();
            }
            if (!keep.skins)
            {
                model.skins.clear();
                for (ImportedMesh& mesh : model.meshes)
                {
                    mesh.skin = -1;
                    mesh.joints.clear();
                    mesh.weights.clear();
                }
                for (ImportedNode& node : model.nodes)
                {
                    node.markedBone = false;
                }
            }
            if (!keep.clips)
            {
                model.clips.clear();
            }
        }

        void KeepClips(ModelImport& model, const ModelImportOptions& options)
        {
            const std::vector<std::string>& names = options.clips;
            // With every clip dropped, the list names nothing to keep.
            if (names.empty() || !options.keep.clips)
            {
                return;
            }
            for (const std::string& name : names)
            {
                if (std::ranges::none_of(model.clips, [&](const ImportedClip& clip) { return clip.name == name; }))
                {
                    model.warnings.push_back(
                        std::format("the import options keep the clip '{}', which the file does not have", name));
                }
            }
            std::erase_if(model.clips,
                          [&](const ImportedClip& clip) { return std::ranges::find(names, clip.name) == names.end(); });
        }

        void MoveRoots(ModelImport& model, const ModelImportOptions& options)
        {
            Math::Quat turn(1.0f, 0.0f, 0.0f, 0.0f);
            if (options.axes != ImportAxes::FromFile)
            {
                const Math::Vec3 wanted =
                    options.axes == ImportAxes::ZUp ? Math::Vec3(0.0f, 0.0f, 1.0f) : Math::Vec3(0.0f, 1.0f, 0.0f);
                // The root nodes already turn the backend's up axis to +Y: that is undone, and the wanted one's put on.
                turn = glm::normalize(TurnToYUp(wanted) * glm::inverse(TurnToYUp(model.up)));
            }
            const float scale = options.scale;
            if (scale == 1.0f && std::abs(std::abs(turn.w) - 1.0f) < 1e-6f)
            {
                return;
            }
            for (ImportedNode& node : model.nodes)
            {
                if (node.parent < 0)
                {
                    PutAbove(node.rest, scale, turn);
                }
            }
            for (ImportedClip& clip : model.clips)
            {
                for (std::size_t c = 0; c < clip.data.channels.size() && c < clip.targets.size(); ++c)
                {
                    if (model.nodes[clip.targets[c]].parent < 0)
                    {
                        PutAbove(clip.data.channels[c], scale, turn);
                    }
                }
            }
        }

        void FindSkeletonRoot(ModelImport& model, const std::string& name)
        {
            if (name.empty())
            {
                return;
            }
            std::size_t found = 0;
            for (std::size_t i = 0; i < model.nodes.size(); ++i)
            {
                if (model.nodes[i].name == name && found++ == 0)
                {
                    model.skeletonRoot = static_cast<std::int32_t>(i);
                }
            }
            if (found == 0)
            {
                model.warnings.push_back(std::format("the import options name '{}' as the skeleton root, but no node "
                                                     "has that name; each skeleton's owner is found as without it",
                                                     name));
            }
            else if (found > 1)
            {
                model.warnings.push_back(std::format("the import options name '{}' as the skeleton root, which {} "
                                                     "nodes are called; the first is taken",
                                                     name, found));
            }
        }
    } // namespace

    void ApplyOptions(ModelImport& model, const ModelImportOptions& options)
    {
        DropKinds(model, options.keep);
        KeepClips(model, options);
        MoveRoots(model, options);
        FindSkeletonRoot(model, options.skeletonRoot);
    }

    bool IsModelFile(const std::filesystem::path& file)
    {
        const std::string extension = LowerExtension(file);
        return IsGltf(extension) || extension == ".fbx" || extension == ".obj";
    }

    ModelImport ImportModel(const std::filesystem::path& file, const ModelImportOptions& options)
    {
        ModelImport model = IsGltf(LowerExtension(file)) ? ImportGltf(file) : ImportUfbx(file);
        if (model.error.empty())
        {
            Normalise(model);
            ApplyOptions(model, options);
            ResolveSkinning(model);
        }
        return model;
    }
} // namespace Fenrir::Detail
