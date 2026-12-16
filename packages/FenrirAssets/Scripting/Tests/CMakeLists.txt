# The asset store from C#, through the scripting fixture harness: an App with assets installed, its asset root
# FenrirAssets's test fixtures, and scripting running a fixture script assembly that uses the Fenrir.Assets contract
# (spec seam 7). The no-op rules (NoOps.cpp) count warnings given once per native call site per process, so they run in
# declaration order. Both executables load models and images from FenrirAssets's test fixtures.
fenrir_scripting_rules_tests(Assets SOURCES NoOps.cpp TEST_ARGS --order decl)
fenrir_scripting_tests(Assets
    SOURCES
        AssetsScriptingApp.hpp
        Loading.cpp
        Meshes.cpp
        Images.cpp
        Materials.cpp
        Shaders.cpp
        Shapes.cpp
        InstanceLists.cpp
        MeshLods.cpp
        SceneComponents.cpp
        SceneDoors.cpp
        DataAssets.cpp
        CSharpDataAssets.cpp
        CSharpDataAssetReload.cpp
        DataAssetTrees.hpp
        Generated/DataAssetsTestDefaultsTests.cpp
        Generated/DataAssetsTestMappings.hpp
)
# With version 2 of the fixture: its EnchantedWeapon in a changed shape at a moved version, for the reload tests
# (CSharpDataAssetReload.cpp).
fenrir_script_fixture(Assets V2)
# The data asset test package's generated classes (Fixture/DataAssets, from DataAssetsTest.binding.toml) are in the fixture
# too, in a folder of their own since the binding owns every .cs in it.
file(GLOB data_asset_classes CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Fixture/DataAssets/*.cs")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/fixture/Fenrir.AssetsScriptFixture.dll" APPEND
    DEPENDS ${data_asset_classes})
# The data asset tests check C# against the C++ types and registration of FenrirAssets' data asset test package, which
# both real tools wrote.
target_sources(FenrirAssetsScriptingTests PRIVATE ../../Tests/Package/Generated/DataAssetsTestPackageTypes.hpp
                                                  ../../Tests/Package/Generated/DataAssetsTestPackageTypes.cpp)
target_link_libraries(FenrirAssetsScriptingTests PRIVATE FenrirAssetsDataTestPackage)
target_compile_definitions(FenrirAssetsScriptingTests PRIVATE
    FENRIR_ASSETS_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/../../Tests/fixtures")
target_compile_definitions(FenrirAssetsScriptingRulesTests PRIVATE
    FENRIR_ASSETS_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/../../Tests/fixtures")
