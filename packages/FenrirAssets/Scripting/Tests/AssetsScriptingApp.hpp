#pragma once

// The assets scripting tests' part of FenrirScripting's ExtensionTestApp (spec seam 7): the fixture CTest names in
// FENRIR_TEST_ASSETS_FIXTURE, assets installed with its asset root FenrirAssets's test fixtures and the fixture shader
// registered as a built-in, and assets' extension. C++ calls the fixture's static methods through Iris and compares
// what C# did with what the store holds and what the same calls do from C++.

#include "ExtensionTestApp.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "DataAssetsTestPackage.hpp"
#include "Generated/DataAssetsTestPackageTypes.hpp"

#include "FenrirAssets/AssetStore.hpp"
#include "FenrirAssets/Assets.hpp"
#include "FenrirAssets/ShaderContainer.hpp"
#include "FenrirAssetsScripting/AssetsScripting.hpp"
#include "FenrirSerialisation/Encoding.hpp"
#include "FenrirSerialisation/Value.hpp"
#include "FenrirTypes/TypeRegistry.hpp"

namespace Fenrir::Testing
{
    // The fixture's types the tests call.
    inline constexpr const char* MeshBuilderType = "AssetsScriptFixture.MeshBuilder";
    inline constexpr const char* AssetCallsType = "AssetsScriptFixture.AssetCalls";
    inline constexpr const char* ImageCallsType = "AssetsScriptFixture.ImageCalls";
    inline constexpr const char* MaterialCallsType = "AssetsScriptFixture.MaterialCalls";
    inline constexpr const char* ShaderCallsType = "AssetsScriptFixture.ShaderCalls";

    // C#'s AssetOwner values.
    inline constexpr int sceneOwner = 0;
    inline constexpr int appOwner = 1;

    // The built-in name the fixture shader is registered under, so C# loads it as a game loads `builtin:lit`.
    inline constexpr const char* FixtureShaderName = "builtin:scripting-fixture";

    // How the tests carry a handle across Iris's scalar-only invoke (FindMethod passes numbers and pointers, not
    // structs): as two 32-bit halves in one std::uint64_t, the generation high and the index low, which the fixture's
    // TestHandle (Fixture/Meshes.cs) packs and unpacks the same way. The harness's own convention; not how a native
    // takes one (that is AssetHandle<T> itself, through a pointer).
    template <typename T>
    std::uint64_t BitsOf(AssetHandle<T> handle)
    {
        return (std::uint64_t{handle.generation} << 32u) | handle.index;
    }

    template <typename T>
    AssetHandle<T> HandleFrom(std::uint64_t bits)
    {
        return {static_cast<std::uint32_t>(bits), static_cast<std::uint32_t>(bits >> 32u)};
    }

    // The data asset a handle's bits (TestHandle) name, and a data asset handle's bits, as BitsOf packs a typed one.
    inline DataAssetHandle DataHandle(std::uint64_t bits)
    {
        return {static_cast<std::uint32_t>(bits), static_cast<std::uint32_t>(bits >> 32u)};
    }

    inline std::uint64_t BitsOf(DataAssetHandle handle)
    {
        return (std::uint64_t{handle.generation} << 32u) | handle.index;
    }

    // The value tree the store holds of the data asset `handle` names, decoded from the tree encoding.
    inline Serialisation::Value DecodedTreeOf(AssetStore& store, DataAssetHandle handle)
    {
        const std::optional<DataTree> tree = store.DataAssetTree(handle);
        {
            INFO("The store has no tree of the data asset");
            REQUIRE(tree.has_value());
        }
        RecordingLogger logger;
        Serialisation::ReadTreeResult decoded = Serialisation::DecodeTree(tree->bytes, "the store's tree", logger);
        INFO("The store's tree is not one object in the tree encoding");
        REQUIRE(decoded.tree.has_value());
        REQUIRE(decoded.tree->Kind() == Serialisation::ValueKind::Object);
        return std::move(*decoded.tree);
    }

    // Calls a fixture method that returns text; "<null>" if it returned null.
    template <typename... Args>
    std::string Text(Scripting& scripting, const char* typeName, const char* method, Args... arguments)
    {
        return Call<std::optional<std::string>>(scripting, typeName, method, arguments...).value_or("<null>");
    }

    // The fixture shader's parameters: tint (vec4, a colour), roughness (float), offset (vec2), emissive (vec3, no
    // pragma so zero) and baseColourTexture (default normal), as FenrirShaderCompiler would reflect `#pragma fenrir
    // default` lines for them (FenrirAssets's own material tests use the same).
    inline std::vector<ShaderParameter> FixtureParameters()
    {
        using Type = ShaderParameterType;
        return {
            {"tint", Type::Vector4, {1.0f, 0.5f, 0.25f, 1.0f}},
            {"roughness", Type::Float, {0.5f}},
            {"offset", Type::Vector2, {2.0f, 3.0f}},
            {"emissive", Type::Vector3, {}},
            {"baseColourTexture", Type::Texture, {}, DefaultTexture::Normal},
        };
    }

    // A shader container written by hand: one variant with the fixture's parameters.
    inline ShaderData FixtureShader()
    {
        ShaderContainer container;
        container.name = "ScriptingFixture";
        ShaderVariant variant;
        variant.stages.push_back({ShaderStage::Vertex, {0x07230203u}, {0x07230203u}});
        variant.stages.push_back({ShaderStage::Fragment, {0x07230203u}, {0x07230203u}});
        variant.parameters = FixtureParameters();
        container.variants.push_back(std::move(variant));
        ShaderData data;
        data.bytes = WriteShaderContainer(container);
        return data;
    }

    // Assets with its asset root FenrirAssets's test fixtures, or `root`, and FenrirAssets' data asset test package's
    // types registered, as a game registers its own, before scripting admits the fixture's C# data asset type that
    // extends one of them (Fixture/EnchantedWeapon.cs).
    struct AssetsPackages
    {
        explicit AssetsPackages(App& app,
                                std::filesystem::path root = std::filesystem::absolute(FENRIR_ASSETS_FIXTURES))
            : registered(Generated::RegisterDataAssetsTestPackageTypes(app.GetResource<TypeRegistry>())),
              assets(Assets::Install(app, {std::move(root)}))
        {
        }

        bool registered;
        Assets assets;
    };

    // An App with assets installed, the fixture shader registered as a built-in, and scripting running the fixture
    // with assets' extension.
    struct AssetsScriptingApp : ExtensionTestApp<AssetsPackages>
    {
        AssetsScriptingApp() : AssetsScriptingApp(std::filesystem::absolute(FENRIR_ASSETS_FIXTURES))
        {
        }

        // With its asset root `root`: a test's own, which a save may write into.
        explicit AssetsScriptingApp(std::filesystem::path root)
            : AssetsScriptingApp(
                  FixtureConfig(FixtureFromEnvironment("FENRIR_TEST_ASSETS_FIXTURE"), {Assets::ScriptingExtension()}),
                  std::move(root))
        {
        }

        // With scripting from `config`, which must list assets' extension (a test's own copy of the fixture to
        // reload, say), and the asset root `root`.
        AssetsScriptingApp(const ScriptingConfig& config, std::filesystem::path root)
            : ExtensionTestApp(config, std::move(root))
        {
            {
                INFO("The data asset test package's types did not register");
                REQUIRE(registered);
            }
            shader = Store().AddBuiltin<Shader>(FixtureShaderName, FixtureShader());
            INFO("The fixture shader was refused");
            REQUIRE(Store().IsValid(shader));
        }

        AssetsScriptingApp(const AssetsScriptingApp&) = delete;
        AssetsScriptingApp& operator=(const AssetsScriptingApp&) = delete;

        // Frees the data assets of the script's types a test made, before scripting stops, so the generation's end
        // finds their types free rather than keeping them.
        ~AssetsScriptingApp()
        {
            for (const DataAssetHandle& handle : scriptData)
            {
                (void)Store().Unload(handle.As<AssetsTest::WeaponData>());
            }
        }

        AssetHandle<Shader> shader;

        // The data assets of the script's types the test made (Hold), each freed as the app ends.
        std::vector<DataAssetHandle> scriptData;

        // Keeps `handle`, a data asset of one of the script's types, to free as the app ends; gives it back.
        DataAssetHandle Hold(DataAssetHandle handle)
        {
            if (!handle.IsEmpty())
            {
                scriptData.push_back(handle);
            }
            return handle;
        }

        AssetStore& Store()
        {
            return assets.Store();
        }

        template <typename... Args>
        std::string Text(const char* typeName, const char* method, Args... arguments)
        {
            return Testing::Text(scripting, typeName, method, arguments...);
        }
    };
} // namespace Fenrir::Testing
