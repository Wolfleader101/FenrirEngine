# The demo scaffold's tests: a demo app on the null backend with no window, its input fed through the input feed and
# the App driven one frame at a time, or run as a smoke run.
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/FenrirCatch2.cmake")
fenrir_add_catch2()

add_executable(FenrirDemoScaffoldTests DemoTestApp.hpp SmokeRuns.cpp SceneList.cpp FreeFlyCamera.cpp DemoUIKit.cpp
    DemoPanel.cpp DemoSwitches.cpp DemoTutorials.cpp DemoSlots.cpp Helpers.cpp DemoProject.cpp)
target_link_libraries(FenrirDemoScaffoldTests PRIVATE FenrirDemoScaffold FenrirDebugDraw Catch2::Catch2WithMain)
# The smoke run's round-trip comparison (src/DemoRoundTrip.hpp), a seam the tests need, kept out of the scaffold's
# public header.
target_include_directories(FenrirDemoScaffoldTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../src")
add_test(NAME FenrirDemoScaffold COMMAND FenrirDemoScaffoldTests)
# RendererDemo's shipped project file, whose fields a run's logged stack shows.
target_compile_definitions(FenrirDemoScaffoldTests PRIVATE
    FENRIR_RENDERER_DEMO_PROJECT="${CMAKE_CURRENT_SOURCE_DIR}/../../RendererDemo/RendererDemo.project.json5")
# An app's packages installed from the project, as PhysicsDemo installs FenrirPhysics, where physics is built.
if(TARGET FenrirPhysics)
    target_link_libraries(FenrirDemoScaffoldTests PRIVATE FenrirPhysics)
    target_compile_definitions(FenrirDemoScaffoldTests PRIVATE FENRIR_DEMO_TESTS_PHYSICS=1)
endif()
# The script assembly's resolution beside the executable (src/DemoScripting.hpp).
if(FENRIR_ENABLE_SCRIPTING)
    target_link_libraries(FenrirDemoScaffoldTests PRIVATE FenrirCore)
endif()
# With scripting built the scaffold links it, so the tests need what it loads at run time beside them.
if(FENRIR_ENABLE_SCRIPTING)
    fenrir_deploy_scripting(FenrirDemoScaffoldTests EXTENSIONS ${FENRIR_DEMO_SCRIPTING_EXTENSIONS})
endif()
