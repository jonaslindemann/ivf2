// Package consumer test for ivfproc: noise, a mesh from a distance field, and sampling.

#include <ivfproc/ivfproc.h>

#include <glm/glm.hpp>

int main()
{
    const ivfproc::Noise noise(1);
    const auto mesh =
        ivfproc::meshField([&](glm::vec3 p) { return glm::length(p) - 1.0f + 0.1f * noise.simplex(p * 2.0f); },
                           {glm::vec3(-1.5f), glm::vec3(1.5f)}, glm::ivec3(24));
    const auto points = ivfproc::poissonDisk(glm::vec2(0.0f), glm::vec2(4.0f), 0.5f, 3);
    return !mesh.indices.empty() && !points.empty() ? 0 : 1;
}
