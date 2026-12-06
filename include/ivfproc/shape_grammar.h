#pragma once

/**
 * @file shape_grammar.h
 * @brief A shape grammar for buildings (in the spirit of CGA shape): rules split boxes and faces
 * into smaller shapes until they are filled with geometry or replaced by modules.
 *
 * A shape is an oriented box, its scope, with a symbol. A rule for the symbol replaces the shape
 * with new shapes: split along an axis, repeated tiles, the faces of a box, an extruded
 * footprint, a part of it. Terminal operations add geometry (fill(), roof()) to a mesh per
 * material name, or place a module (insert()) to draw with instancing. Shapes whose symbol has
 * no rule are dropped.
 *
 * @code
 * ivfproc::ShapeGrammar g;
 * using ivfproc::ScopeAxis, ivfproc::SplitSize;
 * g.rule("Lot", [](ivfproc::Shape &s) { s.extrude(s.random().uniform(8.0f, 20.0f), "Mass"); });
 * g.rule("Mass", [](ivfproc::Shape &s) { s.faces({.sides = "Facade", .top = "Roof"}); });
 * g.rule("Facade", [](ivfproc::Shape &s) { s.repeat(ScopeAxis::Y, 3.0f, "Floor"); });
 * g.rule("Floor", [](ivfproc::Shape &s) { s.repeat(ScopeAxis::X, 2.5f, "Tile"); });
 * g.rule("Tile", [](ivfproc::Shape &s) {
 *     s.split(ScopeAxis::X, {{SplitSize::fill(), "Wall"}, {SplitSize::units(1.2f), "Window"}, {SplitSize::fill(), "Wall"}});
 * });
 * g.rule("Wall", [](ivfproc::Shape &s) { s.fill("wall"); });
 * g.rule("Window", [](ivfproc::Shape &s) { s.insert("window"); });
 * g.rule("Roof", [](ivfproc::Shape &s) { s.roof(ivfproc::RoofType::Hip, 30.0f, 0.4f, "roof"); });
 * auto city = g.derive(ivfproc::Scope::footprint({0, 0, 0}, 12.0f, 10.0f), "Lot", seed);
 * // city.meshes["wall"], city.modules["window"] (placements of a module in a unit box)
 * @endcode
 *
 * Scopes: Y is up. A footprint is a flat scope on the ground (size.y = 0); the faces of a box are
 * flat scopes in their local x, y plane with local +Z pointing out of the box (x to the right
 * seen from outside, y up on the sides). Modules are modelled in a unit box: x and y in [0, 1]
 * are stretched over the scope; on flat scopes z stays in model units (depth in front of or
 * behind the face).
 *
 * Outlines: a footprint, a box (as a prism) or a face can have a polygon outline instead of
 * filling its rectangle (Shape::outline(), or derive() with an outline). Extrude, split, repeat,
 * part and inset clip or offset it; faces() makes one side per polygon edge; fill() and roof()
 * follow it (hip roofs on convex outlines; other roof types and concave outlines get flat roofs).
 *
 * Rules can also be written in JSON (ShapeGrammar::parseJson(), see the guide page "Shape
 * Grammars").
 */

#include <ivfproc/random.h>
#include <ivfproc/scatter.h>

#include <ivf/mesh_data.h>
#include <ivf/result.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ivfproc {

/** @brief A local axis of a scope. */
enum class ScopeAxis {
    X,
    Y,
    Z
};

/** @brief An oriented box: a corner, a rotation (its local axes) and a size along them. */
struct Scope {
    glm::vec3 origin{0.0f};                     ///< Corner at local (0, 0, 0).
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f}; ///< Local axes in the world.
    glm::vec3 size{1.0f};                       ///< Extent along the local axes (0 on flat scopes).

    /** @brief A flat scope on the ground (Y up) with its corner at @p corner, turned by @p yawDegrees. */
    [[nodiscard]] static Scope footprint(glm::vec3 corner, float width, float depth, float yawDegrees = 0.0f);

    /** @brief World position of local coordinates (in units, not fractions). */
    [[nodiscard]] glm::vec3 toWorld(glm::vec3 local) const;

    /** @brief Local axis @p axis in the world (unit length). */
    [[nodiscard]] glm::vec3 axis(ScopeAxis axis) const;

    /** @brief World position of the centre. */
    [[nodiscard]] glm::vec3 center() const;
};

/** @brief The size of a part in Shape::split(). */
struct SplitSize {
    enum class Kind {
        Units,    ///< A fixed size.
        Fraction, ///< A fraction of the scope's extent.
        Fill      ///< A share (by weight) of what is left.
    };
    Kind kind{Kind::Fill};
    float value{1.0f};

    [[nodiscard]] static SplitSize units(float size)
    {
        return {Kind::Units, size};
    }
    [[nodiscard]] static SplitSize fraction(float f)
    {
        return {Kind::Fraction, f};
    }
    [[nodiscard]] static SplitSize fill(float weight = 1.0f)
    {
        return {Kind::Fill, weight};
    }
};

/** @brief A part of Shape::split(): its size and its symbol (empty: the part is dropped). */
struct SplitPart {
    SplitSize size;
    std::string symbol;
};

/** @brief Symbols for the faces of a box in Shape::faces() (empty: no shape). */
struct BoxFaces {
    std::string sides{};  ///< All four sides, where front/back/left/right are not given.
    std::string front{};  ///< Local +Z side.
    std::string back{};   ///< Local -Z side.
    std::string left{};   ///< Local -X side.
    std::string right{};  ///< Local +X side.
    std::string top{};    ///< Local +Y (local y of the face runs towards -Z).
    std::string bottom{}; ///< Local -Y.
};

/** @brief Roof shapes for Shape::roof(). */
enum class RoofType {
    Flat,  ///< A slab.
    Gable, ///< Two slopes with the ridge along the longer side, gable ends below.
    Hip,   ///< Slopes on all sides (a pyramid on a square; any convex outline).
    Shed   ///< One slope rising along local y.
};

/** @brief How much of a shape lies inside occluders (Shape::occlusion()). */
enum class Occlusion {
    None,    ///< Nothing.
    Partial, ///< Some of it.
    Full     ///< All of it.
};

/** @brief What ShapeGrammar::derive() produces. */
struct GrammarResult {
    std::map<std::string, ivf::MeshData> meshes;                  ///< Geometry by material name.
    std::map<std::string, std::vector<ScatterInstance>> modules; ///< Module placements by name.
    std::size_t shapes{0};                                        ///< Shapes processed.
    bool truncated{false}; ///< Stopped at the depth or shape limit.
};

class ShapeGrammar;

/**
 * @brief A shape being derived: its scope, symbol and attributes, and the operations a rule
 * uses to replace it. Each operation may be used several times in a rule.
 */
class Shape {
public:
    [[nodiscard]] const Scope &scope() const
    {
        return m_scope;
    }
    [[nodiscard]] glm::vec3 size() const
    {
        return m_scope.size;
    }
    [[nodiscard]] const std::string &symbol() const
    {
        return m_symbol;
    }
    /** @brief Position among the shapes made by the same split, repeat or faces call. */
    [[nodiscard]] int index() const
    {
        return m_index;
    }
    /** @brief Number of shapes made by that call. */
    [[nodiscard]] int count() const
    {
        return m_count;
    }
    /** @brief Derivation depth (the axiom is 0). */
    [[nodiscard]] int depth() const
    {
        return m_depth;
    }
    /** @brief Random numbers for this shape (from the seed and the shape's place in the derivation). */
    [[nodiscard]] Random &random()
    {
        return m_random;
    }

    /** @brief An attribute set by this shape or an ancestor, or @p fallback. */
    [[nodiscard]] float attribute(const std::string &name, float fallback = 0.0f) const;

    /** @brief Set an attribute for this shape and the shapes it makes. */
    void setAttribute(const std::string &name, float value);

    /** @brief A footprint (flat on local y) raised to a box of @p height. */
    void extrude(float height, const std::string &symbol);

    /** @brief Split along @p axis into parts (see SplitSize). */
    void split(ScopeAxis axis, const std::vector<SplitPart> &parts);

    /** @brief As many tiles of about @p size as fit along @p axis (stretched to fill it, at least one). */
    void repeat(ScopeAxis axis, float size, const std::string &symbol);

    /** @brief The faces of a box as flat shapes (index: front 0, right 1, back 2, left 3, top 4, bottom 5). */
    void faces(const BoxFaces &faces);

    /** @brief A part of the scope: local @p offset and @p size in units. */
    void part(glm::vec3 offset, glm::vec3 size, const std::string &symbol);

    /**
     * @brief The scope shrunk by @p amount on each side: x and z of a footprint or a box (a box
     * keeps its height), x and y of a face.
     */
    void inset(float amount, const std::string &symbol);

    /** @brief Continue with the same scope under another symbol. */
    void derive(const std::string &symbol);

    /** @brief Add the scope's geometry (a box, or a quad facing local +Z if flat) to @p material. */
    void fill(const std::string &material);

    /**
     * @brief A roof on a flat, horizontal scope (a footprint or a box's top face): slopes of
     * @p pitchDegrees, eaves reaching @p overhang beyond the scope. Slopes go to @p material,
     * gable ends to @p gableMaterial (default: @p material).
     */
    void roof(RoofType type, float pitchDegrees, float overhang, const std::string &material,
              const std::string &gableMaterial = "");

    /** @brief Place module @p name in the scope (a ScatterInstance in GrammarResult::modules). */
    void insert(const std::string &name);

    /**
     * @brief The outline: a polygon in the scope's plane (x, z of a footprint or a box, x, y of a
     * face), relative to the scope's origin; empty when the shape fills its rectangle.
     */
    [[nodiscard]] const std::vector<glm::vec2> &outline() const
    {
        return m_outline;
    }

    /**
     * @brief A shape with the polygon @p points (in the scope's plane, see outline()) as its
     * outline; its scope is the polygon's bounding rectangle.
     */
    void outline(std::span<const glm::vec2> points, const std::string &symbol);

    /** @brief Make this shape's volume an occluder for occlusion() queries of later shapes. */
    void occluder();

    /**
     * @brief How much of this shape is inside occluders: for a flat shape, points @p distance in
     * front of it are tested (a facade against a neighbouring building), for a box points inside
     * it. Occluders are the shapes that called occluder() before (shapes are derived breadth
     * first, so all shapes of a lower depth), except this shape itself.
     */
    [[nodiscard]] Occlusion occlusion(float distance = 0.1f) const;

private:
    friend class ShapeGrammar;
    struct Context;

    Shape(Context &context, Scope scope, std::string symbol, int depth, std::uint32_t seed);

    void push(const Scope &scope, const std::string &symbol, int index, int count,
              std::vector<glm::vec2> outline = {});
    ivf::MeshData &mesh(const std::string &material);

    Context *m_context;
    Scope m_scope;
    std::string m_symbol;
    int m_index{0};
    int m_count{1};
    int m_depth{0};
    std::uint32_t m_seed{0};
    std::uint32_t m_children{0};
    Random m_random;
    std::vector<std::pair<std::string, float>> m_attributes;
    std::vector<glm::vec2> m_outline;
    std::size_t m_serial{0}; // position in the derivation (tells occluders apart)
};

/** @brief Rules by symbol; derive() applies them to an axiom shape. */
class ShapeGrammar {
public:
    using Rule = std::function<void(Shape &)>;

    /** @brief Set the rule for @p symbol (replacing an earlier one). */
    void rule(const std::string &symbol, Rule rule);

    /** @brief Whether @p symbol has a rule. */
    [[nodiscard]] bool hasRule(const std::string &symbol) const;

    /**
     * @brief Derive from @p axiom with symbol @p symbol. Shapes are processed breadth first; a
     * derivation deeper than @p maxDepth or with more than @p maxShapes shapes stops (truncated).
     */
    [[nodiscard]] GrammarResult derive(const Scope &axiom, const std::string &symbol, std::uint32_t seed = 1,
                                       int maxDepth = 64, std::size_t maxShapes = 2'000'000) const;

    /** @brief Derive from an axiom with a polygon @p outline (see Shape::outline()). */
    [[nodiscard]] GrammarResult derive(const Scope &axiom, std::span<const glm::vec2> outline,
                                       const std::string &symbol, std::uint32_t seed = 1, int maxDepth = 64,
                                       std::size_t maxShapes = 2'000'000) const;

    /**
     * @brief Rules from JSON (format in the guide page "Shape Grammars"): "axiom", "constants"
     * and "rules", each rule a list of operations with numbers or expressions. @p constants
     * replace (or add to) the file's constants, e.g. settings of the application.
     */
    [[nodiscard]] static ivf::Result<ShapeGrammar> parseJson(std::string_view json,
                                                             const std::map<std::string, float> &constants = {});

    /** @brief parseJson() of a file. */
    [[nodiscard]] static ivf::Result<ShapeGrammar> loadJson(const std::string &path,
                                                            const std::map<std::string, float> &constants = {});

    /** @brief The axiom's symbol given in JSON ("axiom"; empty if none). */
    [[nodiscard]] const std::string &axiom() const
    {
        return m_axiom;
    }

private:
    std::map<std::string, Rule> m_rules;
    std::string m_axiom;
};

} // namespace ivfproc
