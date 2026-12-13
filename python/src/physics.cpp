// ivf2.physics: rigid bodies on scene nodes (ivfphysics). The C++ world is wrapped in World,
// which keeps the Python functions of its events (visible to the garbage collector) and calls
// them after each fixed step; step() releases the GIL.

#include "bindings.h"
#include "scene_window.h"
#include "vis.h" // rowsToNumpy()

#include <nanobind/stl/function.h>
#include <nanobind/stl/pair.h>
#include <nanobind/stl/vector.h>

#include <ivf/render_context.h>
#include <ivf/transform_node.h>

#include <ivfphysics/ivfphysics.h>

#include <array>
#include <exception>
#include <functional>
#include <span>
#include <unordered_set>
#include <utility>

namespace phys = ivfphysics;

namespace ivfpy {
namespace {

// --- World -----------------------------------------------------------------------------------------

enum class WorldEvent { Contact, Trigger, JointBreak, Step, Count };

struct World {
    phys::PhysicsWorldPtr world;
    std::array<std::vector<nb::object>, static_cast<size_t>(WorldEvent::Count)> handlers;
    std::array<bool, static_cast<size_t>(WorldEvent::Count)> installed{};
    std::exception_ptr pending; // from a Python function, raised when the step is over

    std::vector<nb::object> &of(WorldEvent event) { return handlers[static_cast<size_t>(event)]; }

    // Called by the engine, without the GIL. After an exception the other functions are skipped.
    template <typename... Args> void emit(WorldEvent event, const Args &...args)
    {
        nb::gil_scoped_acquire gil;
        if (pending)
            return;
        try
        {
            const auto functions = of(event); // a function may add another
            for (const auto &function : functions)
                function(nb::cast(args, nb::rv_policy::copy)...);
        }
        catch (...)
        {
            pending = std::current_exception();
        }
    }

    void raisePending()
    {
        if (pending)
            std::rethrow_exception(std::exchange(pending, nullptr));
    }

    nb::object add(WorldEvent event, nb::object function)
    {
        if (!PyCallable_Check(function.ptr()))
            throw nb::type_error("Expected a function");
        of(event).push_back(function);
        auto &done = installed[static_cast<size_t>(event)];
        if (!std::exchange(done, true)) // the engine calls Python only for events that have functions
            switch (event)
            {
            case WorldEvent::Contact:
                world->setContactCallback([this](const phys::Contact &c) { emit(WorldEvent::Contact, c); });
                break;
            case WorldEvent::Trigger:
                world->setTriggerCallback([this](const phys::TriggerEvent &e) { emit(WorldEvent::Trigger, e); });
                break;
            case WorldEvent::JointBreak:
                world->setJointBreakCallback([this](const phys::JointPtr &j) { emit(WorldEvent::JointBreak, j); });
                break;
            case WorldEvent::Step:
                world->addStepCallback([this](double h) { emit(WorldEvent::Step, h); });
                break;
            default:
                break;
            }
        return function;
    }

    template <typename F> auto run(F &&f)
    {
        decltype(f()) result;
        {
            nb::gil_scoped_release release;
            result = f();
        }
        raisePending();
        return result;
    }
};

int traverseWorld(PyObject *self, visitproc visit, void *arg)
{
    Py_VISIT(Py_TYPE(self));
    if (nb::inst_ready(self))
        for (const auto &list : nb::inst_ptr<World>(self)->handlers)
            for (const auto &function : list)
                Py_VISIT(function.ptr());
    return 0;
}

int clearWorld(PyObject *self)
{
    for (auto &list : nb::inst_ptr<World>(self)->handlers)
        list.clear();
    return 0;
}

PyType_Slot worldSlots[] = {{Py_tp_traverse, reinterpret_cast<void *>(traverseWorld)},
                            {Py_tp_clear, reinterpret_cast<void *>(clearWorld)},
                            {0, nullptr}};

phys::RigidBodyPtr validBody(const phys::RigidBodyPtr &body, const char *name)
{
    if (!body)
        throw nb::value_error((std::string(name) + " is None").c_str());
    if (!body->isValid())
        throw nb::value_error((std::string(name) + " was removed from its world").c_str());
    return body;
}

using Skip = std::optional<std::variant<phys::RigidBodyPtr, std::vector<phys::RigidBodyPtr>>>;

phys::RaycastOptions raycastOptions(float maxDistance, int mask, bool triggers, const Skip &skip,
                                    std::unordered_set<const phys::RigidBody *> &skipped)
{
    phys::RaycastOptions options;
    options.maxDistance = maxDistance;
    options.mask = static_cast<std::uint16_t>(mask);
    options.triggers = triggers;
    if (skip)
    {
        if (const auto *body = std::get_if<phys::RigidBodyPtr>(&*skip))
            skipped.insert(body->get());
        else
            for (const auto &each : std::get<std::vector<phys::RigidBodyPtr>>(*skip))
                skipped.insert(each.get());
        options.skip = [&skipped](const phys::RigidBodyPtr &body) { return skipped.contains(body.get()); };
    }
    return options;
}

nb::object hitOrNone(const phys::RaycastHit &hit)
{
    return hit ? nb::cast(hit, nb::rv_policy::copy) : nb::none();
}

// Bodies and joints are compared by what they are, also after Python made a new wrapper
template <typename Cls> void defIdentity(Cls &cls)
{
    using T = typename Cls::Type;
    cls.def("__eq__", [](const T &self, nb::handle other) {
           return nb::isinstance<T>(other) && &nb::cast<const T &>(other) == &self;
       })
        .def("__hash__", [](const T &self) { return std::hash<const T *>()(&self); });
}

// --- Bindings ----------------------------------------------------------------------------------

void bindEnums(nb::module_ &m)
{
    nb::enum_<phys::BodyType>(m, "BodyType", "How a body moves.")
        .value("STATIC", phys::BodyType::Static, "Never moves (ground, walls).")
        .value("KINEMATIC", phys::BodyType::Kinematic, "Follows its node, which the program moves; pushes others.")
        .value("DYNAMIC", phys::BodyType::Dynamic, "Moved by the simulation; moves its node.");
    nb::enum_<phys::ShapeType>(m, "ShapeType")
        .value("BOX", phys::ShapeType::Box)
        .value("SPHERE", phys::ShapeType::Sphere)
        .value("CAPSULE", phys::ShapeType::Capsule)
        .value("CONVEX_HULL", phys::ShapeType::ConvexHull)
        .value("TRIANGLE_MESH", phys::ShapeType::TriangleMesh)
        .value("COMPOUND", phys::ShapeType::Compound);
    nb::enum_<phys::ContactPhase>(m, "Phase", "Where in its life a contact or overlap is.")
        .value("BEGIN", phys::ContactPhase::Begin)
        .value("STAY", phys::ContactPhase::Stay, "Reported only with World(stay_events=True).")
        .value("END", phys::ContactPhase::End);
    nb::enum_<phys::JointType>(m, "JointType")
        .value("BALL_SOCKET", phys::JointType::BallSocket)
        .value("HINGE", phys::JointType::Hinge)
        .value("SLIDER", phys::JointType::Slider)
        .value("FIXED", phys::JointType::Fixed);
}

void setOffset(phys::Shape &shape, std::optional<glm::vec3> offset, std::optional<glm::quat> rotation)
{
    if (offset || rotation)
        shape.setOffset(offset.value_or(glm::vec3(0.0f)), rotation.value_or(glm::quat(1.0f, 0.0f, 0.0f, 0.0f)));
}

void bindShape(nb::module_ &m)
{
    using S = phys::Shape;
    const auto place = [](phys::ShapePtr shape, std::optional<glm::vec3> offset, std::optional<glm::quat> rotation) {
        setOffset(*shape, offset, rotation);
        return shape;
    };
    nb::class_<S>(m, "Shape",
                  "The geometry a body collides with, in the body's coordinates. Sizes are world units: shapes\n"
                  "are not scaled with the node (from_node() bakes the node's scale in). A shape can be shared\n"
                  "by any number of bodies. offset and offset_rotation place it in the body; the factories\n"
                  "take them as keywords, which is handy for the parts of compound().")
        .def_static(
            "box",
            [place](glm::vec3 halfExtents, std::optional<glm::vec3> offset, std::optional<glm::quat> rotation) {
                if (!(halfExtents.x > 0 && halfExtents.y > 0 && halfExtents.z > 0))
                    throw nb::value_error("The half extents of a box must be positive");
                return place(S::box(halfExtents), offset, rotation);
            },
            "half_extents"_a, nb::kw_only(), "offset"_a = nb::none(), "offset_rotation"_a = nb::none(),
            "A box with half extents (as ivf2.Box): Shape.box((1, 1, 1)) is 2 units wide.")
        .def_static(
            "sphere",
            [place](float radius, std::optional<glm::vec3> offset, std::optional<glm::quat> rotation) {
                if (!(radius > 0))
                    throw nb::value_error("The radius must be positive");
                return place(S::sphere(radius), offset, rotation);
            },
            "radius"_a, nb::kw_only(), "offset"_a = nb::none(), "offset_rotation"_a = nb::none())
        .def_static(
            "capsule",
            [place](float radius, float height, std::optional<glm::vec3> offset, std::optional<glm::quat> rotation) {
                if (!(radius > 0) || height < 0)
                    throw nb::value_error("The radius must be positive and the height not negative");
                return place(S::capsule(radius, height), offset, rotation);
            },
            "radius"_a, "height"_a, nb::kw_only(), "offset"_a = nb::none(), "offset_rotation"_a = nb::none(),
            "A capsule along y; height is the distance between the centres of the caps.")
        .def_static("plane", &S::plane, "normal"_a = glm::vec3(0.0f, 1.0f, 0.0f), "offset"_a = 0.0f,
                    "size"_a = 1000.0f,
                    "Ground through normal * offset, solid below: a box size wide and 1 thick, so fast\n"
                    "bodies do not pass through it.")
        .def_static(
            "convex_hull",
            [place](const ArrayLike &points, std::optional<glm::vec3> offset, std::optional<glm::quat> rotation) {
                return place(unwrap(S::convexHull(toVectors<glm::vec3>(points, "points"))), offset, rotation);
            },
            "points"_a, nb::kw_only(), "offset"_a = nb::none(), "offset_rotation"_a = nb::none(),
            "The convex hull of points (n, 3): at least four, not all in one plane.")
        .def_static(
            "triangle_mesh",
            [](const ArrayLike &positions, const ArrayLike &triangles) {
                auto vertices = toVectors<glm::vec3>(positions, "positions");
                auto faces = toTriangles(triangles, vertices.size());
                return unwrap(S::triangleMesh(vertices, faces));
            },
            "positions"_a, "triangles"_a,
            "Any triangles (n, 3), counter-clockwise seen from outside; for static and kinematic bodies.")
        .def_static(
            "compound",
            [place](const std::vector<phys::ShapePtr> &parts, std::optional<glm::vec3> offset,
                    std::optional<glm::quat> rotation) {
                if (parts.empty())
                    throw nb::value_error("A compound shape needs at least one part");
                return place(S::compound(parts), offset, rotation);
            },
            "parts"_a, nb::kw_only(), "offset"_a = nb::none(), "offset_rotation"_a = nb::none(),
            "Several shapes, each placed by its offset; the mass is spread over them by volume.")
        .def_static(
            "from_node", [](const std::shared_ptr<ivf::TransformNode> &node, bool concave) {
                return unwrap(S::fromNode(node, concave));
            },
            "node"_a, "concave"_a = false,
            "The shape of a node: boxes, spheres and capsules as such, other meshes as their convex hull,\n"
            "or with concave=True their triangles (static bodies). The node's scale is baked in.")
        .def_prop_ro("type", &S::type)
        .def_prop_ro("half_extents", &S::halfExtents)
        .def_prop_ro("radius", &S::radius)
        .def_prop_ro("height", &S::height)
        .def_prop_ro("points", [](const S &self) { return rowsToNumpy(self.points()); },
                     "Hull points or mesh vertices (n, 3).")
        .def_prop_ro(
            "triangles",
            [](const S &self) {
                const auto &faces = self.triangles();
                static const glm::uvec3 none{};
                return nb::steal(numbersToNumpy(faces.empty() ? &none[0] : &faces[0][0], nullptr, faces.size(), 3));
            },
            "Triangles of a triangle mesh (n, 3).")
        .def_prop_ro("parts", &S::parts)
        .def_prop_ro("concave", &S::isConcave)
        .def_prop_ro("volume", &S::volume)
        .def_prop_ro("bounds", &S::bounds, "(min, max) in body coordinates, offset included.")
        .def_prop_rw(
            "offset", &S::offsetPosition, [](S &self, glm::vec3 p) { self.setOffset(p, self.offsetRotation()); },
            "Position in the body; read when the shape is added to a body.")
        .def_prop_rw(
            "offset_rotation", &S::offsetRotation,
            [](S &self, const glm::quat &q) { self.setOffset(self.offsetPosition(), q); },
            "Rotation in the body (x, y, z, w).")
        .def("__repr__", [](const S &self) { return std::string("<Shape ") + phys::toString(self.type()) + ">"; });
}

void bindBody(nb::module_ &m)
{
    using B = phys::RigidBody;
    nb::class_<B> body(m, "RigidBody",
                       "A simulated body on a node, made by World.add(). A dynamic body moves its node; a\n"
                       "kinematic one follows it. Values are those of the latest step, in world coordinates,\n"
                       "so the node should have no transformed parents.");
    defIdentity(body);
    body.def_prop_ro("node", &B::node)
        .def_prop_ro("shape", &B::shape)
        .def_prop_ro("valid", &B::isValid, "False once removed from its world, or the world is gone.")
        .def_prop_rw(
            "type", &B::type, [](B &self, const EnumArg<phys::BodyType> &type) { self.setType(enumValue(type)); },
            "'static', 'kinematic' or 'dynamic' (a triangle mesh cannot be dynamic).")
        .def_prop_rw("position", &B::position, &B::setPosition, "Moving a body teleports it and wakes it.")
        .def_prop_rw("quaternion", &B::rotation, &B::setRotation, "Rotation as (x, y, z, w).")
        .def_prop_rw("linear_velocity", &B::linearVelocity, &B::setLinearVelocity)
        .def_prop_rw("angular_velocity", &B::angularVelocity, &B::setAngularVelocity,
                     "Radians per second around each world axis.")
        .def("velocity_at", &B::velocityAt, "point"_a)
        .def(
            "apply_force",
            [](B &self, glm::vec3 force, std::optional<glm::vec3> at) {
                at ? self.applyForceAt(force, *at) : self.applyForce(force);
            },
            "force"_a, "at"_a = nb::none(),
            "Push during the next step (N), at the centre of mass or at a world point. Forces in\n"
            "World.on_step() act in every step.")
        .def("apply_torque", &B::applyTorque, "torque"_a)
        .def(
            "apply_impulse",
            [](B &self, glm::vec3 impulse, std::optional<glm::vec3> at) {
                at ? self.applyImpulseAt(impulse, *at) : self.applyImpulse(impulse);
            },
            "impulse"_a, "at"_a = nb::none(), "Change the momentum at once (N s).")
        .def_prop_rw("mass", &B::mass, &B::setMass, "0 for static and kinematic bodies.")
        .def_prop_ro("center_of_mass", &B::centerOfMass)
        .def_prop_rw("friction", &B::friction, &B::setFriction)
        .def_prop_rw("bounciness", &B::bounciness, &B::setBounciness, "0 (no bounce) to 1.")
        .def_prop_rw("linear_damping", &B::linearDamping,
                     [](B &self, float value) { self.setDamping(value, self.angularDamping()); })
        .def_prop_rw("angular_damping", &B::angularDamping,
                     [](B &self, float value) { self.setDamping(self.linearDamping(), value); })
        .def_prop_rw("gravity", &B::gravityEnabled, &B::setGravityEnabled, "Whether the world's gravity acts.")
        .def_prop_ro("sleeping", &B::isSleeping)
        .def("wake_up", &B::wakeUp)
        .def_prop_rw("can_sleep", &B::canSleep, &B::setCanSleep)
        .def_prop_rw(
            "category", [](const B &self) { return int(self.collisionCategory()); },
            [](B &self, int bits) { self.setCollisionFilter(static_cast<std::uint16_t>(bits), self.collisionMask()); },
            "Collision category bits; two bodies collide if each one's category is in the other's\n"
            "collides_with.")
        .def_prop_rw(
            "collides_with", [](const B &self) { return int(self.collisionMask()); },
            [](B &self, int bits) {
                self.setCollisionFilter(self.collisionCategory(), static_cast<std::uint16_t>(bits));
            })
        .def_prop_rw("trigger", &B::isTrigger, &B::setTrigger,
                     "A trigger reports overlaps (World.on_trigger()) but nothing collides with it.")
        .def_prop_ro("kinetic_energy", &B::kineticEnergy)
        .def("__repr__", [](const B &self) {
            if (!self.isValid())
                return std::string("<RigidBody removed>");
            const auto node = self.node();
            return std::string("<RigidBody ") + (node && !node->name().empty() ? node->name() + " " : "") +
                   phys::toString(self.shape()->type()) + ">";
        });
}

void bindJoint(nb::module_ &m)
{
    using J = phys::Joint;
    nb::class_<J> joint(m, "Joint",
                        "A constraint between two bodies, or a body and the world, made by World.add_hinge() etc.\n"
                        "Angles are radians, measured from the pose when the joint was made.");
    defIdentity(joint);
    joint.def_prop_ro("type", &J::type)
        .def_prop_ro("body1", &J::body1)
        .def_prop_ro("body2", &J::body2, "None if the joint holds body1 to the world.")
        .def_prop_ro("valid", &J::isValid)
        .def_prop_ro("broken", &J::isBroken, "True after it broke, until World.reset().")
        .def_prop_ro("anchor", &J::anchor)
        .def_prop_ro("axis", &J::axis)
        .def_prop_ro("reaction_force", &J::reactionForce)
        .def_prop_ro("reaction_torque", &J::reactionTorque)
        .def_prop_ro("angle", &J::angle, "Of a hinge, -pi to pi.")
        .def_prop_ro("translation", &J::translation, "Of a slider.")
        .def_prop_ro("cone_angle", &J::coneAngle, "Of a ball and socket joint.")
        .def_prop_rw(
            "limits",
            [](const J &self) -> std::optional<std::pair<float, float>> {
                if (!self.limitsEnabled())
                    return std::nullopt;
                return std::make_pair(self.lowerLimit(), self.upperLimit());
            },
            [](J &self, std::optional<std::pair<float, float>> limits) {
                if (!limits)
                    self.setLimitsEnabled(false);
                else
                {
                    if (!(limits->first <= 0.0f && 0.0f <= limits->second))
                        throw nb::value_error("The limits must contain 0, the pose when the joint was made");
                    self.setLimits(limits->first, limits->second);
                    self.setLimitsEnabled(true);
                }
            },
            "value"_a.none(),
            "(lower, upper) angle of a hinge or translation of a slider, or None for none.")
        .def_prop_rw(
            "cone_limit",
            [](const J &self) -> std::optional<float> {
                if (!self.limitsEnabled())
                    return std::nullopt;
                return self.coneLimit();
            },
            [](J &self, std::optional<float> halfAngle) {
                if (!halfAngle)
                    self.setLimitsEnabled(false);
                else
                {
                    self.setConeLimit(*halfAngle);
                    self.setLimitsEnabled(true);
                }
            },
            "value"_a.none(),
            "Half angle of the cone a ball and socket joint may swing in, or None.")
        .def(
            "set_motor", [](J &self, float speed, float maxForce) { self.setMotor(speed, maxForce); }, "speed"_a,
            "max_force"_a,
            "Drive a hinge (radians/s, torque in N m) or a slider (units/s, force in N); turns the motor on.")
        .def_prop_rw("motor_enabled", &J::motorEnabled, &J::setMotorEnabled)
        .def_prop_ro("motor_speed", &J::motorSpeed)
        .def_prop_ro("max_motor_force", &J::maxMotorForce)
        .def_prop_rw("break_force", &J::breakForce, &J::setBreakForce, "0: never breaks.")
        .def_prop_rw("break_torque", &J::breakTorque, &J::setBreakTorque, "0: never breaks.")
        .def("__repr__", [](const J &self) { return std::string("<Joint ") + phys::toString(self.type()) + ">"; });
}

void bindPhysicsEvents(nb::module_ &m)
{
    nb::class_<phys::ContactPoint>(m, "ContactPoint")
        .def_ro("position", &phys::ContactPoint::position, "On the surface of body1.")
        .def_ro("normal", &phys::ContactPoint::normal, "From body1 towards body2.")
        .def_ro("depth", &phys::ContactPoint::depth);
    nb::class_<phys::Contact>(m, "Contact", "Two bodies touching (World.on_contact()).")
        .def_ro("phase", &phys::Contact::phase)
        .def_ro("body1", &phys::Contact::body1)
        .def_ro("body2", &phys::Contact::body2)
        .def_ro("points", &phys::Contact::points, "Empty for Phase.END.")
        .def_ro("impact_speed", &phys::Contact::impactSpeed, "How fast they met along the normal; for sounds.")
        .def("other", &phys::Contact::other, "body"_a, "The other body, or None if body is in neither.");
    nb::class_<phys::TriggerEvent>(m, "TriggerEvent", "A body entering or leaving a trigger (World.on_trigger()).")
        .def_ro("phase", &phys::TriggerEvent::phase)
        .def_ro("trigger", &phys::TriggerEvent::trigger)
        .def_ro("other", &phys::TriggerEvent::other);
    nb::class_<phys::RaycastHit>(m, "RaycastHit")
        .def_ro("body", &phys::RaycastHit::body)
        .def_ro("point", &phys::RaycastHit::point)
        .def_ro("normal", &phys::RaycastHit::normal)
        .def_ro("distance", &phys::RaycastHit::distance);
    using St = phys::PhysicsStats;
    nb::class_<St>(m, "Stats")
        .def_ro("bodies", &St::bodies)
        .def_ro("dynamic_bodies", &St::dynamicBodies)
        .def_ro("awake_bodies", &St::awakeBodies)
        .def_ro("contacts", &St::contacts)
        .def_ro("contact_points", &St::contactPoints)
        .def_ro("steps_last_update", &St::stepsLastUpdate)
        .def_ro("update_time_ms", &St::updateTimeMs)
        .def_ro("average_update_time_ms", &St::averageUpdateTimeMs);
}

phys::JointDesc jointDesc(bool collideConnected, float breakForce, float breakTorque)
{
    return {.collideConnected = collideConnected, .breakForce = breakForce, .breakTorque = breakTorque};
}

phys::RigidBodyPtr optionalBody(const phys::RigidBodyPtr &body)
{
    return body ? validBody(body, "body2") : nullptr;
}

void bindWorld(nb::module_ &m)
{
    nb::class_<World> world(
        m, "World", nb::type_slots(worldSlots), nb::is_weak_referenceable(),
        "Rigid bodies stepped with a fixed time step; their nodes are shown between the last two steps,\n"
        "so motion is smooth at any frame rate. Call step(dt) in each frame, or attach() it to a window.\n\n"
        "    world = physics.World()\n"
        "    world.add(ground, type='static')\n"
        "    world.add(cube, mass=2.0)\n"
        "    world.attach(window)  # steps in each frame; the left mouse button drags bodies");
    world
        .def(
            "__init__",
            [](World *self, glm::vec3 gravity, double fixedTimeStep, int maxSubSteps, int velocityIterations,
               int positionIterations, bool sleeping, bool interpolate, bool stayEvents) {
                if (!(fixedTimeStep > 0) || maxSubSteps < 1)
                    throw nb::value_error("fixed_time_step and max_sub_steps must be positive");
                new (self) World{phys::PhysicsWorld::create({.gravity = gravity,
                                                              .fixedTimeStep = fixedTimeStep,
                                                              .maxSubSteps = maxSubSteps,
                                                              .velocityIterations = velocityIterations,
                                                              .positionIterations = positionIterations,
                                                              .sleeping = sleeping,
                                                              .interpolate = interpolate,
                                                              .stayEvents = stayEvents})};
            },
            nb::kw_only(), "gravity"_a = glm::vec3(0.0f, -9.81f, 0.0f), "fixed_time_step"_a = 1.0 / 240.0,
            "max_sub_steps"_a = 16, "velocity_iterations"_a = 10, "position_iterations"_a = 5, "sleeping"_a = true,
            "interpolate"_a = true, "stay_events"_a = false)
        .def(
            "add",
            [](World &self, const std::shared_ptr<ivf::TransformNode> &node, const std::optional<phys::ShapePtr> &shape,
               const EnumArg<phys::BodyType> &type, float mass, float friction, float bounciness, float linearDamping,
               float angularDamping, bool gravity, bool canSleep, int category, int collidesWith, bool trigger) {
                if (!node)
                    throw nb::value_error("node is None");
                if (!(mass > 0) || friction < 0 || bounciness < 0 || bounciness > 1)
                    throw nb::value_error("mass must be positive, friction not negative and bounciness 0 to 1");
                const phys::BodyDesc desc{.type = enumValue(type),
                                          .mass = mass,
                                          .friction = friction,
                                          .bounciness = bounciness,
                                          .linearDamping = linearDamping,
                                          .angularDamping = angularDamping,
                                          .gravity = gravity,
                                          .canSleep = canSleep,
                                          .category = static_cast<std::uint16_t>(category),
                                          .collidesWith = static_cast<std::uint16_t>(collidesWith),
                                          .trigger = trigger};
                if (shape && *shape)
                    return self.world->addBody(node, *shape, desc);
                return unwrap(self.world->addBody(node, desc));
            },
            "node"_a, "shape"_a = nb::none(), nb::kw_only(), "type"_a = phys::BodyType::Dynamic, "mass"_a = 1.0f,
            "friction"_a = 0.5f, "bounciness"_a = 0.1f, "linear_damping"_a = 0.0f, "angular_damping"_a = 0.05f,
            "gravity"_a = true, "can_sleep"_a = true, "category"_a = 1, "collides_with"_a = 0xFFFF,
            "trigger"_a = false,
            "A body for a node, starting where the node is. Without a shape it is Shape.from_node(node).\n"
            "Adding a node again replaces its body.")
        .def(
            "remove",
            [](World &self, const std::variant<phys::RigidBodyPtr, phys::JointPtr> &item) {
                if (const auto *body = std::get_if<phys::RigidBodyPtr>(&item))
                    self.world->removeBody(*body);
                else
                    self.world->removeJoint(std::get<phys::JointPtr>(item));
            },
            "item"_a, "Remove a body (with its joints) or a joint. The node stays in the scene.")
        .def("clear", [](World &self) { self.world->clear(); }, "Remove all bodies and joints.")
        .def_prop_ro("bodies", [](const World &self) { return self.world->bodies(); })
        .def_prop_ro("joints", [](const World &self) { return self.world->joints(); })
        .def(
            "body_of", [](const World &self, const std::shared_ptr<ivf::TransformNode> &node) {
                return self.world->bodyOf(node);
            },
            "node"_a, "The body of a node, or None.")
        .def(
            "step", [](World &self, double dt) { return self.run([&] { return self.world->step(dt); }); }, "dt"_a,
            "Advance by dt seconds (times time_scale); returns the number of fixed steps run.")
        .def(
            "step_once",
            [](World &self) {
                self.run([&] {
                    self.world->stepOnce();
                    return 0;
                });
            },
            "One fixed step, also when paused.")
        .def_prop_rw(
            "paused", [](const World &self) { return self.world->isPaused(); },
            [](World &self, bool paused) { self.world->setPaused(paused); })
        .def_prop_rw(
            "time_scale", [](const World &self) { return self.world->timeScale(); },
            [](World &self, double scale) {
                if (scale < 0)
                    throw nb::value_error("time_scale must not be negative");
                self.world->setTimeScale(scale);
            },
            "Below 1: slow motion.")
        .def("reset", [](World &self) { self.world->reset(); },
             "Every body back where it was added, at rest; broken joints mended; time 0.")
        .def_prop_rw(
            "gravity", [](const World &self) { return self.world->gravity(); },
            [](World &self, glm::vec3 gravity) { self.world->setGravity(gravity); })
        .def_prop_ro("time", [](const World &self) { return self.world->time(); }, "Simulated seconds.")
        .def_prop_ro("step_count", [](const World &self) { return self.world->stepCount(); })
        .def_prop_ro("fixed_time_step", [](const World &self) { return self.world->settings().fixedTimeStep; })
        .def_prop_ro("awake_body_count", [](const World &self) { return self.world->awakeBodyCount(); })
        .def_prop_ro("stats", [](const World &self) { return self.world->stats(); })
        .def_prop_ro(
            "contact_points",
            [](const World &self) {
                std::vector<glm::vec3> points;
                for (const auto &point : self.world->contactPoints())
                    points.push_back(point.position);
                return rowsToNumpy(points);
            },
            "Positions (n, 3) of all contact points after the latest step.")
        .def(
            "add_ball_socket",
            [](World &self, const phys::RigidBodyPtr &body1, const phys::RigidBodyPtr &body2, glm::vec3 anchor,
               bool collide, float breakForce, float breakTorque) {
                return self.world->addBallSocketJoint(validBody(body1, "body1"), optionalBody(body2), anchor,
                                                      jointDesc(collide, breakForce, breakTorque));
            },
            "body1"_a, "body2"_a.none(), "anchor"_a, nb::kw_only(), "collide_connected"_a = false,
            "break_force"_a = 0.0f, "break_torque"_a = 0.0f,
            "The bodies share a point (world coordinates) and turn freely about it; with body2 None,\n"
            "body1 hangs from the world there.")
        .def(
            "add_hinge",
            [](World &self, const phys::RigidBodyPtr &body1, const phys::RigidBodyPtr &body2, glm::vec3 anchor,
               glm::vec3 axis, bool collide, float breakForce, float breakTorque) {
                return self.world->addHingeJoint(validBody(body1, "body1"), optionalBody(body2), anchor, axis,
                                                 jointDesc(collide, breakForce, breakTorque));
            },
            "body1"_a, "body2"_a.none(), "anchor"_a, "axis"_a, nb::kw_only(), "collide_connected"_a = false,
            "break_force"_a = 0.0f, "break_torque"_a = 0.0f, "Rotation about an axis through anchor.")
        .def(
            "add_slider",
            [](World &self, const phys::RigidBodyPtr &body1, const phys::RigidBodyPtr &body2, glm::vec3 anchor,
               glm::vec3 axis, bool collide, float breakForce, float breakTorque) {
                return self.world->addSliderJoint(validBody(body1, "body1"), optionalBody(body2), anchor, axis,
                                                  jointDesc(collide, breakForce, breakTorque));
            },
            "body1"_a, "body2"_a.none(), "anchor"_a, "axis"_a, nb::kw_only(), "collide_connected"_a = false,
            "break_force"_a = 0.0f, "break_torque"_a = 0.0f, "Movement along an axis.")
        .def(
            "add_fixed",
            [](World &self, const phys::RigidBodyPtr &body1, const phys::RigidBodyPtr &body2, glm::vec3 anchor,
               bool collide, float breakForce, float breakTorque) {
                return self.world->addFixedJoint(validBody(body1, "body1"), optionalBody(body2), anchor,
                                                 jointDesc(collide, breakForce, breakTorque));
            },
            "body1"_a, "body2"_a.none(), "anchor"_a, nb::kw_only(), "collide_connected"_a = false,
            "break_force"_a = 0.0f, "break_torque"_a = 0.0f, "The bodies move as one, as they are now.")
        .def(
            "raycast",
            [](const World &self, glm::vec3 origin, glm::vec3 direction, float maxDistance, int mask, bool triggers,
               const Skip &skip) {
                std::unordered_set<const phys::RigidBody *> skipped;
                return hitOrNone(self.world->raycast({origin, direction},
                                                     raycastOptions(maxDistance, mask, triggers, skip, skipped)));
            },
            "origin"_a, "direction"_a, nb::kw_only(), "max_distance"_a = 10000.0f, "mask"_a = 0xFFFF,
            "triggers"_a = false, "skip"_a = nb::none(),
            "The nearest body on a ray, or None. skip is a body or a list of bodies to look through.\n"
            "With a window: world.raycast(*window.camera_ray(x, y)).")
        .def(
            "raycast_all",
            [](const World &self, glm::vec3 origin, glm::vec3 direction, float maxDistance, int mask, bool triggers,
               const Skip &skip) {
                std::unordered_set<const phys::RigidBody *> skipped;
                return self.world->raycastAll({origin, direction},
                                              raycastOptions(maxDistance, mask, triggers, skip, skipped));
            },
            "origin"_a, "direction"_a, nb::kw_only(), "max_distance"_a = 10000.0f, "mask"_a = 0xFFFF,
            "triggers"_a = false, "skip"_a = nb::none(), "All bodies on a ray, nearest first.")
        .def(
            "on_contact", [](World &self, nb::object f) { return self.add(WorldEvent::Contact, f); }, "function"_a,
            nb::sig("def on_contact(self, function: typing.Callable[[Contact], typing.Any]) -> typing.Any"),
            "Decorator: function(contact) after each step for contacts that began or ended in it.")
        .def(
            "on_trigger", [](World &self, nb::object f) { return self.add(WorldEvent::Trigger, f); }, "function"_a,
            nb::sig("def on_trigger(self, function: typing.Callable[[TriggerEvent], typing.Any]) -> typing.Any"),
            "Decorator: function(event) when a body enters or leaves a trigger.")
        .def(
            "on_joint_break", [](World &self, nb::object f) { return self.add(WorldEvent::JointBreak, f); },
            "function"_a,
            nb::sig("def on_joint_break(self, function: typing.Callable[[Joint], typing.Any]) -> typing.Any"),
            "Decorator: function(joint) after a step in which a joint broke.")
        .def(
            "on_step", [](World &self, nb::object f) { return self.add(WorldEvent::Step, f); }, "function"_a,
            nb::sig("def on_step(self, function: typing.Callable[[float], typing.Any]) -> typing.Any"),
            "Decorator: function(h) before every fixed step of h seconds: forces applied in it act in\n"
            "that step (springs, wind, thrusters). Called hundreds of times a second: keep it short.")
        .def(
            "draw_debug",
            [](const World &self, Window &window, bool colliders, bool staticBodies, bool contacts, bool velocities,
               bool joints) {
                phys::DebugViewOptions options;
                options.colliders = colliders;
                options.staticBodies = staticBodies;
                options.contacts = contacts;
                options.velocities = velocities;
                options.joints = joints;
                phys::drawDebug(*self.world, *open(window).renderContext()->debugDraw(), options);
            },
            "window"_a, nb::kw_only(), "colliders"_a = true, "static_bodies"_a = true, "contacts"_a = true,
            "velocities"_a = false, "joints"_a = true,
            "Draw shapes, contacts and joints as lines in the window's next frame (call it in each frame).");

    // Python helpers in ivf2._physics
    const auto helper = [&world](const char *name, const char *signature, const char *doc) {
        world.def(
            name,
            [name](nb::handle_t<World> self, const nb::args &args, const nb::kwargs &kwargs) {
                return nb::module_::import_("ivf2._physics").attr(name)(self, *args, **kwargs);
            },
            nb::sig(signature), doc);
    };
    helper("attach",
           "def attach(self, window: _ivf2.SceneWindow, *, drag: bool = True, debug: bool = False) -> DragController | None",
           "Step the world in each frame of a window. With drag the left mouse button drags bodies\n"
           "(the camera keeps the other buttons); debug draws the shapes. Returns the DragController.");

    using D = phys::DragController;
    nb::class_<D>(m, "DragController",
                  "Drags a body: a damped spring pulls the grabbed point towards a target, so the body still\n"
                  "collides and pushes others. Give it rays: drag.grab(*window.camera_ray(x, y)).")
        .def(nb::new_([](const World &world, float frequency, float dampingRatio, float maxAcceleration,
                         float angularDamping) {
                 return D::create(world.world, {.frequency = frequency,
                                                .dampingRatio = dampingRatio,
                                                .maxAcceleration = maxAcceleration,
                                                .angularDamping = angularDamping});
             }),
             "world"_a, nb::kw_only(), "frequency"_a = 5.0f, "damping_ratio"_a = 0.9f, "max_acceleration"_a = 200.0f,
             "angular_damping"_a = 3.0f,
             "frequency (Hz): how fast the body follows; damping_ratio 1: no overshoot;\n"
             "max_acceleration keeps heavy stacks from being flung; angular_damping calms spinning.")
        .def(
            "grab",
            [](D &self, glm::vec3 origin, glm::vec3 direction) { return self.grab(ivf::Ray{origin, direction}); },
            "origin"_a, "direction"_a, "Grab the nearest body on the ray if it is dynamic; False if there is none.")
        .def(
            "drag", [](D &self, glm::vec3 origin, glm::vec3 direction) { self.drag(ivf::Ray{origin, direction}); },
            "origin"_a, "direction"_a, "Move the target to the point of the ray at the grab distance.")
        .def("release", &D::release)
        .def_prop_ro("dragging", &D::isDragging)
        .def_prop_ro("body", &D::body)
        .def_prop_rw("target", &D::target, &D::setTarget)
        .def_prop_ro("anchor", &D::anchor, "The grabbed point on the body.")
        .def_prop_rw("distance", &D::distance, &D::setDistance, "From the ray origin to the target.")
        .def(
            "draw_debug",
            [](const D &self, Window &window) { phys::drawDebug(self, *open(window).renderContext()->debugDraw()); },
            "window"_a, "Draw the spring as a line in the window's next frame.");

    m.def(
        "throw_body",
        [](const phys::RigidBodyPtr &body, glm::vec3 origin, glm::vec3 direction, float speed, glm::vec3 spin) {
            phys::throwBody(validBody(body, "body"), ivf::Ray{origin, direction}, speed, spin);
        },
        "body"_a, "origin"_a, "direction"_a, "speed"_a, "spin"_a = glm::vec3(0.0f),
        "Launch a body from origin along direction:\n"
        "physics.throw_body(ball, *window.camera_ray(x, y), speed=20).");
}

} // namespace

void bindPhysics(nb::module_ &m)
{
    nb::module_ sub = m.def_submodule("physics", "Rigid bodies on scene nodes: worlds, shapes, joints and queries.");
    bindEnums(sub);
    bindShape(sub);
    bindBody(sub);
    bindJoint(sub);
    bindPhysicsEvents(sub);
    bindWorld(sub);
}

} // namespace ivfpy
