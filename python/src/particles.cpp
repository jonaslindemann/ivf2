// Particles and the flow field that moves them. All particles are arrays in Python: a function
// called for each of them would be too slow.

#include "node_args.h"

#include <nanobind/stl/pair.h>

#include <ivf/flow_field.h>
#include <ivf/particle_system.h>

#include <algorithm>

namespace ivfpy {

namespace {

using P = ivf::ParticleSystem;
using F = ivf::FlowField;
using Range = std::pair<float, float>;
using Box = std::pair<glm::vec3, glm::vec3>;

auto particleFields()
{
    return std::make_tuple(
        IVFPY_FIELD(P, "emit_rate", emitRate, setEmitRate),
        field<P, Range>(
            "lifetime", [](P &self) { return Range(self.minLifetime(), self.maxLifetime()); },
            [](P &self, const Range &range) { self.setLifetime(range.first, range.second); },
            "(shortest, longest) in seconds."),
        field<P, Box>(
            "initial_velocity", [](P &self) { return Box(self.minInitialVelocity(), self.maxInitialVelocity()); },
            [](P &self, const Box &range) { self.setInitialVelocity(range.first, range.second); },
            "(lowest, highest) velocity; each particle starts with one between them."),
        IVFPY_FIELD(P, "gravity", gravity, setGravity), IVFPY_FIELD_AS(P, Color, "start_color", startColor, setStartColor),
        IVFPY_FIELD_AS(P, Color, "end_color", endColor, setEndColor),
        IVFPY_FIELD(P, "start_size", startSize, setStartSize), IVFPY_FIELD(P, "end_size", endSize, setEndSize),
        IVFPY_FIELD(P, "billboard", billboard, setBillboard),
        IVFPY_FIELD(P, "texture", particleTexture, setTexture));
}

auto flowFields()
{
    return std::make_tuple(
        IVFPY_FIELD(F, "scale", scale, setScale), IVFPY_FIELD(F, "strength", strength, setStrength),
        IVFPY_FIELD(F, "octaves", octaves, setOctaves), IVFPY_FIELD(F, "lacunarity", lacunarity, setLacunarity),
        IVFPY_FIELD(F, "gain", gain, setGain), IVFPY_FIELD(F, "time_scale", timeScale, setTimeScale),
        IVFPY_FIELD(F, "offset", offset, setOffset), IVFPY_FIELD(F, "time", time, setTime));
}

// One vector of each live particle as an array (n, 3)
template <auto Member> auto vectorProperty(nb::class_<P, ivf::Node> &cls, const char *name, const char *doc)
{
    cls.def_prop_rw(
        name,
        [](P &self) {
            const auto particles = self.particles();
            std::vector<glm::vec3> values(particles.size());
            std::transform(particles.begin(), particles.end(), values.begin(), [](const auto &p) { return p.*Member; });
            return nb::steal(numbersToNumpy(reinterpret_cast<const float *>(values.data()), nullptr, values.size(), 3));
        },
        [name](P &self, const ArrayLike &values) {
            const auto vectors = toVectors<glm::vec3>(values, name);
            const auto particles = self.particles();
            if (vectors.size() != particles.size())
                throw nb::value_error((std::string(name) + " has " + std::to_string(vectors.size()) + " rows, not " +
                                       std::to_string(particles.size()) + " for the live particles")
                                          .c_str());
            for (size_t i = 0; i < vectors.size(); ++i)
                particles[i].*Member = vectors[i];
        },
        nb::for_getter(nb::sig((std::string("def ") + name + "(self) -> numpy.typing.NDArray").c_str())), doc);
}

// The velocity at points (n, 3), or at one point
nb::object flowVelocity(const F &self, const ArrayLike &points)
{
    const nb::object array = nb::module_::import_("numpy").attr("asarray")(points);
    const bool one = nb::cast<int>(array.attr("ndim")) == 1;
    auto vectors = toVectors<glm::vec3>(one ? array.attr("reshape")(1, -1) : array, "points");
    {
        nb::gil_scoped_release release;
        for (auto &each : vectors)
            each = self.sampleVelocity(each);
    }
    if (one)
        return nb::cast(vectors[0]);
    return nb::steal(numbersToNumpy(reinterpret_cast<const float *>(vectors.data()), nullptr, vectors.size(), 3));
}

} // namespace

void bindParticles(nb::module_ &m)
{
    nb::class_<P, ivf::Node> particles(
        m, "ParticleSystem",
        "Many small glowing pictures that are born, move and fade. Call update() in each frame.\n\n"
        "positions and velocities hold all live particles, so NumPy can move them.");
    std::apply(
        [&](const auto &...f) {
            particles.def(nb::new_([f...](int maxParticles,
                                          std::optional<typename std::decay_t<decltype(f)>::Value>... values) {
                              if (maxParticles < 1)
                                  throw nb::value_error("max_particles must be at least 1");
                              auto object = P::create(maxParticles);
                              (applyField(*object, f, values), ...);
                              return object;
                          }),
                          "max_particles"_a = 10000, nb::kw_only(), (nb::arg(f.keyword()) = nb::none())...);
        },
        particleFields());
    defProperties(particles, particleFields());
    vectorProperty<&P::Particle::position>(particles, "positions",
                                           "Of the live particles, as a copy; assign an array of the same size to move them.");
    vectorProperty<&P::Particle::velocity>(particles, "velocities", "Of the live particles, as a copy; can be assigned.");
    particles.def_prop_ro("max_particles", &P::maxParticles)
        .def("__len__", &P::aliveCount)
        .def("__bool__", [](const P &) { return true; }) // also without live particles
        .def_prop_ro("playing", &P::isPlaying)
        .def("start", &P::start, "Create emit_rate particles per second from now on.")
        .def("stop", &P::stop, "Create no more particles; those that live go on.")
        .def("emit", &P::emit, "count"_a = 1, "Create particles now.")
        .def("update", &P::update, "dt"_a, nb::call_guard<nb::gil_scoped_release>(),
             "Move all particles by a time in seconds, and create and remove some.")
        .def("emit_from_point", &P::setEmitFromPoint, "position"_a)
        .def("emit_from_sphere", &P::setEmitFromSphere, "center"_a, "radius"_a)
        .def("emit_from_box", &P::setEmitFromBox, "minimum"_a, "maximum"_a, "New particles start inside this box.");

    nb::class_<F> flow(m, "FlowField", "Swirling velocities everywhere in space, made of noise without sources or sinks.");
    defConstructor(flow, &F::create, flowFields());
    defProperties(flow, flowFields());
    flow.def("velocity", &flowVelocity, "points"_a, nb::sig("def velocity(self, points: ArrayLike) -> numpy.typing.NDArray"),
             "The velocity at points (n, 3), or at one point.")
        .def(
            "steer",
            [](const std::shared_ptr<F> &self, P &system, float blendRate) {
                // As FlowField::applyToParticleSystem(), which does not keep the field
                system.setUpdateFunction([self, blendRate](P::Particle &p, float dt) {
                    p.velocity = glm::mix(p.velocity, self->sampleVelocity(p.position), std::min(1.0f, blendRate * dt));
                    p.position += p.velocity * dt;
                });
            },
            "particles"_a, "blend_rate"_a = 5.0f,
            "Let particles follow the field instead of gravity. They take its velocity within about\n"
            "1 / blend_rate seconds.");
}

} // namespace ivfpy
