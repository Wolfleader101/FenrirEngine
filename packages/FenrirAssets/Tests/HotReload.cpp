// Hot reload (ADR-0081): the store watches each file it loaded, data asset or imported, and, between frames, replaces
// a changed one in place under the handles it already gave, bumping revisions and listing each swap in Reloaded(). A
// broken edit keeps the old value and says why once; a deleted file keeps its data with one warning. Every test runs
// on a temporary asset root of its own, with both reload intervals at zero, and rewrites files between RunFrame calls.
// An imported model or image's import sidecar is watched beside it: a change to it reimports the file it configures.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "AssetsProbe.hpp"
#include "DataAssetsTest.hpp"
#include "FenrirAssets/ShaderContainer.hpp"

using AssetsTest::CountContaining;
using AssetsTest::DataApp;
using AssetsTest::Fixtures;
using AssetsTest::ShieldData;
using AssetsTest::Sword;
using AssetsTest::TempRoot;

namespace
{
    namespace fs = std::filesystem;

    constexpr std::string_view SwordPath = "data/sword.asset.json5";
    constexpr std::string_view SheathedPath = "data/sheathed-sword.asset.json5";

    // A frame's length; the store's watch reads the real clock, so only the reload intervals matter.
    constexpr double Frame = 1.0 / 60.0;

    // A sword envelope whose display name is `name`, its other fields the fixture's.
    std::string SwordText(std::string_view name, std::string_view extra = {})
    {
        return std::string(
                   "{\n  format: 1,\n  type: \"AssetsTest::Sword\",\n  version: 2,\n  data: {\n    displayName: \"") +
               std::string(name) + "\",\n    stats: { damage: 25, weight: 3.5 },\n" + std::string(extra) + "  },\n}\n";
    }

    // A config whose asset root is `root`, watching with no interval and no debounce, as a test needs.
    Fenrir::AssetsConfig Watching(const TempRoot& root, bool hotReload = true)
    {
        Fenrir::AssetsConfig config{root.Path()};
        config.hotReload = hotReload;
        config.reloadInterval = 0;
        config.reloadDebounce = 0;
        return config;
    }

    // Runs `frames` frames.
    void RunFrames(DataApp& test, int frames)
    {
        for (int frame = 0; frame < frames; ++frame)
        {
            test.app.RunFrame(Frame);
        }
    }

    // How many of this frame's reloads are of `handle`.
    template <typename T>
    std::size_t TimesReloaded(DataApp& test, Fenrir::AssetHandle<T> handle)
    {
        std::size_t times = 0;
        for (const Fenrir::ReloadedAsset& reloaded : test.store.Reloaded())
        {
            times += reloaded.Is(handle) ? 1 : 0;
        }
        return times;
    }

    // Loads the copied sword for the app, and runs a frame so the watch has looked at it once.
    Fenrir::AssetHandle<Sword> LoadSword(DataApp& test)
    {
        const Fenrir::LoadResult<Sword> loaded = test.store.Load<Sword>(SwordPath, Fenrir::AssetOwner::App());
        INFO("the copied sword loads whole");
        REQUIRE(loaded.Status() == Fenrir::LoadStatus::Succeeded);
        RunFrames(test, 1);
        return loaded.handle;
    }
} // namespace

TEST_CASE("A rewritten data asset reads its new value through the same handle within two frames",
          "[assets][data][reload]")
{
    TempRoot root;
    root.Copy(Fixtures() / SwordPath, SwordPath);
    DataApp test(Watching(root));
    const Fenrir::AssetHandle<Sword> sword = LoadSword(test);
    const std::uint32_t revision = test.store.Revision(sword);

    root.Write(SwordPath, SwordText("Reforged longsword"));
    RunFrames(test, 2);

    const Sword* value = test.store.TryGet(sword);
    INFO("the handle the load gave still resolves, now to the file's new value");
    REQUIRE(value != nullptr);
    REQUIRE(value->displayName == "Reforged longsword");
    INFO("its revision moved, so a copy of it knows to update");
    REQUIRE(test.store.Revision(sword) == revision + 1);
    INFO("Reloaded() names it once, by its asset path");
    REQUIRE(TimesReloaded(test, sword) == 1);
    REQUIRE(test.store.Reloaded().size() == 1);
    REQUIRE(test.store.Reloaded().front().path == SwordPath);
    INFO("no error was logged");
    REQUIRE(test.errors->empty());

    RunFrames(test, 1);
    INFO("the next poll clears the list, and nothing changed reloads again");
    REQUIRE(test.store.Reloaded().empty());
    REQUIRE(test.store.Revision(sword) == revision + 1);
}

TEST_CASE("A broken rewrite keeps the old value, says why once, and a fix reloads", "[assets][data][reload]")
{
    TempRoot root;
    root.Copy(Fixtures() / SwordPath, SwordPath);
    DataApp test(Watching(root));
    const Fenrir::AssetHandle<Sword> sword = LoadSword(test);
    const std::uint32_t revision = test.store.Revision(sword);

    root.Write(SwordPath, "{\n  format: 1,\n  type: \"AssetsTest::Sword\",\n  data: { displayName: \"Half-wri");
    RunFrames(test, 5);

    INFO("the sword keeps the value it loaded, at the same revision, and nothing is listed as reloaded");
    REQUIRE(test.store.TryGet(sword)->displayName == "Longsword");
    REQUIRE(test.store.Revision(sword) == revision);
    REQUIRE(test.store.Reloaded().empty());
    INFO("one error names the file and keeps what it loaded, with the located diagnostic, once over five frames");
    REQUIRE(CountContaining(*test.errors, "Could not reload data asset 'data/sword.asset.json5'") == 1);
    REQUIRE(CountContaining(*test.errors, "sword.asset.json5:") == 1);

    root.Write(SwordPath, SwordText("Mended longsword"));
    RunFrames(test, 2);

    INFO("the fixed file reloads under the same handle");
    REQUIRE(test.store.TryGet(sword)->displayName == "Mended longsword");
    REQUIRE(TimesReloaded(test, sword) == 1);
}

TEST_CASE("A rewrite with a value that does not read keeps the whole old value", "[assets][data][reload]")
{
    TempRoot root;
    root.Copy(Fixtures() / SwordPath, SwordPath);
    DataApp test(Watching(root));
    const Fenrir::AssetHandle<Sword> sword = LoadSword(test);

    root.Write(SwordPath, SwordText("Bent longsword", "    edge: \"very\",\n"));
    RunFrames(test, 3);

    INFO("all or nothing: the name that did read is not taken either");
    REQUIRE(test.store.TryGet(sword)->displayName == "Longsword");
    REQUIRE(test.store.Reloaded().empty());
    INFO("the field's located diagnostic and the kept reload are logged once each");
    REQUIRE(CountContaining(*test.errors, "Could not reload data asset") == 1);
    REQUIRE(CountContaining(*test.errors, "edge") == 1);
}

TEST_CASE("A data asset reloads into its one instance, so a pointer Edit gave still points at it",
          "[assets][data][reload]")
{
    TempRoot root;
    root.Copy(Fixtures() / SwordPath, SwordPath);
    DataApp test(Watching(root));
    const Fenrir::AssetHandle<Sword> sword = LoadSword(test);
    Sword* edited = test.store.Edit(sword, "hold a sword");
    INFO("the sword is editable");
    REQUIRE(edited != nullptr);

    root.Write(SwordPath, SwordText("Reloaded longsword"));
    RunFrames(test, 2);

    INFO("the reload lands at the address Edit and TryGet gave");
    REQUIRE(TimesReloaded(test, sword) == 1);
    REQUIRE(test.store.TryGet(sword) == edited);
    REQUIRE(edited->displayName == "Reloaded longsword");
}

TEST_CASE("A reload that would change a data asset's type is refused, even to a type extending it",
          "[assets][data][reload][types]")
{
    TempRoot root;
    root.Copy(Fixtures() / "data/weapon.asset.json5", "data/weapon.asset.json5");
    DataApp test(Watching(root));
    const Fenrir::LoadResult<AssetsTest::WeaponData> loaded =
        test.store.Load<AssetsTest::WeaponData>("data/weapon.asset.json5", Fenrir::AssetOwner::App());
    INFO("the weapon loads whole");
    REQUIRE(loaded.Status() == Fenrir::LoadStatus::Succeeded);
    const std::string before = test.store.TryGet(loaded.handle)->displayName;
    RunFrames(test, 1);

    root.Write("data/weapon.asset.json5", SwordText("Weapon made sword"));
    RunFrames(test, 2);
    INFO("a sword extends a weapon, but its value cannot land in the weapon's instance: the weapon is kept");
    REQUIRE(test.store.TryGet(loaded.handle)->displayName == before);
    REQUIRE(TimesReloaded(test, loaded.handle) == 0);
    REQUIRE(CountContaining(*test.errors, "a reload keeps the `AssetsTest::WeaponData` it holds") == 1);

    root.Write("data/weapon.asset.json5",
               R"({ format: 1, type: "AssetsTest::WeaponData", version: 1, data: { displayName: "A weapon again" } }
)");
    RunFrames(test, 2);
    INFO("the same type again reloads");
    REQUIRE(test.store.TryGet(loaded.handle)->displayName == "A weapon again");
    REQUIRE(TimesReloaded(test, loaded.handle) == 1);
}

TEST_CASE("A deleted data asset file keeps its data with one warning, and reloads when it comes back",
          "[assets][data][reload]")
{
    TempRoot root;
    root.Copy(Fixtures() / SwordPath, SwordPath);
    DataApp test(Watching(root));
    const Fenrir::AssetHandle<Sword> sword = LoadSword(test);

    fs::remove(root.Path() / SwordPath);
    RunFrames(test, 4);

    INFO("the sword keeps its data, with one warning naming the file over four frames, and no error");
    REQUIRE(test.store.TryGet(sword)->displayName == "Longsword");
    REQUIRE(CountContaining(*test.warnings, "'data/sword.asset.json5' is gone") == 1);
    REQUIRE(test.errors->empty());

    root.Write(SwordPath, SwordText("Returned longsword"));
    RunFrames(test, 2);

    INFO("the file that came back reloads under the same handle");
    REQUIRE(test.store.TryGet(sword)->displayName == "Returned longsword");
    REQUIRE(TimesReloaded(test, sword) == 1);
}

TEST_CASE("With hotReload off, a rewritten data asset is not reloaded", "[assets][data][reload]")
{
    TempRoot root;
    root.Copy(Fixtures() / SwordPath, SwordPath);
    DataApp test(Watching(root, false));
    const Fenrir::AssetHandle<Sword> sword = LoadSword(test);
    const std::uint32_t revision = test.store.Revision(sword);

    root.Write(SwordPath, SwordText("Reforged longsword"));
    RunFrames(test, 3);

    INFO("the sword is as it loaded, nothing is listed and nothing is logged");
    REQUIRE(test.store.TryGet(sword)->displayName == "Longsword");
    REQUIRE(test.store.Revision(sword) == revision);
    REQUIRE(test.store.Reloaded().empty());
    REQUIRE(test.errors->empty());
    REQUIRE(test.warnings->empty());
}

TEST_CASE("A rewritten file reloads its sub-assets under their own handles", "[assets][data][reload][sub]")
{
    TempRoot root;
    root.Copy(Fixtures() / SheathedPath, SheathedPath);
    DataApp test(Watching(root));
    const Fenrir::LoadResult<Sword> top = test.store.Load<Sword>(SheathedPath, Fenrir::AssetOwner::App());
    const Fenrir::LoadResult<ShieldData> sheath =
        test.store.Load<ShieldData>(std::string(SheathedPath) + "#sheath", Fenrir::AssetOwner::App());
    const Fenrir::LoadResult<Sword> spare =
        test.store.Load<Sword>(std::string(SheathedPath) + "#spare", Fenrir::AssetOwner::App());
    INFO("the sheathed sword and both its sub-assets load");
    REQUIRE(top.Ok());
    REQUIRE(sheath.Ok());
    REQUIRE(spare.Ok());
    RunFrames(test, 1);

    root.Write(SheathedPath, R"({
  format: 1,
  type: "AssetsTest::Sword",
  version: 2,
  data: { displayName: "Resheathed sword" },
  sub: {
    sheath: { type: "AssetsTest::ShieldData", version: 1, data: { block: 0.25 } },
    spare: { type: "AssetsTest::Sword", version: 2, data: { displayName: "Second spare" } },
  },
}
)");
    RunFrames(test, 2);

    INFO("each handle reads its entry's new value");
    REQUIRE(test.store.TryGet(top.handle)->displayName == "Resheathed sword");
    REQUIRE(test.store.TryGet(sheath.handle)->block == 0.25f);
    REQUIRE(test.store.TryGet(spare.handle)->displayName == "Second spare");
    INFO("Reloaded() lists the top level and each sub-asset once, by its own asset path");
    REQUIRE(test.store.Reloaded().size() == 3);
    REQUIRE(TimesReloaded(test, top.handle) == 1);
    REQUIRE(TimesReloaded(test, sheath.handle) == 1);
    REQUIRE(TimesReloaded(test, spare.handle) == 1);
    REQUIRE(test.store.PathOf(sheath.handle) == std::string(SheathedPath) + "#sheath");
}

TEST_CASE("A reference a reload adds loads with every owner of the reloaded asset", "[assets][data][reload][owners]")
{
    TempRoot root;
    root.Copy(Fixtures() / SwordPath, SwordPath);
    root.Copy(Fixtures() / "fourbytwo.png", "fourbytwo.png");
    DataApp test(Watching(root));
    Fenrir::Scene& level = test.app.CreateScene("Level");
    const Fenrir::LoadResult<Sword> loaded = test.store.Load<Sword>(SwordPath, level);
    INFO("the sword loads for the scene");
    REQUIRE(loaded.Ok());
    RunFrames(test, 1);

    root.Write(SwordPath, SwordText("Gilded longsword", "    icon: \"fourbytwo.png\",\n"));
    RunFrames(test, 2);

    const Sword* sword = test.store.TryGet(loaded.handle);
    INFO("the sword reads the new file");
    REQUIRE(sword != nullptr);
    REQUIRE(sword->displayName == "Gilded longsword");
    const Fenrir::AssetHandle<Fenrir::Image> icon = sword->icon;
    INFO("the icon the new file names loaded with the sword");
    REQUIRE(test.store.TryGet(icon) != nullptr);
    REQUIRE(test.store.PathOf(icon) == "fourbytwo.png");

    test.app.DestroyScene("Level");
    INFO("the scene was the icon's only owner: the reload held it for no one else, so it goes with the scene");
    REQUIRE_FALSE(test.store.IsValid(icon));
    REQUIRE_FALSE(test.store.IsValid(loaded.handle));
}

TEST_CASE("A failed reload frees what its read loaded", "[assets][data][reload][owners]")
{
    TempRoot root;
    root.Copy(Fixtures() / SwordPath, SwordPath);
    root.Copy(Fixtures() / "fourbytwo.png", "fourbytwo.png");
    DataApp test(Watching(root));
    const Fenrir::AssetHandle<Sword> sword = LoadSword(test);

    // The icon reads and loads; the edge does not, so the reload keeps the old sword.
    root.Write(SwordPath, SwordText("Gilded longsword", "    icon: \"fourbytwo.png\",\n    edge: \"very\",\n"));
    RunFrames(test, 2);

    INFO("the reload is refused, so the sword keeps the name it loaded");
    REQUIRE(test.store.TryGet(sword)->displayName == "Longsword");
    INFO("the image the failed read loaded is held for no one: loaded now for a scene, it goes with the scene");
    Fenrir::Scene& level = test.app.CreateScene("Level");
    const Fenrir::LoadResult<Fenrir::Image> image = test.store.Load<Fenrir::Image>("fourbytwo.png", level);
    REQUIRE(image.Ok());
    test.app.DestroyScene("Level");
    REQUIRE_FALSE(test.store.IsValid(image.handle));
    REQUIRE(test.store.Reloaded().empty());
}

TEST_CASE("Saving a data asset to its own file is no change to reload", "[assets][data][reload][saving]")
{
    TempRoot root;
    root.Copy(Fixtures() / SwordPath, SwordPath);
    DataApp test(Watching(root));
    const Fenrir::AssetHandle<Sword> sword = LoadSword(test);

    test.store.Edit(sword, "rename")->displayName = "Saved longsword";
    const std::uint32_t revision = test.store.Revision(sword);
    INFO("the edited sword saves to its own file");
    REQUIRE(test.store.Save(sword).status == Fenrir::SaveStatus::Succeeded);
    RunFrames(test, 3);

    INFO("the store's own write reloads nothing");
    REQUIRE(test.store.Reloaded().empty());
    REQUIRE(test.store.Revision(sword) == revision);
    REQUIRE(test.store.TryGet(sword)->displayName == "Saved longsword");
}

TEST_CASE("An unloaded data asset's file is no longer watched", "[assets][data][reload]")
{
    TempRoot root;
    root.Copy(Fixtures() / SwordPath, SwordPath);
    DataApp test(Watching(root));
    const Fenrir::AssetHandle<Sword> sword = LoadSword(test);

    INFO("the sword unloads");
    REQUIRE(test.store.Unload(sword));
    fs::remove(root.Path() / SwordPath);
    RunFrames(test, 2);

    INFO("a file the store holds nothing from is not warned about when it goes");
    REQUIRE(test.warnings->empty());
    REQUIRE(test.store.Reloaded().empty());
}

// Imported files (ADR-0081 §2): an image, cubemap, font or model file reloads through its importer, replacing its
// assets under the handles they had.

namespace
{
    constexpr std::string_view ImagePath = "images/icon.png";
    constexpr std::string_view CubemapPath = "cubemap/sky.cubemap";
    constexpr std::string_view FontPath = "fonts/tagged.ttf";
    constexpr std::string_view ModelPath = "models/prop.gltf";
    constexpr std::string_view ShaderPath = "shaders/strength.fshader";

    // A one-variant shader container named `name` whose `strength` parameter defaults to `strength`, as
    // FenrirShaderCompiler would write it.
    std::vector<std::byte> StrengthShader(float strength, std::string_view name = "Strength")
    {
        Fenrir::ShaderContainer container;
        container.name = std::string(name);
        Fenrir::ShaderVariant variant;
        variant.stages.push_back({Fenrir::ShaderStage::Vertex, {0x07230203u, 1u, 2u}, {0x07230203u, 3u}});
        variant.stages.push_back({Fenrir::ShaderStage::Fragment, {0x07230203u, 4u}, {0x07230203u, 5u, 6u}});
        variant.bindings = {{2, 0, Fenrir::ShaderBindingKind::UniformBuffer, "MaterialParams", 16}};
        variant.materialBlockBinding = 0;
        variant.materialMembers = {{"strength", Fenrir::ShaderValueType::Float, 0, 4}};
        variant.parameters = {{"strength", Fenrir::ShaderParameterType::Float, {strength}}};
        variant.defaultBlock.assign(16, std::byte{0});
        container.variants.push_back(std::move(variant));
        return Fenrir::WriteShaderContainer(container);
    }

    // Writes the shader container `bytes` to the asset path `to` under `root`.
    void WriteShader(const TempRoot& root, std::string_view to, const std::vector<std::byte>& bytes)
    {
        root.Write(to, std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    }

    // A cubemap file naming the fixture faces, `first` as its +X face and `second` as its -X face.
    std::string CubemapText(std::string_view first, std::string_view second)
    {
        return std::format("+X {}\n-X {}\n+Y py.png\n-Y ny.png\n+Z pz.png\n-Z nz.png\n", first, second);
    }

    // The red, green, blue and alpha of the first pixel of the cubemap's +X face, its top left.
    std::array<unsigned, 4> FirstPixel(const Fenrir::ImageData& image)
    {
        return {std::to_integer<unsigned>(image.pixels.at(0)), std::to_integer<unsigned>(image.pixels.at(1)),
                std::to_integer<unsigned>(image.pixels.at(2)), std::to_integer<unsigned>(image.pixels.at(3))};
    }

    // A root holding the six cubemap fixture faces and a cubemap file naming them in order.
    void CopyCubemap(const TempRoot& root)
    {
        for (const std::string_view face : {"px.png", "nx.png", "py.png", "ny.png", "pz.png", "nz.png"})
        {
            root.Copy(Fixtures() / "cubemap" / face, std::format("cubemap/{}", face));
        }
        root.Write(CubemapPath, CubemapText("px.png", "nx.png"));
    }

    // A root holding the three-mesh tangents glTF as the prop, and the buffers of it and of the two-mesh owners glTF
    // it is rewritten as.
    void CopyModel(const TempRoot& root)
    {
        root.Copy(Fixtures() / "models/tangents.gltf", ModelPath);
        root.Copy(Fixtures() / "models/tangents.bin", "models/tangents.bin");
        root.Copy(Fixtures() / "models/owners.bin", "models/owners.bin");
    }

    // Loads the copied prop for the app, and runs a frame so the watch has looked at it once.
    Fenrir::AssetHandle<Fenrir::Model> LoadModel(DataApp& test)
    {
        const Fenrir::LoadResult<Fenrir::Model> loaded =
            test.store.Load<Fenrir::Model>(ModelPath, Fenrir::AssetOwner::App());
        INFO("the copied prop loads whole");
        REQUIRE(loaded.Status() == Fenrir::LoadStatus::Succeeded);
        RunFrames(test, 1);
        return loaded.handle;
    }
} // namespace

TEST_CASE("A rewritten image reloads under its handle within two frames", "[assets][images][reload]")
{
    TempRoot root;
    root.Copy(Fixtures() / "fourbytwo.png", ImagePath);
    DataApp test(Watching(root));
    const Fenrir::LoadResult<Fenrir::Image> loaded =
        test.store.Load<Fenrir::Image>(ImagePath, Fenrir::AssetOwner::App());
    INFO("the copied 4 by 2 image loads");
    REQUIRE(loaded.Ok());
    RunFrames(test, 1);
    const std::uint32_t revision = test.store.Revision(loaded.handle);

    root.Copy(Fixtures() / "threebyfive.jpg", ImagePath);
    RunFrames(test, 2);

    const Fenrir::ImageData* image = test.store.TryGet(loaded.handle);
    INFO("the handle the load gave reads the new file's 3 by 5 pixels");
    REQUIRE(image != nullptr);
    REQUIRE(image->width == 3);
    REQUIRE(image->height == 5);
    INFO("its revision moved, and Reloaded() names it once, by its asset path");
    REQUIRE(test.store.Revision(loaded.handle) == revision + 1);
    REQUIRE(test.store.Reloaded().size() == 1);
    REQUIRE(TimesReloaded(test, loaded.handle) == 1);
    REQUIRE(test.store.Reloaded().front().path == ImagePath);
    REQUIRE(test.errors->empty());
}

TEST_CASE("A broken rewrite of an image keeps its pixels and says why once", "[assets][images][reload]")
{
    TempRoot root;
    root.Copy(Fixtures() / "fourbytwo.png", ImagePath);
    DataApp test(Watching(root));
    const Fenrir::LoadResult<Fenrir::Image> loaded =
        test.store.Load<Fenrir::Image>(ImagePath, Fenrir::AssetOwner::App());
    INFO("the copied image loads");
    REQUIRE(loaded.Ok());
    RunFrames(test, 1);

    root.Copy(Fixtures() / "corrupt.png", ImagePath);
    RunFrames(test, 5);

    INFO("the image keeps the 4 by 2 pixels it loaded, and nothing is listed as reloaded");
    REQUIRE(test.store.TryGet(loaded.handle)->width == 4);
    REQUIRE(test.store.Reloaded().empty());
    INFO("one error over five frames names the file and keeps what it loaded");
    REQUIRE(CountContaining(*test.errors, "Could not reload image 'images/icon.png'") == 1);
    REQUIRE(test.errors->size() == 1);
}

TEST_CASE("A rewritten .cubemap file reloads its faces under its handle", "[assets][images][cubemaps][reload]")
{
    TempRoot root;
    CopyCubemap(root);
    DataApp test(Watching(root));
    const Fenrir::LoadResult<Fenrir::Image> loaded =
        test.store.Load<Fenrir::Image>(CubemapPath, Fenrir::AssetOwner::App());
    INFO("the copied cubemap loads, its +X face red");
    REQUIRE(loaded.Ok());
    REQUIRE(FirstPixel(*test.store.TryGet(loaded.handle)) == std::array<unsigned, 4>{255, 0, 0, 255});
    RunFrames(test, 1);

    root.Write(CubemapPath, CubemapText("nx.png", "px.png"));
    RunFrames(test, 2);

    INFO("the handle reads the green face the file names for +X now, and Reloaded() names it once");
    REQUIRE(FirstPixel(*test.store.TryGet(loaded.handle)) == std::array<unsigned, 4>{0, 255, 0, 255});
    REQUIRE(TimesReloaded(test, loaded.handle) == 1);
    REQUIRE(test.errors->empty());
}

TEST_CASE("A broken rewrite of a .cubemap file keeps its faces and says why once", "[assets][images][cubemaps][reload]")
{
    TempRoot root;
    CopyCubemap(root);
    DataApp test(Watching(root));
    const Fenrir::LoadResult<Fenrir::Image> loaded =
        test.store.Load<Fenrir::Image>(CubemapPath, Fenrir::AssetOwner::App());
    INFO("the copied cubemap loads");
    REQUIRE(loaded.Ok());
    RunFrames(test, 1);

    root.Write(CubemapPath, CubemapText("nx.png", "gone.png"));
    RunFrames(test, 5);

    INFO("the cubemap keeps its red +X face, and nothing is listed as reloaded");
    REQUIRE(FirstPixel(*test.store.TryGet(loaded.handle)) == std::array<unsigned, 4>{255, 0, 0, 255});
    REQUIRE(test.store.Reloaded().empty());
    INFO("one error over five frames names the file and the face it could not find");
    REQUIRE(CountContaining(*test.errors, "Could not reload image 'cubemap/sky.cubemap'") == 1);
    REQUIRE(CountContaining(*test.errors, "gone.png") == 1);
}

TEST_CASE("A font file broken and then restored keeps its font, then reloads it", "[assets][fonts][reload]")
{
    TempRoot root;
    root.Copy(Fixtures() / FontPath, FontPath);
    DataApp test(Watching(root));
    const Fenrir::LoadResult<Fenrir::Font> loaded = test.store.Load<Fenrir::Font>(FontPath, Fenrir::AssetOwner::App());
    INFO("the copied font loads");
    REQUIRE(loaded.Ok());
    RunFrames(test, 1);
    const std::size_t size = test.store.TryGet(loaded.handle)->bytes.size();

    root.Write(FontPath, "not a font");
    RunFrames(test, 3);
    INFO("the broken rewrite keeps the font's bytes, with one error");
    REQUIRE(test.store.TryGet(loaded.handle)->bytes.size() == size);
    REQUIRE(CountContaining(*test.errors, "Could not reload font 'fonts/tagged.ttf'") == 1);

    root.Copy(Fixtures() / FontPath, FontPath);
    RunFrames(test, 2);
    INFO("the restored file reloads under the same handle");
    REQUIRE(TimesReloaded(test, loaded.handle) == 1);
    REQUIRE(test.store.TryGet(loaded.handle)->bytes.size() == size);
}

TEST_CASE("A rewritten glTF replaces its model and its meshes under their labels", "[assets][models][reload]")
{
    TempRoot root;
    CopyModel(root);
    DataApp test(Watching(root));
    const Fenrir::AssetHandle<Fenrir::Model> model = LoadModel(test);
    const Fenrir::LoadResult<Fenrir::Mesh> second =
        test.store.Load<Fenrir::Mesh>(std::string(ModelPath) + "#Mesh1", Fenrir::AssetOwner::App());
    INFO("the prop has three meshes, its second of four vertices");
    REQUIRE(test.store.TryGet(model)->meshes.size() == 3);
    REQUIRE(test.store.TryGet(second.handle)->positions.size() == 4);
    const std::uint32_t revision = test.store.Revision(second.handle);

    root.Copy(Fixtures() / "models/owners.gltf", ModelPath);
    RunFrames(test, 2);

    INFO("the model's handle reads the new file's two meshes, the first still under the label it had");
    REQUIRE(test.store.TryGet(model)->meshes.size() == 2);
    REQUIRE(test.store.TryGet(model)->meshes.at(1) == second.handle);
    INFO("the second mesh's handle reads the new file's three vertices, a revision on");
    REQUIRE(test.store.TryGet(second.handle)->positions.size() == 3);
    REQUIRE(test.store.Revision(second.handle) == revision + 1);
    INFO("Reloaded() names the model and each mesh it replaced once, by asset path");
    REQUIRE(TimesReloaded(test, model) == 1);
    REQUIRE(TimesReloaded(test, second.handle) == 1);
    REQUIRE(std::ranges::count(test.store.Reloaded(), std::string(ModelPath) + "#Mesh0",
                               &Fenrir::ReloadedAsset::path) == 1);
    REQUIRE(test.errors->empty());
}

TEST_CASE("A mesh the rewritten model file no longer has keeps its data, with one warning", "[assets][models][reload]")
{
    TempRoot root;
    CopyModel(root);
    DataApp test(Watching(root));
    LoadModel(test);
    const Fenrir::LoadResult<Fenrir::Mesh> third =
        test.store.Load<Fenrir::Mesh>(std::string(ModelPath) + "#Mesh2", Fenrir::AssetOwner::App());
    INFO("the prop's third mesh loads");
    REQUIRE(third.Ok());
    const std::uint32_t revision = test.store.Revision(third.handle);

    root.Copy(Fixtures() / "models/owners.gltf", ModelPath);
    RunFrames(test, 3);

    INFO("the third mesh keeps its four vertices at the same revision, and is not listed as reloaded");
    REQUIRE(test.store.TryGet(third.handle)->positions.size() == 4);
    REQUIRE(test.store.Revision(third.handle) == revision);
    REQUIRE(TimesReloaded(test, third.handle) == 0);
    INFO("one warning names the file and the sub-asset it lost");
    REQUIRE(CountContaining(*test.warnings, "'models/prop.gltf' no longer has its sub-asset 'Mesh2'") == 1);
}

TEST_CASE("A broken rewrite of a model file keeps the model and its meshes and says why once",
          "[assets][models][reload]")
{
    TempRoot root;
    CopyModel(root);
    DataApp test(Watching(root));
    const Fenrir::AssetHandle<Fenrir::Model> model = LoadModel(test);
    const std::uint32_t revision = test.store.Revision(model);

    root.Write(ModelPath, "{ \"asset\": { \"version\": ");
    RunFrames(test, 5);

    INFO("the model keeps its three meshes at the same revision, and nothing is listed as reloaded");
    REQUIRE(test.store.TryGet(model)->meshes.size() == 3);
    REQUIRE(test.store.Revision(model) == revision);
    REQUIRE(test.store.Reloaded().empty());
    INFO("one error over five frames names the file and keeps what it loaded");
    REQUIRE(CountContaining(*test.errors, "Could not reload model 'models/prop.gltf'") == 1);
    REQUIRE(test.errors->size() == 1);
}

TEST_CASE("An unloaded image's file is no longer watched", "[assets][images][reload]")
{
    TempRoot root;
    root.Copy(Fixtures() / "fourbytwo.png", ImagePath);
    DataApp test(Watching(root));
    const Fenrir::LoadResult<Fenrir::Image> loaded =
        test.store.Load<Fenrir::Image>(ImagePath, Fenrir::AssetOwner::App());
    INFO("the copied image loads, then unloads");
    REQUIRE(loaded.Ok());
    RunFrames(test, 1);
    REQUIRE(test.store.Unload(loaded.handle));

    fs::remove(root.Path() / ImagePath);
    RunFrames(test, 2);

    INFO("a file the store holds nothing from is not warned about when it goes");
    REQUIRE(test.warnings->empty());
}

TEST_CASE("A model file stays watched while a mesh outlives its model", "[assets][models][reload]")
{
    TempRoot root;
    CopyModel(root);
    DataApp test(Watching(root));
    const Fenrir::AssetHandle<Fenrir::Model> model = LoadModel(test);
    const Fenrir::LoadResult<Fenrir::Mesh> second =
        test.store.Load<Fenrir::Mesh>(std::string(ModelPath) + "#Mesh1", Fenrir::AssetOwner::App());
    INFO("the model unloads, its second mesh held on its own");
    REQUIRE(test.store.Unload(model));
    REQUIRE(test.store.IsValid(second.handle));

    root.Copy(Fixtures() / "models/owners.gltf", ModelPath);
    RunFrames(test, 2);

    INFO("the mesh reloads under its handle; no model is stored again by it");
    REQUIRE(test.store.TryGet(second.handle)->positions.size() == 3);
    REQUIRE(TimesReloaded(test, second.handle) == 1);
    REQUIRE_FALSE(test.store.IsValid(model));
}

TEST_CASE("A mesh a rewritten model file adds loads under its label for the model's owners",
          "[assets][models][reload][owners]")
{
    TempRoot root;
    root.Copy(Fixtures() / "models/owners.gltf", ModelPath);
    root.Copy(Fixtures() / "models/owners.bin", "models/owners.bin");
    root.Copy(Fixtures() / "models/tangents.bin", "models/tangents.bin");
    DataApp test(Watching(root));
    Fenrir::Scene& level = test.app.CreateScene("Level");
    const Fenrir::LoadResult<Fenrir::Model> loaded = test.store.Load<Fenrir::Model>(ModelPath, level);
    INFO("the two-mesh prop loads for the scene");
    REQUIRE(loaded.Ok());
    RunFrames(test, 1);

    root.Copy(Fixtures() / "models/tangents.gltf", ModelPath);
    RunFrames(test, 2);

    INFO("the model reads three meshes, the third loadable by its label");
    REQUIRE(test.store.TryGet(loaded.handle)->meshes.size() == 3);
    const Fenrir::AssetHandle<Fenrir::Mesh> third = test.store.TryGet(loaded.handle)->meshes.at(2);
    REQUIRE(test.store.PathOf(third) == std::string(ModelPath) + "#Mesh2");
    INFO("an added mesh is no replacement, so Reloaded() does not list it");
    REQUIRE(TimesReloaded(test, third) == 0);

    test.app.DestroyScene("Level");
    INFO("the scene was the model's only owner, so the added mesh goes with it");
    REQUIRE_FALSE(test.store.IsValid(third));
}

TEST_CASE("A rewritten model file that imports only in part replaces nothing and says why once",
          "[assets][models][reload]")
{
    TempRoot root;
    CopyModel(root);
    root.Copy(Fixtures() / "models/missing-texture.bin", "models/missing-texture.bin");
    DataApp test(Watching(root));
    const Fenrir::AssetHandle<Fenrir::Model> model = LoadModel(test);
    const std::uint32_t revision = test.store.Revision(model);

    // Its one mesh would import, but its texture names a file that is not there.
    root.Copy(Fixtures() / "models/missing-texture.gltf", ModelPath);
    RunFrames(test, 5);

    INFO("the model keeps its three meshes at the same revision, and nothing is listed as reloaded");
    REQUIRE(test.store.TryGet(model)->meshes.size() == 3);
    REQUIRE(test.store.Revision(model) == revision);
    REQUIRE(test.store.Reloaded().empty());
    INFO("one error over five frames names the file and the texture it left out");
    REQUIRE(CountContaining(*test.errors, "Could not reload model 'models/prop.gltf': it imported only in part") == 1);
    REQUIRE(test.errors->size() == 1);
}

TEST_CASE("A rewritten shader container reloads under its handle with its new parameter table",
          "[assets][shaders][reload]")
{
    TempRoot root;
    WriteShader(root, ShaderPath, StrengthShader(1.0f));
    DataApp test(Watching(root));
    const Fenrir::LoadResult<Fenrir::Shader> loaded =
        test.store.Load<Fenrir::Shader>(ShaderPath, Fenrir::AssetOwner::App());
    INFO("the copied shader loads, its strength defaulting to 1");
    REQUIRE(loaded.Ok());
    REQUIRE(test.store.GetShaderParameters(loaded.handle)[0].value[0] == 1.0f);
    RunFrames(test, 1);
    const std::uint32_t revision = test.store.Revision(loaded.handle);

    // Under a longer name, so the rewrite changes the file's size: the watcher's stamp is its time and size, and a
    // same-size rewrite within one tick of the file system's clock would go unseen.
    WriteShader(root, ShaderPath, StrengthShader(4.0f, "Strength, rewritten"));
    RunFrames(test, 2);

    INFO("the same handle reads the new container's default, a revision on, and Reloaded() names it once");
    REQUIRE(test.store.GetShaderParameters(loaded.handle)[0].value[0] == 4.0f);
    REQUIRE(test.store.Revision(loaded.handle) == revision + 1);
    REQUIRE(TimesReloaded(test, loaded.handle) == 1);
    REQUIRE(test.store.Reloaded().front().path == ShaderPath);
    REQUIRE(test.errors->empty());
}

TEST_CASE("A broken rewrite of a shader container keeps its data and says why once", "[assets][shaders][reload]")
{
    TempRoot root;
    WriteShader(root, ShaderPath, StrengthShader(1.0f));
    DataApp test(Watching(root));
    const Fenrir::LoadResult<Fenrir::Shader> loaded =
        test.store.Load<Fenrir::Shader>(ShaderPath, Fenrir::AssetOwner::App());
    INFO("the copied shader loads");
    REQUIRE(loaded.Ok());
    RunFrames(test, 1);

    root.Write(ShaderPath, "half a container");
    RunFrames(test, 5);

    INFO("the shader keeps its parameter table, and nothing is listed as reloaded");
    REQUIRE(test.store.GetShaderParameters(loaded.handle)[0].value[0] == 1.0f);
    REQUIRE(test.store.Reloaded().empty());
    INFO("one error over five frames names the file and keeps what it loaded");
    REQUIRE(CountContaining(*test.errors, "Could not reload shader 'shaders/strength.fshader'") == 1);
    REQUIRE(test.errors->size() == 1);
}

// Import sidecars (ADR-0084): each imported model and image file's sidecar is watched beside it, whether or not it is
// there, and a change to it reimports the file it configures. Each rewrite changes the sidecar's size, since the watch
// can miss a same-size rewrite within one tick of the file clock.

namespace
{
    constexpr std::string_view SidecarModelPath = "models/scene.glb";
    constexpr std::string_view ModelSidecarPath = "models/scene.glb.import.json5";
    constexpr std::string_view ImageSidecarPath = "images/icon.png.import.json5";

    std::string ModelSidecar(std::string_view data)
    {
        return AssetsTest::SidecarEnvelope("Fenrir::ModelImportOptions", data);
    }

    std::string ImageSidecar(std::string_view data)
    {
        return AssetsTest::SidecarEnvelope("Fenrir::ImageImportOptions", data);
    }

    bool Near(const Fenrir::Math::Vec3& a, const Fenrir::Math::Vec3& b)
    {
        return std::abs(a.x - b.x) < 1e-4f && std::abs(a.y - b.y) < 1e-4f && std::abs(a.z - b.z) < 1e-4f;
    }

    // The position of scene.glb's root node, named Root: (1, 2, 3) as the file holds it.
    Fenrir::Math::Vec3 RootPosition(DataApp& test, Fenrir::AssetHandle<Fenrir::Model> model)
    {
        const Fenrir::Model* held = test.store.TryGet(model);
        REQUIRE(held != nullptr);
        const auto root = std::ranges::find(held->nodes, std::string("Root"), &Fenrir::ModelNode::name);
        REQUIRE(root != held->nodes.end());
        return root->rest.pos;
    }

    // Loads scene.glb, copied to the root, for the app, and runs a frame so the watch has looked at it once.
    Fenrir::AssetHandle<Fenrir::Model> LoadSidecarModel(DataApp& test)
    {
        const Fenrir::LoadResult<Fenrir::Model> loaded =
            test.store.Load<Fenrir::Model>(SidecarModelPath, Fenrir::AssetOwner::App());
        INFO("the copied scene.glb loads");
        REQUIRE(loaded.Ok());
        RunFrames(test, 1);
        return loaded.handle;
    }
} // namespace

TEST_CASE("A sidecar written beside a loaded model reimports it with the new scale within two frames",
          "[assets][models][reload][import-options]")
{
    TempRoot root;
    root.Copy(Fixtures() / "models/scene.glb", SidecarModelPath);
    DataApp test(Watching(root));
    const Fenrir::AssetHandle<Fenrir::Model> model = LoadSidecarModel(test);
    INFO("with no sidecar, the root sits where the file puts it");
    REQUIRE(Near(RootPosition(test, model), {1.0f, 2.0f, 3.0f}));
    const std::uint32_t revision = test.store.Revision(model);

    root.Write(ModelSidecarPath, ModelSidecar("{ scale: 0.5 }"));
    RunFrames(test, 2);

    INFO("the model's handle reads the root at half the distance, a revision on");
    REQUIRE(Near(RootPosition(test, model), {0.5f, 1.0f, 1.5f}));
    REQUIRE(test.store.Revision(model) == revision + 1);
    INFO("Reloaded() names the model once, by its own asset path, never the sidecar's");
    REQUIRE(TimesReloaded(test, model) == 1);
    REQUIRE(std::ranges::count(test.store.Reloaded(), std::string(ModelSidecarPath), &Fenrir::ReloadedAsset::path) ==
            0);
    REQUIRE(test.errors->empty());
    REQUIRE(test.warnings->empty());
}

TEST_CASE("Editing an image's sidecar to mipmaps false reimports the image", "[assets][images][reload][import-options]")
{
    TempRoot root;
    root.Copy(Fixtures() / "fourbytwo.png", ImagePath);
    root.Write(ImageSidecarPath, ImageSidecar("{}"));
    DataApp test(Watching(root));
    const Fenrir::LoadResult<Fenrir::Image> loaded =
        test.store.Load<Fenrir::Image>(ImagePath, Fenrir::AssetOwner::App());
    INFO("the image loads with mipmaps, its sidecar holding no options");
    REQUIRE(loaded.Status() == Fenrir::LoadStatus::Succeeded);
    REQUIRE(test.store.TryGet(loaded.handle)->mipmaps);
    RunFrames(test, 1);
    const std::uint32_t revision = test.store.Revision(loaded.handle);

    root.Write(ImageSidecarPath, ImageSidecar("{ mipmaps: false }"));
    RunFrames(test, 2);

    INFO("the same handle reads the image without mipmaps, a revision on, and Reloaded() names it once");
    REQUIRE_FALSE(test.store.TryGet(loaded.handle)->mipmaps);
    REQUIRE(test.store.Revision(loaded.handle) == revision + 1);
    REQUIRE(test.store.Reloaded().size() == 1);
    REQUIRE(TimesReloaded(test, loaded.handle) == 1);
    REQUIRE(test.store.Reloaded().front().path == ImagePath);
    REQUIRE(test.errors->empty());
}

TEST_CASE("Deleting a sidecar reimports with the default options, with no warning",
          "[assets][models][reload][import-options]")
{
    TempRoot root;
    root.Copy(Fixtures() / "models/scene.glb", SidecarModelPath);
    root.Write(ModelSidecarPath, ModelSidecar("{ scale: 0.5 }"));
    DataApp test(Watching(root));
    const Fenrir::AssetHandle<Fenrir::Model> model = LoadSidecarModel(test);
    INFO("the sidecar's scale halves the root's position");
    REQUIRE(Near(RootPosition(test, model), {0.5f, 1.0f, 1.5f}));
    const std::uint32_t revision = test.store.Revision(model);

    fs::remove(root.Path() / ModelSidecarPath);
    RunFrames(test, 1);

    INFO("a deletion has nothing to settle, so the next frame reimports the model at scale 1, a revision on, listed "
         "once in Reloaded()");
    REQUIRE(Near(RootPosition(test, model), {1.0f, 2.0f, 3.0f}));
    REQUIRE(test.store.Revision(model) == revision + 1);
    REQUIRE(TimesReloaded(test, model) == 1);
    INFO("a sidecar's going is a change, not a deleted file to warn about");
    REQUIRE(test.warnings->empty());
    REQUIRE(test.errors->empty());

    RunFrames(test, 3);
    INFO("and it reimports once");
    REQUIRE(test.store.Revision(model) == revision + 1);
}

TEST_CASE("A broken sidecar edit reimports with what read, and says why once",
          "[assets][models][reload][import-options]")
{
    TempRoot root;
    root.Copy(Fixtures() / "models/scene.glb", SidecarModelPath);
    DataApp test(Watching(root));
    const Fenrir::AssetHandle<Fenrir::Model> model = LoadSidecarModel(test);
    INFO("with no sidecar, the model keeps its images");
    REQUIRE_FALSE(test.store.TryGet(model)->images.empty());
    const std::uint32_t revision = test.store.Revision(model);

    // `scale` does not read; `keep` does.
    root.Write(ModelSidecarPath, ModelSidecar("{\n    scale: \"big\",\n    keep: { images: false },\n  }"));
    RunFrames(test, 2);

    INFO("the model reimports without its images, at the file's own scale, a revision on");
    REQUIRE(test.store.TryGet(model)->images.empty());
    REQUIRE(Near(RootPosition(test, model), {1.0f, 2.0f, 3.0f}));
    REQUIRE(test.store.Revision(model) == revision + 1);
    REQUIRE(TimesReloaded(test, model) == 1);
    INFO("the sidecar's one diagnostic is logged once, naming the sidecar");
    REQUIRE(CountContaining(*test.errors, "scene.glb.import.json5") == 1);
    REQUIRE(test.errors->size() == 1);

    RunFrames(test, 3);
    INFO("three frames more log nothing again, and reimport nothing");
    REQUIRE(test.errors->size() == 1);
    REQUIRE(test.store.Revision(model) == revision + 1);
}

TEST_CASE("Freeing a model or image file's last asset drops its sidecar's watch", "[assets][reload][import-options]")
{
    TempRoot root;
    root.Copy(Fixtures() / "models/scene.glb", SidecarModelPath);
    root.Copy(Fixtures() / "fourbytwo.png", ImagePath);
    DataApp test(Watching(root));
    Fenrir::Scene& level = test.app.CreateScene("Level");
    REQUIRE(test.store.Load<Fenrir::Model>(SidecarModelPath, level).Ok());
    REQUIRE(test.store.Load<Fenrir::Image>(ImagePath, level).Ok());
    RunFrames(test, 1);

    INFO("each file's sidecar is watched, though neither is there");
    REQUIRE(Fenrir::AssetsProbe::WatchesSidecarOf(test.store, SidecarModelPath));
    REQUIRE(Fenrir::AssetsProbe::WatchesSidecarOf(test.store, ImagePath));

    // The scene owns the model, its sub-assets and the image, so all of them go with it.
    test.app.DestroyScene("Level");

    INFO("neither is watched once the store holds nothing from its file");
    REQUIRE_FALSE(Fenrir::AssetsProbe::WatchesSidecarOf(test.store, SidecarModelPath));
    REQUIRE_FALSE(Fenrir::AssetsProbe::WatchesSidecarOf(test.store, ImagePath));
    root.Write(ModelSidecarPath, ModelSidecar("{ scale: 0.5 }"));
    RunFrames(test, 2);
    INFO("a sidecar written after reloads nothing, and logs nothing");
    REQUIRE(test.store.Reloaded().empty());
    REQUIRE(test.errors->empty());
}

TEST_CASE("With hotReload off, no sidecar is watched", "[assets][reload][import-options]")
{
    TempRoot root;
    root.Copy(Fixtures() / "fourbytwo.png", ImagePath);
    DataApp test(Watching(root, false));
    INFO("the image loads, and its sidecar is not watched");
    REQUIRE(test.store.Load<Fenrir::Image>(ImagePath, Fenrir::AssetOwner::App()).Ok());
    REQUIRE_FALSE(Fenrir::AssetsProbe::WatchesSidecarOf(test.store, ImagePath));
}

TEST_CASE("A deleted sidecar reimports nothing until it has stayed gone for the debounce",
          "[assets][models][reload][import-options]")
{
    TempRoot root;
    root.Copy(Fixtures() / "models/scene.glb", SidecarModelPath);
    root.Write(ModelSidecarPath, ModelSidecar("{ scale: 0.5 }"));
    Fenrir::AssetsConfig config = Watching(root);
    // Far longer than the test runs, as an editor saving by deleting and renaming takes far less.
    config.reloadDebounce = 60'000;
    DataApp test(config);
    const Fenrir::AssetHandle<Fenrir::Model> model = LoadSidecarModel(test);
    const std::uint32_t revision = test.store.Revision(model);

    fs::remove(root.Path() / ModelSidecarPath);
    RunFrames(test, 3);

    INFO("the model keeps the sidecar's scale, at the same revision, with no warning");
    REQUIRE(Near(RootPosition(test, model), {0.5f, 1.0f, 1.5f}));
    REQUIRE(test.store.Revision(model) == revision);
    REQUIRE(test.warnings->empty());
}
