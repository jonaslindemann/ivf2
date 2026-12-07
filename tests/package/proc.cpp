// Package consumer test for ivfproc: noise, a mesh from a distance field, sampling, an L-system
// plant, a shape grammar (also from JSON: nlohmann-json is a private dependency), Catmull-Clark,
// tiles and voxels, and growth (reaction-diffusion, differential growth, aggregation).

#include <ivfproc/ivfproc.h>

#include <glm/glm.hpp>
#include <span>

int main()
{
    const ivfproc::Noise noise(1);
    const auto mesh =
        ivfproc::meshField([&](glm::vec3 p) { return glm::length(p) - 1.0f + 0.1f * noise.simplex(p * 2.0f); },
                           {glm::vec3(-1.5f), glm::vec3(1.5f)}, glm::ivec3(24));
    const auto points = ivfproc::poissonDisk(glm::vec2(0.0f), glm::vec2(4.0f), 0.5f, 3);

    auto system = ivfproc::LSystem::parse("axiom: X\nX -> F[+X][-X]FX\nF -> FF");
    if (!system)
        return 1;
    auto modules = system->derive(3);
    if (!modules)
        return 1;
    auto plant = ivfproc::interpret(*modules);
    ivfproc::pipeModel(plant, 0.02f);
    const auto wood = ivfproc::branchMesh(plant);

    ivfproc::ShapeGrammar grammar;
    grammar.rule("Lot", [](ivfproc::Shape &s) { s.extrude(6.0f, "Mass"); });
    grammar.rule("Mass", [](ivfproc::Shape &s) { s.fill("wall"); });
    const auto building = grammar.derive(ivfproc::Scope::footprint(glm::vec3(0.0f), 4.0f, 3.0f), "Lot");

    const auto json = ivfproc::ShapeGrammar::parseJson(
        R"json({"rules": {"Lot": [{"extrude": 6, "symbol": "Mass"}], "Mass": [{"fill": "wall"}]}})json");
    if (!json)
        return 1;
    const auto fromJson = json->derive(ivfproc::Scope::footprint(glm::vec3(0.0f), 4.0f, 3.0f), "Lot");
    const auto smooth = ivfproc::subdivideCatmullClark(fromJson.meshes.at("wall"), 1);

    ivfproc::WfcTileSet tiles;
    tiles.add({.name = "grass", .sockets = {"g", "g", "", "", "g", "g"}});
    tiles.add({.name = "road", .sockets = {"r", "r", "", "", "g", "g"}, .rotations = 2});
    ivfproc::WfcSettings settings;
    settings.size = {6, 1, 6};
    const auto tiling = ivfproc::solveTiles(tiles, settings);
    ivfproc::VoxelGrid voxels({2, 2, 2});
    voxels.set({0, 0, 0}, 1);
    const auto blocks = ivfproc::greedyMesh(voxels);

    ivfproc::ReactionDiffusion rd(32, 32);
    rd.seedRandom(3, 3.0f, 1);
    rd.step(10);
    ivfproc::DifferentialGrowth growth({{1, 0, 0}, {0, 0, 1}, {-1, 0, 0}, {0, 0, -1}}, true);
    growth.step(5);
    const auto tube = ivfproc::curveMesh(growth.points(), true, 0.05f);
    const glm::vec3 seed(0.0f);
    ivfproc::Dla dla(std::span<const glm::vec3>(&seed, 1));
    dla.grow(20);

    return !mesh.indices.empty() && !points.empty() && !wood.indices.empty() && building.meshes.contains("wall") &&
                   !smooth.indices.empty() && tiling.has_value() && blocks.indices.size() == 12u &&
                   rd.iterations() == 10 && !tube.indices.empty() && dla.cluster().points.size() == 21u
               ? 0
               : 1;
}
