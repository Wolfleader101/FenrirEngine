// C# data assets through the Assets facade (ADR-0083 §2, the serialisation csharp spec's "The tree natives and the
// facade"): the fixture's EnchantedWeapon (Fixture/EnchantedWeapon.cs), a C# type extending FenrirAssets' test
// package's AssetsTest::WeaponData, loaded, read, replaced, added and saved from C# (Fixture/EnchantedWeaponCalls.cs)
// and seen from C++ through the store: its revision, its tree, and the C++ base TryGet<WeaponData> reads.

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "AssetsScriptingApp.hpp"
#include "DataAssetsTestPackage.hpp"

#include "FenrirAssets/AssetStore.hpp"
#include "FenrirSerialisation/Encoding.hpp"
#include "FenrirSerialisation/Value.hpp"

using namespace Fenrir;
using namespace Fenrir::Testing;
using namespace std::string_view_literals;

namespace
{
    constexpr const char* WeaponCallsType = "AssetsScriptFixture.EnchantedWeaponCalls";

    // The fixture file, under FenrirAssets' test fixtures.
    constexpr std::string_view WeaponFile = "scripting/enchanted-weapon.asset.json5";

    // A fixture file whose handles are set: its icon is IconFile, and it upgrades to UpgradeFile.
    constexpr std::string_view IconedWeaponFile = "scripting/iconed-enchanted-weapon.asset.json5";
    constexpr std::string_view IconFile = "fourbytwo.png";
    constexpr std::string_view UpgradeFile = "data/weapon.asset.json5";

    // What C# reads of the fixture file, as EnchantedWeaponCalls.Summary joins it.
    constexpr std::string_view WeaponSummary = "Frostbrand|blade,cold|30|frost|3,2,1|1.5";

    // The data asset a handle's bits (TestHandle) name.
    DataAssetHandle DataHandle(std::uint64_t bits)
    {
        return {static_cast<std::uint32_t>(bits), static_cast<std::uint32_t>(bits >> 32u)};
    }

    // The bytes of `file`.
    std::string ReadFile(const std::filesystem::path& file)
    {
        std::ifstream stream(file, std::ios::binary);
        return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    }

    // An asset root of the test's own in the system's temporary directory, holding a copy of each fixture file the
    // tests load, removed with everything in it when the test ends, so a save never writes into the fixtures.
    class TempRoot
    {
      public:
        TempRoot()
        {
            static std::atomic<int> made = 0;
            m_root = std::filesystem::temp_directory_path() /
                     std::format("FenrirAssetsScriptingTest-{}-{}",
                                 std::chrono::steady_clock::now().time_since_epoch().count(), made++);
            for (const std::string_view file : {WeaponFile, IconedWeaponFile, IconFile, UpgradeFile})
            {
                const std::filesystem::path copy = m_root / file;
                std::filesystem::create_directories(copy.parent_path());
                std::filesystem::copy_file(std::filesystem::path(FENRIR_ASSETS_FIXTURES) / file, copy);
            }
        }
        TempRoot(const TempRoot&) = delete;
        TempRoot& operator=(const TempRoot&) = delete;
        ~TempRoot()
        {
            std::error_code error;
            std::filesystem::remove_all(m_root, error);
        }

        [[nodiscard]] const std::filesystem::path& Path() const noexcept
        {
            return m_root;
        }

      private:
        std::filesystem::path m_root;
    };

    // Loads `file` from C# for the app, requiring a handle, which the app frees as it ends.
    DataAssetHandle LoadWeapon(AssetsScriptingApp& test, std::string_view file = WeaponFile)
    {
        const auto bits = test.Call<std::uint64_t>(WeaponCallsType, "Load", file, appOwner);
        INFO("C#'s Assets.Load<EnchantedWeapon> did not load the fixture file");
        REQUIRE(bits != 0);
        return test.Hold(DataHandle(bits));
    }

    std::uint64_t BitsOf(DataAssetHandle handle)
    {
        return (std::uint64_t{handle.generation} << 32u) | handle.index;
    }

    // The value tree the store holds of `handle`.
    Serialisation::Value DecodedTreeOf(AssetStore& store, DataAssetHandle handle)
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

    // A number of the tree, whatever its width.
    double NumberOf(const Serialisation::Value& value)
    {
        {
            INFO("The tree's value is not a number");
            REQUIRE(value.Kind() == Serialisation::ValueKind::Number);
        }
        const Serialisation::Number& number = value.AsNumber();
        switch (number.Width())
        {
        case Serialisation::NumberWidth::Signed:
            return static_cast<double>(number.AsSigned());
        case Serialisation::NumberWidth::Unsigned:
            return static_cast<double>(number.AsUnsigned());
        case Serialisation::NumberWidth::Single:
            return number.AsSingle();
        case Serialisation::NumberWidth::Double:
            return number.AsDouble();
        }
        return 0.0;
    }
} // namespace

TEST_CASE("A C# data asset extending a C++ one loads from its file, reads from C#, and C++ reads its base",
          "[assets][scripting][data-assets]")
{
    AssetsScriptingApp test;
    const DataAssetHandle weapon = LoadWeapon(test);

    {
        INFO("C# should read the base's fields and its own from the store's tree");
        REQUIRE(test.Text(WeaponCallsType, "Summary", BitsOf(weapon)) == WeaponSummary);
    }
    {
        INFO("A read through a handle to the base's class should give the asset's own class");
        REQUIRE(test.Text(WeaponCallsType, "ReadThroughBase", BitsOf(weapon)) ==
                "EnchantedWeapon:" + std::string(WeaponSummary));
    }
    {
        const std::optional<DataTree> tree = test.Store().DataAssetTree(weapon);
        INFO("The store should hold the asset as its C# type");
        REQUIRE(tree.has_value());
        REQUIRE(tree->type == "AssetsScriptFixture.EnchantedWeapon");
    }
    const AssetsTest::WeaponData* base = test.Store().TryGet(weapon.As<AssetsTest::WeaponData>());
    {
        INFO("C++'s TryGet<WeaponData> should read the C# asset's C++ base");
        REQUIRE(base != nullptr);
    }
    INFO("The base C++ reads should hold the file's base fields");
    REQUIRE(base->displayName == "Frostbrand");
    REQUIRE(base->tags == std::vector<std::string>{"blade", "cold"});
    REQUIRE(base->stats.damage == 30.0f);
    REQUIRE(base->stats.weight == 4.0f);
}

TEST_CASE("Assets.TryGet keeps one instance while the revision stands, and reads again once it moves",
          "[assets][scripting][data-assets]")
{
    AssetsScriptingApp test;
    const DataAssetHandle weapon = LoadWeapon(test);

    {
        INFO("Two reads in a row should give the one cached instance");
        REQUIRE(test.Call<bool>(WeaponCallsType, "ReadsCached", BitsOf(weapon)));
    }
    (void)test.Call<bool>(WeaponCallsType, "SameAsLastRead", BitsOf(weapon));
    {
        INFO("A read with the revision unchanged should give the instance the last read gave");
        REQUIRE(test.Call<bool>(WeaponCallsType, "SameAsLastRead", BitsOf(weapon)));
    }

    const std::optional<DataTree> tree = test.Store().DataAssetTree(weapon);
    REQUIRE(tree.has_value());
    {
        INFO("C++ could not replace the asset with its own tree");
        REQUIRE(test.Store().ReplaceDataAsset(weapon, tree->bytes));
    }
    {
        INFO("A read once C++ moved the revision should materialise a new instance");
        REQUIRE_FALSE(test.Call<bool>(WeaponCallsType, "SameAsLastRead", BitsOf(weapon)));
    }
    INFO("The new instance should read as the old one did");
    REQUIRE(test.Text(WeaponCallsType, "Summary", BitsOf(weapon)) == WeaponSummary);
}

TEST_CASE("A Replace from C# is seen from C++ as a revision bump and a changed tree",
          "[assets][scripting][data-assets]")
{
    AssetsScriptingApp test;
    const DataAssetHandle weapon = LoadWeapon(test);
    const std::uint32_t before = test.Store().Revision(weapon);
    const std::vector<std::byte> treeBefore = test.Store().DataAssetTree(weapon)->bytes;

    {
        INFO("C#'s Assets.Replace was refused, or TryGet did not give the replaced instance after it");
        REQUIRE(test.Call<bool>(WeaponCallsType, "Enchant", BitsOf(weapon), std::string_view("Rimefang"), 2.5f));
    }
    {
        INFO("The replace should bump the revision once");
        REQUIRE(test.Store().Revision(weapon) == before + 1);
    }
    {
        INFO("The replace should change the store's tree");
        REQUIRE(test.Store().DataAssetTree(weapon)->bytes != treeBefore);
    }
    const Serialisation::Value tree = DecodedTreeOf(test.Store(), weapon);
    const Serialisation::Object& fields = tree.AsObject();
    {
        INFO("The store's tree should hold C#'s name, power and charges");
        REQUIRE(fields.Find("displayName") != nullptr);
        REQUIRE(fields.Find("displayName")->AsString() == "Rimefang");
        REQUIRE(fields.Find("Power") != nullptr);
        REQUIRE(NumberOf(*fields.Find("Power")) == 2.5);
        REQUIRE(fields.Find("Charges") != nullptr);
        REQUIRE(fields.Find("Charges")->AsArray().elements.size() == 4);
    }
    const AssetsTest::WeaponData* base = test.Store().TryGet(weapon.As<AssetsTest::WeaponData>());
    INFO("C++'s TryGet<WeaponData> should read the replaced base");
    REQUIRE(base != nullptr);
    REQUIRE(base->displayName == "Rimefang");
}

TEST_CASE("An Add from C#, then a Save, then a Load round-trips the asset", "[assets][scripting][data-assets]")
{
    const TempRoot root;
    AssetsScriptingApp test(root.Path());

    const auto added = test.Call<std::uint64_t>(WeaponCallsType, "AddNamed", std::string_view("made.asset.json5"));
    {
        INFO("C#'s Assets.Add with a name was refused");
        REQUIRE(added != 0);
    }
    (void)test.Hold(DataHandle(added));
    {
        INFO("C#'s Assets.Save of the added asset did not write its file");
        REQUIRE(test.Call<bool>(WeaponCallsType, "Save", added));
        REQUIRE(std::filesystem::exists(root.Path() / "made.asset.json5"));
    }
    {
        INFO("C#'s Assets.Save to another path did not write it there");
        REQUIRE(test.Call<bool>(WeaponCallsType, "SaveTo", added, std::string_view("copy.asset.json5")));
        REQUIRE(std::filesystem::exists(root.Path() / "copy.asset.json5"));
    }

    const auto loaded =
        test.Call<std::uint64_t>(WeaponCallsType, "Load", std::string_view("copy.asset.json5"), appOwner);
    {
        INFO("C#'s Assets.Load of the saved copy did not load it as a new asset");
        REQUIRE(loaded != 0);
        REQUIRE(loaded != added);
    }
    (void)test.Hold(DataHandle(loaded));
    {
        INFO("The saved copy should read back as C# added it");
        REQUIRE(test.Text(WeaponCallsType, "Summary", loaded) == "Stormcaller|spear,storm|18|lightning|5,4|3.25");
    }
    INFO("The copy's tree should be the added asset's");
    REQUIRE(test.Store().DataAssetTree(DataHandle(loaded))->bytes ==
            test.Store().DataAssetTree(DataHandle(added))->bytes);
}

TEST_CASE("An unnamed Add from C# has no file to save to", "[assets][scripting][data-assets]")
{
    AssetsScriptingApp test;
    const auto added = test.Call<std::uint64_t>(WeaponCallsType, "AddUnnamed");
    {
        INFO("C#'s Assets.Add with no name was refused");
        REQUIRE(added != 0);
    }
    (void)test.Hold(DataHandle(added));
    INFO("A save of an asset with no file wrote something");
    REQUIRE_FALSE(test.Call<bool>(WeaponCallsType, "Save", added));
}

TEST_CASE("An unchanged TryGet, Replace and Save from C# writes the file back byte for byte",
          "[assets][scripting][data-assets]")
{
    const TempRoot root;
    AssetsScriptingApp test(root.Path());
    const DataAssetHandle weapon = LoadWeapon(test);
    const std::filesystem::path file = root.Path() / WeaponFile;

    // The store's own save first, so the comparison is with what the store writes of the file.
    {
        INFO("C++ could not save the asset");
        REQUIRE(test.Store().SaveDataAsset(weapon).status == SaveStatus::Succeeded);
    }
    const std::string saved = ReadFile(file);
    {
        INFO("C#'s unchanged TryGet, Replace and Save did not all succeed");
        REQUIRE(test.Call<bool>(WeaponCallsType, "ReplaceUnchangedAndSave", BitsOf(weapon)));
    }
    INFO("C#'s save of the unchanged asset should write the bytes C++'s did");
    REQUIRE(ReadFile(file) == saved);
}

TEST_CASE("A load from C# of a file whose type is not the one asked for gives the empty handle",
          "[assets][scripting][data-assets]")
{
    AssetsScriptingApp test;
    INFO("A plain WeaponData loaded as an EnchantedWeapon");
    REQUIRE(test.Call<std::uint64_t>(WeaponCallsType, "LoadAsSubtype", std::string_view("data/weapon.asset.json5")) ==
            0);
}

TEST_CASE("A C# data asset's references read as the store's handles, and an unchanged TryGet, Replace and Save keeps "
          "them byte for byte",
          "[assets][scripting][data-assets]")
{
    const TempRoot root;
    AssetsScriptingApp test(root.Path());
    const DataAssetHandle weapon = LoadWeapon(test, IconedWeaponFile);
    const AssetsTest::WeaponData* base = test.Store().TryGet(weapon.As<AssetsTest::WeaponData>());
    {
        INFO("The store did not load the weapon's icon and the weapon it upgrades to");
        REQUIRE(base != nullptr);
        REQUIRE(test.Store().IsValid(base->icon));
        REQUIRE(test.Store().IsValid(base->upgradesTo));
    }
    {
        INFO("C# should read each reference as the handle the store holds");
        REQUIRE(test.Text(WeaponCallsType, "References", BitsOf(weapon)) ==
                std::to_string(BitsOf(base->icon)) + "|" + std::to_string(BitsOf(base->upgradesTo)));
    }

    const std::vector<std::byte> treeBefore = test.Store().DataAssetTree(weapon)->bytes;
    {
        INFO("C++ could not save the asset");
        REQUIRE(test.Store().SaveDataAsset(weapon).status == SaveStatus::Succeeded);
    }
    const std::filesystem::path file = root.Path() / IconedWeaponFile;
    const std::string saved = ReadFile(file);
    {
        INFO("C#'s unchanged TryGet, Replace and Save did not all succeed");
        REQUIRE(test.Call<bool>(WeaponCallsType, "ReplaceUnchangedAndSave", BitsOf(weapon)));
    }
    {
        INFO("C#'s Replace should give the store the tree it held, references included");
        REQUIRE(test.Store().DataAssetTree(weapon)->bytes == treeBefore);
    }
    {
        INFO("C#'s save should write the bytes C++'s did, each reference as its path");
        REQUIRE(ReadFile(file) == saved);
    }
    const Serialisation::Value tree = DecodedTreeOf(test.Store(), weapon);
    INFO("The store's tree should name the icon and the upgrade by their paths");
    REQUIRE(tree.AsObject().Find("icon") != nullptr);
    REQUIRE(tree.AsObject().Find("icon")->AsString() == IconFile);
    REQUIRE(tree.AsObject().Find("upgradesTo") != nullptr);
    REQUIRE(tree.AsObject().Find("upgradesTo")->AsString() == UpgradeFile);
}

TEST_CASE("A reference C# adds is written as its target's path", "[assets][scripting][data-assets]")
{
    const TempRoot root;
    AssetsScriptingApp test(root.Path());
    const DataAssetHandle iconed = LoadWeapon(test, IconedWeaponFile);
    const DataAssetHandle plain = LoadWeapon(test);
    {
        INFO("C# could not give the plain weapon the iconed one's icon and upgrade");
        REQUIRE(test.Call<bool>(WeaponCallsType, "CopyReferences", BitsOf(iconed), BitsOf(plain)));
    }
    const Serialisation::Value tree = DecodedTreeOf(test.Store(), plain);
    INFO("The store's tree of the plain weapon should name the icon and the upgrade by their paths");
    REQUIRE(tree.AsObject().Find("icon") != nullptr);
    REQUIRE(tree.AsObject().Find("icon")->AsString() == IconFile);
    REQUIRE(tree.AsObject().Find("upgradesTo") != nullptr);
    REQUIRE(tree.AsObject().Find("upgradesTo")->AsString() == UpgradeFile);
}
