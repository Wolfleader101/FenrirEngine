using System.Diagnostics;
using System.Runtime.CompilerServices;
using System.Text.Json.Nodes;
using Microsoft.CodeAnalysis;
using Microsoft.CodeAnalysis.CSharp;
using Xunit;

namespace Iris.Bindings.Tests;

public sealed class BindingTests
{
    private static string TestsDirectory([CallerFilePath] string here = "") => Path.GetDirectoryName(here)!;

    private static string FixtureDirectory => Path.Combine(TestsDirectory(), "Fixture");

    private static string FixtureConfig => Path.Combine(FixtureDirectory, "Fixture.binding.toml");

    private static string FixtureDescription => Path.Combine(FixtureDirectory, "Fixture.api.json");

    private static string FixtureNatives => Path.Combine(FixtureDirectory, "Fixture.natives.json");

    private static string UsesConfig => Path.Combine(FixtureDirectory, "Uses", "Common.binding.toml");

    private static string DefaultsFile => Path.Combine(FixtureDirectory, "Host.binding-defaults.toml");

    private static CSharpParseOptions Latest => CSharpParseOptions.Default.WithLanguageVersion(LanguageVersion.Latest);

    private static CancellationToken Cancel => TestContext.Current.CancellationToken;

    [Fact]
    public void TheFixtureGivesTheCommittedFilesByteForByte()
    {
        var generated = Generator.Generate(FixtureConfig, [FixtureDescription]);

        foreach (var (path, text) in generated)
        {
            Assert.True(File.Exists(path), $"{path} is generated but not committed. Run the bindings target and commit it.");
            var committed = File.ReadAllText(path);
            Assert.True(committed == text,
                        $"{path} differs from what the fixture generates. If the change is meant, regenerate it (the " +
                        "bindings target) and review the diff.\n" + FirstDifference(committed, text));
        }

        var mirrors = Path.Combine(FixtureDirectory, "Contract", "Generated");
        foreach (var file in Directory.EnumerateFiles(mirrors, "*.cs"))
        {
            Assert.True(generated.ContainsKey(Path.GetFullPath(file)), $"{file} is committed but no longer generated.");
        }

        Assert.True(generated.Count == 32,
                    $"The fixture should give 19 mirrors, two data asset classes, the mirror of the struct only they hold, " +
                    $"the class registering their codecs, the natives' class, its two facade parts, the stages' class, the " +
                    $"mappings, the natives header, the registration and the defaults test's two files, but gave {generated.Count} files.");
    }

    [Fact]
    public void ABindingWithNoComponentsOrEventsStatesNoSdkName()
    {
        // The Common binding mirrors one shared struct and has no registration: its [csharp] names only its paths.
        var generated = Generator.Generate(UsesConfig, [Path.Combine(FixtureDirectory, "Uses", "Common.api.json")]);

        Assert.Contains(generated.Keys, path => path.EndsWith("Spring.cs", StringComparison.Ordinal));
        Assert.DoesNotContain("component-attribute", File.ReadAllText(UsesConfig), StringComparison.Ordinal);
    }

    [Fact]
    public void APointerWithACountIsASpanAndTheCountIsFoldedIntoIt()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "");
        var description = WriteDescription(directory, _ => { });
        // A doc on the count would name a parameter the declaration no longer has.
        WriteNatives(directory, root => Parameter(root, "Sum", "count")["doc"] = "How many values.");

        var natives = Generator.Generate(config, [description]).Single(file => file.Key.EndsWith("FixtureNative.cs", StringComparison.Ordinal)).Value;

        Assert.Contains("FindAll(in Vector3 origin, Span<Hit> hits);", natives, StringComparison.Ordinal);
        Assert.Contains("Sum(ReadOnlySpan<uint> values, bool all, double scale);", natives, StringComparison.Ordinal);
        Assert.DoesNotContain("int capacity", natives, StringComparison.Ordinal);
        Assert.DoesNotContain("<param name=\"count\">", natives, StringComparison.Ordinal);
        Assert.Contains("using System;", natives, StringComparison.Ordinal);
    }

    [Fact]
    public void AScalarTheBindingStatesReplacesTheDefault()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "", edit: text => text.Replace("class = \"FixtureNative\"\n", "class = \"FixtureNative\"\nmake = \"Host::Other::Make\"\n", StringComparison.Ordinal));

        var registration = Generator.Generate(config, [FixtureDescription]).Single(file => file.Key.EndsWith("FixtureRegistration.cpp", StringComparison.Ordinal)).Value;

        Assert.Contains("Host::Other::Make<", registration, StringComparison.Ordinal);
        Assert.DoesNotContain("Host::NativeFunction::Make<", registration, StringComparison.Ordinal);
    }

    [Fact]
    public void AListTheBindingStatesFollowsTheDefaults()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "", edit: text => text.Replace("class = \"FixtureNative\"\n", "class = \"FixtureNative\"\nincludes = [\"Extra.hpp\"]\n", StringComparison.Ordinal));

        var header = Output(Generator.Generate(config, [FixtureDescription]), "FixtureNatives.hpp");

        var sdk = header.IndexOf("#include \"Host/Extension.hpp\"", StringComparison.Ordinal);
        var own = header.IndexOf("#include \"Extra.hpp\"", StringComparison.Ordinal);
        Assert.True(sdk >= 0 && own > sdk, $"The SDK's include should come before the binding's, but the natives header is:\n{header}");
    }

    [Fact]
    public void TheNativesHeaderDeclaresEachNativeAndTheRegistrationFunctionAndTheRegistrationDeclaresNothing()
    {
        var generated = Generator.Generate(FixtureConfig, [FixtureDescription]);

        var header = Output(generated, "FixtureNatives.hpp");
        var registration = Output(generated, "FixtureRegistration.cpp");
        string[] declared =
        [
            "#pragma once",
            "#include \"Host/Extension.hpp\"",
            "namespace Fixture::Natives\n{\n    bool Push(const Host::CallContext&, Host::State&, const Fixture::EntityId* body, const Fixture::Vec3* force);",
            "    std::int32_t FindAll(const Host::CallContext&, const Fixture::Vec3* origin, Fixture::Hit* hits, std::int32_t capacity);\n} // namespace Fixture::Natives",
            "namespace Fixture\n{\n    void Say(const Host::CallContext&, const char* text, std::int32_t length) noexcept;",
            "namespace Fixture::Bindings\n{\n    void Register(Host::Extension& extension);\n} // namespace Fixture::Bindings",
        ];
        foreach (var line in declared)
        {
            Assert.True(header.Contains(line, StringComparison.Ordinal), $"The natives header should hold\n{line}\nbut is:\n{header}");
        }

        Assert.True(registration.Contains("#include \"FixtureNatives.hpp\"", StringComparison.Ordinal) &&
                    !registration.Contains("Host::CallContext&", StringComparison.Ordinal) &&
                    !registration.Contains("void Register(Host::Extension& extension);", StringComparison.Ordinal) &&
                    !registration.Contains("Host/Extension.hpp", StringComparison.Ordinal),
                    "The registration should include the natives header by file name and declare nothing itself, but is:\n" + registration);
    }

    [Fact]
    public void AMakerMakesTheExtensionFromItsStateAndTakesTheRegisterFunctionsPlaceInTheHeader()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "", edit: text => text.Replace("function = \"Fixture::Bindings::Register\"\n", "function = \"Fixture::Bindings::Register\"\nmaker = \"Fixture::Bindings::MakeExtension\"\n", StringComparison.Ordinal));

        var generated = Generator.Generate(config, [FixtureDescription]);

        var header = Output(generated, "FixtureNatives.hpp");
        var registration = Output(generated, "FixtureRegistration.cpp");
        Assert.True(header.Contains("#include <memory>", StringComparison.Ordinal) &&
                    header.Contains("namespace Fixture::Bindings\n{\n    Host::Extension MakeExtension(std::shared_ptr<Host::State> state);\n} // namespace Fixture::Bindings", StringComparison.Ordinal) &&
                    !header.Contains("void Register(", StringComparison.Ordinal),
                    $"The natives header should declare the maker in the register function's place, but is:\n{header}");
        string[] defined =
        [
            "    namespace\n    {\n        void Register(Host::Extension& extension)\n        {",
            "    Host::Extension MakeExtension(std::shared_ptr<Host::State> state)\n    {\n" +
            "        Host::Extension extension;\n" +
            "        extension.name = \"Fixture\";\n" +
            "        extension.SetState(std::move(state));\n" +
            "        extension.sharedAssemblies = {\"Fixture.Bindings.dll\"};\n" +
            "        Fixture::Bindings::Register(extension);\n" +
            "        return extension;\n    }",
        ];
        foreach (var lines in defined)
        {
            Assert.True(registration.Contains(lines, StringComparison.Ordinal), $"The registration should hold\n{lines}\nbut is:\n{registration}");
        }
    }

    [Fact]
    public void TheMadeExtensionSharesTheAssembliesListedAfterItsContract()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "", edit: text => text.Replace("function = \"Fixture::Bindings::Register\"\n", "function = \"Fixture::Bindings::Register\"\nmaker = \"Fixture::Bindings::MakeExtension\"\nshares = [\"First.dll\", \"Second.dll\"]\n", StringComparison.Ordinal));

        var registration = Output(Generator.Generate(config, [FixtureDescription]), "FixtureRegistration.cpp");

        const string shared = "        extension.sharedAssemblies = {\"Fixture.Bindings.dll\", \"First.dll\", \"Second.dll\"};\n";
        Assert.True(registration.Contains(shared, StringComparison.Ordinal), $"The registration should hold\n{shared}\nbut is:\n{registration}");
    }

    [Fact]
    public void SharesWithoutAMakerIsAnError()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "", edit: text => text.Replace("function = \"Fixture::Bindings::Register\"\n", "function = \"Fixture::Bindings::Register\"\nshares = [\"First.dll\"]\n", StringComparison.Ordinal));

        var error = Assert.Throws<BindingException>(() => Generator.Generate(config, [FixtureDescription]));
        Assert.Contains("[registration] shares needs maker", error.Message, StringComparison.Ordinal);
    }

    [Fact]
    public void WithoutAMakerTheHeaderDeclaresTheRegisterFunctionAndTheRegistrationDefinesItAlone()
    {
        var generated = Generator.Generate(FixtureConfig, [FixtureDescription]);

        var header = Output(generated, "FixtureNatives.hpp");
        var registration = Output(generated, "FixtureRegistration.cpp");
        Assert.True(header.Contains("    void Register(Host::Extension& extension);\n", StringComparison.Ordinal) &&
                    registration.Contains("namespace Fixture::Bindings\n{\n    void Register(Host::Extension& extension)\n    {", StringComparison.Ordinal) &&
                    !registration.Contains("sharedAssemblies", StringComparison.Ordinal) &&
                    !registration.Contains("namespace\n", StringComparison.Ordinal),
                    $"Without a maker the register function is declared and defined as before, but the header is:\n{header}\nand the registration:\n{registration}");
    }

    [Theory]
    [InlineData("NoNatives", "[registration] maker needs [natives]")]
    [InlineData("NoState", "[registration] maker: no native in Fixture.natives.json takes an extension state")]
    [InlineData("TwoStates", "[registration] maker: the natives in Fixture.natives.json take two extension states, Host::State and Host::Other")]
    public void AMakerTheBindingCannotMakeFailsSayingWhy(string problem, string diagnostic)
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "", edit: text =>
        {
            text = text.Replace("function = \"Fixture::Bindings::Register\"\n", "function = \"Fixture::Bindings::Register\"\nmaker = \"Fixture::Bindings::MakeExtension\"\n", StringComparison.Ordinal);
            return problem == "NoNatives" ? WithoutNatives(text) : text;
        });
        var description = WriteDescription(directory, _ => { });
        WriteNatives(directory, root =>
        {
            foreach (var function in root["functions"]!.AsArray())
            {
                if (problem == "NoState")
                {
                    function!.AsObject().Remove("state");
                }
                else if (problem == "TwoStates" && function!["name"]!.GetValue<string>() == "Find")
                {
                    function["state"] = "Host::Other";
                }
            }
        });

        var exception = Assert.Throws<BindingException>(() => Generator.Generate(config, [description]));

        Assert.True(exception.Message.Contains(diagnostic, StringComparison.Ordinal),
                    $"Binding should fail with\n  {diagnostic}\nbut failed with\n  {exception.Message}");
    }

    [Fact]
    public void StagesGiveAClassOfTheirNamesAndTheExtensionsStagesFromOneList()
    {
        var generated = Generator.Generate(FixtureConfig, [FixtureDescription]);
        var stages = generated[Path.Combine(FixtureDirectory, "Contract", "Generated", "FixtureStages.cs")];
        var registration = generated[Path.Combine(FixtureDirectory, "Native", "Generated", "FixtureRegistration.cpp")];

        Assert.Contains("public static class FixtureStages", stages, StringComparison.Ordinal);
        Assert.Contains("public const string Early = \"Fixture.Bindings.Early\";", stages, StringComparison.Ordinal);
        Assert.Contains("/// <summary>Runs first: what a &lt;Stage&gt; summary says, escaped.</summary>", stages, StringComparison.Ordinal);
        Assert.True(stages.IndexOf("Early", StringComparison.Ordinal) < stages.IndexOf("Late =", StringComparison.Ordinal),
                    "The constants should be in the configuration's order.");
        Assert.Contains("extension.stages = {\"Fixture.Bindings.Early\", \"Fixture.Bindings.Late\"};", registration,
                        StringComparison.Ordinal);
    }

    [Theory]
    [InlineData("class = \"FixtureStages\"", "class = \"Body\"", "[stages] class Body is also the name of a mirror")]
    [InlineData("class = \"FixtureStages\"", "class = \"FixtureNative\"", "[stages] class FixtureNative is also the name of a mirror")]
    [InlineData("Late = { name = \"Fixture.Bindings.Late\"", "Late = { name = \"Fixture.Bindings.Early\"", "[stages.names] Early and Late both name Fixture.Bindings.Early")]
    [InlineData("Late = { name = \"Fixture.Bindings.Late\", summary = \"Runs last.\" }", "Late = \"Fixture.Bindings.Late\"", "stage 'Late' is a table")]
    public void AStagesSectionTheBindingCannotHonourFailsSayingWhy(string from, string to, string diagnostic)
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "", edit: text => text.Replace(from, to, StringComparison.Ordinal));

        var exception = Assert.Throws<BindingException>(() => Generator.Generate(config, [FixtureDescription]));

        Assert.True(exception.Message.Contains(diagnostic, StringComparison.Ordinal),
                    $"Expected the diagnostic '{diagnostic}', but failed with\n  {exception.Message}");
    }

    [Fact]
    public void StagesWithoutARegistrationFailSayingTheyNeedOne()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "", edit: text =>
        {
            var start = text.IndexOf("[registration]", StringComparison.Ordinal);
            var end = text.IndexOf("\n\n", start, StringComparison.Ordinal);
            return WithoutNatives(text[..start] + text[end..]);
        });

        var exception = Assert.Throws<BindingException>(() => Generator.Generate(config, [FixtureDescription]));

        Assert.True(exception.Message.Contains("[stages] needs [registration]", StringComparison.Ordinal),
                    $"Stages without a registration should say they need one, but failed with\n  {exception.Message}");
    }

    [Fact]
    public void AConfigurationKeepingRegistrationIncludesFailsSayingWhereTheyMoved()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "", edit: text => text.Replace("function = \"Fixture::Bindings::Register\"\n", "function = \"Fixture::Bindings::Register\"\nincludes = [\"Extra.hpp\"]\n", StringComparison.Ordinal));

        var exception = Assert.Throws<BindingException>(() => Generator.Generate(config, [FixtureDescription]));

        Assert.True(exception.Message.Contains("[registration] includes moved to [natives] includes", StringComparison.Ordinal),
                    $"A configuration keeping [registration] includes should be told where they moved, but failed with\n  {exception.Message}");
    }

    [Fact]
    public void ABoundTypeComesThroughUsesWithItsNamespaceAndItsMappingHeader()
    {
        using var directory = new TemporaryDirectory();
        var other = BindingWithBoundTypes(directory, "Other",
                                          "\"Fixture::Vec3\" = { type = \"Vector3\", constructor = [\"x\", \"y\", \"z\"], include = \"OtherBound.hpp\" }\n");
        // The fixture's own Vec3 entry gone, and Other used.
        var config = CopyConfig(directory, OwnBoundTypesWithoutVec3,
                                edit: text => text.Replace("uses = [", $"uses = [\"{other}\", ", StringComparison.Ordinal));

        var generated = Generator.Generate(config, [FixtureDescription]);

        var naming = generated.Where(file => file.Key.EndsWith(".cs", StringComparison.Ordinal) && file.Value.Contains("Vector3", StringComparison.Ordinal)).ToList();
        Assert.NotEmpty(naming);
        foreach (var (path, text) in generated.Where(file => file.Key.EndsWith(".cs", StringComparison.Ordinal)))
        {
            Assert.True(text.Contains("using Fixture.Other;", StringComparison.Ordinal) == text.Contains("Vector3", StringComparison.Ordinal),
                        $"{path} should name Fixture.Other exactly when it names Vector3:\n{text}");
        }

        var mappings = generated.Single(file => file.Key.EndsWith("FixtureMappings.hpp", StringComparison.Ordinal)).Value;
        Assert.Contains("#include \"OtherBound.hpp\"", mappings, StringComparison.Ordinal);
        Assert.DoesNotContain("Extra.hpp", mappings, StringComparison.Ordinal);
    }

    [Fact]
    public void AnOwnBoundTypeOverridesAnInheritedOne()
    {
        using var directory = new TemporaryDirectory();
        var other = BindingWithBoundTypes(directory, "Other", "\"Fixture::Vec3\" = { type = \"Vector3\", constructor = [\"x\", \"y\", \"z\"] }\n");
        var config = CopyConfig(directory, OwnBoundTypesWithoutVec3 + "\"Fixture::Vec3\" = { type = \"OwnVector\", constructor = [\"x\", \"y\", \"z\"] }\n",
                                edit: text => text.Replace("uses = [", $"uses = [\"{other}\", ", StringComparison.Ordinal));

        var generated = Generator.Generate(config, [FixtureDescription]);

        var body = generated.Single(file => file.Key.EndsWith("Body.cs", StringComparison.Ordinal)).Value;
        Assert.Contains("OwnVector", body, StringComparison.Ordinal);
        Assert.DoesNotContain("using Fixture.Other;", body, StringComparison.Ordinal);
    }

    // The fixture's [bound-types] without Vec3, for a test that inherits it.
    private const string OwnBoundTypesWithoutVec3 =
        "\"Fixture::Quat\" = { type = \"Quaternion\", include = \"BoundMappings.hpp\" }\n" +
        "\"Fixture::Handle\" = { type = \"Handle\", default = \"new()\", include = \"BoundMappings.hpp\" }\n" +
        "\"Fixture::Size\" = { type = \"Size\", include = \"BoundMappings.hpp\" }\n" +
        "\"Fixture::Pair<double>\" = { type = \"DoublePair\", include = \"BoundMappings.hpp\" }\n";

    [Fact]
    public void AChangedDefaultChangesExactlyItsInitialiser()
    {
        using var directory = new TemporaryDirectory();
        var description = WriteDescription(directory, root => Field(root, "Fixture::SphereShape", "radius")["default"] = 0.25);

        var before = Generator.Generate(FixtureConfig, [FixtureDescription]);
        var after = Generator.Generate(FixtureConfig, [description]);

        var changed = Changes(before, after);
        Assert.True(changed.SequenceEqual(["SphereShape.cs: '    public float Radius = 0.5f;' became '    public float Radius = 0.25f;'"]),
                    "Changing SphereShape::radius's default should change only its C# initialiser, but changed:\n" +
                    string.Join('\n', changed));
    }

    [Fact]
    public void AMirrorWhoseDefaultsAreAllZeroHasNoConstructorOrInitialisers()
    {
        using var directory = new TemporaryDirectory();
        var description = WriteDescription(directory, root => Field(root, "Fixture::SphereShape", "radius")["default"] = 0);

        var sphere = Mirror(Generator.Generate(FixtureConfig, [description]), "SphereShape.cs");

        Assert.True(sphere.Contains("    public float Radius;\n", StringComparison.Ordinal) &&
                    !sphere.Contains("public SphereShape()", StringComparison.Ordinal),
                    "With every default zero, C#'s default already holds them, so SphereShape should have a bare field " +
                    $"and no constructor, but is:\n{sphere}");
    }

    [Fact]
    public void AReadOnlyMirrorKeepsItsConstructorWhateverItsDefaults()
    {
        using var directory = new TemporaryDirectory();
        var description = WriteDescription(directory, root =>
        {
            foreach (var field in Type(root, "Fixture::Limits")["fields"]!.AsArray())
            {
                field!["default"] = 0;
            }
        });

        var limits = Mirror(Generator.Generate(FixtureConfig, [description]), "Limits.cs");

        Assert.True(limits.Contains("public readonly partial struct Limits", StringComparison.Ordinal) &&
                    limits.Contains("    public readonly float Infinity = 0;\n", StringComparison.Ordinal) &&
                    limits.Contains("public Limits()", StringComparison.Ordinal),
                    $"Limits is in readonly-structs, so it should keep its readonly fields and constructor, but is:\n{limits}");
    }

    [Fact]
    public void ABoundTypesOwnDefaultIsTheConfiguredExpression()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "\"Fixture::Vec3\" = { type = \"Vector3\", constructor = [\"x\", \"y\", \"z\"] }\n" +
                                           "\"Fixture::Quat\" = { type = \"Quaternion\" }\n" +
                                           "\"Fixture::Handle\" = { type = \"Handle\", default = \"Handle.None\" }\n" +
                                           "\"Fixture::Size\" = { type = \"Size\" }\n" +
                                           "\"Fixture::Pair<double>\" = { type = \"DoublePair\" }\n" +
                                           "\"Fixture::Ticket\" = { type = \"Ticket\", wrapper = \"u32\" }\n");
        var description = WriteDescription(directory, _ => { });

        var body = Mirror(Generator.Generate(config, [description]), "Body.cs");

        Assert.True(body.Contains("    public Handle Owner = Handle.None;\n", StringComparison.Ordinal),
                    $"A field holding a bound type's own default should be its configured default, but Body is:\n{body}");
    }

    [Fact]
    public void AnIntegralComponentOfABoundTypeIsWrittenAsTheInteger()
    {
        using var directory = new TemporaryDirectory();
        var description = WriteDescription(directory, root =>
            Field(root, "Fixture::Body", "offset")["default"] = JsonNode.Parse("""{"x": 16777217, "y": 2, "z": 3.5}"""));

        var body = Mirror(Generator.Generate(FixtureConfig, [description]), "Body.cs");

        Assert.True(body.Contains("    public Vector3 Offset = new(16777217, 2, 3.5f);\n", StringComparison.Ordinal),
                    "A bound type's components have no described kind, so an integer should stay the integer it is (a " +
                    $"float would round 16777217), but Body is:\n{body}");
    }

    [Fact]
    public void AnExcludedTypeGetsNoMirrorMappingRegistrationOrTest()
    {
        using var directory = new TemporaryDirectory();
        // Without natives: one of them takes a Hit.
        var config = CopyConfig(directory, "", "exclude = [\"Fixture::Hit\"]\n", WithoutNatives);
        var description = WriteDescription(directory, _ => { });

        var generated = Generator.Generate(config, [description]);

        Assert.False(generated.Keys.Any(path => Path.GetFileName(path) == "Hit.cs"), "An excluded type should get no mirror.");
        var named = generated.Where(file => file.Value.Contains("Fixture::Hit", StringComparison.Ordinal) ||
                                            file.Value.Contains("Fixture.Bindings.Hit", StringComparison.Ordinal))
                             .Select(file => Path.GetFileName(file.Key))
                             .ToList();
        Assert.True(named.Count == 0,
                    $"An excluded type should be in no mapping, registration or test, but these name it: {string.Join(", ", named)}");
    }

    [Theory]
    [InlineData("exclude = [\"Fixture::Numbers\"]\n",
                "exclude names Fixture::Numbers, but Fixture::Body::numbers holds one: exclude Fixture::Body too")]
    [InlineData("exclude = [\"Fixture::Missing\"]\n", "exclude names Fixture::Missing, which no description describes")]
    public void AnExclusionTheBindingCannotHonourFailsSayingWhy(string exclude, string diagnostic)
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "", exclude);
        var description = WriteDescription(directory, _ => { });

        var exception = Assert.Throws<BindingException>(() => Generator.Generate(config, [description]));

        Assert.True(exception.Message.Contains(diagnostic, StringComparison.Ordinal),
                    $"Binding should fail with\n  {diagnostic}\nbut failed with\n  {exception.Message}");
    }

    [Fact]
    public void AnImmutableStructIsReadOnlyButAWritableHolderAssignsItWhole()
    {
        using var directory = new TemporaryDirectory();
        var description = WriteDescription(directory, _ => { });

        var generated = Generator.Generate(FixtureConfig, [description]);
        var numbers = Mirror(generated, "Numbers.cs");
        var body = Mirror(generated, "Body.cs");

        Assert.True(numbers.Contains("public readonly partial struct Numbers", StringComparison.Ordinal) &&
                    numbers.Contains("    public readonly sbyte I8 = -8;\n", StringComparison.Ordinal) &&
                    numbers.Contains("public Numbers()", StringComparison.Ordinal),
                    $"Numbers is in immutable-structs, so its mirror should be readonly with readonly fields and a constructor, but is:\n{numbers}");
        Assert.True(body.Contains("    public Numbers Numbers = new();\n", StringComparison.Ordinal),
                    $"Body holds an immutable-structs mirror, which C# assigns whole, so its field should not be readonly, but Body is:\n{body}");
    }

    [Fact]
    public void AWritableHolderOfAReadOnlyStructGetsAReadOnlyField()
    {
        using var directory = new TemporaryDirectory();
        var description = WriteDescription(directory, _ => { });

        var body = Mirror(Generator.Generate(FixtureConfig, [description]), "Body.cs");

        Assert.True(body.Contains("    public readonly Limits Limits = new();\n", StringComparison.Ordinal),
                    $"Body holds a readonly-structs mirror, which C# cannot write whole, so its field should be readonly, but Body is:\n{body}");
    }

    [Fact]
    public void AStructInBothReadOnlyAndImmutableStructsFails()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "", edit: text => text.Replace("immutable-structs = [\"Fixture::Numbers\"]",
                                                                         "immutable-structs = [\"Fixture::Numbers\", \"Fixture::Limits\"]"));
        var description = WriteDescription(directory, _ => { });

        var exception = Assert.Throws<BindingException>(() => Generator.Generate(config, [description]));

        Assert.True(exception.Message.Contains("Fixture::Limits is in readonly-structs and immutable-structs: pick one",
                                               StringComparison.Ordinal),
                    $"A struct in both lists should fail naming both keys, but failed with\n  {exception.Message}");
    }

    [Theory]
    [InlineData("readonly-structs")]
    [InlineData("immutable-structs")]
    public void AReadOnlyOrImmutableStructThatIsNotADescribedStructFails(string key)
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "", edit: text => text.Replace(key + " = [\"Fixture::" + (key == "readonly-structs" ? "Limits" : "Numbers") + "\"]",
                                                                         key + " = [\"Fixture::Motion\"]"));
        var description = WriteDescription(directory, _ => { });

        var exception = Assert.Throws<BindingException>(() => Generator.Generate(config, [description]));

        Assert.True(exception.Message.Contains($"{key} names Fixture::Motion, which is not a described struct",
                                               StringComparison.Ordinal),
                    $"An enum in {key} should fail naming it, but failed with\n  {exception.Message}");
    }

    [Theory]
    [InlineData("private-fields = [\"Fixture::Tag::m_name\"]",
                "private-fields names Fixture::Tag::m_name, which is not a field of a described struct")]
    [InlineData("fixed-buffers = [\"Fixture::Tag::m_id\"]", "fixed-buffers names Fixture::Tag::m_id, which is not an array of numbers")]
    [InlineData("fixed-buffers = [\"Fixture::Body::springs\"]",
                "fixed-buffers names Fixture::Body::springs, which is not an array of numbers")]
    [InlineData("fixed-buffers = [\"Fixture::Tag::m_label\"]\nreadonly-structs = [\"Fixture::Limits\", \"Fixture::Tag\"]",
                "fixed-buffers names Fixture::Tag::m_label, but Fixture::Tag's mirror is read-only and a fixed buffer cannot be")]
    public void AFieldListTheBindingCannotHonourFailsNamingTheField(string lists, string diagnostic)
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "", edit: text =>
        {
            var start = text.IndexOf("private-fields = ", StringComparison.Ordinal);
            var end = text.IndexOf('\n', text.IndexOf("fixed-buffers = ", StringComparison.Ordinal)) + 1;
            text = text[..start] + lists + "\n" + text[end..];
            return lists.Contains("readonly-structs", StringComparison.Ordinal)
                       ? text.Replace("readonly-structs = [\"Fixture::Limits\"]\n", "", StringComparison.Ordinal)
                       : text;
        });
        var description = WriteDescription(directory, _ => { });

        var exception = Assert.Throws<BindingException>(() => Generator.Generate(config, [description]));

        Assert.True(exception.Message.Contains(diagnostic, StringComparison.Ordinal),
                    $"Binding should fail with\n  {diagnostic}\nbut failed with\n  {exception.Message}");
    }

    [Fact]
    public void ARegisteredNamespaceNamesTheComponentsAndEventsButNotTheSharedStructsOrMirrors()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "", "registered-namespace = \"Fixture\"\n");
        var description = WriteDescription(directory, _ => { });

        var generated = Generator.Generate(config, [description]);

        var registration = generated.Single(file => file.Key.EndsWith("FixtureRegistration.cpp", StringComparison.Ordinal)).Value;
        var body = Mirror(generated, "Body.cs");
        var touched = Mirror(generated, "Touched.cs");
        var mappings = generated.Single(file => file.Key.EndsWith("FixtureMappings.hpp", StringComparison.Ordinal)).Value;
        Assert.True(registration.Contains("Host::MakeComponent<Fixture::Body>(\"Fixture.Body\")", StringComparison.Ordinal) &&
                    registration.Contains("Host::MakeEvent<Fixture::Touched>(\"Fixture.Touched\")", StringComparison.Ordinal) &&
                    registration.Contains("Host::MakeSharedStruct<Fixture::Hit>(\"Fixture.Bindings.Hit\")", StringComparison.Ordinal),
                    $"Components and events should be registered in the registered namespace, and shared structs by their C# " +
                    $"name, but the registration is:\n{registration}");
        Assert.True(body.Contains("[NativeComponent(\"Fixture.Body\")]", StringComparison.Ordinal) &&
                    touched.Contains("[NativeEvent(\"Fixture.Touched\")]", StringComparison.Ordinal) &&
                    body.Contains("namespace Fixture.Bindings;", StringComparison.Ordinal),
                    $"The attributes should name the registered names, in mirrors of the C# namespace, but Body is:\n{body}");
        Assert.True(mappings.Contains("typeName = \"Fixture.Bindings.Body\"", StringComparison.Ordinal),
                    $"A mapping names the C# type, whatever it is registered as, but the mappings are:\n{mappings}");
    }

    [Fact]
    public void RunningTwiceRewritesNothing()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "");
        var description = WriteDescription(directory, _ => { });

        var first = Generator.Write(config, Generator.Generate(config, [description]));
        var second = Generator.Write(config, Generator.Generate(config, [description]));

        Assert.True(first.Count == 32, $"The first run should write every file, but reported:\n{string.Join('\n', first)}");
        Assert.True(second.Count == 0, $"A second run should write nothing, but reported:\n{string.Join('\n', second)}");
    }

    [Fact]
    public void AMirrorNoLongerDescribedIsDeleted()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "");
        var description = WriteDescription(directory, _ => { });
        var stale = Path.Combine(directory.Path, "Contract", "Generated", "Removed.cs");
        Directory.CreateDirectory(Path.GetDirectoryName(stale)!);
        File.WriteAllText(stale, "// A mirror of a type removed from the description.\n");

        Generator.Write(config, Generator.Generate(config, [description]));

        Assert.False(File.Exists(stale), "A generated mirror whose type is no longer described should be deleted.");
    }

    [Fact]
    public void AHandWrittenFieldBesideAGeneratedMirrorFailsNamingTheStructAndField()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "");
        var description = WriteDescription(directory, _ => { });
        var contract = Path.Combine(directory.Path, "Contract");
        Directory.CreateDirectory(contract);
        File.WriteAllText(Path.Combine(contract, "SphereShape.cs"),
                          "namespace Fixture.Bindings;\n\npublic partial struct SphereShape\n{\n    public float Extra;\n" +
                          "    public int Count { get; set; }\n    public static int Made;\n    public float Total => Extra;\n}\n");

        var exception = Assert.Throws<BindingException>(() => Generator.Generate(config, [description]));

        Assert.True(exception.Message.Contains("SphereShape.cs:5: error: Fixture.Bindings.SphereShape declares the field 'Extra' by hand",
                                               StringComparison.Ordinal) &&
                    exception.Message.Contains("declares the field 'Count' by hand", StringComparison.Ordinal),
                    "A hand-written field and auto-property in a generated mirror's partial should each fail, naming the " +
                    $"struct and member, but the failure was:\n{exception.Message}");
        Assert.False(exception.Message.Contains("'Made'", StringComparison.Ordinal) ||
                     exception.Message.Contains("'Total'", StringComparison.Ordinal),
                     $"A static field and a computed property add no layout and should pass, but:\n{exception.Message}");
        Assert.False(Directory.Exists(Path.Combine(contract, "Generated")), "A failed run should write nothing.");
    }

    [Theory]
    [InlineData("DefaultKindNotZero",
                "Fixture::Shape's default kind is m_sphere, but a tagged union's C# new() makes the kind whose tag value is 0 (Box)")]
    [InlineData("UnboundType", "Fixture::Quat is a bound type (")]
    [InlineData("FieldNamedAfterItsType",
                "Fixture::SphereShape::sphereShape: C# cannot name a field SphereShape inside SphereShape; give it another name in [names]")]
    [InlineData("ComponentFieldNamedLikeARefMember",
                "Fixture::Body::value: Value is a member of the SDK's reference to a component or resource " +
                "([csharp] component-ref-members), which would hide the field; give it another name in [names]")]
    [InlineData("OtherTarget", "the description is for another target")]
    public void WhatCannotBeBoundFailsSayingWhy(string problem, string diagnostic)
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, problem == "UnboundType"
                                               ? "\"Fixture::Vec3\" = { type = \"Vector3\" }\n\"Fixture::Handle\" = { type = \"Handle\" }\n"
                                               : "");
        var description = WriteDescription(directory, root =>
        {
            switch (problem)
            {
                case "DefaultKindNotZero":
                    Type(root, "Fixture::Shape")["defaultKind"] = "m_sphere";
                    break;
                case "FieldNamedAfterItsType":
                    Field(root, "Fixture::SphereShape", "radius")["name"] = "sphereShape";
                    break;
                case "ComponentFieldNamedLikeARefMember":
                    Field(root, "Fixture::Body", "mass")["name"] = "value";
                    break;
                case "OtherTarget":
                    root["pointerSize"] = 4;
                    break;
            }
        });

        var exception = Assert.Throws<BindingException>(() => Generator.Generate(config, [description]));

        Assert.True(exception.Message.Contains(diagnostic, StringComparison.Ordinal),
                    $"Binding should fail with\n  {diagnostic}\nbut failed with\n  {exception.Message}");
    }

    [Fact]
    public void TheRegistrationZeroesEachSingleOutputAndNothingElse()
    {
        var registration = Output(Generator.Generate(FixtureConfig, [FixtureDescription]), "FixtureRegistration.cpp");

        // The indices count the full C++ parameter list: Find's hit follows the context, the state, origin and distance.
        string[] expected =
        [
            "Host::NativeFunction::Make<&Host::ZeroingOutputs<&Fixture::Natives::Find, 4>::Call>(\"Fixture.Bindings.FixtureNative.Find\"),",
            "Host::NativeFunction::Make<&Host::ZeroingOutputs<&Fixture::Natives::Extremes, 3, 4>::Call>(\"Fixture.Bindings.FixtureNative.Extremes\"),",
            // Inputs only, an output span (hits, sized by capacity) and a pointer read and written (cursor) are not zeroed.
            "Host::NativeFunction::Make<&Fixture::Natives::Push>(\"Fixture.Bindings.FixtureNative.Push\"),",
            "Host::NativeFunction::Make<&Fixture::Natives::FindAll>(\"Fixture.Bindings.FixtureNative.FindAll\"),",
            "Host::NativeFunction::Make<&Fixture::Next>(\"Fixture.Bindings.FixtureNative.Next\", nullptr),",
        ];
        foreach (var line in expected)
        {
            Assert.True(registration.Contains(line, StringComparison.Ordinal),
                        $"The registration should make the native as\n  {line}\nbut is:\n{registration}");
        }
    }

    [Fact]
    public void ANativeAddedWithAnOutputIsDeclaredAndRegisteredThroughTheZeroingTemplate()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "");
        var description = WriteDescription(directory, _ => { });
        var before = Generator.Generate(config, [description]);
        WriteNatives(directory, root =>
        {
            var added = Native(root, "Find").DeepClone();
            added["name"] = "Nearest";
            // Without Find's mark: a second Hits.Find of the same parameters is refused.
            added.AsObject().Remove("facade");
            root["functions"]!.AsArray().Add(added);
        });

        var after = Generator.Generate(config, [description]);

        var added = Changes(before, after).Where(change => change.Contains("Nearest", StringComparison.Ordinal)).ToList();
        string[] expected =
        [
            "FixtureNative.cs: '' became '    public static partial bool Nearest(in Vector3 origin, float distance, out Hit hit);'",
            "FixtureNatives.hpp: '} // namespace Fixture::Natives' became '    bool Nearest(const Host::CallContext&, Host::State&, const Fixture::Vec3* origin, float distance, Fixture::Hit* hit);'",
            "FixtureRegistration.cpp: '' became '            Host::NativeFunction::Make<&Host::ZeroingOutputs<&Fixture::Natives::Nearest, 4>::Call>(\"Fixture.Bindings.FixtureNative.Nearest\"),'",
        ];
        foreach (var line in expected)
        {
            Assert.True(added.Any(change => change.EndsWith(line[(line.IndexOf("became", StringComparison.Ordinal))..], StringComparison.Ordinal) &&
                                            change.StartsWith(line[..line.IndexOf(':')], StringComparison.Ordinal)),
                        $"A native with an output, added to the description, should give\n  {line}\nbut the changes naming it were:\n  " +
                        string.Join("\n  ", added));
        }
    }

    [Theory]
    [InlineData("ByValue", "Fixture.natives.json: Find::origin: cannot map the C++ type 'Fixture::Hit' to C#: a struct " +
                           "crosses by value only as a wrapper (one field of a number, bool, char or enum, or a bound type " +
                           "whose [bound-types] entry names its wrapper kind): take a const pointer")]
    [InlineData("UndescribedByValue", "Fixture.natives.json: Find::origin: cannot map the C++ type 'Fixture::Unknown' to " +
                                      "C#: no description describes Fixture::Unknown, and [natives] types does not name it")]
    [InlineData("TextResult", "Fixture.natives.json: Sum (result): cannot map the C++ type 'std::string_view' to C#: a " +
                              "native returns a number, a bool, an enum, a wrapper, nothing or a void*")]
    [InlineData("Undescribed", "Fixture.natives.json: Find::origin: cannot map the C++ type 'const Fixture::Unknown*' to " +
                               "C#: no description describes Fixture::Unknown, and [natives] types does not name it")]
    [InlineData("NeitherOutNorSpan", "Fixture.natives.json: Find::hit: cannot map the C++ type 'Fixture::Hit*' to C#: a " +
                                     "pointer to non-const data is an output (its doc says [out]), read and " +
                                     "written (its doc says [in,out]) or a span (its std::int32_t count follows it)")]
    [InlineData("Result", "Fixture.natives.json: Sum (result): cannot map the C++ type 'const Fixture::Vec3*' to C#: a " +
                          "native returns a number, a bool, an enum, a wrapper, nothing or a void*")]
    [InlineData("ConstCharSpan", "Fixture.natives.json: FindAll::hits: cannot map the C++ type 'const char16_t*' to C#: a const " +
                                 "char16_t* with a count would be declared ReadOnlySpan<char>, which is text")]
    public void ANativeParameterTheBindingCannotMapFailsNamingTheFunctionAndParameter(string problem, string diagnostic)
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "");
        var description = WriteDescription(directory, _ => { });
        WriteNatives(directory, root =>
        {
            switch (problem)
            {
                case "ByValue":
                    Parameter(root, "Find", "origin").ReplaceWith(JsonNode.Parse(
                        """{ "name": "origin", "type": "Fixture::Hit", "kind": "struct" }"""));
                    break;
                case "UndescribedByValue":
                    Parameter(root, "Find", "origin").ReplaceWith(JsonNode.Parse(
                        """{ "name": "origin", "type": "Fixture::Unknown", "kind": "enum" }"""));
                    break;
                case "TextResult":
                    Native(root, "Sum")["returns"] = JsonNode.Parse("""{ "type": "std::string_view", "kind": "string" }""");
                    break;
                case "ConstCharSpan":
                    Parameter(root, "FindAll", "hits").ReplaceWith(JsonNode.Parse(
                        """{ "name": "hits", "type": "const char16_t*", "kind": "pointer", "pointee": "char16_t", "pointeeKind": "char16", "const": true }"""));
                    break;
                case "Undescribed":
                    Parameter(root, "Find", "origin")["type"] = "const Fixture::Unknown*";
                    Parameter(root, "Find", "origin")["pointee"] = "Fixture::Unknown";
                    break;
                case "NeitherOutNorSpan":
                    Parameter(root, "Find", "hit").AsObject().Remove("output");
                    break;
                case "Result":
                    Native(root, "Sum")["returns"] = JsonNode.Parse(
                        """{ "type": "const Fixture::Vec3*", "kind": "pointer", "pointee": "Fixture::Vec3", "pointeeKind": "struct", "const": true }""");
                    break;
            }
        });

        var exception = Assert.Throws<BindingException>(() => Generator.Generate(config, [description]));

        Assert.True(exception.Message.Contains(diagnostic, StringComparison.Ordinal),
                    $"Binding should fail with\n  {diagnostic}\nbut failed with\n  {exception.Message}");
    }

    [Fact]
    public void AFacadeMarkGeneratesAPublicPassThroughThatTakesByValueWhatTheDeclarationTakesIn()
    {
        var generated = Generator.Generate(FixtureConfig, [FixtureDescription]);

        var bodies = Output(generated, "Bodies.cs");
        var hits = Output(generated, "Hits.cs");
        foreach (var (part, line) in new[]
                 {
                     (bodies, "public static partial class Bodies"),
                     (bodies, "public static bool Push(Entity body, Vector3 force) => FixtureNative.Push(in body, in force);"),
                     (hits, "public static bool Find(Vector3 origin, float distance, out Hit hit) =>"),
                     (hits, "    FixtureNative.Find(in origin, distance, out hit);"),
                     (hits, "public static int Find(Vector3 origin, Span<Hit> hits) => FixtureNative.FindAll(in origin, hits);"),
                     (hits, "/// <param name=\"hit\">Where it hit; the default when it did not.</param>"),
                     (hits, "using System;"),
                 })
        {
            Assert.True(part.Contains(line, StringComparison.Ordinal), $"A facade part should hold\n  {line}\nbut is:\n{part}");
        }

        Assert.True(!bodies.Contains("using System;", StringComparison.Ordinal),
                    "A facade part whose methods take no span should not declare System:\n" + bodies);
        Assert.True(!bodies.Contains("///", StringComparison.Ordinal) || !bodies.Contains("<summary>The generated part", StringComparison.Ordinal),
                    "The class summary is the hand-written part's: the generated part carries a // comment.\n" + bodies);
    }

    [Fact]
    public void AFacadeMarkNamingAMirrorPutsItsMethodOnTheMirrorOnThisWhenItsFirstParameterIsTheMirror()
    {
        var generated = Generator.Generate(FixtureConfig, [FixtureDescription]);

        var body = Mirror(generated, "Body.cs");
        foreach (var line in new[]
                 {
                     "// Its methods are the natives of FixtureNative marked @facade Body.<Method> (Fixture.natives.json): change their C++ definitions.",
                     "    /// <param name=\"mass\">Kilograms.</param>\n    public bool Outweighs(float mass) => FixtureNative.Outweighs(in this, mass);",
                     "    /// <param name=\"body\">The body; the default when none was made.</param>\n    /// <returns>Whether one was made.</returns>\n" +
                     "    public static bool TryMake(out Body body, float mass) => FixtureNative.Make(out body, mass);",
                 })
        {
            Assert.True(body.Contains(line, StringComparison.Ordinal), $"The mirror should hold\n  {line}\nbut is:\n{body}");
        }

        Assert.True(!body.Contains("<param name=\"body\">The body, which", StringComparison.Ordinal),
                    "The parameter bound to this should get no <param>:\n" + body);
        Assert.True(generated.Keys.All(path => Path.GetFileName(path) != "Body.cs" || path.Contains("Generated", StringComparison.Ordinal)) &&
                    generated.Keys.Count(path => Path.GetFileName(path) == "Body.cs") == 1,
                    "A mark naming a mirror should give no facade part of its own.");
    }

    [Fact]
    public void AFacadeMarkNamingAMirrorIsStaticWhenItsFirstParameterIsNotTheMirror()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "");
        var description = WriteDescription(directory, _ => { });
        // Push takes an Entity first, not a Body: a static method of Body, as it would be of the Bodies class.
        WriteNatives(directory, root => Native(root, "Push")["facade"] = "Body.Push");

        var generated = Generator.Generate(config, [description]);

        var body = Mirror(generated, "Body.cs");
        Assert.True(body.Contains("    public static bool Push(Entity body, Vector3 force) => FixtureNative.Push(in body, in force);", StringComparison.Ordinal),
                    "A mark naming a mirror on a native whose first parameter is not the mirror should give a static method, but the mirror is:\n" + body);
        Assert.DoesNotContain(generated.Keys, path => Path.GetFileName(path) == "Bodies.cs");
    }

    [Fact]
    public void AFacadeClassNoMarkNamesAnyMoreIsDeleted()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "");
        var description = WriteDescription(directory, _ => { });
        Generator.Write(config, Generator.Generate(config, [description]));
        var bodies = Path.Combine(directory.Path, "Contract", "Generated", "Bodies.cs");
        Assert.True(File.Exists(bodies), "The fixture's Bodies facade should be written.");

        WriteNatives(directory, root => Native(root, "Push").AsObject().Remove("facade"));
        var report = Generator.Write(config, Generator.Generate(config, [description]));

        Assert.False(File.Exists(bodies), "A facade class no mark names should be deleted.");
        Assert.Contains(report, line => line == $"{bodies} deleted");
    }

    [Theory]
    [InlineData("Internal", "Fixture.natives.json: Find: @facade Hits.Find cannot be public: it takes Tag")]
    [InlineData("Pointer", "Fixture.natives.json: Next: @facade Records.Next cannot be public: it takes void* body")]
    [InlineData("PointerResult", "Fixture.natives.json: Next: @facade Records.Next cannot be public: it returns void*")]
    [InlineData("Doubled", "Fixture.natives.json: Push and Shove: both are @facade Bodies.Push(Entity, Vector3)")]
    [InlineData("DoubledOnThis", "Fixture.natives.json: Outweighs and Weigh: both are @facade Body.Outweighs(float)")]
    [InlineData("Enum", "Fixture.natives.json: Push: @facade Motion is the name of the enum Fixture::Motion")]
    [InlineData("TaggedUnion", "Fixture.natives.json: Push: @facade Shape is the name of the tagged union Fixture::Shape")]
    [InlineData("Field", "Fixture.natives.json: Push: @facade Body.Mass is the name of a field of the mirror of Fixture::Body")]
    [InlineData("UsedMirror", "Fixture.natives.json: Push: @facade Spring is the name of the mirror of Fixture::Spring in the binding it uses")]
    [InlineData("BoundType", "Fixture.natives.json: Push: @facade Vector3 is the name of the C# type of the bound type Fixture::Vec3")]
    [InlineData("NativesClass", "Fixture.natives.json: Push: @facade FixtureNative is the name of the [natives] class")]
    [InlineData("Malformed", "Fixture.natives.json: Push: @facade 'Bodies' names a public method as Class.Method")]
    [InlineData("ReturnsNotOut", "Fixture.natives.json: Nearest: @facade Hits.Nearest returns 'origin', which is not an out of its declaration")]
    [InlineData("ReturnsBesideAnother", "Fixture.natives.json: Extremes: @facade Hits.Extremes returns one output, but the declaration has 2 outs")]
    [InlineData("ReturnsLosesResult", "Fixture.natives.json: Nearest: @facade Hits.Nearest returns an output, but the declaration's result is int, which the method would lose")]
    public void AFacadeMarkTheBindingCannotHonourFailsNamingTheNativeAndTheMark(string problem, string diagnostic)
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "");
        var description = WriteDescription(directory, _ => { });
        WriteNatives(directory, root =>
        {
            switch (problem)
            {
                case "Internal":
                    Parameter(root, "Find", "origin")["type"] = "const Fixture::Tag*";
                    Parameter(root, "Find", "origin")["pointee"] = "Fixture::Tag";
                    break;
                case "Pointer":
                    Native(root, "Next")["facade"] = "Records.Next";
                    Native(root, "Next")["returns"] = JsonNode.Parse("""{ "type": "bool", "kind": "bool" }""");
                    Native(root, "Next")["parameters"]!.AsArray().RemoveAt(0);
                    break;
                case "PointerResult":
                    Native(root, "Next")["facade"] = "Records.Next";
                    Native(root, "Next")["parameters"] = new JsonArray();
                    break;
                case "Doubled":
                    var shove = Native(root, "Push").DeepClone();
                    shove["name"] = "Shove";
                    root["functions"]!.AsArray().Add(shove);
                    break;
                case "DoubledOnThis":
                    // A static Body.Outweighs(float) beside the instance one: C# would refuse them too.
                    var weigh = Native(root, "Outweighs").DeepClone();
                    weigh["name"] = "Weigh";
                    weigh["parameters"]!.AsArray().RemoveAt(0);
                    root["functions"]!.AsArray().Add(weigh);
                    break;
                case "Enum":
                    Native(root, "Push")["facade"] = "Motion.Push";
                    break;
                case "TaggedUnion":
                    Native(root, "Push")["facade"] = "Shape.Push";
                    break;
                case "Field":
                    Native(root, "Push")["facade"] = "Body.Mass";
                    break;
                case "UsedMirror":
                    Native(root, "Push")["facade"] = "Spring.Push";
                    break;
                case "BoundType":
                    Native(root, "Push")["facade"] = "Vector3.Push";
                    break;
                case "NativesClass":
                    Native(root, "Push")["facade"] = "FixtureNative.Push";
                    break;
                case "Malformed":
                    Native(root, "Push")["facade"] = "Bodies";
                    break;
                case "ReturnsNotOut":
                    Native(root, "Nearest")["facadeReturns"] = "origin";
                    break;
                case "ReturnsBesideAnother":
                    Native(root, "Extremes")["facade"] = "Hits.Extremes";
                    Native(root, "Extremes")["facadeReturns"] = "nearest";
                    Native(root, "Extremes")["returns"] = JsonNode.Parse("""{ "type": "bool", "kind": "bool" }""");
                    break;
                case "ReturnsLosesResult":
                    Native(root, "Nearest")["returns"] = JsonNode.Parse("""{ "type": "std::int32_t", "kind": "i32" }""");
                    break;
            }
        });

        var exception = Assert.Throws<BindingException>(() => Generator.Generate(config, [description]));

        Assert.True(exception.Message.Contains(diagnostic, StringComparison.Ordinal),
                    $"Binding should fail with\n  {diagnostic}\nbut failed with\n  {exception.Message}");
    }

    [Fact]
    public void AFacadeMarkThatReturnsAnOutputGeneratesAMethodGivingItBackAsItsValue()
    {
        var generated = Generator.Generate(FixtureConfig, [FixtureDescription]);

        var hits = Output(generated, "Hits.cs");
        var natives = Output(generated, "FixtureNative.cs");
        foreach (var (part, line) in new[]
                 {
                     // The method returns the output's type, takes the rest, declares the output in its call, drops the
                     // bool and returns the output as the call left it: no conditional, no C#-side "none".
                     (hits, "public static Hit Nearest(Vector3 origin)"),
                     (hits, "    _ = FixtureNative.Nearest(in origin, out Hit hit);"),
                     (hits, "    return hit;"),
                     (hits, "/// <returns>Where it hit; the C++ default when the call did nothing.</returns>"),
                     // The plain mark beside it keeps the declaration's shape, bool and out.
                     (hits, "public static bool Find(Vector3 origin, float distance, out Hit hit) =>"),
                     // The declaration itself is unchanged by the mark.
                     (natives, "public static partial bool Nearest(in Vector3 origin, out Hit hit);"),
                 })
        {
            Assert.True(part.Contains(line, StringComparison.Ordinal), $"The output should hold\n  {line}\nbut is:\n{part}");
        }

        Assert.False(hits.Contains("<param name=\"hit\">Where it hit.</param>", StringComparison.Ordinal),
                     "The returned output is documented as the method's result, not as a parameter:\n" + hits);
    }

    [Fact]
    public void TheMirrorsAndDefaultsClassCompileAgainstStubsOfTheSdk()
    {
        // The natives' class has no bodies until the SDK's generator writes them, and the facade parts call it: the SDK
        // check compiles them. Body's methods call it too, so NativeStubs.cs stands in for the natives they call.
        // The data assets' classes and codecs need the SDK's tree and codecs, which only the SDK check has.
        var sources = Directory.EnumerateFiles(Path.Combine(FixtureDirectory, "Contract"), "*.cs", SearchOption.AllDirectories)
                          .Where(path => Path.GetFileName(path) is not ("FixtureNative.cs" or "Bodies.cs" or "Hits.cs" or
                                                                       "WeaponData.cs" or "Sword.cs" or "NativeDataAssets.cs"))
                          .Concat(Directory.EnumerateFiles(Path.Combine(FixtureDirectory, "Uses", "Contract"), "*.cs", SearchOption.AllDirectories))
                          .Concat(Directory.EnumerateFiles(Path.Combine(FixtureDirectory, "Tests", "Generated"), "*.cs"))
                          .Append(Path.Combine(TestsDirectory(), "Checks", "Stubs.cs"))
                          .Append(Path.Combine(TestsDirectory(), "Checks", "NativeStubs.cs"))
                          .Select(path => CSharpSyntaxTree.ParseText(File.ReadAllText(path), Latest, path, cancellationToken: Cancel))
                          .Append(CSharpSyntaxTree.ParseText("global using System;", Latest, cancellationToken: Cancel));
        var references = ((string)AppContext.GetData("TRUSTED_PLATFORM_ASSEMBLIES")!)
                             .Split(Path.PathSeparator)
                             .Select(path => MetadataReference.CreateFromFile(path));
        var compilation = CSharpCompilation.Create(
            "Iris.Bindings.StubCheck", sources, references,
            new CSharpCompilationOptions(OutputKind.DynamicallyLinkedLibrary, nullableContextOptions: NullableContextOptions.Enable,
                                         allowUnsafe: true));

        using var assembly = new MemoryStream();
        var result = compilation.Emit(assembly, cancellationToken: Cancel);

        var problems = result.Diagnostics.Where(diagnostic => diagnostic.Severity >= DiagnosticSeverity.Warning).ToList();
        Assert.True(result.Success && problems.Count == 0,
                    "The generated C# should compile against the stubs with no warning:\n" + string.Join('\n', problems));
    }

    [Fact]
    public async Task TheMirrorsBuildAgainstTheScriptingSdkWithNoDiagnostic()
    {
        var project = Path.Combine(TestsDirectory(), "Checks", "Sdk", "Iris.Bindings.SdkCheck.csproj");
        var sdk = Path.GetFullPath(Path.Combine(TestsDirectory(), "../../../../FenrirScripting/Managed/Fenrir.Scripting.InRepo.props"));
        if (!File.Exists(sdk))
        {
            Assert.Skip($"The Fenrir scripting SDK is not beside Iris ({sdk}), so only the stubs are compiled against.");
        }

        // No node reuse: a reused MSBuild node outlives the build holding its redirected output open, and the reads below
        // would wait for it.
        var start = new ProcessStartInfo("dotnet", ["build", project, "--nologo", "-v:q", "-warnaserror", "--no-incremental",
                                                    "-nodeReuse:false"])
        {
            RedirectStandardOutput = true,
            RedirectStandardError = true,
        };
        using var build = Process.Start(start)!;
        var output = build.StandardOutput.ReadToEndAsync(Cancel);
        var errors = build.StandardError.ReadToEndAsync(Cancel);
        await build.WaitForExitAsync(Cancel);

        Assert.True(build.ExitCode == 0,
                    "The generated mirrors should build against the scripting SDK, its tagged-union, component and event " +
                    $"generators included, with no diagnostic:\n{await output}\n{await errors}");
    }

    [Fact]
    public void AResourceIsMirroredRegisteredAndTestedInEachScopeAndReadOnly()
    {
        var generated = Generator.Generate(FixtureConfig, [FixtureDescription]);

        var weather = Mirror(generated, "Weather.cs");
        var clock = Mirror(generated, "Clock.cs");
        var sky = Mirror(generated, "Sky.cs");
        Assert.True(weather.Contains("[NativeResource(\"Fixture.Bindings.Weather\")]\npublic partial struct Weather : IResource\n", StringComparison.Ordinal) &&
                    clock.Contains("[NativeResource(\"Fixture.Bindings.Clock\")]\npublic readonly partial struct Clock : IReadOnlyResource\n", StringComparison.Ordinal) &&
                    sky.Contains("[NativeResource(\"Fixture.Bindings.Sky\")]\n[TaggedUnion]\n", StringComparison.Ordinal) &&
                    sky.Contains("public partial struct Sky : IResource\n", StringComparison.Ordinal),
                    "A scene resource, a read-only app resource and a tagged-union app resource should each carry the " +
                    $"resource attribute and their interface, but are:\n{weather}\n{clock}\n{sky}");
        var registration = Output(generated, "FixtureRegistration.cpp");
        Assert.True(registration.Contains("Host::MakeSceneResource<Fixture::Weather>(\"Fixture.Bindings.Weather\")", StringComparison.Ordinal) &&
                    registration.Contains("Host::MakeReadOnlyAppResource<Fixture::Clock>(\"Fixture.Bindings.Clock\")", StringComparison.Ordinal) &&
                    registration.Contains("Host::MakeAppResource<Fixture::Sky>(\"Fixture.Bindings.Sky\")", StringComparison.Ordinal),
                    $"Each resource should be in extension.resources, made by its scope's factory, but the registration is:\n{registration}");
        var defaults = Output(generated, "FixtureDefaultsTests.cpp");
        Assert.True(new[] { "Weather", "Clock", "Sky" }.All(name => defaults.Contains($"CheckDefaults<Fixture::{name}>", StringComparison.Ordinal)),
                    $"The defaults test should have a case per resource, but is:\n{defaults}");
    }

    [Fact]
    public void TheDefaultsTestComparesThroughIrisFieldDifferencesAndNamesNothingInIrisDetail()
    {
        var generated = Generator.Generate(FixtureConfig, [FixtureDescription]);

        var defaults = Output(generated, "FixtureDefaultsTests.cpp");
        Assert.True(defaults.Contains("Iris::FieldDifferences(native, managed, taggedUnions)", StringComparison.Ordinal) &&
                    !defaults.Contains("Iris::Detail", StringComparison.Ordinal),
                    $"The comparison is Iris's, so the defaults test should call Iris::FieldDifferences and name nothing in Iris::Detail, but is:\n{defaults}");
    }

    [Fact]
    public void AnInternalStructIsMirroredInternalWithNoDefaultsCase()
    {
        var generated = Generator.Generate(FixtureConfig, [FixtureDescription]);

        var tag = Mirror(generated, "Tag.cs");
        var defaults = Output(generated, "FixtureDefaults.cs");
        Assert.True(tag.Contains("internal unsafe partial struct Tag\n", StringComparison.Ordinal),
                    $"Tag is in internal-structs, so its mirror should be internal, but is:\n{tag}");
        Assert.False(defaults.Contains(" Tag()", StringComparison.Ordinal),
                     $"A public test method cannot return an internal mirror, so Tag should have no defaults case:\n{defaults}");
    }

    [Fact]
    public void AByHandTypeIsMirroredMappedAndTestedButNotInTheGeneratedRegistration()
    {
        var generated = Generator.Generate(FixtureConfig, [FixtureDescription]);

        Assert.True(Mirror(generated, "BodyId.cs").Contains("public partial struct BodyId", StringComparison.Ordinal) &&
                    Output(generated, "FixtureMappings.hpp").Contains("struct Iris::StructMapping<Fixture::BodyId>", StringComparison.Ordinal) &&
                    Output(generated, "FixtureDefaultsTests.cpp").Contains("CheckDefaults<Fixture::BodyId>", StringComparison.Ordinal),
                    "BodyId is in by-hand, so it should still get its mirror, mapping and defaults case.");
        var registration = Output(generated, "FixtureRegistration.cpp");
        Assert.False(registration.Contains("<Fixture::BodyId>", StringComparison.Ordinal),
                     $"BodyId is in by-hand, so the generated registration should not make it, but is:\n{registration}");
    }

    [Fact]
    public void ATypeABindingItUsesMirrorsIsNamedThereAndNotGeneratedHere()
    {
        var generated = Generator.Generate(FixtureConfig, [FixtureDescription]);

        Assert.False(generated.Keys.Any(path => Path.GetFileName(path) == "Spring.cs"),
                     "Spring is the used Common binding's, so this one should give it no mirror.");
        var body = Mirror(generated, "Body.cs");
        Assert.True(body.Contains("using Fixture.Common;\n", StringComparison.Ordinal) &&
                    body.Contains("    public Spring Tuned = new() { Stiffness = 4 };\n", StringComparison.Ordinal),
                    $"Body should name the Common binding's Spring, members by its names, but is:\n{body}");
        var mappings = Output(generated, "FixtureMappings.hpp");
        Assert.True(mappings.Contains("#include \"../../Uses/Native/Generated/CommonMappings.hpp\"\n", StringComparison.Ordinal) &&
                    !mappings.Contains("StructMapping<Fixture::Spring>", StringComparison.Ordinal),
                    $"The mappings should include the Common binding's and map Spring no more, but are:\n{mappings}");
        Assert.False(generated.Values.Any(text => text.Contains("Fixture.Bindings.Spring", StringComparison.Ordinal)),
                     "No output should name a Spring of this binding's namespace.");
    }

    [Fact]
    public void ANativeTakesATypeTheBindingItUsesDescribesAndThisOneDoesNot()
    {
        // Angles and Damper are the Common binding's alone: its bound type and its mirror.
        var description = File.ReadAllText(FixtureDescription);
        Assert.False(description.Contains("Fixture::Angles", StringComparison.Ordinal) || description.Contains("Fixture::Damper", StringComparison.Ordinal),
                     "The fixture's own description should not describe the Common binding's Angles or Damper.");

        var generated = Generator.Generate(FixtureConfig, [FixtureDescription]);

        var natives = Mirror(generated, "FixtureNative.cs");
        Assert.True(natives.Contains("using Fixture.Common;\n", StringComparison.Ordinal) &&
                    natives.Contains("    public static partial void Damp(in Entity body, in Damper damper, in Angles angles);\n", StringComparison.Ordinal),
                    $"Damp should take the Common binding's Damper and Angles by their C# names, with its using, but the class is:\n{natives}");
        var header = Output(generated, "FixtureNatives.hpp");
        Assert.True(header.Contains("    void Damp(const Host::CallContext&, const Fixture::EntityId* body, const Fixture::Damper* damper, " +
                                    "const Fixture::Angles* angles);\n", StringComparison.Ordinal),
                    $"The natives header should declare Damp over the C++ types, but is:\n{header}");
        Assert.False(generated.Keys.Any(path => Path.GetFileName(path) is "Angles.cs" or "Damper.cs"),
                     "Angles and Damper are the Common binding's, so this one should give them no mirror.");
        var mappings = Output(generated, "FixtureMappings.hpp");
        Assert.False(mappings.Contains("Fixture::Angles", StringComparison.Ordinal) || mappings.Contains("Fixture::Damper", StringComparison.Ordinal),
                     $"The mappings should map neither Angles nor Damper, which the Common binding's do, but are:\n{mappings}");
    }

    [Fact]
    public void AFieldHoldsATypeTheBindingItUsesDescribesAndThisOneDoesNot()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "");
        // Hit holds a Damper, which only the Common binding describes: a field holding a nested struct with its own
        // defaults, as a description records one, without that struct described beside it.
        var description = WriteDescription(directory, root => Type(root, "Fixture::Hit")["fields"]!.AsArray().Add(new JsonObject
        {
            ["name"] = "damper", ["offset"] = 32, ["kind"] = "struct", ["type"] = "Fixture::Damper", ["default"] = new JsonObject(),
        }));

        var generated = Generator.Generate(config, [description]);

        var hit = Mirror(generated, "Hit.cs");
        Assert.True(hit.Contains("using Fixture.Common;\n", StringComparison.Ordinal) &&
                    hit.Contains("    public Damper Damper = new();\n", StringComparison.Ordinal),
                    $"Hit should hold the Common binding's Damper, with its using, but is:\n{hit}");
        Assert.False(generated.Keys.Any(path => Path.GetFileName(path) == "Damper.cs"),
                     "Damper is the Common binding's, so this one should give it no mirror.");
    }

    [Fact]
    public void NativesTakeTextEnumsAndWrappersByValue()
    {
        var natives = Mirror(Generator.Generate(FixtureConfig, [FixtureDescription]), "FixtureNative.cs");

        string[] expected =
        [
            "using System;\n",
            "    public static partial void Show(ReadOnlySpan<char> text, uint glyph);\n",
            "    public static partial BodyId Advance(BodyId body, Motion motion);\n",
            "    public static partial Motion MotionOf(BodyId body);\n",
            "    public static partial Ticket Renew(Ticket ticket);\n",
            "    public static partial void Turn(in Quaternion rotation, int turns);\n",
        ];
        foreach (var line in expected)
        {
            Assert.True(natives.Contains(line, StringComparison.Ordinal),
                        $"The natives' class should declare\n  {line}but is:\n{natives}");
        }
    }

    [Theory]
    [InlineData("UsedAndExcluded", "Fixture::Spring is mirrored by the binding it uses, ", "but exclude names it too")]
    [InlineData("UsedAndBound", "Fixture::Spring is mirrored by the binding it uses, ", "but [bound-types] names it too")]
    [InlineData("UsedOnlyThereAndBound", "Fixture::Damper is mirrored by the binding it uses, ", "but [bound-types] names it too")]
    [InlineData("UsedAndSelected", "Fixture::Spring is mirrored by the binding it uses, ",
                "but Fixture.api.json selects it as a component and Common.api.json as a shared struct: select it as one")]
    [InlineData("UsedWithAnotherLayout", "Fixture::Spring is mirrored by the binding it uses, ", "which describes it with another layout")]
    [InlineData("UsedTwice", "Fixture::Spring is mirrored by the binding it uses, ", "use the type from one of them")]
    [InlineData("UsesMissing", "uses ", "Missing.binding.toml, which does not exist")]
    [InlineData("UsesWithoutDescriptions", "uses ", "which names no descriptions: list the descriptions it binds in its 'descriptions'")]
    [InlineData("UsesItself", "Other.binding.toml: uses itself, through ", "")]
    [InlineData("DescriptionsDisagree", "'descriptions' names ", "name the same descriptions")]
    [InlineData("NoComponentAttribute", "Fixture::Body is a component, but [csharp] has no component-attribute", "")]
    [InlineData("NoReadOnlyComponentInterface",
                "Fixture::Collider is a read-only component, but [csharp] has no read-only-component-interface", "")]
    [InlineData("NoEventInterface", "Fixture::Touched is an event, but [csharp] has no event-interface", "")]
    [InlineData("NoTaggedUnionAttribute", "Fixture::Shape is a tagged union, but [csharp] has no tagged-union-attribute", "")]
    [InlineData("NoMakeEvent", "Fixture::Touched is an event, but [registration] has no make-event", "")]
    [InlineData("NoMakeReadOnlyComponent",
                "Fixture::Collider is a read-only component, but [registration] has no make-read-only-component", "")]
    [InlineData("NoResourceAttribute", "resource, but [csharp] has no resource-attribute", "")]
    [InlineData("NoReadOnlyResourceInterface",
                "Fixture::Clock is a read-only app resource, but [csharp] has no read-only-resource-interface", "")]
    [InlineData("NoResourceFactory", "Fixture::Weather is a scene resource, but [registration] has no make-scene-resource", "")]
    [InlineData("ReadOnlyNotRegistrable", "[registration] read-only names Fixture::Hit, which is not a described component or resource", "")]
    [InlineData("ByHandNotRegistrable",
                "[registration] by-hand names Fixture::Numbers, which is not a described component, event, resource or " +
                "shared struct this binding mirrors", "")]
    [InlineData("InternalHeld", "internal-structs names Fixture::Limits, but the public Fixture::Body holds one: list it too", "")]
    [InlineData("InternalNotStruct", "internal-structs names Fixture::Motion, which is not a described struct this binding mirrors", "")]
    [InlineData("WrapperNotNumber", "[bound-types] Fixture::Ticket's wrapper is 'struct', which is not a number kind", "")]
    [InlineData("NoZeroOutputs", "'zero-outputs' is missing or is not a string", "")]
    [InlineData("RestatedScalar", "[natives] 'make' is already the default from ", "; delete it")]
    [InlineData("RestatedListEntry", "[natives] includes lists \"Host/Extension.hpp\", which is already the default from ", "; delete it")]
    [InlineData("RestatedTestsComponent", "[tests] 'component' is already the default from ", "; delete it")]
    [InlineData("DefaultsStatesNamespace", "'namespace' is not a section a defaults file may state", "")]
    [InlineData("DefaultsStatesDefaults", "'defaults' is not a section a defaults file may state", "")]
    [InlineData("DefaultsStatesNames", "'names' is not a section a defaults file may state", "")]
    [InlineData("DefaultsStatesSource", "'source' in [registration] is not a key a defaults file may state (a binding's own)", "")]
    [InlineData("DefaultsMissing", "Missing.binding-defaults.toml, which does not exist", "")]
    [InlineData("DefaultsMisnamed", "a defaults file is named <Name>.binding-defaults.toml", "")]
    [InlineData("RestatedDefaultBoundType", "[bound-types] \"Fixture::Ticket\" is already the default from ", "; delete it")]
    [InlineData("RestatedInheritedBoundType", "[bound-types] \"Fixture::Vec3\" is already inherited from ", "; delete it")]
    [InlineData("InheritedBoundTypesDisagree", "give \"Fixture::Vec3\" different [bound-types] entries", "")]
    [InlineData("NativesTestKeys", "[tests] natives-cpp, natives-class: the natives test is no longer generated, since the " +
                                   "registration zeroes each native's outputs ([natives] zero-outputs)", "remove the keys")]
    public void WhatTheConfigurationCannotHonourFailsSayingWhy(string problem, string diagnostic, string rest)
    {
        using var directory = new TemporaryDirectory();
        // A copy of the used binding's configuration, edited, in the directory.
        string Other(Func<string, string> edit)
        {
            var path = Path.Combine(directory.Path, "Other.binding.toml");
            var text = System.IO.File.ReadAllText(UsesConfig)
                           .Replace("\"Common.api.json\"", $"\"{Path.Combine(FixtureDirectory, "Uses", "Common.api.json").Replace('\\', '/')}\"",
                                    StringComparison.Ordinal);
            System.IO.File.WriteAllText(path, edit(text));
            return path.Replace('\\', '/');
        }

        string Uses(string text, string used) => text.Replace("uses = [", $"uses = [\"{used}\", ", StringComparison.Ordinal);

        // A copy of the defaults file, edited, in the directory, and the configuration pointed at it.
        string Defaults(Func<string, string> edit)
        {
            var path = Path.Combine(directory.Path, "Host.binding-defaults.toml");
            System.IO.File.WriteAllText(path, edit(System.IO.File.ReadAllText(DefaultsFile)));
            return path.Replace('\\', '/');
        }

        string Misnamed()
        {
            var path = Path.Combine(directory.Path, "Host.toml");
            System.IO.File.Copy(DefaultsFile, path, overwrite: true);
            return path.Replace('\\', '/');
        }

        string WithDefaults(string text, string file) =>
            text.Replace($"\"{DefaultsFile.Replace('\\', '/')}\"", $"\"{file}\"", StringComparison.Ordinal);

        // The configuration with one line of its defaults file gone.
        string Without(string text, string line) => WithDefaults(text, Defaults(defaults => defaults.Replace(line, "", StringComparison.Ordinal)));

        Func<string, string> edit = problem switch
        {
            "UsedAndExcluded" => text => text.Replace("[csharp]", "exclude = [\"Fixture::Spring\"]\n\n[csharp]", StringComparison.Ordinal),
            "UsedAndBound" => text => text.Replace("[bound-types]\n", "[bound-types]\n\"Fixture::Spring\" = { type = \"Spring\" }\n", StringComparison.Ordinal),
            "UsedOnlyThereAndBound" => text => text.Replace("[bound-types]\n", "[bound-types]\n\"Fixture::Damper\" = { type = \"Damper\" }\n", StringComparison.Ordinal),
            "UsedTwice" => text => Uses(text, Other(other => other.Replace("Fixture.Common", "Fixture.Other", StringComparison.Ordinal))),
            "UsesMissing" => text => Uses(text, "Missing.binding.toml"),
            "UsesWithoutDescriptions" => text => Uses(text, Other(other => other.Replace("descriptions = [", "# [", StringComparison.Ordinal))),
            "UsesItself" => text => Uses(text, Other(other => "uses = [\"Other.binding.toml\"]\n" + other)),
            "DescriptionsDisagree" => text => text.Replace("[csharp]", "descriptions = [\"Elsewhere.api.json\"]\n\n[csharp]", StringComparison.Ordinal),
            "NoComponentAttribute" => text => Without(text, "component-attribute = \"NativeComponent\"\n"),
            "NoReadOnlyComponentInterface" => text => Without(text, "read-only-component-interface = \"IReadOnlyComponent\"\n"),
            "NoEventInterface" => text => Without(text, "event-interface = \"IEvent\"\n"),
            "NoTaggedUnionAttribute" => text => Without(text, "tagged-union-attribute = \"TaggedUnion\"\n"),
            "NoMakeEvent" => text => Without(text, "make-event = \"Host::MakeEvent\"\n"),
            "NoMakeReadOnlyComponent" => text => Without(text, "make-read-only-component = \"Host::MakeReadOnlyComponent\"\n"),
            "NoResourceAttribute" => text => Without(text, "resource-attribute = \"NativeResource\"\n"),
            "NoReadOnlyResourceInterface" => text => Without(text, "read-only-resource-interface = \"IReadOnlyResource\"\n"),
            "NoResourceFactory" => text => Without(text, "make-scene-resource = \"Host::MakeSceneResource\"\n"),
            "ReadOnlyNotRegistrable" => text => text.Replace("read-only = [\"Fixture::Collider\"", "read-only = [\"Fixture::Hit\"", StringComparison.Ordinal),
            "ByHandNotRegistrable" => text => text.Replace("by-hand = [\"Fixture::BodyId\"]", "by-hand = [\"Fixture::Numbers\"]", StringComparison.Ordinal),
            "InternalHeld" => text => text.Replace("internal-structs = [\"Fixture::Tag\"]", "internal-structs = [\"Fixture::Tag\", \"Fixture::Limits\"]", StringComparison.Ordinal),
            "InternalNotStruct" => text => text.Replace("internal-structs = [\"Fixture::Tag\"]", "internal-structs = [\"Fixture::Motion\"]", StringComparison.Ordinal),
            "WrapperNotNumber" => text => WithDefaults(text, Defaults(defaults => defaults.Replace("wrapper = \"u32\"", "wrapper = \"struct\"", StringComparison.Ordinal))),
            "NoZeroOutputs" => text => Without(text, "zero-outputs = \"Host::ZeroingOutputs\"\n"),
            "RestatedScalar" => text => text.Replace("class = \"FixtureNative\"\n", "class = \"FixtureNative\"\nmake = \"Host::NativeFunction::Make\"\n", StringComparison.Ordinal),
            "RestatedListEntry" => text => text.Replace("class = \"FixtureNative\"\n", "class = \"FixtureNative\"\nincludes = [\"Host/Extension.hpp\"]\n", StringComparison.Ordinal),
            "RestatedTestsComponent" => text => text.Replace("tags = \"[bindings]\"\n", "tags = \"[bindings]\"\ncomponent = \"harness.Component()\"\n", StringComparison.Ordinal),
            "DefaultsStatesNamespace" => text => WithDefaults(text, Defaults(defaults => "namespace = \"Host\"\n" + defaults)),
            "DefaultsStatesDefaults" => text => WithDefaults(text, Defaults(defaults => "defaults = \"Other.binding-defaults.toml\"\n" + defaults)),
            "DefaultsStatesNames" => text => WithDefaults(text, Defaults(defaults => defaults + "\n[names]\n\"f64\" = \"Double\"\n")),
            "DefaultsStatesSource" => text => WithDefaults(text, Defaults(defaults => defaults.Replace("[registration]\n", "[registration]\nsource = \"Native/Generated/FixtureRegistration.cpp\"\n", StringComparison.Ordinal))),
            "DefaultsMissing" => text => WithDefaults(text, "Missing.binding-defaults.toml"),
            "DefaultsMisnamed" => text => WithDefaults(text, Misnamed()),
            "RestatedDefaultBoundType" => text => text.Replace("[bound-types]\n", "[bound-types]\n\"Fixture::Ticket\" = { type = \"Ticket\", wrapper = \"u32\", include = \"BoundMappings.hpp\" }\n", StringComparison.Ordinal),
            "RestatedInheritedBoundType" => text => Uses(text, BindingWithBoundTypes(directory, "Other", "\"Fixture::Vec3\" = { type = \"Vector3\", constructor = [\"x\", \"y\", \"z\"], include = \"BoundMappings.hpp\" }\n")),
            "InheritedBoundTypesDisagree" => text => Uses(Uses(text.Replace("\"Fixture::Vec3\" = { type = \"Vector3\", constructor = [\"x\", \"y\", \"z\"], include = \"BoundMappings.hpp\" }\n", "", StringComparison.Ordinal),
                                                           BindingWithBoundTypes(directory, "Other", "\"Fixture::Vec3\" = { type = \"Vector3\" }\n")),
                                                      BindingWithBoundTypes(directory, "Second", "\"Fixture::Vec3\" = { type = \"Vec3\" }\n")),
            "NativesTestKeys" => text => text.Replace("tags = \"[bindings]\"\n",
                                                      "tags = \"[bindings]\"\nnatives-cpp = \"Tests/Generated/FixtureNativesTests.cpp\"\n" +
                                                      "natives-class = \"Fixture.Bindings.Tests.Natives\"\n", StringComparison.Ordinal),
            _ => text => text,
        };
        var config = CopyConfig(directory, "", edit: edit);
        var description = WriteDescription(directory, root =>
        {
            switch (problem)
            {
                case "UsedAndSelected":
                    Type(root, "Fixture::Spring")["role"] = "component";
                    break;
                case "UsedWithAnotherLayout":
                    Type(root, "Fixture::Spring")["alignment"] = 8;
                    break;
            }
        });

        var exception = Assert.Throws<BindingException>(() => Generator.Generate(config, [description]));

        Assert.True(exception.Message.Contains(diagnostic, StringComparison.Ordinal) && exception.Message.Contains(rest, StringComparison.Ordinal),
                    $"Binding should fail with\n  {diagnostic}...{rest}\nbut failed with\n  {exception.Message}");
    }

    [Fact]
    public void TheDocCommandKeysAndBoundTypeComponentsLeaveTheBindingAsItWas()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "");
        var plain = Generator.Generate(config, [WriteDescription(directory, root =>
        {
            foreach (var type in root["types"]!.AsArray())
            {
                type!.AsObject().Remove("components");
            }
        })]);
        // What describe-api's doc commands record (SCHEMA.md, "Type and field doc commands"): the binding reads none.
        var commanded = Generator.Generate(config, [WriteDescription(directory, root =>
        {
            var body = Type(root, "Fixture::Body");
            body["version"] = 3;
            body["formerly"] = new JsonArray("Fixture::OldBody");
            body["transient"] = true;
            body["editorOnly"] = true;
            var mass = Field(root, "Fixture::Body", "mass");
            mass["formerly"] = new JsonArray("weight");
            mass["metadata"] = new JsonObject
            {
                ["range"] = new JsonObject { ["min"] = 0, ["max"] = 10 }, ["step"] = 0.5, ["display"] = "Mass",
                ["group"] = "Physics", ["readonly"] = true, ["hidden"] = true, ["multiline"] = true, ["units"] = "kg",
            };
        })]);

        var changes = Changes(plain, commanded);
        Assert.True(changes.Count == 0, "The doc command keys and components changed the binding:\n" + string.Join("\n", changes));
    }

    // describe-api's fixed-layout kinds (SCHEMA.md, "Kinds"): each binds as the shape it was described as before it had a
    // kind of its own, so the generated files do not move.

    [Fact]
    public void AnEntityBindsAsTheBuiltInEntityAStructOfItWasBoundAs()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "");
        var asStruct = Generator.Generate(config, [WriteDescription(directory, root => HoldAnEntity(root, new JsonObject
        {
            ["kind"] = "struct", ["type"] = "Fenrir::Entity", ["default"] = new JsonObject(),
        }))]);
        var asEntity = Generator.Generate(config, [WriteDescription(directory, root => HoldAnEntity(root, new JsonObject
        {
            ["kind"] = "entity", ["default"] = null,
        }))]);

        Assert.Contains(" Entity Owner", Mirror(asEntity, "Hit.cs"), StringComparison.Ordinal);
        var changes = Changes(asStruct, asEntity);
        Assert.True(changes.Count == 0, "An entity kind bound otherwise than its struct:\n" + string.Join("\n", changes));

        // The engine's entity, as FenrirECS describes it, and a field of Hit holding one by the kind given.
        static void HoldAnEntity(JsonNode root, JsonObject kind) => AddToHit(root, new JsonObject
        {
            ["name"] = "Fenrir::Entity", ["category"] = "struct", ["role"] = "shared-struct", ["size"] = 16,
            ["alignment"] = 8,
            ["fields"] = new JsonArray(
                new JsonObject { ["name"] = "m_entityId", ["offset"] = 0, ["kind"] = "u32", ["default"] = 4294967295 },
                new JsonObject { ["name"] = "m_entityList", ["offset"] = 8, ["kind"] = "pointer", ["default"] = null }),
        }, "owner", kind);
    }

    [Fact]
    public void AFixedStringBindsAsTheFixedByteBufferAnArrayOfU8WasBoundAs()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "");
        var asBytes = Generator.Generate(config, [WriteDescription(directory, root => Label(root, new JsonObject
        {
            ["kind"] = "array", ["elementKind"] = "u8", ["length"] = 4, ["default"] = new JsonArray(97, 0, 0, 0),
        }))]);
        var asText = Generator.Generate(config, [WriteDescription(directory, root => Label(root, new JsonObject
        {
            ["kind"] = "fixed-string", ["length"] = 4, ["default"] = "a",
        }))]);

        Assert.Contains(" fixed byte Label[4];", Mirror(asText, "Tag.cs"), StringComparison.Ordinal);
        var changes = Changes(asBytes, asText);
        Assert.True(changes.Count == 0, "A fixed string bound otherwise than its bytes:\n" + string.Join("\n", changes));

        // Tag's label, a fixed buffer of the binding's, held by the kind given.
        static void Label(JsonNode root, JsonObject kind)
        {
            var label = Field(root, "Fixture::Tag", "m_label").AsObject();
            foreach (var key in new[] { "kind", "elementKind", "length", "default" })
            {
                label.Remove(key);
            }

            SetKind(label, kind);
        }
    }

    [Fact]
    public void AReferenceBindsAsTheBoundHandleItsTargetNames()
    {
        using var directory = new TemporaryDirectory();
        var config = ConfigBindingAMeshHandle(directory);
        var asStruct = Generator.Generate(config, [WriteDescription(directory, root => HoldAMesh(root, new JsonObject
        {
            ["kind"] = "struct", ["type"] = "Fenrir::AssetHandle<Fenrir::Mesh>", ["default"] = new JsonObject(),
        }))]);
        var asReference = Generator.Generate(config, [WriteDescription(directory, root => HoldAMesh(root, new JsonObject
        {
            ["kind"] = "reference", ["target"] = "Fenrir::Mesh", ["default"] = null,
        }))]);

        Assert.Contains(" MeshHandle Mesh", Mirror(asReference, "Hit.cs"), StringComparison.Ordinal);
        var changes = Changes(asStruct, asReference);
        Assert.True(changes.Count == 0, "A reference bound otherwise than its bound handle:\n" + string.Join("\n", changes));
    }

    [Fact]
    public void AReferenceWhoseHandleNoDescriptionDescribesFailsNamingTheField()
    {
        using var directory = new TemporaryDirectory();
        var config = ConfigBindingAMeshHandle(directory);
        var description = WriteDescription(directory, root => HoldAMesh(root, new JsonObject
        {
            ["kind"] = "reference", ["target"] = "Fenrir::Font", ["default"] = null,
        }));

        var exception = Assert.Throws<BindingException>(() => Generator.Generate(config, [description]));

        Assert.True(exception.Message.Contains("Fixture::Hit::mesh: an asset handle of Fenrir::Font, but no description " +
                                               "read describes Fenrir::AssetHandle<Fenrir::Font>", StringComparison.Ordinal),
                    $"A reference whose handle nothing describes should fail naming it, but failed with\n  {exception.Message}");
    }

    // describe-api's settings role and its owning kinds (SCHEMA.md, "Owning kinds"): the settings spec binds settings;
    // until then a binding skips them and the nested types only they hold, and generates what it did without them.

    [Fact]
    public void SettingsTypesAndWhatOnlyTheyHoldAreSkipped()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "");
        var without = Generator.Generate(config, [WriteDescription(directory, root =>
        {
            var types = root["types"]!.AsArray();
            types.Remove(Type(root, "Fixture::Paths"));
        })]);
        var with = Generator.Generate(config, [FixtureDescription]);

        var changes = Changes(without, with);
        Assert.True(changes.Count == 0, "A settings type changed the binding:\n" + string.Join("\n", changes));
        Assert.DoesNotContain(with.Values, text => text.Contains("Paths", StringComparison.Ordinal));
    }

    [Fact]
    public void ANestedTypeASkippedTypeAndABoundTypeBothHoldStaysBound()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "");
        var description = WriteDescription(directory, root => Type(root, "Fixture::Paths")["fields"]!.AsArray().Add(
            new JsonObject
            {
                ["name"] = "springs", ["kind"] = "list", ["elementKind"] = "struct", ["elementType"] = "Fixture::Spring",
                ["default"] = new JsonArray(),
            }));

        var changes = Changes(Generator.Generate(config, [FixtureDescription]), Generator.Generate(config, [description]));

        Assert.True(changes.Count == 0, "A settings type holding a nested type Body holds changed the binding:\n" +
                                        string.Join("\n", changes));
    }

    [Fact]
    public void AnEnumOnlyASkippedTypeHoldsIsSkippedToo()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "");
        var description = WriteDescription(directory, root =>
        {
            root["types"]!.AsArray().Insert(0, new JsonObject
            {
                ["name"] = "Fixture::Grade", ["category"] = "enum", ["size"] = 4, ["alignment"] = 4, ["underlying"] = "i32",
                ["values"] = new JsonArray(new JsonObject { ["name"] = "Common", ["value"] = 0 }),
            });
            Type(root, "Fixture::Paths")["fields"]!.AsArray().Add(new JsonObject
            {
                ["name"] = "grade", ["kind"] = "enum", ["type"] = "Fixture::Grade", ["default"] = "Common",
            });
        });

        var changes = Changes(Generator.Generate(config, [FixtureDescription]), Generator.Generate(config, [description]));

        Assert.True(changes.Count == 0, "An enum only a settings type holds changed the binding:\n" +
                                        string.Join("\n", changes));
    }

    [Fact]
    public void AnOwningKindInAnyOtherRoleFailsNamingTheField()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "");
        var description = WriteDescription(directory, root => Type(root, "Fixture::Hit")["fields"]!.AsArray().Add(
            new JsonObject { ["name"] = "label", ["kind"] = "string", ["default"] = "" }));

        var exception = Assert.Throws<BindingException>(() => Generator.Generate(config, [description]));

        Assert.True(exception.Message.Contains("Fixture::Hit::label: a string, an owning kind, which a binding binds only " +
                                               "in a data asset and the nested structs only data assets reach",
                                               StringComparison.Ordinal),
                    $"A string in a shared struct should fail naming it, but failed with\n  {exception.Message}");
    }

    // The data asset role (ADR-0083 §3): a class of properties over the store's tree, extending its base's class, with the
    // codecs that write and read the tree as C++'s bridge does, registered from the contract as it loads.

    [Fact]
    public void ADataAssetIsAClassOfPropertiesExtendingItsBaseWithItsCodecs()
    {
        var generated = Generator.Generate(FixtureConfig, [FixtureDescription]);

        var weapon = Mirror(generated, "WeaponData.cs");
        var sword = Mirror(generated, "Sword.cs");
        foreach (var line in new[]
                 {
                     "[NativeDataAsset(\"Fixture::WeaponData\")]\npublic partial class WeaponData : IDataAsset\n",
                     "    public string DisplayName { get; set; } = \"Weapon\";\n",
                     "    public List<Stat> Stats { get; set; } = new();\n",
                     "    public float? Cooldown { get; set; }\n",
                     "    public float Damage { get; set; } = 10;\n",
                     "    public static DataAssetCodec<WeaponData> Codec { get; } = new(\"Fixture::WeaponData\", 1, null,\n",
                 })
        {
            Assert.True(weapon.Contains(line, StringComparison.Ordinal), $"WeaponData.cs should hold\n{line}but is:\n{weapon}");
        }

        foreach (var line in new[]
                 {
                     "[NativeDataAsset(\"Fixture::Sword\")]\npublic partial class Sword : WeaponData\n",
                     "    public List<List<int>> Combos { get; set; } = new();\n",
                     "    public static new DataAssetCodec<Sword> Codec { get; } = new(\"Fixture::Sword\", 1, \"Fixture::WeaponData\",\n",
                     "        WeaponData.Codec.WriteFields(tree, value, defaults);\n",
                     "        WeaponData.Codec.ReadFields(tree, value);\n",
                 })
        {
            Assert.True(sword.Contains(line, StringComparison.Ordinal), $"Sword.cs should hold\n{line}but is:\n{sword}");
        }

        // The nested struct only data assets reach is a mirror of fields with no mapping; the codecs register bases first.
        var stat = Mirror(generated, "Stat.cs");
        var registration = Mirror(generated, "NativeDataAssets.cs");
        Assert.True(stat.Contains("public partial struct Stat\n{\n    public string Name = \"\";\n    public float Value = 1;\n", StringComparison.Ordinal),
                    "Stat should be a mirror of fields with initialisers:\n" + stat);
        Assert.True(registration.Contains("[global::System.Runtime.CompilerServices.ModuleInitializer]", StringComparison.Ordinal) &&
                    registration.IndexOf("DataAssetCodecs.RegisterValue(new ValueCodec<Stat>(\"Fixture::Stat\"", StringComparison.Ordinal) <
                    registration.IndexOf("DataAssetCodecs.Register(WeaponData.Codec);", StringComparison.Ordinal) &&
                    registration.IndexOf("DataAssetCodecs.Register(WeaponData.Codec);", StringComparison.Ordinal) <
                    registration.IndexOf("DataAssetCodecs.Register(Sword.Codec);", StringComparison.Ordinal),
                    "The module initialiser should register Stat's codecs, then WeaponData's, then Sword's:\n" + registration);
        Assert.DoesNotContain("Fixture::WeaponData", Output(generated, "FixtureMappings.hpp"), StringComparison.Ordinal);
        Assert.DoesNotContain("Fixture::Stat", Output(generated, "FixtureMappings.hpp"), StringComparison.Ordinal);
        Assert.DoesNotContain("WeaponData", Output(generated, "FixtureRegistration.cpp"), StringComparison.Ordinal);
    }

    [Fact]
    public void AReferenceToADataAssetIsItsAssetHandleWithNoBoundType()
    {
        using var directory = new TemporaryDirectory();
        var description = WriteDescription(directory, root => Type(root, "Fixture::Sword")["fields"]!.AsArray().Add(
            new JsonObject { ["name"] = "upgrade", ["kind"] = "reference", ["target"] = "Fixture::WeaponData", ["default"] = null }));
        var config = CopyConfig(directory, "", edit: text => text.Replace("[csharp]\n", "[csharp]\nasset-handle = \"AssetHandle\"\n",
                                                                          StringComparison.Ordinal));

        var sword = Mirror(Generator.Generate(config, [description]), "Sword.cs");

        Assert.True(sword.Contains("    public AssetHandle<WeaponData> Upgrade { get; set; }\n", StringComparison.Ordinal) &&
                    sword.Contains("TreeCodec.WriteReference((v).Index, (v).Generation, \"Fixture::WeaponData\")", StringComparison.Ordinal) &&
                    sword.Contains("static (i, g) => new AssetHandle<WeaponData>(i, g)", StringComparison.Ordinal),
                    "A reference to a data asset should be its class's AssetHandle<T>, written as a path:\n" + sword);

        var without = CopyConfig(directory, "");
        var exception = Assert.Throws<BindingException>(() => Generator.Generate(without, [description]));
        Assert.True(exception.Message.Contains("[csharp] has no asset-handle", StringComparison.Ordinal),
                    $"With no asset-handle the binding should say so, but failed with\n  {exception.Message}");
    }

    [Fact]
    public void ATransientFieldOfAStructADataAssetHoldsIsMirroredButNotWritten()
    {
        using var directory = new TemporaryDirectory();
        var description = WriteDescription(directory, root => Type(root, "Fixture::Stat")["fields"]!.AsArray().Add(
            new JsonObject { ["name"] = "cached", ["kind"] = "f32", ["default"] = 0, ["transient"] = true }));

        var generated = Generator.Generate(CopyConfig(directory, ""), [description]);

        Assert.Contains("    public float Cached;\n", Mirror(generated, "Stat.cs"), StringComparison.Ordinal);
        Assert.DoesNotContain("cached", Mirror(generated, "NativeDataAssets.cs"), StringComparison.Ordinal);
    }

    [Theory]
    [InlineData("entity", "Fixture::Sword::grip: an entity, which a data asset never holds (ADR-0075)")]
    [InlineData("array", "Fixture::Sword::grip: a fixed-size array or fixed string")]
    [InlineData("optional", "Fixture::Sword::grip: an optional of a string, but C# holds an optional only of a value type")]
    [InlineData("pointer", "Fixture::Sword::grip: a pointer, which no file holds")]
    public void WhatADataAssetCannotHoldFailsNamingTheField(string kind, string message)
    {
        using var directory = new TemporaryDirectory();
        var description = WriteDescription(directory, root => Type(root, "Fixture::Sword")["fields"]!.AsArray().Add(kind switch
        {
            "entity" => new JsonObject { ["name"] = "grip", ["kind"] = "entity", ["default"] = null },
            "array" => new JsonObject
            {
                ["name"] = "grip", ["kind"] = "array", ["elementKind"] = "i32", ["length"] = 2, ["default"] = new JsonArray(0, 0),
            },
            "optional" => new JsonObject { ["name"] = "grip", ["kind"] = "optional", ["elementKind"] = "string", ["default"] = null },
            _ => new JsonObject { ["name"] = "grip", ["kind"] = "pointer", ["default"] = null },
        }));

        var exception = Assert.Throws<BindingException>(() => Generator.Generate(CopyConfig(directory, ""), [description]));

        Assert.True(exception.Message.Contains(message, StringComparison.Ordinal),
                    $"A data asset holding {kind} should fail naming the field, but failed with\n  {exception.Message}");
    }

    [Fact]
    public void ADataAssetExtendingNoDescribedDataAssetFails()
    {
        using var directory = new TemporaryDirectory();
        var description = WriteDescription(directory, root => Type(root, "Fixture::Sword")["base"] = "Fixture::Blade");

        var exception = Assert.Throws<BindingException>(() => Generator.Generate(CopyConfig(directory, ""), [description]));

        Assert.True(exception.Message.Contains("Fixture::Sword extends Fixture::Blade, which no description read describes as a data asset",
                                               StringComparison.Ordinal),
                    $"A data asset extending nothing described should fail naming its base, but failed with\n  {exception.Message}");
    }

    [Fact]
    public void WithADataAssetCheckTheDefaultsTestComparesEachDataAssetsTrees()
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "", edit: text => text.Replace("tags = \"[bindings]\"\n",
                                                                          "tags = \"[bindings]\"\ndata-asset-check = \"Host::CheckDataAsset\"\n",
                                                                          StringComparison.Ordinal));

        var generated = Generator.Generate(config, [FixtureDescription]);

        var cpp = Output(generated, "FixtureDefaultsTests.cpp");
        var csharp = Output(generated, "FixtureDefaults.cs");
        Assert.True(cpp.Contains("TEST_CASE(\"C#'s new Sword() writes C++'s Fixture::Sword{} tree, byte for byte\", \"[bindings]\")\n", StringComparison.Ordinal) &&
                    cpp.Contains("    Host::CheckDataAsset<Fixture::Sword>(harness.Component(), DefaultsClass, \"Sword\");\n", StringComparison.Ordinal),
                    "Each data asset should have a case calling the check:\n" + cpp);
        Assert.True(csharp.Contains("using Fenrir.Scripting;\n", StringComparison.Ordinal) &&
                    csharp.Contains("    public static byte[] WeaponData(bool full) =>\n" +
                                    "        TreeWriter.Write(global::Fixture.Bindings.WeaponData.Codec.ToTree(new global::Fixture.Bindings.WeaponData(), " +
                                    "full ? null : new global::Fixture.Bindings.WeaponData()));\n", StringComparison.Ordinal),
                    "Each data asset should have a method giving its trees:\n" + csharp);

        // Without the check, a data asset has no case, so a binding whose test cannot reach the bridge still builds.
        var plain = Generator.Generate(FixtureConfig, [FixtureDescription]);
        Assert.DoesNotContain("Sword", Output(plain, "FixtureDefaultsTests.cpp"), StringComparison.Ordinal);
        Assert.DoesNotContain("WeaponData", Output(plain, "FixtureDefaults.cs"), StringComparison.Ordinal);
    }

    // The fixture's configuration, binding the mesh handle beside its own bound types.
    private static string ConfigBindingAMeshHandle(TemporaryDirectory directory) =>
        CopyConfig(directory, string.Join('\n', File.ReadAllLines(FixtureConfig)
                                                    .SkipWhile(line => line != "[bound-types]").Skip(1)
                                                    .TakeWhile(line => line.Length > 0)) +
                              "\n\"Fenrir::AssetHandle<Fenrir::Mesh>\" = { type = \"MeshHandle\", include = \"BoundMappings.hpp\" }\n");

    // The mesh handle as FenrirAssets describes it, and a field of Hit holding one by the kind given.
    private static void HoldAMesh(JsonNode root, JsonObject kind) => AddToHit(root, new JsonObject
    {
        ["name"] = "Fenrir::AssetHandle<Fenrir::Mesh>", ["category"] = "bound-type", ["role"] = "bound-type",
        ["size"] = 8, ["alignment"] = 4,
    }, "mesh", kind);

    // A described type, first in the description, and a field of Hit after its others, named and of the kind given.
    private static void AddToHit(JsonNode root, JsonObject type, string field, JsonObject kind)
    {
        root["types"]!.AsArray().Insert(0, type);
        var added = new JsonObject { ["name"] = field, ["offset"] = 32 };
        SetKind(added, kind);
        Type(root, "Fixture::Hit")["fields"]!.AsArray().Add(added);
    }

    // A field's kind keys (kind, type, length, default, ...) set from the object given.
    private static void SetKind(JsonObject field, JsonObject kind)
    {
        foreach (var (key, value) in kind)
        {
            field[key] = value?.DeepClone();
        }
    }

    [Theory]
    [InlineData("Alike", "")]
    [InlineData("Differently", "Fixture::Hit is also described by")]
    [InlineData("TwoRoles", "with another role; a type described twice is selected in one description at most")]
    public void ATypeTwoDescriptionsDescribeIsKeptOnceWhenAlike(string problem, string diagnostic)
    {
        using var directory = new TemporaryDirectory();
        var config = CopyConfig(directory, "");
        var description = WriteDescription(directory, _ => { });
        // A second description holding Hit as a binding's own description holds a package's type: nested, its own doc.
        var root = JsonNode.Parse(System.IO.File.ReadAllText(FixtureDescription))!;
        var hit = Type(root, "Fixture::Hit").DeepClone();
        hit["role"] = problem == "TwoRoles" ? "component" : "nested";
        hit["doc"] = "Described again.";
        if (problem == "Differently")
        {
            hit["fields"]![2]!["offset"] = 32;
        }

        var second = Path.Combine(directory.Path, "Second.api.json");
        System.IO.File.WriteAllText(second, new JsonObject
        {
            ["package"] = "Second", ["pointerSize"] = 8, ["alignment"] = "natural", ["types"] = new JsonArray(hit),
        }.ToJsonString());

        if (problem != "Alike")
        {
            var exception = Assert.Throws<BindingException>(() => Generator.Generate(config, [description, second]));
            Assert.True(exception.Message.Contains(diagnostic, StringComparison.Ordinal),
                        $"Binding should fail with\n  {diagnostic}\nbut failed with\n  {exception.Message}");
            return;
        }

        var once = Generator.Generate(config, [description]);
        var twice = Generator.Generate(config, [description, second]);
        Assert.True(Changes(once, twice).Count == 0,
                    "A type a second description describes alike should be bound once, as the first selects it, but " +
                    $"the outputs changed:\n{string.Join('\n', Changes(once, twice))}");
    }

    // A copy of the fixture's configuration in the directory, so every output lands there. `boundTypes` replaces the
    // entries of [bound-types] when not empty; `topLevel` is added after the namespace, and `edit` applied last.
    private static string CopyConfig(TemporaryDirectory directory, string boundTypes, string topLevel = "",
                                     Func<string, string>? edit = null)
    {
        var text = File.ReadAllText(FixtureConfig);
        var namespaceLine = text.IndexOf('\n', text.IndexOf("namespace = ", StringComparison.Ordinal)) + 1;
        text = text[..namespaceLine] + topLevel + text[namespaceLine..];
        if (boundTypes.Length > 0)
        {
            var start = text.IndexOf("[bound-types]", StringComparison.Ordinal);
            var end = text.IndexOf("\n\n", start, StringComparison.Ordinal);
            text = text[..start] + "[bound-types]\n" + boundTypes + text[end..];
        }

        // The binding it uses and its defaults file stay where they are: only this binding's outputs land in the directory.
        text = text.Replace("\"Uses/Common.binding.toml\"", $"\"{UsesConfig.Replace('\\', '/')}\"", StringComparison.Ordinal);
        text = text.Replace("\"Host.binding-defaults.toml\"", $"\"{DefaultsFile.Replace('\\', '/')}\"", StringComparison.Ordinal);
        var config = Path.Combine(directory.Path, "Fixture.binding.toml");
        File.WriteAllText(config, edit == null ? text : edit(text));
        File.Copy(FixtureNatives, Path.Combine(directory.Path, "Fixture.natives.json"), overwrite: true);
        return config;
    }

    // A configuration's text without [natives].
    private static string WithoutNatives(string text)
    {
        var start = text.IndexOf("[natives]", StringComparison.Ordinal);
        var end = text.IndexOf("\n\n", start, StringComparison.Ordinal);
        return text[..start] + text[end..];
    }

    // The fixture's natives description, edited, written as Fixture.natives.json beside a copied configuration.
    private static void WriteNatives(TemporaryDirectory directory, Action<JsonNode> edit)
    {
        var root = JsonNode.Parse(File.ReadAllText(FixtureNatives))!;
        edit(root);
        File.WriteAllText(Path.Combine(directory.Path, "Fixture.natives.json"), root.ToJsonString());
    }

    private static JsonNode Native(JsonNode root, string name) =>
        root["functions"]!.AsArray().First(function => (string)function!["name"]! == name)!;

    private static JsonNode Parameter(JsonNode root, string function, string parameter) =>
        Native(root, function)["parameters"]!.AsArray().First(node => (string)node!["name"]! == parameter)!;

    // The generated mirror of that file name.
    private static string Mirror(IReadOnlyDictionary<string, string> generated, string fileName) =>
        Output(generated, fileName);

    // The generated file of that name.
    private static string Output(IReadOnlyDictionary<string, string> generated, string fileName) =>
        generated.Single(file => Path.GetFileName(file.Key) == fileName).Value;

    // The fixture's description, edited, written as Fixture.api.json in the directory (the generated files name it).
    // A binding like the Common one, in the directory, describing only Fixture::Vec3 and an Extra bound type nothing in
    // the fixture holds, binding Extra and whatever the [bound-types] text given binds: a used binding that supplies
    // bound types and mirrors nothing.
    private static string BindingWithBoundTypes(TemporaryDirectory directory, string name, string boundTypes)
    {
        var vec3 = Type(JsonNode.Parse(File.ReadAllText(FixtureDescription))!, "Fixture::Vec3").DeepClone();
        var extra = vec3.DeepClone();
        extra["name"] = "Fixture::Extra";
        var description = Path.Combine(directory.Path, name + ".api.json");
        File.WriteAllText(description, new JsonObject
        {
            ["package"] = name, ["pointerSize"] = 8, ["alignment"] = "natural", ["types"] = new JsonArray(extra, vec3),
        }.ToJsonString());

        // The Common binding's own [bound-types] (its Angles, which this description lacks) replaced by the table given.
        var text = File.ReadAllText(UsesConfig)
                       .Replace("Fixture.Common", "Fixture." + name, StringComparison.Ordinal)
                       .Replace("\"Common.api.json\"", $"\"{description.Replace('\\', '/')}\"", StringComparison.Ordinal);
        text = text[..text.IndexOf("[bound-types]", StringComparison.Ordinal)];
        var config = Path.Combine(directory.Path, name + ".binding.toml");
        File.WriteAllText(config, text + "\n[bound-types]\n\"Fixture::Extra\" = { type = \"Extra\", include = \"Extra.hpp\" }\n" + boundTypes);
        return config.Replace('\\', '/');
    }

    private static string WriteDescription(TemporaryDirectory directory, Action<JsonNode> edit)
    {
        var root = JsonNode.Parse(File.ReadAllText(FixtureDescription))!;
        edit(root);
        var path = Path.Combine(directory.Path, "Fixture.api.json");
        File.WriteAllText(path, root.ToJsonString());
        return path;
    }

    private static JsonNode Type(JsonNode root, string name) =>
        root["types"]!.AsArray().First(type => (string)type!["name"]! == name)!;

    private static JsonNode Field(JsonNode root, string type, string field) =>
        Type(root, type)["fields"]!.AsArray().First(node => (string)node!["name"]! == field)!;

    // Every line that differs between two runs over the same configuration, by file name.
    private static List<string> Changes(IReadOnlyDictionary<string, string> before, IReadOnlyDictionary<string, string> after)
    {
        var changes = new List<string>();
        foreach (var (path, text) in after)
        {
            var old = before[path].Split('\n');
            var lines = text.Split('\n');
            for (var index = 0; index < Math.Max(old.Length, lines.Length); index++)
            {
                var was = index < old.Length ? old[index] : "";
                var now = index < lines.Length ? lines[index] : "";
                if (was != now)
                {
                    changes.Add($"{Path.GetFileName(path)}: '{was}' became '{now}'");
                }
            }
        }

        return changes;
    }

    private static string FirstDifference(string expected, string actual)
    {
        var expectedLines = expected.Split('\n');
        var actualLines = actual.Split('\n');
        for (var index = 0; index < Math.Max(expectedLines.Length, actualLines.Length); index++)
        {
            var committed = index < expectedLines.Length ? expectedLines[index] : "<end of file>";
            var generated = index < actualLines.Length ? actualLines[index] : "<end of file>";
            if (committed != generated)
            {
                return $"First difference, line {index + 1}:\n  committed: {committed}\n  generated: {generated}";
            }
        }

        return "";
    }

    private sealed class TemporaryDirectory : IDisposable
    {
        public TemporaryDirectory()
        {
            Path = System.IO.Path.Combine(System.IO.Path.GetTempPath(), "iris-bindings-" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(Path);
        }

        public string Path { get; }

        public void Dispose() => Directory.Delete(Path, true);
    }
}
