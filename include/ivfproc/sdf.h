#pragma once

/**
 * @file sdf.h
 * @brief Signed distance fields: shapes built from primitives and operators, evaluated on the
 * CPU, meshed, or ray marched on the GPU from generated GLSL.
 *
 * An Sdf is negative inside a shape, positive outside and (for most operators) the distance to
 * the surface. Sdf values are small immutable expression trees: cheap to copy and safe to use
 * from several threads, so they can be captured by ProceduralNode jobs.
 *
 * @code
 * using ivfproc::Sdf;
 * Sdf body = Sdf::roundedBox({1.0f, 0.6f, 0.6f}, 0.1f);
 * Sdf hole = Sdf::cylinder(0.35f, 2.0f).rotated(glm::angleAxis(glm::half_pi<float>(), glm::vec3(1, 0, 0)));
 * Sdf shape = smoothSubtract(body, hole, 0.05f) | Sdf::sphere(0.5f).translated({1.2f, 0.0f, 0.0f});
 *
 * auto mesh = ivfproc::meshSdf(shape, {.resolution = 96});              // marching cubes
 * auto sharp = ivfproc::meshSdf(shape, {.method = ivfproc::SdfMesher::DualContouring});
 * @endcode
 */

#include <ivfproc/field.h>
#include <ivfproc/noise.h>

#include <ivf/mesh_data.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <memory>
#include <string>
#include <vector>

namespace ivfproc {

struct SdfNode; // the tree's nodes (sdf.cpp)

/** @brief A metaball for Sdf::metaballs(). */
struct Metaball {
    glm::vec3 center{0.0f};
    float radius{1.0f}; ///< Radius of influence; a lone ball's surface is somewhat smaller.
};

/**
 * @brief A signed distance field: a shape as an expression tree.
 *
 * Build shapes from the static primitives and combine them with the operators (|, &, -,
 * smoothUnion(), ...) and the member functions that return transformed copies. All are cheap.
 *
 * Exactness: primitives, unions, translations, rotations and uniform scaling give true
 * distances; intersections, subtractions, smooth operators, twist, bend, displacement and
 * metaballs give bounds or estimates. Meshing only needs the sign; ray marching uses a smaller
 * step where the field is not exact.
 */
class Sdf {
public:
    /** @brief The empty shape (no surface: +infinity everywhere). */
    Sdf();

    // ---- Primitives (centred at the origin) ----------------------------------------------

    [[nodiscard]] static Sdf sphere(float radius);
    /** @brief Box with half extents @p halfExtents. */
    [[nodiscard]] static Sdf box(glm::vec3 halfExtents);
    /** @brief Box with edges rounded by @p radius (outer size stays @p halfExtents). */
    [[nodiscard]] static Sdf roundedBox(glm::vec3 halfExtents, float radius);
    /** @brief Torus in the XZ plane: ring radius @p major, tube radius @p minor. */
    [[nodiscard]] static Sdf torus(float major, float minor);
    /** @brief Capsule from @p a to @p b with radius @p radius. */
    [[nodiscard]] static Sdf capsule(glm::vec3 a, glm::vec3 b, float radius);
    /** @brief Capped cylinder along Y: radius, half height. */
    [[nodiscard]] static Sdf cylinder(float radius, float halfHeight);
    /** @brief Capped cone along Y: base radius at y = -height/2, tip at y = +height/2. */
    [[nodiscard]] static Sdf cone(float radius, float height);
    /** @brief Half space below the plane dot(n, p) = offset (n normalised). */
    [[nodiscard]] static Sdf plane(glm::vec3 normal, float offset = 0.0f);
    /** @brief Metaballs (blobby field, Wyvill falloff): the surface where the field reaches @p threshold. */
    [[nodiscard]] static Sdf metaballs(std::vector<Metaball> balls, float threshold = 0.5f);

    // ---- Transformed copies --------------------------------------------------------------

    [[nodiscard]] Sdf translated(glm::vec3 offset) const;
    [[nodiscard]] Sdf rotated(const glm::quat &rotation) const;
    /** @brief Uniform scale (keeps distances exact). */
    [[nodiscard]] Sdf scaled(float factor) const;
    /** @brief Twisted around Y by @p radiansPerUnit (radians per unit of height). */
    [[nodiscard]] Sdf twisted(float radiansPerUnit) const;
    /** @brief Bent in the XY plane: the X axis curves upwards by @p curvature. */
    [[nodiscard]] Sdf bent(float curvature) const;
    /** @brief Repeated infinitely with period @p spacing (0 in an axis: not repeated). */
    [[nodiscard]] Sdf repeated(glm::vec3 spacing) const;
    /** @brief Repeated @p count times per axis (odd counts are centred on the origin). */
    [[nodiscard]] Sdf repeated(glm::vec3 spacing, glm::ivec3 count) const;
    /** @brief A shell of thickness @p thickness around the surface (hollow). */
    [[nodiscard]] Sdf shell(float thickness) const;
    /** @brief The surface moved outwards by @p radius (rounds edges, grows the shape). */
    [[nodiscard]] Sdf rounded(float radius) const;
    /**
     * @brief Surface displaced by fractal noise: distance minus amplitude * fbm(p).
     * The GPU preview uses the first displacement's noise table for all.
     */
    [[nodiscard]] Sdf displaced(const Noise &noise, float amplitude, const FractalSettings &settings = {}) const;

    // ---- Evaluation ----------------------------------------------------------------------

    /** @brief The signed distance at @p p. */
    [[nodiscard]] float operator()(glm::vec3 p) const;

    /** @brief The field's gradient at @p p (central differences with step @p h). */
    [[nodiscard]] glm::vec3 gradient(glm::vec3 p, float h = 1e-3f) const;

    /** @brief Unit normal at @p p (the normalised gradient). */
    [[nodiscard]] glm::vec3 normal(glm::vec3 p) const;

    /** @brief A box that contains the surface (empty for the empty shape; huge if repeated infinitely). */
    [[nodiscard]] Bounds bounds() const;

    /** @brief False for the empty shape. */
    [[nodiscard]] bool valid() const;

    /** @brief True if the tree repeats infinitely (meshing then needs explicit bounds). */
    [[nodiscard]] bool unbounded() const;

    /**
     * @brief GLSL of the field: a function `float <name>(vec3 p)` with its helpers. Prepend
     * ivfproc::noise_glsl if the tree contains displacements. Used by SdfPreview.
     */
    [[nodiscard]] std::string glsl(const std::string &name = "ivfSdf") const;

    /** @brief True if the tree displaces by noise (its GLSL needs noise_glsl). */
    [[nodiscard]] bool usesNoise() const;

    /** @brief The first displacement's noise seed (for the GPU preview's noise table). */
    [[nodiscard]] std::uint32_t noiseSeed() const;

    // ---- Combinations --------------------------------------------------------------------

    friend Sdf operator|(const Sdf &a, const Sdf &b); ///< Union.
    friend Sdf operator&(const Sdf &a, const Sdf &b); ///< Intersection.
    friend Sdf operator-(const Sdf &a, const Sdf &b); ///< a minus b.
    friend Sdf smoothUnion(const Sdf &a, const Sdf &b, float k);
    friend Sdf smoothIntersect(const Sdf &a, const Sdf &b, float k);
    friend Sdf smoothSubtract(const Sdf &a, const Sdf &b, float k);

private:
    explicit Sdf(std::shared_ptr<const SdfNode> node);
    std::shared_ptr<const SdfNode> m_node;
};

/** @brief Union of @p a and @p b. */
Sdf operator|(const Sdf &a, const Sdf &b);
/** @brief Intersection of @p a and @p b. */
Sdf operator&(const Sdf &a, const Sdf &b);
/** @brief @p a with @p b cut away. */
Sdf operator-(const Sdf &a, const Sdf &b);
/** @brief Union blended over a distance of about @p k. */
Sdf smoothUnion(const Sdf &a, const Sdf &b, float k);
/** @brief Intersection blended over about @p k. */
Sdf smoothIntersect(const Sdf &a, const Sdf &b, float k);
/** @brief Subtraction blended over about @p k. */
Sdf smoothSubtract(const Sdf &a, const Sdf &b, float k);

/** @brief How meshSdf() builds the surface. */
enum class SdfMesher {
    MarchingCubes,  ///< Smooth surfaces; edges and corners are rounded off at the cell size.
    DualContouring, ///< Places vertices on the surface's features: sharp edges and corners stay sharp.
};

/** @brief Options of meshSdf(). */
struct SdfMeshOptions {
    SdfMesher method{SdfMesher::MarchingCubes};
    int resolution{64};                              ///< Cells along the longest side of the bounds.
    Bounds bounds{glm::vec3(0.0f), glm::vec3(0.0f)}; ///< Region to mesh; empty (the default): the Sdf's bounds.
    float padding{0.05f};                            ///< Bounds grown by this fraction of their size.
    float creaseAngle{40.0f};                        ///< DualContouring: edges sharper than this get split normals.
    float tolerance{0.0f}; ///< DualContouring: > 0 merges cells (octree-like) while the surface stays this close: fewer triangles on flat parts.
};

/** @brief A mesh of the surface of @p sdf (its zero set). */
[[nodiscard]] ivf::MeshData meshSdf(const Sdf &sdf, const SdfMeshOptions &options = {});

/**
 * @brief Dual contouring of a field sampled on a grid of @p resolution points over @p bounds,
 * with @p gradient for the normals (Hermite data). Negative inside. The field is sampled on
 * several threads: it must be safe to call concurrently.
 *
 * Vertices are placed on sharp edges and corners, also on corners that poke into a cell without
 * a grid point inside (from the surface points nearest the cells' corners; exact for distance
 * fields). With @p tolerance > 0, blocks of 2 x 2 x 2 cells, then of blocks (up to 32 cells
 * across), share one vertex where it fits all their planes within @p tolerance: adaptive
 * resolution, with fewer triangles on flat parts. Parts thinner than the tolerance may be lost.
 */
[[nodiscard]] ivf::MeshData dualContour(const ScalarFunction &field,
                                        const std::function<glm::vec3(glm::vec3)> &gradient, const Bounds &bounds,
                                        glm::ivec3 resolution, float creaseAngle = 40.0f, float tolerance = 0.0f);

} // namespace ivfproc
