using AssetsScriptFixture.DataAssets;
using Fenrir.Scripting;

namespace AssetsScriptFixture;

/// <summary>
/// A C# data asset type extending a C++ one (ADR-0083 §1): FenrirAssets' test package's <c>AssetsTest::WeaponData</c>,
/// through its generated class, so C++'s <c>TryGet&lt;WeaponData&gt;</c> reads its base. Its canonical name is
/// <c>AssetsScriptFixture.EnchantedWeapon</c>, and its fixture file is FenrirAssets' <c>scripting/enchanted-weapon.asset.json5</c>.
/// </summary>
/// <remarks>
/// Version 2 of the fixture (VARIANT2), which the reload tests swap in, changes its shape: it drops <c>Power</c>, adds
/// <c>Potency</c>, and moves to version 2, with an upgrader from 1 that turns a file's power into potency.
/// </remarks>
#if VARIANT2
[Version(2)]
#endif
public class EnchantedWeapon : WeaponData
{
    /// <summary>What the weapon is enchanted with.</summary>
    public string Enchantment { get; set; } = "none";

    /// <summary>The charges each use spends, in order.</summary>
    public List<int> Charges { get; set; } = new();

#if VARIANT2
    /// <summary>How strong the enchantment is, in tenths: version 1's power, ten times over.</summary>
    public int Potency = 7;

    // Version 1 held the strength as a float `Power`; version 2 holds ten times it as a whole `Potency`.
    [Upgrader(1)]
    public static TreeNode From1(TreeNode tree)
    {
        if (tree.Find("Power") is { } power && power.TryGetDouble(out double value))
            tree.Set("Potency", TreeNode.From((long)Math.Round(value * 10)));
        tree.Remove("Power");
        return tree;
    }
#else
    /// <summary>How strong the enchantment is.</summary>
    public float Power = 1;
#endif
}
