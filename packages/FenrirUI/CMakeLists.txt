# FenrirUI: UI roots of elements laid out by Yoga flexbox behind the layout bridge and painted every frame through
# FenrirPainter into each root's 2D target (ADR-0063, ADR-0064, ADR-0066). Yoga is linked PRIVATE and included by
# src/LayoutBridge.cpp only, so no Yoga type reaches a public header. A root on a window reads its size from FenrirWindow
# and submits to FenrirRenderer's overlay, both linked PRIVATE too. Built with FENRIR_ENABLE_UI, which needs the renderer.
# It registers its described types with FenrirTypes' type registry (ADR-0074), through the generated registration
# it compiles, so it links FenrirTypes PUBLIC: the generated header, public, gives a game Describe<T>.
add_subdirectory(libs)

# The default stylesheet, embedded as one raw string literal, which MSVC holds to 16380 bytes. Configure reads it again
# when it changes.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/Resources/default.css" FENRIR_UI_DEFAULT_STYLESHEET)
string(LENGTH "${FENRIR_UI_DEFAULT_STYLESHEET}" FENRIR_UI_DEFAULT_STYLESHEET_LENGTH)
if(FENRIR_UI_DEFAULT_STYLESHEET_LENGTH GREATER 16000)
    message(FATAL_ERROR "FenrirUI: Resources/default.css is over 16000 bytes; split its embedded literal")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/default.css")
configure_file(src/DefaultStylesheet.cpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/DefaultStylesheet.cpp" @ONLY)

add_library(FenrirUI STATIC
    include/FenrirUI/Controls.hpp
    include/FenrirUI/Element.hpp
    include/FenrirUI/ElementId.hpp
    include/FenrirUI/Markup.hpp
    include/FenrirUI/Style.hpp
    include/FenrirUI/Stylesheet.hpp
    include/FenrirUI/UIEvent.hpp
    include/FenrirUI/UI.hpp
    include/FenrirUI/UIImageTarget.hpp
    include/FenrirUI/UIRoot.hpp
    include/FenrirUI/UITarget.hpp
    include/FenrirUI/UIWorldTarget.hpp
    include/FenrirUI/WindowCursor.hpp

    src/AttributeValues.hpp
    src/BoxPainting.cpp
    src/BoxPainting.hpp
    src/Cascade.cpp
    src/Cascade.hpp
    src/Controls.cpp
    src/DefaultStylesheet.cpp.in
    "${CMAKE_CURRENT_BINARY_DIR}/generated/DefaultStylesheet.cpp"
    src/ElementGeometry.cpp
    src/ElementGeometry.hpp
    src/ElementText.cpp
    src/ElementText.hpp
    src/HotReload.cpp
    src/InputRouting.cpp
    src/InputRouting.hpp
    src/LayoutBridge.cpp
    src/LayoutBridge.hpp
    src/Markup.cpp
    src/Rects.hpp
    src/Scrolling.cpp
    src/Scrolling.hpp
    src/Style.cpp
    src/StyleAnimation.cpp
    src/StyleAnimation.hpp
    src/StyleFiles.cpp
    src/StyleFiles.hpp
    src/StyleValues.cpp
    src/StyleValues.hpp
    src/Stylesheet.cpp
    src/UI.cpp
    src/UIImageTarget.cpp
    src/UIRoot.cpp
    src/UIRootState.hpp
    src/UITarget.cpp
    src/UIWorldTarget.cpp
    src/Utf8.hpp
)
target_include_directories(FenrirUI PUBLIC include PRIVATE src)
target_link_libraries(FenrirUI PUBLIC FenrirPainter FenrirInput FenrirApp FenrirAssets
                               PRIVATE FenrirYoga FenrirWindow FenrirRenderer)

# Its shared types (ADR-0042): `cmake --build <dir> --target fenrir-describe-api` regenerates api/FenrirUI.api.json,
# which is committed.
fenrir_describe_api(FenrirUI api/FenrirUI.api.toml)
# Its type registration (ADR-0074), generated from that description: `cmake --build <dir> --target
# fenrir-generate-type-registry` regenerates include/FenrirUI/Generated/ and src/Generated/.
fenrir_generate_type_registry(FenrirUI api/FenrirUI.api.toml)
target_sources(FenrirUI PRIVATE include/FenrirUI/Generated/FenrirUITypes.hpp src/Generated/FenrirUITypes.cpp)
target_link_libraries(FenrirUI PUBLIC FenrirTypes)

# Tests that use Catch2: only with -DFENRIR_BUILD_TESTS=ON (see the root CMakeLists.txt). The test support library,
# FenrirUITestSupport, is built with them, for the UI scripting tests and UIDemo's tests too.
if(FENRIR_BUILD_TESTS)
    add_subdirectory(Tests/Support)
    add_subdirectory(Tests)
endif()
