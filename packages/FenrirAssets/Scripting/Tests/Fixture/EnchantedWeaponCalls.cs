using System.Globalization;
using Fenrir.Assets;
using Fenrir.Scripting;

namespace AssetsScriptFixture;

/// <summary>
/// The C# half of CSharpDataAssets.cpp: an <see cref="EnchantedWeapon"/> loaded, read, replaced, added and saved through
/// the <c>Assets</c> facade's data asset doors, its handle carried as <see cref="TestHandle"/> bits. In version 2 of the
/// fixture, where the weapon has a potency in place of its power, each power below is that potency.
/// </summary>
public static class EnchantedWeaponCalls
{
    // `owner` is 0 for the active scene and 1 for the app, as AssetOwner.
    public static ulong Load(string path, int owner) => TestHandle.Of(Assets.Load<EnchantedWeapon>(path, (AssetOwner)owner));

    /// <summary>A load of a file of another type: a plain WeaponData read as an enchanted one, which the store refuses.</summary>
    public static ulong LoadAsSubtype(string path) => TestHandle.Of(Assets.Load<EnchantedWeapon>(path, AssetOwner.App));

    /// <summary>What C# reads of the asset: its name, tags, damage, enchantment, charges and power, joined by '|'; "null" for none.</summary>
    public static string Summary(ulong weapon) =>
        Assets.TryGet(TestHandle.To<EnchantedWeapon>(weapon)) is { } read ? SummaryOf(read) : "null";

    /// <summary>
    /// The handles C# read of the asset's icon and of the weapon it upgrades to, as <see cref="TestHandle"/> bits joined by
    /// '|'; "null" for no asset.
    /// </summary>
    public static string References(ulong weapon) =>
        Assets.TryGet(TestHandle.To<EnchantedWeapon>(weapon)) is { } read
            ? string.Join('|', TestHandle.Of(read.Icon), TestHandle.Of(read.UpgradesTo))
            : "null";

    /// <summary>
    /// The asset read through a handle to its C++ base's class: "EnchantedWeapon:" and its summary when C# materialised it
    /// as its own type's class, as it should.
    /// </summary>
    public static string ReadThroughBase(ulong weapon) =>
        Assets.TryGet(TestHandle.To<AssetsScriptFixture.DataAssets.WeaponData>(weapon)) switch
        {
            null => "null",
            EnchantedWeapon enchanted => "EnchantedWeapon:" + SummaryOf(enchanted),
            { } other => other.GetType().Name,
        };

    /// <summary>
    /// Whether two reads in a row give the one cached instance: a hit, with no tree copied or read, while the revision has
    /// not moved.
    /// </summary>
    public static bool ReadsCached(ulong weapon)
    {
        AssetHandle<EnchantedWeapon> handle = TestHandle.To<EnchantedWeapon>(weapon);
        EnchantedWeapon? first = Assets.TryGet(handle);
        return first is not null && ReferenceEquals(first, Assets.TryGet(handle));
    }

    /// <summary>Whether this read gives the instance the last one gave: false once the store's revision moved.</summary>
    public static bool SameAsLastRead(ulong weapon)
    {
        AssetHandle<EnchantedWeapon> handle = TestHandle.To<EnchantedWeapon>(weapon);
        EnchantedWeapon? read = Assets.TryGet(handle);
        bool same = read is not null && ReferenceEquals(read, s_lastRead);
        s_lastRead = read;
        return same;
    }

    private static EnchantedWeapon? s_lastRead;

    /// <summary>Renames the weapon, raises its power and adds a charge, and hands it back: whether the store took it.</summary>
    public static bool Enchant(ulong weapon, string name, float power)
    {
        AssetHandle<EnchantedWeapon> handle = TestHandle.To<EnchantedWeapon>(weapon);
        if (Assets.TryGet(handle) is not { } read)
            return false;
        read.DisplayName = name;
#if VARIANT2
        read.Potency = (int)MathF.Round(power * 10);
#else
        read.Power = power;
#endif
        read.Charges.Add(9);
        return Assets.Replace(handle, read) && ReferenceEquals(Assets.TryGet(handle), read);
    }

    /// <summary>Gives <paramref name="to"/> the icon and upgrade <paramref name="from"/> has, and hands it back: whether the store took it.</summary>
    public static bool CopyReferences(ulong from, ulong to)
    {
        AssetHandle<EnchantedWeapon> target = TestHandle.To<EnchantedWeapon>(to);
        if (Assets.TryGet(TestHandle.To<EnchantedWeapon>(from)) is not { } source || Assets.TryGet(target) is not { } read)
            return false;
        read.Icon = source.Icon;
        read.UpgradesTo = source.UpgradesTo;
        return Assets.Replace(target, read);
    }

    /// <summary>Reads the weapon and hands it back unchanged, then saves it to its file: whether both were done.</summary>
    public static bool ReplaceUnchangedAndSave(ulong weapon)
    {
        AssetHandle<EnchantedWeapon> handle = TestHandle.To<EnchantedWeapon>(weapon);
        return Assets.TryGet(handle) is { } read && Assets.Replace(handle, read) && Assets.Save(handle);
    }

    /// <summary>Adds a new enchanted weapon under <paramref name="name"/> for the app; its handle's bits.</summary>
    public static ulong AddNamed(string name)
    {
        var weapon = new EnchantedWeapon
        {
            DisplayName = "Stormcaller",
            Tags = ["spear", "storm"],
            Enchantment = "lightning",
            Charges = [5, 4],
#if VARIANT2
            Potency = 33,
#else
            Power = 3.25f,
#endif
            Stats = new AssetsScriptFixture.DataAssets.WeaponStats { Damage = 18 },
        };
        return TestHandle.Of(Assets.Add(weapon, AssetOwner.App, name));
    }

    /// <summary>Adds a new enchanted weapon with no name for the app; its handle's bits.</summary>
    public static ulong AddUnnamed() => TestHandle.Of(Assets.Add(new EnchantedWeapon { Enchantment = "unnamed" }, AssetOwner.App));

    public static bool Save(ulong weapon) => Assets.Save(TestHandle.To<EnchantedWeapon>(weapon));

    public static bool SaveTo(ulong weapon, string path) => Assets.Save(TestHandle.To<EnchantedWeapon>(weapon), path);

    /// <summary>How many instances the generation cache holds.</summary>
    public static int Cached() => DataAssetCache.Count;

    /// <summary>
    /// The version of <see cref="EnchantedWeapon"/> the codecs this generation finds by its canonical name were made for,
    /// with the fixture variant whose class they read: "1:V1" or "2:V2" when they are this generation's own.
    /// </summary>
    public static string CodecVersion()
    {
        if (DataAssetCodecs.Find("AssetsScriptFixture.EnchantedWeapon") is not { } codec)
            return "none";
        string version = codec.Entry().Find("version") is { } node && node.TryGetInt64(out long number)
            ? number.ToString(CultureInfo.InvariantCulture)
            : "?";
        string variant = codec.Type == typeof(EnchantedWeapon) ? Variant : "another generation's";
        return version + ":" + variant;
    }

#if VARIANT2
    private const string Variant = "V2";
#else
    private const string Variant = "V1";
#endif

    private static string SummaryOf(EnchantedWeapon weapon) =>
        string.Join('|', weapon.DisplayName, string.Join(',', weapon.Tags), weapon.Stats.Damage.ToString(CultureInfo.InvariantCulture),
            weapon.Enchantment, string.Join(',', weapon.Charges),
#if VARIANT2
            weapon.Potency.ToString(CultureInfo.InvariantCulture));
#else
            weapon.Power.ToString(CultureInfo.InvariantCulture));
#endif
}
