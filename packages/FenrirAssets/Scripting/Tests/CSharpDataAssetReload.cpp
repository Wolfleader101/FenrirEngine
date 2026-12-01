// A script reload that changes a C# data asset type's shape (ADR-0083 §2, the serialisation csharp spec's "Reload"):
// the fixture's EnchantedWeapon, which version 2 of the fixture (FENRIR_TEST_ASSETS_FIXTURE_V2) gives a potency in
// place of its power, at version 2 with an upgrader from 1. The store's kept tree is the truth: after the reload the
// new type is registered in the old one's place, the kept tree is read again as it with the dropped field warned about
// once and the added one defaulted, and a version-1 file the store reads again goes through the C# upgrader. Nothing of
// version 1 (a codec, a cached instance) keeps its assembly alive.

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include "AssetsScriptingApp.hpp"
#include "DataAssetsTestPackage.hpp"

#include "FenrirAssets/AssetStore.hpp"
#include "FenrirSerialisation/Encoding.hpp"
#include "FenrirSerialisation/Upgrade.hpp"
#include "FenrirSerialisation/Value.hpp"
#include "FenrirTypes/TypeRegistry.hpp"

using namespace Fenrir;
using namespace Fenrir::Testing;

namespace
{
    constexpr const char* WeaponCallsType = "AssetsScriptFixture.EnchantedWeaponCalls";
    constexpr std::string_view WeaponName = "AssetsScriptFixture.EnchantedWeapon";

    // The fixture file, a version-1 EnchantedWeapon with a power of 1.5, under FenrirAssets' test fixtures.
    constexpr std::string_view WeaponFile = "scripting/enchanted-weapon.asset.json5";

    // What the warning about the kept tree's dropped field says.
    constexpr std::string_view PowerDropped = "`Power` names no field, so it is dropped";

    // A directory of the test's own in the system's temporary directory, removed with everything in it when the test
    // ends: the asset root, holding a copy of the fixture file; a copy of the fixture's build, which the test
    // overwrites with version 2 as a build would; and the copies scripting loads each generation from.
    class ReloadScratch
    {
      public:
        ReloadScratch()
        {
            static std::atomic<int> made = 0;
            m_directory = std::filesystem::temp_directory_path() /
                          std::format("FenrirAssetsReloadTest-{}-{}",
                                      std::chrono::steady_clock::now().time_since_epoch().count(), made++);
            const std::filesystem::path copy = Root() / WeaponFile;
            std::filesystem::create_directories(copy.parent_path());
            std::filesystem::copy_file(std::filesystem::path(FENRIR_ASSETS_FIXTURES) / WeaponFile, copy);
            std::filesystem::create_directories(m_directory / "build");
            Overwrite(FixtureFromEnvironment("FENRIR_TEST_ASSETS_FIXTURE"));
        }
        ReloadScratch(const ReloadScratch&) = delete;
        ReloadScratch& operator=(const ReloadScratch&) = delete;
        ~ReloadScratch()
        {
            std::error_code error;
            std::filesystem::remove_all(m_directory, error);
        }

        [[nodiscard]] std::filesystem::path Root() const
        {
            return m_directory / "root";
        }

        // Scripting running the build's copy of the fixture, with assets' extension and no watcher.
        [[nodiscard]] ScriptingConfig Config() const
        {
            const std::filesystem::path fixture = FixtureFromEnvironment("FENRIR_TEST_ASSETS_FIXTURE");
            ScriptingConfig config =
                FixtureConfig(m_directory / "build" / fixture.filename(), {Assets::ScriptingExtension()});
            config.reloadDirectory = m_directory / "copies";
            return config;
        }

        // Replaces the build with the one `assembly` is in: the whole directory, as a build writes it.
        void Overwrite(const std::filesystem::path& assembly) const
        {
            std::filesystem::copy(assembly.parent_path(), m_directory / "build",
                                  std::filesystem::copy_options::recursive |
                                      std::filesystem::copy_options::overwrite_existing);
        }

      private:
        std::filesystem::path m_directory;
    };

    bool HasField(const TypeDescription& type, std::string_view name)
    {
        for (const FieldInfo& field : type.fields)
        {
            if (field.name == name)
            {
                return true;
            }
        }
        return false;
    }

    // A whole number of a tree, signed or unsigned.
    std::int64_t WholeNumberOf(const Serialisation::Value& value)
    {
        {
            INFO("The tree's value is not a number");
            REQUIRE(value.Kind() == Serialisation::ValueKind::Number);
        }
        const Serialisation::Number& number = value.AsNumber();
        INFO("The tree's number is not a whole one");
        REQUIRE((number.Width() == Serialisation::NumberWidth::Signed ||
                 number.Width() == Serialisation::NumberWidth::Unsigned));
        return number.Width() == Serialisation::NumberWidth::Signed ? number.AsSigned()
                                                                    : static_cast<std::int64_t>(number.AsUnsigned());
    }

    // Reloads `test`'s scripting from version 2 of the fixture, requiring generation two with no generation left
    // pending: nothing of version 1 (its codecs, the generation cache's instances of its classes) keeps it alive.
    void ReloadIntoVersion2(AssetsScriptingApp& test, const ReloadScratch& scratch)
    {
        scratch.Overwrite(FixtureFromEnvironment("FENRIR_TEST_ASSETS_FIXTURE_V2"));
        {
            const auto reloaded = test.scripting.Reload();
            INFO("Version 2 of the fixture did not load: " << reloaded.diagnostic);
            REQUIRE((reloaded.Succeeded() && test.scripting.Generation() == 2));
        }
        INFO("Version 1 of the fixture did not unload: something of it, a codec or a cached instance, holds it");
        REQUIRE(test.scripting.PendingUnloadCount() == 0);
    }
} // namespace

TEST_CASE("A reload that changes a C# data asset type's shape registers the new type and rematerialises the kept tree",
          "[assets][scripting][data-assets][reload]")
{
    const ReloadScratch scratch;
    AssetsScriptingApp test(scratch.Config(), scratch.Root());
    const TypeRegistry& types = test.Get().GetResource<TypeRegistry>();
    {
        const TypeDescription* version1 = types.Find(WeaponName);
        INFO("Version 1 of EnchantedWeapon should be registered, with its power");
        REQUIRE(version1 != nullptr);
        REQUIRE((version1->version == 1 && HasField(*version1, "Power") && !HasField(*version1, "Potency")));
        REQUIRE(test.Text(WeaponCallsType, "CodecVersion") == "1:V1");
    }

    // A weapon only the store's kept tree holds: added from C# with no file behind it, then enchanted, so what it holds
    // after the reload can only have come from that tree.
    const auto added = test.Call<std::uint64_t>(WeaponCallsType, "AddNamed", std::string_view("made.asset.json5"));
    {
        INFO("C#'s Assets.Add with a name was refused");
        REQUIRE(added != 0);
    }
    const DataAssetHandle weapon = test.Hold(DataHandle(added));
    {
        INFO("C#'s Assets.Replace was refused");
        REQUIRE(test.Call<bool>(WeaponCallsType, "Enchant", BitsOf(weapon), std::string_view("Kept"), 2.5f));
    }
    REQUIRE(test.Text(WeaponCallsType, "Summary", BitsOf(weapon)) == "Kept|spear,storm|18|lightning|5,4,9|2.5");
    {
        INFO("The generation cache should hold the instance C# read");
        REQUIRE(test.Call<int>(WeaponCallsType, "Cached") == 1);
    }
    const std::uint32_t revision = test.Store().Revision(weapon);

    ReloadIntoVersion2(test, scratch);

    {
        const TypeDescription* version2 = types.Find(WeaponName);
        INFO("Version 2 of EnchantedWeapon should be registered in version 1's place, with its potency and no power");
        REQUIRE(version2 != nullptr);
        REQUIRE((version2->version == 2 && HasField(*version2, "Potency") && !HasField(*version2, "Power")));
    }
    {
        INFO("The kept tree's power, which version 2 has no field for, should be warned about once as it is dropped");
        REQUIRE(LoggedWith(test.headless, LogLevel::Warn, std::string(PowerDropped)) == 1);
    }
    {
        INFO("Reading the kept tree as the new type should bump its revision");
        REQUIRE(test.Store().Revision(weapon) > revision);
    }
    {
        INFO("The kept tree should hold no power now, and no potency, which takes its default");
        const Serialisation::Value tree = DecodedTreeOf(test.Store(), weapon);
        REQUIRE(tree.AsObject().Find("Power") == nullptr);
        REQUIRE(tree.AsObject().Find("Potency") == nullptr);
    }
    {
        INFO("C# should read the kept values in the new shape, its potency the default 7");
        REQUIRE(test.Text(WeaponCallsType, "Summary", BitsOf(weapon)) == "Kept|spear,storm|18|lightning|5,4,9|7");
        REQUIRE(test.Text(WeaponCallsType, "Summary", BitsOf(weapon)) == "Kept|spear,storm|18|lightning|5,4,9|7");
    }
    {
        INFO("Reading it again should warn about the dropped field no more");
        REQUIRE(LoggedWith(test.headless, LogLevel::Warn, std::string(PowerDropped)) == 1);
    }
    const AssetsTest::WeaponData* base = test.Store().TryGet(weapon.As<AssetsTest::WeaponData>());
    INFO("C++'s TryGet<WeaponData> should still read the kept C++ base");
    REQUIRE(base != nullptr);
    REQUIRE(base->displayName == "Kept");
}

TEST_CASE("Nothing of version 1 of a C# data asset type, a codec or a cached instance, survives a reload",
          "[assets][scripting][data-assets][reload]")
{
    const ReloadScratch scratch;
    AssetsScriptingApp test(scratch.Config(), scratch.Root());
    REQUIRE(test.Text(WeaponCallsType, "CodecVersion") == "1:V1");
    const auto added = test.Call<std::uint64_t>(WeaponCallsType, "AddNamed", std::string_view("made.asset.json5"));
    REQUIRE(added != 0);
    const DataAssetHandle weapon = test.Hold(DataHandle(added));
    REQUIRE(test.Text(WeaponCallsType, "Summary", BitsOf(weapon)) != "null");
    {
        INFO("The generation cache should hold the instance C# read");
        REQUIRE(test.Call<int>(WeaponCallsType, "Cached") == 1);
    }

    // Requires version 1's assembly to have unloaded, which a codec or a cached instance of its class would stop.
    ReloadIntoVersion2(test, scratch);

    {
        INFO("The codecs found by the type's name should be version 2's own, and none of version 1's left");
        REQUIRE(test.Text(WeaponCallsType, "CodecVersion") == "2:V2");
    }
    INFO("The new generation's cache should start empty: no instance of version 1's class survives");
    REQUIRE(test.Call<int>(WeaponCallsType, "Cached") == 0);
}

TEST_CASE("A reload that moves a C# data asset type's version registers the new type's C# upgraders",
          "[assets][scripting][data-assets][reload]")
{
    const ReloadScratch scratch;
    AssetsScriptingApp test(scratch.Config(), scratch.Root());
    const TypeRegistry& types = test.Get().GetResource<TypeRegistry>();
    {
        Serialisation::Value tree{Serialisation::Object{}};
        tree.AsObject().members.push_back({"Power", Serialisation::Value(2.0)});
        RecordingLogger logger;
        INFO("Version 1 has no upgraders, so a version-1 tree is left as it is");
        REQUIRE(Serialisation::Upgrade(types, WeaponName, 1, tree, "", logger).status ==
                Serialisation::UpgradeStatus::Succeeded);
        REQUIRE(tree.AsObject().Find("Power") != nullptr);
    }

    ReloadIntoVersion2(test, scratch);

    Serialisation::Value tree{Serialisation::Object{}};
    tree.AsObject().members.push_back({"Power", Serialisation::Value(2.0)});
    RecordingLogger logger;
    INFO(
        "Version 2's C# upgrader from 1 should be registered with the type, turning a power of 2 into a potency of 20");
    REQUIRE(Serialisation::Upgrade(types, WeaponName, 1, tree, "", logger).status ==
            Serialisation::UpgradeStatus::Succeeded);
    REQUIRE(tree.AsObject().Find("Power") == nullptr);
    REQUIRE(tree.AsObject().Find("Potency") != nullptr);
    REQUIRE(WholeNumberOf(*tree.AsObject().Find("Potency")) == 20);
}

TEST_CASE("After a reload that moves a C# data asset type's version, a version-1 file read again goes through the C# "
          "upgrader",
          "[assets][scripting][data-assets][reload]")
{
    const ReloadScratch scratch;
    AssetsScriptingApp test(scratch.Config(), scratch.Root());
    const TypeRegistry& types = test.Get().GetResource<TypeRegistry>();

    // Read as version 1, then let go, so the reload keeps nothing of it and the store reads the file again.
    const auto first = test.Call<std::uint64_t>(WeaponCallsType, "Load", WeaponFile, appOwner);
    {
        INFO("C#'s Assets.Load<EnchantedWeapon> did not load the fixture file");
        REQUIRE(first != 0);
    }
    REQUIRE(test.Text(WeaponCallsType, "Summary", first) == "Frostbrand|blade,cold|30|frost|3,2,1|1.5");
    {
        INFO("The asset did not unload");
        REQUIRE(test.Store().Unload(DataHandle(first).As<AssetsTest::WeaponData>()));
    }

    ReloadIntoVersion2(test, scratch);

    const auto again = test.Call<std::uint64_t>(WeaponCallsType, "Load", WeaponFile, appOwner);
    {
        INFO("C#'s Assets.Load<EnchantedWeapon> did not load the version-1 file as version 2");
        REQUIRE(again != 0);
    }
    const DataAssetHandle weapon = test.Hold(DataHandle(again));
    {
        INFO("The store's tree should hold the potency the C# upgrader made of the file's power, and no power");
        const Serialisation::Value tree = DecodedTreeOf(test.Store(), weapon);
        REQUIRE(tree.AsObject().Find("Power") == nullptr);
        const Serialisation::Value* potency = tree.AsObject().Find("Potency");
        REQUIRE(potency != nullptr);
        REQUIRE(WholeNumberOf(*potency) == 15);
    }
    {
        INFO("C# should read the upgraded file, its potency ten times the file's power");
        REQUIRE(test.Text(WeaponCallsType, "Summary", BitsOf(weapon)) == "Frostbrand|blade,cold|30|frost|3,2,1|15");
    }
    INFO("An upgraded file has no field to drop, so nothing should be warned about");
    REQUIRE(LoggedWith(test.headless, LogLevel::Warn, std::string(PowerDropped)) == 0);
}
