// PhysicsConfig read from a project file (ADR-0084): Project::Get<T> fills it over its code defaults, through the
// description FenrirPhysics generates, its collision layers as a list of nested structs.

#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "FenrirAssets/Project.hpp"
#include "FenrirPhysics/Generated/FenrirPhysicsTypes.hpp"
#include "FenrirPhysics/Physics.hpp"
#include "PhysicsTestApp.hpp"

TEST_CASE("A project file fills PhysicsConfig over its code defaults", "[physics][project]")
{
    std::vector<std::string> warnings;
    std::vector<std::string> errors;
    PhysicsTest::SilentLogger logger(&warnings, &errors);
    Fenrir::Project project = Fenrir::Project::Load(FENRIR_PHYSICS_PROJECT_FIXTURE, {}, logger);

    const Fenrir::PhysicsConfig config = project.Get<Fenrir::PhysicsConfig>();

    INFO("the file reads with no diagnostic");
    REQUIRE(project.Diagnostics().empty());
    INFO("a number and a bool");
    REQUIRE(config.maxBodies == 1024);
    REQUIRE_FALSE(config.interpolate);
    INFO("the collision layers, each a struct, one leaving its mask at the default");
    REQUIRE(config.collisionLayers.size() == 2);
    REQUIRE(config.collisionLayers[0].name == "Static");
    REQUIRE(config.collisionLayers[0].mask == 2);
    REQUIRE(config.collisionLayers[1].name == "Moving");
    REQUIRE(config.collisionLayers[1].mask == ~0u);
    INFO("a field the file leaves keeps its default");
    REQUIRE(config.maxContacts == 10240);
}
