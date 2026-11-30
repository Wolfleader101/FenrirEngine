# Iris.Bindings

Generates a C# binding from API descriptions: the C# mirror of every shared struct, tagged union and enum, the Iris
mappings that check those mirrors against the C++ types, the registration lists of the extension that shares them, and a
test that C#'s `new T()` holds C++'s `T{}` defaults; and from a natives description, the C# declarations, the C++
declarations (a header the natives' own source includes) and the registration of the extension's native functions,
which zeroes each native's outputs before it runs. A shared type is
then written once, in its C++ header, and a native function once, as its C++ definition; everything a binding needs of
them is generated and committed.

The input is one or more **API descriptions** ([`docs/api-description.md`](../../docs/api-description.md)), which a
header reader writes from a package's headers, and one **binding configuration**: the C# side's namespace, directories
and SDK names, and everything else the language-neutral description leaves out. The tool knows nothing of any engine:
its own tests bind a fixture description.

## Running

```sh
dotnet run --project packages/Iris/Tools/Iris.Bindings/src -- <Name>.binding.toml [<Package>.api.json...]
```

The descriptions are those the configuration's `descriptions` names when none are given; when both name them, they must
be the same files. Each output is written only when its content changes. In CMake, `iris_generate_binding()` (from Iris's
`cmake/IrisBindings.cmake`) adds a binding to the bindings target, which the ordinary build never runs:

```cmake
iris_generate_binding(MyPhysics Scripting/api/MyPhysics.binding.toml api/MyPhysics.api.json)
```

```sh
cmake --build <build-dir> --target iris-generate-bindings
```

A parent project names the target by setting `IRIS_GENERATE_BINDINGS_TARGET` before adding Iris (FenrirEngine's is
`fenrir-generate-bindings`). Running it rebuilds the tool and regenerates every binding; commit the result with the
header change, and check in CI that it leaves the tree clean. In FenrirEngine it runs after `fenrir-describe-api`
(`tools/describe-api/README.md`), which writes the descriptions, and before `fenrir-generate-type-registry`
(`tools/generate-type-registry/README.md`), which writes each package's type registration (ADR-0074) from the same
descriptions; the root `README.md` ("Building and testing") has the line that runs the three in that order and says
how CI (`.github/workflows/api-descriptions.yml`) checks them; the workflow also runs this tool's tests.

## The configuration

`<Name>.binding.toml`, with paths relative to it. [`tests/Fixture/Fixture.binding.toml`](tests/Fixture/Fixture.binding.toml)
uses every key but `registered-namespace` and `descriptions`, which tests set, with the SDK's names in
`tests/Fixture/Host.binding-defaults.toml`; `tests/Fixture/Uses/Common.binding.toml`, the
binding it uses, sets `descriptions`.

```toml
namespace = "My.Physics"               # The C# namespace of the mirrors, and of every registered name.
registered-namespace = "My"            # Optional (namespace): components, events and resources are registered as My.Type instead.
descriptions = ["../../api/MyPhysics.api.json"]  # Optional: the descriptions it binds. A binding another uses names them.
uses = ["../../../MyMath/api/MyMath.binding.toml"]  # Optional: bindings whose mirrors it names (below).
defaults = "../../../MyScripting/api/MyScripting.binding-defaults.toml"  # Optional: the SDK's names, stated once (below).
exclude = ["My::RawHit"]               # Optional: described types this binding leaves out (it binds them in another form).

[csharp]
contract = "../Managed/My.Physics"     # The contract project: its hand-written parts are checked (below).
generated = "../Managed/My.Physics/Generated"  # One mirror per type. The tool owns this directory's .cs files.
usings = ["My.Scripting"]              # Where the SDK names below (and the bound types) live.
component-attribute = "NativeComponent"  # With a component: its attribute and interface (the read-only one for a read-only component).
component-interface = "IComponent"
read-only-component-interface = "IReadOnlyComponent"
event-attribute = "NativeEvent"        # With an event: its attribute and interface.
event-interface = "IEvent"
tagged-union-attribute = "TaggedUnion"  # With a tagged union: its attribute.
resource-attribute = "NativeResource"  # With a resource: its attribute and interfaces.
resource-interface = "IResource"
read-only-resource-interface = "IReadOnlyResource"
component-ref-members = ["Value", "IsNull"]  # Optional: members of the SDK's reference to a component or resource; no field of one may share a name with them.
pointer-type = "ulong"                 # Optional (ulong): the C# type of an opaque pointer field.
readonly-events = true                 # Optional (false): events as readonly structs with readonly fields.
readonly-structs = ["My::BodyState"]    # Optional: structs C# only reads, mirrored the same way.
immutable-structs = ["My::Link"]       # Optional: read-only structs C# assigns whole (a link, an id).
private-fields = ["My::Link::m_owner"]  # Optional: fields mirrored private, for hand-written members to reach.
fixed-buffers = ["My::Label::text"]     # Optional: arrays of numbers mirrored as fixed buffers, not [InlineArray] structs.
internal-structs = ["My::ShapeOptions"]  # Optional: structs mirrored internal, for the contract's own use.
data-asset-interface = "IDataAsset"     # With a data asset: the interface its class implements, and the attribute
data-asset-attribute = "NativeDataAsset"  # naming its C++ type (the SDK's tree and codec types are in `usings` too).
asset-handle = "AssetHandle"           # With a reference to a data asset: the generic handle it is (in `usings`).

[cpp]
mappings = "src/Generated/MyPhysicsMappings.hpp"
includes = ["MyPhysics/Components.hpp", "MyScripting/EngineMappings.hpp"]  # The package's headers, and the bound types' mappings.
include = "MyPhysics/Generated/MyPhysicsMappings.hpp"  # Optional: how a binding using this one includes the mappings, from an include directory.

[registration]                         # Optional: the extension's registration lists.
source = "src/Generated/MyPhysicsRegistration.cpp"  # Includes the mappings and, with natives, the natives header.
function = "My::Generated::RegisterPhysics"  # void F(<extension>& extension), declared in the natives header, defined here.
extension = "My::ScriptingExtension"
maker = "My::Generated::MakePhysicsExtension"  # Optional, with natives: <extension> F(std::shared_ptr<State>), the extension made (below).
make-component = "My::MakeComponent"   # With a component in the lists: its factory (the read-only one for one in read-only).
make-read-only-component = "My::MakeReadOnlyComponent"
make-event = "My::MakeEvent"           # With an event in the lists.
make-shared-struct = "My::MakeSharedStruct"  # With a shared struct in the lists.
make-scene-resource = "My::MakeSceneResource"  # With a resource of that scope and kind: its factory.
make-read-only-scene-resource = "My::MakeReadOnlySceneResource"
make-app-resource = "My::MakeAppResource"
make-read-only-app-resource = "My::MakeReadOnlyAppResource"
read-only = ["My::Hierarchy", "My::Clock"]  # Components and resources registered (and mirrored) read-only.
by-hand = ["My::Gravity"]              # Optional: registered by the extension itself, so not in the generated lists.
shares = ["My.Physics.Extras.dll"]     # Optional, with a maker: assemblies the made extension shares after its contract.

[tests]                                # Optional: the defaults test.
cpp = "Tests/Generated/MyPhysicsDefaultsTests.cpp"
csharp = "Tests/Fixture/Generated/MyPhysicsDefaults.cs"
class = "My.Physics.Tests.Defaults"    # The generated C# class, which the C# test assembly compiles.
includes = ["MyTestApp.hpp"]
setup = "MyTestApp app;"               # The first statement of every test case.
component = "app.Component()"          # A const Iris::Component* holding that class.
tags = "[physics][bindings]"
data-asset-check = "My::Testing::CheckDataAssetDefaults"  # Optional: the C++ check of each data asset's trees (below).

[natives]                              # Optional: native functions, from <Name>.natives.json beside this file.
sources = ["src/MyPhysicsScripting.cpp"]  # The source reader's (where the natives are defined, in order); not read here.
context = "My::CallContext"            # The source reader's: what every native takes first.
class = "PhysicsNative"                # The internal static partial class declaring them, in the namespace.
header = "src/Generated/MyPhysicsNatives.hpp"  # Their C++ declarations and the registration function's (below).
includes = ["MyScripting/ScriptingExtension.hpp", "MyPhysicsScriptingState.hpp"]  # What the header's declarations name.
attribute = "NativeFunction"           # The SDK's attribute on each declaration.
make = "My::NativeFunction::Make"      # Each registration is make<&F>("Namespace.Class.F").
zero-outputs = "My::ZeroingOutputs"    # A native with outputs is made as make<&zero-outputs<&F, i, j>::Call>(...) (below).
types = { "My::EntityId" = "Entity" }  # The C# type of an alias a native takes, by its C++ name.

[stages]                               # Optional, with [registration]: the stages the extension hosts (ADR-0039).
class = "PhysicsStages"                # The static class of their names, in the mirrors' directory.
summary = "Physics's stages, which C# systems join with [StageSystem(PhysicsStages.Step)]."
[stages.names]                         # Each stage: its constant, full name and summary, in the order listed.
Step = { name = "My.Physics.Step", summary = "Inside each physics step, before contacts are reported." }

[bound-types]                          # The C# type of each bound type, and optionally its constructor's components.
"Math::Vec3" = { type = "Vector3", constructor = ["x", "y", "z"], include = "MyScripting/BoundMappings.hpp" }  # Its mapping's header (below).
"Math::Quat" = { type = "Quaternion" }  # No constructor: defaults set the components by name, new() { X = 0, ... }.
"My::Handle" = { type = "Handle", default = "Handle.None" }  # Its own default (T{}), when that is not zero bytes.
"My::BodyId" = { type = "BodyId", wrapper = "u32" }  # One member a native passes by value: that member's kind.

[names]                                # Exceptions to the PascalCase rule: Type::member, or a bare member name.
"My::ConvexHullShape::hull" = "Hull"
"aabb" = "Bounds"

[nouns]                                # A tagged union's [TaggedUnion(Noun = ...)].
"My::CollisionShape" = "shape"
```

## What it writes

| Output | Contents |
| --- | --- |
| `<generated>/<Type>.cs` | A `partial struct` per described struct and tagged union, an `enum` per enum. Bound types have their own C# types and get none. With natives, a struct's holds the methods the `@facade <Type>.Method` marks give it ("Facade parts" below). |
| `<generated>/<class>.cs` | With `[stages]`: `public static class <class>`, documented by its summary, with one `public const string <Constant> = "<name>";` per stage, documented by its summary, for `[StageSystem(...)]` to name. |
| `[cpp] mappings` | An `Iris::StructMapping<T>` per struct and tagged union, every field as `Iris::Field<Kind>("Name", offset)`, and an `Iris::EnumMapping<T>` per enum, each with a `static_assert` of the size and alignment the description records (bound types get only the assert: the binding maps them, and the header includes each bound type's `include`). |
| `[cpp] include` | How a binding that `uses` this one includes this one's mappings header: the spelling from an include directory the user's target has. Without it the include is a path relative to the user's header, which MSVC cannot open once the spelled path passes 260 characters (a deep checkout, headers that include each other). |
| `[registration] source` | The function that sets the extension's `components`, `events` and `sharedStructs`, each `Make...<T>("Namespace.Type")`, and, when `[registration]` names a resource factory, its `resources`. A type in `by-hand` is in none of the lists. The source includes the mappings header and, with natives, the natives header; it declares nothing itself. With `maker`, the function is in an anonymous namespace and the **extension maker** is defined beside it: `<extension> <maker>(std::shared_ptr<State> state)`, `State` the extension state the natives take, sets the extension's `name` to the binding's name (the configuration's `<Name>`), `SetState(std::move(state))`, `sharedAssemblies` to `{"<namespace>.dll"}` (the contract's file name) followed by `shares`, calls the function and returns it. With `[stages]`, the function also sets `extension.stages` to their full names, in order, so the C# constants and the stages the extension declares come from one list; the extension still places and removes its stages' groups itself. |

A type in `exclude` gets none of these: no mirror, mapping, registration or test case. It is for a type the binding
carries in another form, such as a struct C# holds with a smaller handle than C++'s, which the binding then describes
itself and binds from that description.
| `[tests] cpp` and `csharp` | A Catch2 case per component, event, resource and shared struct, and the C# class with one `T()` method returning `new T()` for each. A mirror in `internal-structs` has none: a public test method cannot return it. Its layout is checked when the extension registers it, unless it is in `by-hand` too, when only the mappings' size assert checks it. With `data-asset-check`, each data asset has a case too, calling `<data-asset-check><T>(component, DefaultsClass, "<Type>")`, and a C# method `byte[] <Type>(bool full)` giving the tree encoding of its `new T()` through its codec, every field when `full`, else those at their defaults left out; the check (the binding's own, since it needs the C++ bridge) compares them with C++'s `T{}`. Without the key a data asset has no case. |
| `<generated>/<Type>.cs` for a data asset | `[<data-asset-attribute>("Cpp::Name")] public partial class <Type> : <base's class or data-asset-interface>` (ADR-0083 §3): one public read-write property per field, initialised to its recorded default when C#'s is not it, and documented from the description; a `string` or `path` as `string`, a `list` as `List<T>`, an `optional` of a value type as `T?`, a `reference` as its handle (the bound type `Fenrir::AssetHandle<target>`'s C# type, or `<asset-handle><Class>` when the target is a data asset, with no `[bound-types]` entry), and a nested struct as its mirror. Its `static DataAssetCodec<Type> Codec` (`new` in a subtype) holds its description entry and the codecs, which write and read the store's tree as C++'s bridge does: its base's fields first, a field at its default left out, an absent one defaulted and an unknown one dropped. |
| `<generated>/<Struct>.cs` for a struct only data assets reach | A mirror of public fields with no mapping, test or layout, which may hold the owning kinds. |
| `<generated>/NativeDataAssets.cs` | With a data asset: an internal class whose `[ModuleInitializer]` registers every data asset's codecs, and a `ValueCodec<T>` for every struct they hold, with `DataAssetCodecs` as the contract loads; and those structs' codecs. |

**Other bindings' types.** A binding in `uses` is read with the descriptions its own `descriptions` names. A type it
mirrors that this binding's descriptions also describe (another package's type a field holds, which a description records
as `nested`) is that binding's: this binding names it by that binding's C# name, adds a `using` of its namespace to the
mirrors and natives that name it, includes its mappings header (by its `[cpp] include`, else by a path relative to this one's) in this one's mappings,
and gives it no mirror, mapping, registration or test of its own. This binding's description may select it too, with
the role the used binding's gives it (a struct a native here fills through a pointer, say), or hold it as `nested`. Its member and enumerator names in defaults are that
binding's too. A type a used binding describes (through its own `uses` too) that this binding's descriptions do not
is described here all the same, with that binding's mirror or `[bound-types]` entry in force: a native here may take,
return or point at it and a field here may hold it, named and `using`-ed as above, and it gets no mirror, mapping,
registration or test here either; this binding's `[bound-types]` may not name a mirror so described.

**Other bindings' bound types.** A binding's bound types are its own `[bound-types]`, its defaults file's, and every
used binding's (transitively), so a vector every binding holds is named once, in the binding that owns it. An inherited
entry is consulted only for a type a description here holds; the checks on own entries (described, a number wrapper)
stay. A type a used binding's entry names gets a `using` of that binding's namespace where it is held or taken, as a used
mirror does; a defaults file's entry has no namespace of its own, and the file's `usings` cover it. An own entry for an
inherited name overrides it, unless it is identical, which fails ("already inherited from `<file>`; delete it"); two
inherited sources giving one name different entries fail naming both. An entry's `include` is the header of the type's
Iris mapping: this binding's mappings header includes it, once, after the binding's own `[cpp] includes` and before the
used bindings' mappings headers, when this binding binds that type, so a bound type's mapping is named beside the type
rather than in every binding that holds it.

**Names.** A type's C# name is the last segment of its C++ name, its registered name `Namespace.Type` (a component's
or event's `RegisteredNamespace.Type` when `registered-namespace` is set: a mapping still names the C# type). A field's or
enumerator's is its C++ name with the first letter upper-cased, unless `[names]` says otherwise. A C# field cannot share
its struct's name, so that fails until `[names]` renames one; nor may a component's or resource's field take a name in
`component-ref-members`, since the SDK's reference to it has a member of that name already.

**Mirrors.** Fields in storage order, each with its doc comment as `<summary>` (later paragraphs as `<remarks>`) and an
initialiser from its recorded default: `= 1;`, `= 0.05f;`, `= float.PositiveInfinity;`, `= Motion.Simulated;`,
`= new();` for a nested struct or bound type with its own defaults, `= new() { Stiffness = 4 };` when the C++ initialiser
sets some of a nested struct's members, and for a bound type `= new(0.5f, 0.5f, 0.5f);` through its configured
constructor (an integral component as the integer it is), `= new() { X = 0, ..., W = 1 };` by component, or its
configured `default` for its own default. A struct with any default that is not all zero bytes has an explicit
`public T() {}`, so `new T()` runs the initialisers; one whose defaults are all zero (a bound type's own default counts
as zero unless it has a `default`) has bare fields and no constructor, since `default` already holds them, so mirroring
it adds no member C# did not have. A read-only mirror (an event under `readonly-events`, or a struct in
`readonly-structs` or `immutable-structs`) is a `readonly struct` of `readonly` fields, always with the constructor. Only
a field holding a `readonly-structs` mirror (a C++-owned copy C# reads in place) or a read-only resource is `readonly`
too; one holding an `immutable-structs` mirror (a value C# assigns whole, a link or an id) is as writable as its holder. A component gets the component attribute (`[NativeComponent("Namespace.Type")]`) and
interface, an event the event attribute and interface, and a scene or app resource the resource attribute and interface (a
tagged union's mirror too); a resource in `read-only` gets the read-only interface and, unless it is a tagged union, is a
`readonly struct`. A struct in `internal-structs` is `internal`, and a public mirror cannot hold one. An array is an `[InlineArray(N)]` struct nested in its mirror
(`SamplesArray Samples`, with `N` as its `Length` constant; a private field `planes` gets `PlanesArray`), filled by the constructor, since C# cannot initialise one; an array in `fixed-buffers` is a
`fixed` buffer (`public fixed byte Text[256];`) in an `unsafe` mirror instead, which a read-only mirror cannot hold. A
field in `private-fields` is `private`, and its mirror turns off the compiler's unused-field warnings: native code reads
it. A pointer is `pointer-type` at its offset, an empty struct an empty struct. The description's fixed-layout kinds
bind as the shapes they hold: an `entity` as the mirror of `Fenrir::Entity` (the built-in binding's, from FenrirECS's
description), a `fixed-string` as the array of `u8` its bytes are (a `fixed` buffer when `fixed-buffers` names it, its
default text as those bytes), and a `reference` as the bound type `Fenrir::AssetHandle<target>`, which a description read
must describe and `[bound-types]` bind; one no description describes fails naming the field. A `data-asset` type gets a
class over the store's tree (above), and a nested struct that data assets reach and no type with a layout does gets a
mirror of fields with no mapping; the owning kinds (`string`, `list`, `optional`, `path`) are held only there, and an
owning kind in any other type it binds fails naming the field. A data asset's field that its codecs do not write yet
fails naming the field: an entity (which no data asset holds, ADR-0075), a pointer, an array or fixed string, a bound
type other than a handle, a tagged union, an optional of a string or list, and a struct whose mirror is read-only or has
private fields; so does a base no description describes as a data asset. A `settings` type is skipped, with every nested
type and enum that nothing but settings types reaches, generating nothing and logging nothing, until the settings spec
binds them; skipped rather than refused because descriptions hold them for the type registration
(`tools/generate-type-registry`), so a binding over a description with an `Install` config still generates and the
dirty-tree check passes before C# has classes for them.

**Tagged unions.** The mirror holds the storage only, as the scripting SDK's tagged-union generator consumes it:
`[TaggedUnion]`, `[StructLayout(LayoutKind.Explicit)]`, `[FieldOffset(0)] private Tag _type;` and one
`[FieldOffset(unionOffset)] private Kind _kind;` per kind, named `_` and its tag value lowered first. That generator writes
the constructor, which makes the kind whose tag value is 0, so a union whose C++ default is another kind fails.

**The defaults test.** Each case runs `setup`, calls the C# class's method for the type through Iris and compares the
value with C++'s `T{}` through `Iris::FieldDifferences` (`Iris/FieldDifferences.hpp`): the comparison is Iris's, walking
the type's mapping field by field, never padding, and of a tagged union only the tag and the kind it selects. The
generated test holds only the binding's part, which kind each tagged union's tag values select (an `Iris::UnionLayout`
table), and the C# call. A failure names every field that differs, with both sides' bytes. The C# test assembly
compiles the generated class; the C++ test target compiles the generated source with `[tests] includes` on its include
path.

**Natives.** With `[natives]`, the tool also reads the binding's **natives description** (`<Name>.natives.json`,
[its format](../../docs/natives-description.md)), which a source reader writes from the C++ functions themselves, so a
native function is written by hand once, as its C++ definition. It writes:

| Output | Contents |
| --- | --- |
| `<generated>/<class>.cs` | `internal static unsafe partial class <class>` with one `[<attribute>] public static partial R Name(...)` per native, in the description's order, documented from its C++ doc (`@param` and `@return` as `<param>` and `<returns>`). The SDK's generator writes the bodies. |
| `<generated>/<Class>.cs` | For each facade class the natives' `@facade Class.Method` marks name, `public static partial class <Class>` with one `public static R Method(...) => <class>.Name(...);` per mark, in the description's order, documented as the declaration is; a mark with `returns <out>` gives a method whose result is that output's type ("Facade parts" below). The hand-written part beside it is the rest of the facade. A mark naming a struct this binding mirrors gives no part: its method goes into the mirror's own file, static or on `this`. |
| `[natives] header` | The **natives header**: `#pragma once`, the `[natives] includes` (the SDK's first, then the binding's: what the declarations name), each native's C++ declaration in its namespace, and the registration function's declaration (the maker's in its place, with `<memory>`, when `[registration]` names one). The registration includes it by file name, the natives' own source includes it so a definition that drifts from the committed description fails in that source's compile, and the extension's tests include it in place of declarations of their own. It is private to the library: the natives take the extension state. |
| `[registration] source` | Also `extension.functions = { <make><&Ns::F>("Namespace.Class.F"), ... }` in the same function, with its `notRunning` expression as the second argument when it has one. A native with outputs is made as `<make><&<zero-outputs><&Ns::F, i, j>::Call>(...)`, naming the indices of its outputs in its full C++ parameter list (the context and state counted), so the host's template zeroes each before the native runs and a native that returns early writes nothing. |

A native's C# declaration drops the leading context and state and maps each C++ parameter as a hand-written declaration
would: an alias in `types` is its C# type; a number or `bool` is itself (`std::int32_t` is `int`, `std::uint64_t` is
`ulong`, a `char32_t` is `uint`); a `std::string_view` (kind `string`) is a `ReadOnlySpan<char>`, which a `string`
converts to; an enum is its described C# enum, crossing as its underlying integer; a wrapper (a described struct of one
field of a number, `bool`, `char16_t` or enum, or a bound type whose `[bound-types]` entry gives its `wrapper` kind) is
its C# type, crossing as that field; `const char*` followed by a `std::int32_t` length is one `string`; any other pointer followed by a
`std::int32_t` count is a span, `ReadOnlySpan<T>` for a const pointee and `Span<T>` otherwise (a `char16_t*` buffer is
`Span<char>`), with the count folded into it (the SDK's generator pins the span and passes its first element and its
length; a `const char16_t*` with a count is refused, since `ReadOnlySpan<char>` is text), unless its doc marks it `@param[in]`, one value the count after it does
not size; a pointer its doc marks `@param[out]` is `out T`, and one it marks
`@param[in,out]` is `T*`; a `void*` or `const void*` is `void*`, an address C# passes as it is; any other `const T*` is
`in T`. `T` is a number, or the C# name of a described type or a `types` alias. An `out T` is an output the registration
zeroes; an output span and a `T*` read and written are not. A result is a number, `bool`, an enum, a
wrapper, `void` or `void*`. Anything else fails naming the function and parameter: a struct by value that is not a
wrapper, an enum or struct nothing describes, a pointer to a type nothing names, a pointer to non-const data that is
neither an output, read and written, nor followed by a count, or any other result (text among them).

**Facade parts.** A native whose public shape is its declaration's carries `@facade Class.Method` in its C++ doc, and
the tool writes that method into the generated part of `Class`, a `public static partial class` in the binding's
namespace with the natives' `using`s rule (`System` when a method takes a span, and the namespaces of the used bindings
whose types the methods name) and a `//` header, so the hand-written part alone carries the class's summary. The method
has the declaration's result, parameters and docs (`<summary>`, `<param>`, `<returns>`, the C++ doc verbatim) and an
expression body calling the native, with one rule and no mark: a parameter the declaration takes `in T` the facade takes
`T` and passes `in` (no public facade method takes `in`); `out`, spans, text and values are as declared. Two marks may
give one class and method when their parameter types differ: C# overloads them. One more word on the mark,
`@facade Class.Method returns <out>`, names the one `out` the method gives back as its value instead: `bool
Nearest(..., Hit* hit)` marked `@facade Hits.Nearest returns hit` gives `public static Hit Nearest(Vector3 origin)`, a
block body that declares the out in its call, drops the native's `bool` and returns the out exactly as the call left it.
The registration zeroed that out before the native ran and a native that fails returns without writing it, so a failed
call returns the C++ default (an empty handle, a default entity), which the method's `<returns>` says; the generator
knows no per-type "none" and writes no conditional. The word is an opt-in: a plain mark on the same shape keeps
`bool Find(..., out Hit hit)`, for callers that want the bool. The hand-written class is `partial` and holds what a
description cannot say: overloads that are not renames, generics, properties over outputs, constants, defaults,
conversions and a throw on `false`. A mark is refused, naming the native and the mark, on a native whose declaration
cannot be public (it takes a type in `internal-structs`, or a pointer: a `void*`, an `[in,out]` `T*`), when two marks
give one class and method the same parameter types, when the class is named as a mirror a binding it uses generates, as
an enum or tagged union mirrored here, as a bound type's C# type, or as the `[natives] class`, and when `returns` names
anything but the declaration's one `out` or sits on a native whose result is neither `bool` nor nothing (the header
reader refuses those shapes first). A facade class no mark names any more is deleted as a mirror no longer described is.

**Facade methods on a mirror.** The class a mark names may be a struct this binding mirrors (`@facade Entity.Destroy`
on a native of the built-in binding, whose `Entity` is the mirror of `Fenrir::Entity`). The method then goes into the
mirror's generated file, after its layout, with the same doc, result, parameters and body as on a facade class, and one
rule says which kind it is: when the declaration's first parameter is `in` that mirror, the method is an instance
method that passes `in this` for it and drops it from its parameters and its `<param>`s (`ChangeError
EntityDestroy(const CallContext&, EngineContext&, const Entity* entity)` gives `public ChangeError Destroy() =>
Native.EntityDestroy(in this);`); otherwise it is `public static`, an `out` of the mirror included (`bool
EntityCreate(..., Entity* entity)`, marked `@param[out]`, gives `public static bool TryCreate(out Entity entity)`). The
mark names no field and no receiver: a native takes the entity it acts on as a pointer to the mirror, which is already
`in` in C#, so the parameter itself says the method is on `this`, and a mark `Class.Method` is what the header reader
accepts today. A static method taking the mirror first is therefore not expressible by a mark and stays hand-written.
The mirror's file names the natives class and the description its methods come from in its header comment; the
hand-written part beside it keeps what wraps a result (a throw on `false`, a property over an `out`). A mark naming a
mirror is refused when its method is named as a field of the mirror, and a mark naming an enum or a tagged union
(neither holds a method) as any other type's name is.

The C++ outputs turn clang-format off, so a formatting check passes them as written.

## Defaults

The names of an SDK (its attributes, interfaces, factories, headers, call context and native-function names) are the
same in every binding of that SDK, so they are stated once, in a **defaults file**, `<Name>.binding-defaults.toml`, that
each binding names with `defaults`. The file holds the configuration's own sections with only the keys that name an SDK
thing:

| Section | Keys a defaults file may state |
| --- | --- |
| `[csharp]` | `component-attribute`, `component-interface`, `read-only-component-interface`, `event-attribute`, `event-interface`, `tagged-union-attribute`, `resource-attribute`, `resource-interface`, `read-only-resource-interface`, `pointer-type`, `usings`, `component-ref-members`, `data-asset-interface`, `data-asset-attribute`, `asset-handle` |
| `[cpp]` | `includes` |
| `[registration]` | `extension`, `make-component`, `make-read-only-component`, `make-event`, `make-shared-struct`, `make-scene-resource`, `make-read-only-scene-resource`, `make-app-resource`, `make-read-only-app-resource` |
| `[tests]` | `includes`, `component` |
| `[natives]` | `context`, `attribute`, `make`, `zero-outputs`, `includes` |

Anything else (a path, a role list, a name of one binding's) fails naming the key. The file's sections are merged into
the binding's before it is read: a section the binding lacks is not added (a binding with no `[registration]` gets none),
a scalar the binding states replaces the default, and a list the binding states comes after the default's entries (the
SDK's includes, then the package's). A binding restating a default, a scalar or a list entry byte for byte, fails with
"already the default from `<file>`; delete it", so a configuration states only what is its own. The generated `using`s
are sorted and never name the file's own namespace, so their order does not depend on which file lists a namespace.
A defaults file has no `defaults` and no `uses` of its own, and a binding whose assembly does not reference the SDK
(a pure math contract, say) names none.

The header reader that writes the natives description reads two keys of a binding's configuration, `[natives] sources`
and `context`, and takes `context` from the defaults file when the binding does not state it; this tool reads every other
key of both files and alone checks what a defaults file may hold.

## Hand-written parts

C# beside a generated mirror is a second `partial` part that adds behaviour only: methods, computed properties,
interfaces, operators. The tool reads every `.cs` file under `[csharp] contract` outside `generated` (and `bin`, `obj`),
and an instance field or auto-property in a part of a generated struct fails the run, naming the file, line, struct and
field: a field there would change the layout the mapping describes. Attributes the mirror already has cannot be added
again; `[nouns]` sets a tagged union's noun.

## Diagnostics

Everything the tool cannot bind fails the run with a message naming the type and field, and nothing is written: an
unknown key in the configuration, a description for another target, a bound type with no `[bound-types]` entry, two
types with one C# name, a tagged union whose default kind is not tag 0 or whose kind is not a struct, a default of a form
the description does not record, a field named as its struct, a hand-written field, an `exclude` naming a type no
description describes or one that a type it binds holds, a `readonly-structs` or `immutable-structs` entry that is not a
described struct, a struct in both `readonly-structs` and `immutable-structs`, a
`private-fields` or `fixed-buffers` entry that is not a field of a described struct, a fixed buffer that is not an array
of numbers or is in a read-only mirror, a component, event, tagged union or resource with no attribute, interface or
(with a registration listing it) factory (each SDK name is needed only by the kind of type that uses it, so a binding
with no components states no component names),
a `read-only` entry that is not a component or resource, a `by-hand` entry that is not a type the registration would
list, an `internal-structs` entry that is not a struct mirrored here or that a public mirror holds, a `wrapper` that is
not a number kind, a type two descriptions describe differently (a struct, tagged union or enum may be described twice, alike, as a binding's
own description holds a package's type; it is bound once, with the role it is selected with), `descriptions` that
differ from the command line's, a `defaults` file that does not exist, is not named `<Name>.binding-defaults.toml`, states
a key a defaults file may not, or gives a default the binding restates, a `[bound-types]` entry a used binding already
gives identically or that two inherited sources give differently, a `uses` entry that does not exist, names no
descriptions or uses itself, a used type that two used bindings mirror, that this binding excludes, names in
`[bound-types]` or selects with another role than the used binding's description does, or that is described with
another layout, and
a native parameter or result it cannot map (above), a `[natives] types` alias no native takes, a `[natives] class`
that is also a mirror's name, a `@facade` mark on a native whose declaration cannot be public (an `internal-structs`
type or a pointer among its parameters or result), two marks giving one class and method the same parameter types, a
facade class named as a used binding's mirror, an enum or tagged union mirrored here, a bound type's C# type or the
`[natives] class`, a mark on a mirror naming one of its fields as the method, a `returns` on a mark that names anything but
the declaration's one `out` or sits on a native whose result is neither `bool` nor nothing, a
`facade` that is not `Class.Method`, a `[stages]` without `[registration]`, with no stage, with a stage that is not a table of `name` and `summary`, with two constants naming one stage, or whose class is named as a mirror, a facade class or the `[natives] class`, a `[tests]` still naming the natives test (`natives-cpp`, `natives-csharp`,
`natives-class`), which the zeroing registration replaced, a `[registration] includes`, which moved to
`[natives] includes` with the declarations it served, or a `[registration] maker` without `[natives]`, whose natives
take no extension state, or whose natives take two.

## Tests

`tests/` (xunit, the `IrisBindingsTests` CTest when `IRIS_BUILD_TESTS` is on): the fixture
(`tests/Fixture/Fixture.api.json`, every kind of field, default and type a description records, read from
`Fixture.hpp`) and its natives (`tests/Fixture/Fixture.natives.json`, a copy of describe-api's, every form of native
parameter) give their committed outputs byte for byte, with a resource of each scope and a read-only one, an internal
mirror, a by-hand type, a type of the binding it uses (`tests/Fixture/Uses`, a binding of Spring alone), and natives
taking text, an enum and wrappers; the five marked `@facade` give two facade parts, one method taking by value what
its declaration takes `in`, one a span, and two of one name told apart by their parameters, and two methods on the
mirror `Body`, one on `this` from a native taking a `const Body*` first and one static from a native filling a
`Body*`, with a mark on a mirror whose native takes it elsewhere giving a static method; the fixture's two stages give their class, in order, with an escaped summary, and the registration's `extension.stages`, and a `[stages]` the binding cannot honour fails saying why; a mark a binding cannot
honour fails naming the native and the mark, and a facade class no mark names is deleted; a changed default changes
exactly its initialiser; the natives header declares each native and the registration function and the
registration declares nothing; a configuration keeping `[registration] includes` is told where they moved; with a
`maker` the header declares it in the function's place and the registration defines it setting the name, state and
assemblies, with `shares` after the contract, and a maker with no natives, no state or two states, or `shares` with no
maker, fails saying so; the registration zeroes a
native's output (and both of a native with two) and nothing of a native with inputs only, an output span or a pointer
read and written, and a native added with an output is declared and registered so; running
twice rewrites nothing and a mirror no longer described is deleted; two data assets, one extending the other, give
their classes, the mirror of the struct only they hold and the class registering their codecs, a reference to a data
asset is its `asset-handle` with no `[bound-types]` entry, and a `data-asset-check` gives each a defaults case; each
diagnostic above; the generated C# compiles
against stand-ins for the SDK (`tests/Checks/Stubs.cs`) and, when FenrirEngine's scripting SDK is beside Iris, against it
with its source generators (`tests/Checks/Sdk`), which alone compiles the data assets' classes and codecs: they need the
SDK's tree. The `BindingDefaults` CTest builds the fixture's C# assembly
(`tests/Checks/Runtime`) and runs the fixture's generated defaults test against it. The fixture is itself a binding, so
the bindings target regenerates its outputs. Its natives' C# class has no bodies without the SDK's generator, so only the
SDK check compiles it and the facade parts that call it (the mirror `Body`'s methods call it too, so the checks without
the SDK compile `tests/Checks/NativeStubs.cs`, a stand-in for the two natives they call, in its place), and its
registration is never compiled: Iris has no extension
to register natives with.
