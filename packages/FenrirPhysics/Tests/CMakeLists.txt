# FenrirPhysics's tests: the App driven one frame at a time with a chosen delta, against real Jolt (ADR-0010: no fake
# backend). No window, no .NET.
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/FenrirCatch2.cmake")
fenrir_add_catch2()

add_executable(FenrirPhysicsTests PublicHeaders.cpp Bodies.cpp Shapes.cpp Worlds.cpp Materials.cpp CollisionLayers.cpp
                                  Threading.cpp Queries.cpp Forces.cpp Interpolation.cpp Events.cpp Hierarchy.cpp
                                  DebugLines.cpp Joints.cpp JointCollisions.cpp JointSettings.cpp JointState.cpp
                                  JointBreaking.cpp JointEdges.cpp JointMoves.cpp MotionTests.cpp Characters.cpp
                                  CharacterShapes.cpp CharacterPoses.cpp CharacterSwitching.cpp CharacterPlatforms.cpp
                                  CharacterPushes.cpp CharacterDebugLines.cpp CharacterSlopes.cpp CharacterAmongBodies.cpp
                                  CharacterContacts.cpp Vehicles.cpp VehiclePoses.cpp VehicleSettings.cpp VehicleGearbox.cpp
                                  VehicleDifferentials.cpp VehicleSwitching.cpp VehicleRebuilds.cpp
                                  VehicleDebugLines.cpp VehicleGround.cpp VehicleParking.cpp VehicleMotorcycles.cpp
                                  VehicleTrailers.cpp VehicleTracks.cpp VehicleDrivers.cpp ConfigDescription.cpp
                                  CharacterTest.hpp VehicleTest.hpp
                                  PhysicsProbe.hpp)
target_link_libraries(FenrirPhysicsTests PRIVATE FenrirPhysics Catch2::Catch2WithMain)
# PhysicsConfig read from a project file through FenrirAssets's Project (ADR-0084).
target_sources(FenrirPhysicsTests PRIVATE ProjectFile.cpp)
target_link_libraries(FenrirPhysicsTests PRIVATE FenrirAssets)
target_compile_definitions(FenrirPhysicsTests
                           PRIVATE FENRIR_PHYSICS_PROJECT_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/physics.project.json5")
add_test(NAME FenrirPhysics COMMAND FenrirPhysicsTests)
set_tests_properties(FenrirPhysics PROPERTIES TIMEOUT 600) # a deadlocked step fails rather than hangs

# Reading a JointKind as the wrong kind asserts, which ends the process: a program of its own, checked by the assert's
# message. Only where asserts are compiled in.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    add_executable(JointKindWrongView JointKindWrongView.cpp)
    target_link_libraries(JointKindWrongView PRIVATE FenrirPhysics)
    add_test(NAME FenrirPhysics-JointKindWrongViewAsserts COMMAND JointKindWrongView)
    set_tests_properties(FenrirPhysics-JointKindWrongViewAsserts PROPERTIES
        PASS_REGULAR_EXPRESSION "JointKind::As: the joint is a different kind" TIMEOUT 60)
    add_executable(VehicleKindWrongView VehicleKindWrongView.cpp)
    target_link_libraries(VehicleKindWrongView PRIVATE FenrirPhysics)
    add_test(NAME FenrirPhysics-VehicleKindWrongViewAsserts COMMAND VehicleKindWrongView)
    set_tests_properties(FenrirPhysics-VehicleKindWrongViewAsserts PROPERTIES
        PASS_REGULAR_EXPRESSION "VehicleKind::As: the vehicle is a different kind" TIMEOUT 60)
endif()

# Its registration against its description: each described type, default-constructed through its registered
# description, holds the defaults api/FenrirPhysics.api.json records (tools/generate-type-registry writes the test).
target_sources(FenrirPhysicsTests PRIVATE Generated/FenrirPhysicsTypesDefaultsTests.cpp)
target_link_libraries(FenrirPhysicsTests PRIVATE FenrirTypesTesting)
