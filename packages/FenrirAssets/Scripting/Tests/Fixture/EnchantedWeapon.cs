using AssetsScriptFixture.DataAssets;
using Fenrir.Scripting;

namespace AssetsScriptFixture;

/// <summary>
/// A C# data asset type extending a C++ one (ADR-0083 §1): FenrirAssets' test package's <c>AssetsTest::WeaponData</c>,
/// through its generated class, so C++'s <c>TryGet&lt;WeaponData&gt;</c> reads its base. Its canonical name is
/// <c>AssetsScriptFixture.EnchantedWeapon</c>, and its fixture file is FenrirAssets' <c>scripting/enchanted-weapon.asset.json5</c>.
/// </summary>
public class EnchantedWeapon : WeaponData
{
    /// <summary>What the weapon is enchanted with.</summary>
    public string Enchantment { get; set; } = "none";

    /// <summary>The charges each use spends, in order.</summary>
    public List<int> Charges { get; set; } = new();

    /// <summary>How strong the enchantment is.</summary>
    public float Power = 1;
}
