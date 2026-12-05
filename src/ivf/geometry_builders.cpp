#include <ivf/geometry_builders.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <utility>

// Procedural meshes for ivf2's primitives. Written for ivf2 from the standard parametric
// formulas (MIT, like the rest of ivf2).

namespace ivf::geometry {

namespace {

constexpr double Pi = std::numbers::pi;

/**
 * Collects vertices and triangles; orients each triangle by its vertex normals.
 *
 * The builders below give texture coordinates with v growing upwards on the surface. ivf2 loads
 * images top row first (v = 0 is the top of the image), so vertex() stores (u, 1 - v) unless
 * `imageRows` is false.
 */
class Builder {
public:
    explicit Builder(MeshData &mesh, bool imageRows = true) : m_mesh(mesh), m_imageRows(imageRows)
    {}

    std::uint32_t vertex(const glm::dvec3 &p, const glm::dvec3 &n, const glm::dvec2 &t)
    {
        const double len = glm::length(n);
        m_mesh.positions.emplace_back(p);
        m_mesh.normals.emplace_back(len > 0.0 ? n / len : glm::dvec3(0.0, 1.0, 0.0));
        m_mesh.texCoords.emplace_back(m_imageRows ? glm::dvec2(t.x, 1.0 - t.y) : t);
        return static_cast<std::uint32_t>(m_mesh.positions.size() - 1);
    }

    std::uint32_t count() const
    {
        return static_cast<std::uint32_t>(m_mesh.positions.size());
    }

    /// Adds a triangle wound counter-clockwise around its vertex normals; skips degenerate ones.
    void triangle(std::uint32_t a, std::uint32_t b, std::uint32_t c)
    {
        const glm::vec3 &pa = m_mesh.positions[a];
        const glm::vec3 &pb = m_mesh.positions[b];
        const glm::vec3 &pc = m_mesh.positions[c];
        // Degenerate (poles, apexes): coinciding corners, or corners on one line. Not a test of
        // the cross product against zero: with fused multiply-add (e.g. AppleClang on ARM)
        // cross(v, v) is not exactly zero.
        if (pa == pb || pb == pc || pa == pc)
            return;
        const glm::vec3 e1 = pb - pa;
        const glm::vec3 e2 = pc - pa;
        const glm::vec3 g = glm::cross(e1, e2);
        if (glm::length(g) <= 1e-6f * glm::length(e1) * glm::length(e2))
            return;
        const glm::vec3 n = m_mesh.normals[a] + m_mesh.normals[b] + m_mesh.normals[c];
        if (glm::dot(g, n) < 0.0f)
            std::swap(b, c);
        m_mesh.indices.emplace_back(a, b, c);
    }

    /// Quad a-b-c-d (in order around it) as two triangles.
    void quad(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d)
    {
        triangle(a, b, c);
        triangle(a, c, d);
    }

    /// Triangles for a grid of (rows + 1) x (cols + 1) vertices stored row by row from `first`.
    void grid(std::uint32_t first, int rows, int cols)
    {
        const auto stride = static_cast<std::uint32_t>(cols + 1);
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < cols; ++c)
            {
                const std::uint32_t i = first + static_cast<std::uint32_t>(r) * stride + static_cast<std::uint32_t>(c);
                quad(i, i + 1, i + stride + 1, i + stride);
            }
    }

private:
    MeshData &m_mesh;
    bool m_imageRows;
};

int atLeastOne(int n)
{
    return std::max(n, 1);
}

/// Values this close to zero are zero (poles, apexes), so coinciding vertices are exactly equal.
double snap(double x)
{
    return std::abs(x) < 1e-12 ? 0.0 : x;
}

/// One row of a surface of revolution: distance from the axis, height, normal in the
/// (radial, y) plane and the v texture coordinate.
struct ProfilePoint {
    double r;
    double y;
    double nr;
    double ny;
    double v;
};

/**
 * Turns profile rows around the Y axis. u runs 1 -> 0 with the angle for surfaces seen from
 * outside (so a texture reads left to right there) and 0 -> 1 for surfaces seen from inside.
 */
void revolve(Builder &b, const std::vector<ProfilePoint> &rows, int slices, double start, double sweep,
             bool seenFromOutside = true)
{
    const std::uint32_t first = b.count();
    for (const auto &row : rows)
        for (int j = 0; j <= slices; ++j)
        {
            const double f = static_cast<double>(j) / slices;
            const double a = start + sweep * f;
            const double c = snap(std::cos(a));
            const double s = snap(std::sin(a));
            b.vertex({row.r * c, row.y, row.r * s}, {row.nr * c, row.ny, row.nr * s},
                     {seenFromOutside ? 1.0 - f : f, row.v});
        }
    b.grid(first, static_cast<int>(rows.size()) - 1, slices);
}

/// Flat ring (or disk with inner = 0) at height y facing +Y (up) or -Y, planar texture mapping
/// over a circle of radius uvRadius seen from the side the normal points to.
void annulus(Builder &b, double y, double inner, double outer, int rings, int slices, double start, double sweep,
             bool up, double uvRadius)
{
    const std::uint32_t first = b.count();
    const double scale = uvRadius > 0.0 ? 0.5 / uvRadius : 0.0;
    for (int k = 0; k <= rings; ++k)
    {
        const double r = inner + (outer - inner) * k / rings;
        for (int j = 0; j <= slices; ++j)
        {
            const double a = start + sweep * j / slices;
            const double x = snap(r * std::cos(a));
            const double z = snap(r * std::sin(a));
            // Seen from above, right is +X and up is -Z; seen from below, up is +Z.
            const glm::dvec2 uv{0.5 + x * scale, up ? 0.5 - z * scale : 0.5 + z * scale};
            b.vertex({x, y, z}, {0.0, up ? 1.0 : -1.0, 0.0}, uv);
        }
    }
    b.grid(first, rings, slices);
}

/// A box face: outward normal and the right/up directions of its texture seen from outside.
struct Face {
    glm::dvec3 normal;
    glm::dvec3 right;
    glm::dvec3 up;
};

const std::array<Face, 6> BoxFaces{{
    {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}},
    {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
    {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}},
    {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}},
    {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},
    {{0, 0, -1}, {-1, 0, 0}, {0, 1, 0}},
}};

/// Index (0, 1, 2) of the axis a unit direction lies along.
int axisOf(const glm::dvec3 &d)
{
    return d.x != 0.0 ? 0 : (d.y != 0.0 ? 1 : 2);
}

/// Sample positions across one axis of a rounded box face, from -(extent + radius) to
/// +(extent + radius): the rounded bands give equal angle steps (0..45 degrees on this face, the
/// neighbouring face covers the rest), the flat part equal steps.
std::vector<double> roundedSamples(double extent, double radius, int bandSteps, int flatSegments)
{
    std::vector<double> s;
    for (int k = bandSteps; k >= 1; --k)
        s.push_back(-extent - radius * std::tan(Pi / 4.0 * k / bandSteps));
    for (int j = 0; j <= flatSegments; ++j)
        s.push_back(-extent + 2.0 * extent * j / flatSegments);
    for (int k = 1; k <= bandSteps; ++k)
        s.push_back(extent + radius * std::tan(Pi / 4.0 * k / bandSteps));
    return s;
}

} // namespace

MeshData box(const glm::dvec3 &halfExtents, const glm::ivec3 &segments)
{
    MeshData mesh;
    Builder b(mesh);
    for (const auto &face : BoxFaces)
    {
        const int ra = axisOf(face.right);
        const int ua = axisOf(face.up);
        const int cols = atLeastOne(segments[ra]);
        const int rows = atLeastOne(segments[ua]);
        const glm::dvec3 centre = face.normal * halfExtents[axisOf(face.normal)];
        const std::uint32_t first = b.count();
        for (int r = 0; r <= rows; ++r)
            for (int c = 0; c <= cols; ++c)
            {
                const double u = static_cast<double>(c) / cols;
                const double v = static_cast<double>(r) / rows;
                const glm::dvec3 p = centre + face.right * ((2.0 * u - 1.0) * halfExtents[ra]) +
                                     face.up * ((2.0 * v - 1.0) * halfExtents[ua]);
                b.vertex(p, face.normal, {u, v});
            }
        b.grid(first, rows, cols);
    }
    return mesh;
}

MeshData roundedBox(const glm::dvec3 &halfExtents, double radius, int slices, const glm::ivec3 &segments)
{
    if (radius <= 0.0)
        return box(halfExtents, segments);

    MeshData mesh;
    Builder b(mesh);
    const int bandSteps = std::max(1, (atLeastOne(slices) + 1) / 2);
    const glm::dvec3 outer = halfExtents + radius;
    for (const auto &face : BoxFaces)
    {
        const int na = axisOf(face.normal);
        const int ra = axisOf(face.right);
        const int ua = axisOf(face.up);
        const auto rs = roundedSamples(halfExtents[ra], radius, bandSteps, atLeastOne(segments[ra]));
        const auto us = roundedSamples(halfExtents[ua], radius, bandSteps, atLeastOne(segments[ua]));
        const std::uint32_t first = b.count();
        for (double vq : us)
            for (double uq : rs)
            {
                // Point on the outer box, pulled onto the rounded surface around the inner box.
                const glm::dvec3 q = face.normal * outer[na] + face.right * uq + face.up * vq;
                const glm::dvec3 c = glm::clamp(q, -halfExtents, halfExtents);
                const glm::dvec3 n = glm::normalize(q - c);
                const glm::dvec2 uv{(uq + outer[ra]) / (2.0 * outer[ra]), (vq + outer[ua]) / (2.0 * outer[ua])};
                b.vertex(c + n * radius, n, uv);
            }
        b.grid(first, static_cast<int>(us.size()) - 1, static_cast<int>(rs.size()) - 1);
    }
    return mesh;
}

MeshData sphere(double radius, int slices, int segments, double sliceStart, double sliceSweep,
                double segmentStart, double segmentSweep)
{
    slices = atLeastOne(slices);
    segments = atLeastOne(segments);
    std::vector<ProfilePoint> rows;
    for (int i = 0; i <= segments; ++i)
    {
        const double f = static_cast<double>(i) / segments;
        const double a = segmentStart + segmentSweep * f;
        const double s = snap(std::sin(a));
        const double c = snap(std::cos(a));
        rows.push_back({radius * s, radius * c, s, c, 1.0 - f});
    }
    MeshData mesh;
    Builder b(mesh);
    revolve(b, rows, slices, sliceStart, sliceSweep);
    return mesh;
}

MeshData capsule(double radius, double halfLength, int slices, int segments, int rings, double start, double sweep)
{
    slices = atLeastOne(slices);
    segments = atLeastOne(segments);
    rings = atLeastOne(rings);
    const double total = 2.0 * (halfLength + radius);
    auto row = [&](double r, double y, double nr, double ny) {
        return ProfilePoint{r, y, nr, ny, total > 0.0 ? (y + halfLength + radius) / total : 0.0};
    };

    std::vector<ProfilePoint> rows;
    for (int i = 0; i <= rings; ++i) // top hemisphere, pole to equator
    {
        const double a = Pi / 2.0 * i / rings;
        const double s = snap(std::sin(a));
        const double c = snap(std::cos(a));
        rows.push_back(row(radius * s, halfLength + radius * c, s, c));
    }
    for (int k = 1; k <= segments; ++k) // cylinder
        rows.push_back(row(radius, halfLength - 2.0 * halfLength * k / segments, 1.0, 0.0));
    for (int i = 1; i <= rings; ++i) // bottom hemisphere, equator to pole
    {
        const double a = Pi / 2.0 + Pi / 2.0 * i / rings;
        const double s = snap(std::sin(a));
        const double c = snap(std::cos(a));
        rows.push_back(row(radius * s, -halfLength + radius * c, s, c));
    }
    MeshData mesh;
    Builder b(mesh);
    revolve(b, rows, slices, start, sweep);
    return mesh;
}

MeshData cylinder(double radius, double halfHeight, int slices, int segments, double start, double sweep,
                  bool capped, int rings)
{
    slices = atLeastOne(slices);
    segments = atLeastOne(segments);
    std::vector<ProfilePoint> rows;
    for (int k = 0; k <= segments; ++k)
    {
        const double f = static_cast<double>(k) / segments;
        rows.push_back({radius, halfHeight - 2.0 * halfHeight * f, 1.0, 0.0, 1.0 - f});
    }
    MeshData mesh;
    Builder b(mesh);
    revolve(b, rows, slices, start, sweep);
    if (capped)
    {
        rings = atLeastOne(rings);
        annulus(b, halfHeight, 0.0, radius, rings, slices, start, sweep, true, radius);
        annulus(b, -halfHeight, 0.0, radius, rings, slices, start, sweep, false, radius);
    }
    return mesh;
}

MeshData cone(double radius, double halfHeight, int slices, int segments, double start, double sweep, bool capped,
              int rings)
{
    slices = atLeastOne(slices);
    segments = atLeastOne(segments);
    // The side's outward normal is perpendicular to the slope (radius, -2 * halfHeight).
    const glm::dvec2 n = glm::normalize(glm::dvec2(2.0 * halfHeight, radius));
    std::vector<ProfilePoint> rows;
    for (int k = 0; k <= segments; ++k)
    {
        const double f = static_cast<double>(k) / segments;
        rows.push_back({radius * f, halfHeight - 2.0 * halfHeight * f, n.x, n.y, 1.0 - f});
    }
    MeshData mesh;
    Builder b(mesh);
    revolve(b, rows, slices, start, sweep);
    if (capped)
        annulus(b, -halfHeight, 0.0, radius, atLeastOne(rings), slices, start, sweep, false, radius);
    return mesh;
}

MeshData tube(double radius, double innerRadius, double halfHeight, int slices, int segments, double start,
              double sweep, bool capped, int rings)
{
    slices = atLeastOne(slices);
    segments = atLeastOne(segments);
    std::vector<ProfilePoint> outerRows;
    std::vector<ProfilePoint> innerRows;
    for (int k = 0; k <= segments; ++k)
    {
        const double f = static_cast<double>(k) / segments;
        const double y = halfHeight - 2.0 * halfHeight * f;
        outerRows.push_back({radius, y, 1.0, 0.0, 1.0 - f});
        innerRows.push_back({innerRadius, y, -1.0, 0.0, 1.0 - f});
    }
    MeshData mesh;
    Builder b(mesh);
    revolve(b, outerRows, slices, start, sweep);
    revolve(b, innerRows, slices, start, sweep, false);
    if (capped)
    {
        rings = atLeastOne(rings);
        annulus(b, halfHeight, innerRadius, radius, rings, slices, start, sweep, true, radius);
        annulus(b, -halfHeight, innerRadius, radius, rings, slices, start, sweep, false, radius);
    }
    return mesh;
}

MeshData disk(double radius, double innerRadius, int slices, int rings, double start, double sweep)
{
    MeshData mesh;
    Builder b(mesh);
    annulus(b, 0.0, innerRadius, radius, atLeastOne(rings), atLeastOne(slices), start, sweep, true, radius);
    return mesh;
}

MeshData plane(double halfWidth, double halfDepth, int xSegments, int zSegments)
{
    xSegments = atLeastOne(xSegments);
    zSegments = atLeastOne(zSegments);
    MeshData mesh;
    Builder b(mesh);
    // Rows run from +Z to -Z so v grows towards -Z (texture upright seen from above).
    for (int r = 0; r <= zSegments; ++r)
        for (int c = 0; c <= xSegments; ++c)
        {
            const double u = static_cast<double>(c) / xSegments;
            const double v = static_cast<double>(r) / zSegments;
            b.vertex({(2.0 * u - 1.0) * halfWidth, 0.0, (1.0 - 2.0 * v) * halfDepth}, {0.0, 1.0, 0.0}, {u, v});
        }
    b.grid(0, zSegments, xSegments);
    return mesh;
}

MeshData dodecahedron(double radius, int segments, int rings)
{
    segments = atLeastOne(segments);
    rings = atLeastOne(rings);
    const double phi = std::numbers::phi;
    const double iphi = 1.0 / phi;

    // The 20 corners: (+-1, +-1, +-1) and the cyclic permutations of (0, +-1/phi, +-phi).
    std::vector<glm::dvec3> corners;
    for (int i = 0; i < 8; ++i)
        corners.emplace_back(i & 1 ? -1.0 : 1.0, i & 2 ? -1.0 : 1.0, i & 4 ? -1.0 : 1.0);
    for (int i = 0; i < 4; ++i)
    {
        const double a = i & 1 ? -iphi : iphi;
        const double c = i & 2 ? -phi : phi;
        corners.emplace_back(0.0, a, c);
        corners.emplace_back(a, c, 0.0);
        corners.emplace_back(c, 0.0, a);
    }
    for (auto &p : corners)
        p *= radius / std::sqrt(3.0);

    // The 12 face normals point at the corners of the dual icosahedron: the cyclic
    // permutations of (+-1, 0, +-phi).
    std::vector<glm::dvec3> normals;
    for (int i = 0; i < 4; ++i)
    {
        const double a = i & 1 ? -1.0 : 1.0;
        const double c = i & 2 ? -phi : phi;
        normals.push_back(glm::normalize(glm::dvec3(a, 0.0, c)));
        normals.push_back(glm::normalize(glm::dvec3(c, a, 0.0)));
        normals.push_back(glm::normalize(glm::dvec3(0.0, c, a)));
    }

    // Orientation: a face centred on (phi, 0, 1), as ivf2's Dodecahedron has always had
    for (auto &p : corners)
        std::swap(p.x, p.z);
    for (auto &n : normals)
        std::swap(n.x, n.z);

    MeshData mesh;
    Builder b(mesh);
    for (const auto &n : normals)
    {
        // The five corners farthest along the normal, ordered around it.
        std::vector<glm::dvec3> face = corners;
        std::partial_sort(face.begin(), face.begin() + 5, face.end(),
                          [&](const glm::dvec3 &l, const glm::dvec3 &r) { return glm::dot(l, n) > glm::dot(r, n); });
        face.resize(5);
        glm::dvec3 centre(0.0);
        for (const auto &p : face)
            centre += p / 5.0;
        const glm::dvec3 e1 = glm::normalize(face[0] - centre);
        const glm::dvec3 e2 = glm::cross(n, e1);
        std::sort(face.begin(), face.end(), [&](const glm::dvec3 &l, const glm::dvec3 &r) {
            return std::atan2(glm::dot(l - centre, e2), glm::dot(l - centre, e1)) <
                   std::atan2(glm::dot(r - centre, e2), glm::dot(r - centre, e1));
        });

        // Texture frame seen from outside: up is +Y projected onto the face (+Z for faces
        // whose normal is nearly vertical).
        glm::dvec3 up = glm::dvec3(0.0, 1.0, 0.0) - n * n.y;
        if (glm::length(up) < 0.3)
            up = glm::dvec3(0.0, 0.0, -1.0) - n * -n.z;
        up = glm::normalize(up);
        const glm::dvec3 right = glm::cross(up, n);
        const double faceRadius = glm::length(face[0] - centre);

        // Each of the five sectors (centre, edge) as a grid: rings from the centre, segments
        // along the edge.
        for (int e = 0; e < 5; ++e)
        {
            const glm::dvec3 &p0 = face[e];
            const glm::dvec3 &p1 = face[(e + 1) % 5];
            const std::uint32_t first = b.count();
            for (int k = 0; k <= rings; ++k)
                for (int j = 0; j <= segments; ++j)
                {
                    const glm::dvec3 edge = p0 + (p1 - p0) * (static_cast<double>(j) / segments);
                    const glm::dvec3 p = centre + (edge - centre) * (static_cast<double>(k) / rings);
                    const glm::dvec3 d = p - centre;
                    b.vertex(p, n,
                             {0.5 + glm::dot(d, right) / (2.0 * faceRadius), 0.5 + glm::dot(d, up) / (2.0 * faceRadius)});
                }
            b.grid(first, rings, segments);
        }
    }
    return mesh;
}

MeshData torus(double minorRadius, double majorRadius, int slices, int segments)
{
    slices = atLeastOne(slices);
    segments = atLeastOne(segments);
    MeshData mesh;
    Builder b(mesh);
    for (int i = 0; i <= slices; ++i) // around the tube, starting at the top
    {
        const double fv = static_cast<double>(i) / slices;
        const double psi = Pi / 2.0 - 2.0 * Pi * fv;
        const double cp = snap(std::cos(psi));
        const double sp = snap(std::sin(psi));
        for (int j = 0; j <= segments; ++j) // around the Y axis
        {
            const double fu = static_cast<double>(j) / segments;
            const double theta = 2.0 * Pi * fu;
            const double ct = snap(std::cos(theta));
            const double st = snap(std::sin(theta));
            const double r = majorRadius + minorRadius * cp;
            b.vertex({r * ct, minorRadius * sp, r * st}, {cp * ct, sp, cp * st}, {1.0 - fu, 1.0 - fv});
        }
    }
    b.grid(0, slices, segments);
    return mesh;
}

MeshData icoSphere(double radius, int subdivisions)
{
    const double phi = std::numbers::phi;
    std::vector<glm::dvec3> points;
    for (int i = 0; i < 4; ++i)
    {
        const double a = i & 1 ? -1.0 : 1.0;
        const double c = i & 2 ? -phi : phi;
        points.push_back(glm::normalize(glm::dvec3(0.0, a, c)));
        points.push_back(glm::normalize(glm::dvec3(a, c, 0.0)));
        points.push_back(glm::normalize(glm::dvec3(c, 0.0, a)));
    }

    // The 20 faces: triples of mutually adjacent corners (edge length 2 before normalising).
    const double edge = 2.0 / std::sqrt(1.0 + phi * phi);
    std::vector<std::array<std::uint32_t, 3>> faces;
    auto adjacent = [&](std::uint32_t a, std::uint32_t c) {
        return std::abs(glm::length(points[a] - points[c]) - edge) < 1e-6;
    };
    for (std::uint32_t a = 0; a < 12; ++a)
        for (std::uint32_t c = a + 1; c < 12; ++c)
            for (std::uint32_t d = c + 1; d < 12; ++d)
                if (adjacent(a, c) && adjacent(c, d) && adjacent(a, d))
                    faces.push_back({a, c, d});

    for (int s = 0; s < std::max(subdivisions, 0); ++s)
    {
        std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint32_t> midpoints;
        auto midpoint = [&](std::uint32_t a, std::uint32_t c) {
            const auto key = std::minmax(a, c);
            if (auto it = midpoints.find(key); it != midpoints.end())
                return it->second;
            points.push_back(glm::normalize(points[a] + points[c]));
            const auto index = static_cast<std::uint32_t>(points.size() - 1);
            midpoints.emplace(key, index);
            return index;
        };
        std::vector<std::array<std::uint32_t, 3>> next;
        for (const auto &f : faces)
        {
            const std::uint32_t ab = midpoint(f[0], f[1]);
            const std::uint32_t bc = midpoint(f[1], f[2]);
            const std::uint32_t ca = midpoint(f[2], f[0]);
            next.push_back({f[0], ab, ca});
            next.push_back({f[1], bc, ab});
            next.push_back({f[2], ca, bc});
            next.push_back({ab, bc, ca});
        }
        faces = std::move(next);
    }

    // Spherical texture coordinates; triangles across the seam get their own copies of the
    // vertices on the u = 0 side with u + 1, so the texture does not wrap backwards.
    auto uv = [](const glm::dvec3 &p) {
        double u = 1.0 - (std::atan2(p.z, p.x) / (2.0 * Pi) + 0.5);
        return glm::dvec2(u, 1.0 - std::acos(std::clamp(p.y, -1.0, 1.0)) / Pi);
    };
    MeshData mesh;
    Builder b(mesh);
    for (const auto &p : points)
        b.vertex(p * radius, p, uv(p));
    for (const auto &f : faces)
    {
        std::array<std::uint32_t, 3> v = f;
        std::array<double, 3> u{};
        for (int i = 0; i < 3; ++i)
            u[i] = mesh.texCoords[v[i]].x;
        if (*std::max_element(u.begin(), u.end()) - *std::min_element(u.begin(), u.end()) > 0.5)
            for (int i = 0; i < 3; ++i)
                if (u[i] < 0.5)
                {
                    const glm::dvec3 p = points[v[i]];
                    v[i] = b.vertex(p * radius, p, uv(p) + glm::dvec2(1.0, 0.0));
                }
        b.triangle(v[0], v[1], v[2]);
    }
    return mesh;
}

MeshData lathe(const std::vector<glm::dvec2> &profile, int slices, double start, double sweep)
{
    MeshData mesh;
    if (profile.size() < 2)
        return mesh;

    std::vector<double> length(profile.size(), 0.0);
    for (std::size_t i = 1; i < profile.size(); ++i)
        length[i] = length[i - 1] + glm::length(profile[i] - profile[i - 1]);

    std::vector<ProfilePoint> rows;
    for (std::size_t i = 0; i < profile.size(); ++i)
    {
        const glm::dvec2 &prev = profile[i > 0 ? i - 1 : i];
        const glm::dvec2 &next = profile[i + 1 < profile.size() ? i + 1 : i];
        const glm::dvec2 t = next - prev;
        const double tl = glm::length(t);
        const glm::dvec2 n = tl > 0.0 ? glm::dvec2(t.y, -t.x) / tl : glm::dvec2(1.0, 0.0);
        rows.push_back({profile[i].x, profile[i].y, n.x, n.y, length.back() > 0.0 ? length[i] / length.back() : 0.0});
    }
    Builder b(mesh);
    revolve(b, rows, atLeastOne(slices), start, sweep);
    return mesh;
}

MeshData parametric(const std::function<glm::dvec3(double u, double v)> &surface, int uSegments, int vSegments)
{
    uSegments = atLeastOne(uSegments);
    vSegments = atLeastOne(vSegments);
    MeshData mesh;
    Builder b(mesh, false); // texture coordinates are the caller's (u, v)
    const double h = 1e-4;
    for (int r = 0; r <= vSegments; ++r)
        for (int c = 0; c <= uSegments; ++c)
        {
            const double u = static_cast<double>(c) / uSegments;
            const double v = static_cast<double>(r) / vSegments;
            const double u0 = std::max(u - h, 0.0), u1 = std::min(u + h, 1.0);
            const double v0 = std::max(v - h, 0.0), v1 = std::min(v + h, 1.0);
            const glm::dvec3 du = surface(u1, v) - surface(u0, v);
            const glm::dvec3 dv = surface(u, v1) - surface(u, v0);
            b.vertex(surface(u, v), glm::cross(du, dv), {u, v});
        }
    b.grid(0, vSegments, uSegments);
    return mesh;
}

} // namespace ivf::geometry
