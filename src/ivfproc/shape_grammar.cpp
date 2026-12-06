#include <ivfproc/shape_grammar.h>

#include <ivfproc/mesh_ops.h>

#include "expression.h"

#include <ivf/logger.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <fstream>
#include <memory>
#include <numbers>
#include <sstream>

using namespace ivfproc;

struct Shape::Context {
    struct Pending {
        Scope scope;
        std::string symbol;
        int index{0};
        int count{1};
        int depth{0};
        std::uint32_t seed{0};
        std::vector<std::pair<std::string, float>> attributes;
        std::vector<glm::vec2> outline;
    };
    struct Occluder {
        Scope scope;
        std::vector<glm::vec2> outline; // in local x, z
        std::size_t shape{0};           // Shape::m_serial of the shape that made it
    };
    std::deque<Pending> queue;
    std::vector<Occluder> occluders;
    GrammarResult *result{nullptr};
};

namespace {

constexpr float Pi = std::numbers::pi_v<float>;

int axisIndex(ScopeAxis axis)
{
    return static_cast<int>(axis);
}

// ---------------------------------------------------------------------------------------------
// Polygons in a scope's plane

// The local axes of a scope's plane: x, z of a footprint or a box, x, y of a face
struct PlaneAxes {
    int u{0};
    int v{2};
};

bool isFace(const Scope &s)
{
    return s.size.y > 0.0f && s.size.z <= 0.0f;
}

PlaneAxes planeOf(const Scope &s)
{
    return isFace(s) ? PlaneAxes{0, 1} : PlaneAxes{0, 2};
}

float signedArea(const std::vector<glm::vec2> &p)
{
    float a = 0.0f;
    for (std::size_t i = 0; i < p.size(); ++i)
    {
        const glm::vec2 &q = p[i], &r = p[(i + 1) % p.size()];
        a += q.x * r.y - r.x * q.y;
    }
    return 0.5f * a;
}

// Without repeated and collinear points, counter-clockwise (positive area); false if degenerate
bool cleanPolygon(std::vector<glm::vec2> &p)
{
    constexpr float eps = 1e-5f;
    std::vector<glm::vec2> q;
    for (const auto &x : p)
        if (q.empty() || glm::length(x - q.back()) > eps)
            q.push_back(x);
    while (q.size() > 1 && glm::length(q.front() - q.back()) <= eps)
        q.pop_back();
    bool removed = true;
    while (removed && q.size() >= 3)
    {
        removed = false;
        for (std::size_t i = 0; i < q.size(); ++i)
        {
            const glm::vec2 a = q[(i + q.size() - 1) % q.size()], b = q[i], c = q[(i + 1) % q.size()];
            const glm::vec2 d1 = b - a, d2 = c - b;
            const float cross = d1.x * d2.y - d1.y * d2.x;
            if (std::abs(cross) <= eps * glm::length(d1) * glm::length(d2) + 1e-12f && glm::dot(d1, d2) > 0.0f)
            {
                q.erase(q.begin() + static_cast<std::ptrdiff_t>(i));
                removed = true;
                break;
            }
        }
    }
    if (q.size() < 3)
        return false;
    const float area = signedArea(q);
    if (std::abs(area) < 1e-6f)
        return false;
    if (area < 0.0f)
        std::reverse(q.begin(), q.end());
    p = std::move(q);
    return true;
}

bool isConvex(const std::vector<glm::vec2> &p)
{
    for (std::size_t i = 0; i < p.size(); ++i)
    {
        const glm::vec2 a = p[i], b = p[(i + 1) % p.size()], c = p[(i + 2) % p.size()];
        const glm::vec2 d1 = b - a, d2 = c - b;
        if (d1.x * d2.y - d1.y * d2.x < -1e-6f * glm::length(d1) * glm::length(d2))
            return false;
    }
    return true;
}

// Keeps the part of the polygon where dot(n, x) <= c (Sutherland-Hodgman)
std::vector<glm::vec2> clipHalfPlane(const std::vector<glm::vec2> &p, glm::vec2 n, float c)
{
    std::vector<glm::vec2> out;
    for (std::size_t i = 0; i < p.size(); ++i)
    {
        const glm::vec2 a = p[i], b = p[(i + 1) % p.size()];
        const float da = glm::dot(n, a) - c, db = glm::dot(n, b) - c;
        if (da <= 0.0f)
            out.push_back(a);
        if ((da < 0.0f && db > 0.0f) || (da > 0.0f && db < 0.0f))
            out.push_back(a + (b - a) * (da / (da - db)));
    }
    return out;
}

// The polygon between lo and hi along coordinate @p c (0: u, 1: v)
std::vector<glm::vec2> clipSlab(const std::vector<glm::vec2> &p, int c, float lo, float hi)
{
    glm::vec2 n(0.0f);
    n[c] = 1.0f;
    return clipHalfPlane(clipHalfPlane(p, n, hi), -n, -lo);
}

// Inward unit normal of edge i (counter-clockwise polygon)
glm::vec2 inwardNormal(const std::vector<glm::vec2> &p, std::size_t i)
{
    const glm::vec2 d = glm::normalize(p[(i + 1) % p.size()] - p[i]);
    return {-d.y, d.x};
}

// The polygon offset inwards by @p d (outwards if negative). Convex polygons are clipped by the
// edges' offset half-planes (exact, edges may disappear); concave ones get mitred corners and
// fail (empty) where an edge would turn over.
std::vector<glm::vec2> offsetPolygon(const std::vector<glm::vec2> &p, float d)
{
    if (d > 0.0f && isConvex(p))
    {
        std::vector<glm::vec2> q = p;
        for (std::size_t i = 0; i < p.size() && q.size() >= 3; ++i)
        {
            const glm::vec2 n = inwardNormal(p, i);
            q = clipHalfPlane(q, -n, -(glm::dot(n, p[i]) + d)); // keep dot(n, x) >= dot(n, p_i) + d
        }
        if (!cleanPolygon(q))
            return {};
        return q;
    }
    std::vector<glm::vec2> q(p.size());
    for (std::size_t i = 0; i < p.size(); ++i)
    {
        const glm::vec2 n0 = inwardNormal(p, (i + p.size() - 1) % p.size()), n1 = inwardNormal(p, i);
        const float k = std::max(1.0f + glm::dot(n0, n1), 0.1f); // limits spikes at sharp corners
        q[i] = p[i] + d * (n0 + n1) / k;
    }
    for (std::size_t i = 0; i < p.size(); ++i)
        if (glm::dot(q[(i + 1) % q.size()] - q[i], p[(i + 1) % p.size()] - p[i]) <= 0.0f)
            return {};
    if (signedArea(q) <= 1e-6f)
        return {};
    return q;
}

bool insidePolygon(const std::vector<glm::vec2> &p, glm::vec2 x)
{
    bool inside = false;
    for (std::size_t i = 0, j = p.size() - 1; i < p.size(); j = i++)
        if ((p[i].y > x.y) != (p[j].y > x.y) &&
            x.x < (p[j].x - p[i].x) * (x.y - p[i].y) / (p[j].y - p[i].y) + p[i].x)
            inside = !inside;
    return inside;
}

// Fits the scope to the outline's bounding rectangle (outline relative to the new origin);
// clears the outline if it is the rectangle. False if the outline is degenerate.
bool fitOutline(Scope &scope, std::vector<glm::vec2> &outline)
{
    if (!cleanPolygon(outline))
        return false;
    glm::vec2 lo(outline[0]), hi(outline[0]);
    for (const auto &x : outline)
    {
        lo = glm::min(lo, x);
        hi = glm::max(hi, x);
    }
    const PlaneAxes axes = planeOf(scope);
    glm::vec3 shift(0.0f);
    shift[axes.u] = lo.x;
    shift[axes.v] = lo.y;
    scope.origin = scope.toWorld(shift);
    scope.size[axes.u] = hi.x - lo.x;
    scope.size[axes.v] = hi.y - lo.y;
    for (auto &x : outline)
        x -= lo;
    const float rect = (hi.x - lo.x) * (hi.y - lo.y);
    if (outline.size() == 4 && std::abs(signedArea(outline) - rect) <= 1e-5f * std::max(rect, 1.0f))
        outline.clear();
    return true;
}

// The outline of the part [lo, hi] along local axis @p a, relative to the part's origin; false if
// the part misses the outline. Axes outside the outline's plane keep it as it is.
bool partOutline(const Scope &scope, const std::vector<glm::vec2> &outline, int a, float lo, float hi,
                 std::vector<glm::vec2> &out)
{
    out.clear();
    if (outline.empty())
        return true;
    const PlaneAxes axes = planeOf(scope);
    const int c = a == axes.u ? 0 : (a == axes.v ? 1 : -1);
    if (c < 0)
    {
        out = outline;
        return true;
    }
    out = clipSlab(outline, c, lo, hi);
    for (auto &x : out)
        x[c] -= lo;
    return out.size() >= 3 && std::abs(signedArea(out)) > 1e-6f;
}

// ---------------------------------------------------------------------------------------------
// Geometry

// The six faces of a box scope as flat scopes, local +Z out of the box:
// front (+Z), right (+X), back (-Z), left (-X), top (+Y), bottom (-Y)
std::array<Scope, 6> faceScopes(const Scope &box)
{
    const glm::vec3 s = box.size;
    struct Local {
        glm::vec3 origin;
        glm::quat rotation;
        glm::vec2 size;
    };
    const glm::vec3 y(0.0f, 1.0f, 0.0f), x(1.0f, 0.0f, 0.0f);
    const std::array<Local, 6> local = {{
        {{0.0f, 0.0f, s.z}, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), {s.x, s.y}},
        {{s.x, 0.0f, s.z}, glm::angleAxis(0.5f * Pi, y), {s.z, s.y}},
        {{s.x, 0.0f, 0.0f}, glm::angleAxis(Pi, y), {s.x, s.y}},
        {{0.0f, 0.0f, 0.0f}, glm::angleAxis(-0.5f * Pi, y), {s.z, s.y}},
        {{0.0f, s.y, s.z}, glm::angleAxis(-0.5f * Pi, x), {s.x, s.z}},
        {{0.0f, 0.0f, 0.0f}, glm::angleAxis(0.5f * Pi, x), {s.x, s.z}},
    }};
    std::array<Scope, 6> faces;
    for (std::size_t i = 0; i < 6; ++i)
    {
        faces[i].origin = box.toWorld(local[i].origin);
        faces[i].rotation = glm::normalize(box.rotation * local[i].rotation);
        faces[i].size = glm::vec3(local[i].size, 0.0f);
    }
    return faces;
}

// The side of a prism (a box with an outline) along outline edge i, seen from outside: x from
// the edge's end to its start, y up, +Z out
Scope prismSide(const Scope &box, const std::vector<glm::vec2> &outline, std::size_t i)
{
    const glm::vec2 a = outline[i], b = outline[(i + 1) % outline.size()];
    const glm::vec2 d = glm::normalize(a - b);
    // local x = (d.x, 0, d.y), y = up, z = x cross y = (-d.y, 0, d.x)
    const glm::mat3 m(glm::vec3(d.x, 0.0f, d.y), glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(-d.y, 0.0f, d.x));
    Scope s;
    s.origin = box.toWorld(glm::vec3(b.x, 0.0f, b.y));
    s.rotation = glm::normalize(box.rotation * glm::quat_cast(m));
    s.size = glm::vec3(glm::length(a - b), box.size.y, 0.0f);
    return s;
}

// The top (y = size.y) or bottom face of a prism with its outline in the face's x, y
std::pair<Scope, std::vector<glm::vec2>> prismCap(const Scope &box, const std::vector<glm::vec2> &outline, bool top)
{
    const Scope face = faceScopes(box)[top ? 4 : 5];
    std::vector<glm::vec2> o;
    o.reserve(outline.size());
    for (const auto &x : outline)
        o.emplace_back(x.x, top ? box.size.z - x.y : x.y); // top: face y runs towards -z
    if (signedArea(o) < 0.0f)
        std::reverse(o.begin(), o.end());
    return {face, o};
}

void addQuad(ivf::MeshData &mesh, const std::array<glm::vec3, 4> &corners, glm::vec3 normal,
             const std::array<glm::vec2, 4> &uvs)
{
    const auto first = static_cast<std::uint32_t>(mesh.positions.size());
    for (std::size_t i = 0; i < 4; ++i)
    {
        mesh.positions.push_back(corners[i]);
        mesh.normals.push_back(normal);
        mesh.texCoords.push_back(uvs[i]);
    }
    mesh.indices.emplace_back(first, first + 1, first + 2);
    mesh.indices.emplace_back(first, first + 2, first + 3);
}

// A quad over a flat scope (in its local x, y plane, facing local +Z), texture in units
void fillFace(ivf::MeshData &mesh, const Scope &face)
{
    const float w = face.size.x, h = face.size.y;
    if (w <= 0.0f || h <= 0.0f)
        return;
    addQuad(mesh,
            {face.toWorld({0.0f, 0.0f, 0.0f}), face.toWorld({w, 0.0f, 0.0f}), face.toWorld({w, h, 0.0f}),
             face.toWorld({0.0f, h, 0.0f})},
            face.axis(ScopeAxis::Z), {glm::vec2(0.0f, 0.0f), glm::vec2(w, 0.0f), glm::vec2(w, h), glm::vec2(0.0f, h)});
}

// A planar polygon at origin + U u + V v (counter-clockwise in u, v), triangulated, facing @p normal;
// texture coordinates u, v in units
void addPlanar(ivf::MeshData &mesh, const std::vector<glm::vec2> &polygon, glm::vec3 origin, glm::vec3 U, glm::vec3 V,
               glm::vec3 normal)
{
    if (polygon.size() < 3)
        return;
    const auto triangles = triangulate(polygon);
    const bool flip = glm::dot(glm::cross(U, V), normal) < 0.0f;
    const auto first = static_cast<std::uint32_t>(mesh.positions.size());
    for (const auto &x : polygon)
    {
        mesh.positions.push_back(origin + U * x.x + V * x.y);
        mesh.normals.push_back(normal);
        mesh.texCoords.push_back(x);
    }
    for (const auto &t : triangles)
    {
        if (flip)
            mesh.indices.emplace_back(first + t.x, first + t.z, first + t.y);
        else
            mesh.indices.emplace_back(first + t.x, first + t.y, first + t.z);
    }
}

// A face scope's outline (or its rectangle) as a polygon facing local +Z
void fillFaceOutline(ivf::MeshData &mesh, const Scope &face, const std::vector<glm::vec2> &outline)
{
    if (outline.empty())
        fillFace(mesh, face);
    else
        addPlanar(mesh, outline, face.origin, face.axis(ScopeAxis::X), face.axis(ScopeAxis::Y), face.axis(ScopeAxis::Z));
}

// A convex polygon's triangles (fan) with flat normals turned away from @p inside, texture
// projected along the normal's dominant axis (world units)
void addPolygon(ivf::MeshData &mesh, const std::vector<glm::vec3> &p, glm::vec3 inside)
{
    if (p.size() < 3)
        return;
    glm::vec3 normal(0.0f);
    for (std::size_t i = 1; i + 1 < p.size(); ++i)
        normal += glm::cross(p[i] - p[0], p[i + 1] - p[0]);
    if (glm::length(normal) < 1e-10f)
        return;
    normal = glm::normalize(normal);
    glm::vec3 centroid(0.0f);
    for (const auto &q : p)
        centroid += q;
    centroid /= static_cast<float>(p.size());
    const bool flip = glm::dot(normal, centroid - inside) < 0.0f;
    if (flip)
        normal = -normal;
    const glm::vec3 a = glm::abs(normal);
    const auto first = static_cast<std::uint32_t>(mesh.positions.size());
    for (const auto &q : p)
    {
        mesh.positions.push_back(q);
        mesh.normals.push_back(normal);
        if (a.y >= a.x && a.y >= a.z)
            mesh.texCoords.emplace_back(q.x, q.z);
        else if (a.x >= a.z)
            mesh.texCoords.emplace_back(q.z, q.y);
        else
            mesh.texCoords.emplace_back(q.x, q.y);
    }
    for (std::uint32_t i = 1; i + 1 < static_cast<std::uint32_t>(p.size()); ++i)
    {
        if (flip)
            mesh.indices.emplace_back(first, first + i + 1, first + i);
        else
            mesh.indices.emplace_back(first, first + i, first + i + 1);
    }
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Scope

Scope Scope::footprint(glm::vec3 corner, float width, float depth, float yawDegrees)
{
    Scope s;
    s.origin = corner;
    s.rotation = glm::angleAxis(glm::radians(yawDegrees), glm::vec3(0.0f, 1.0f, 0.0f));
    s.size = glm::vec3(width, 0.0f, depth);
    return s;
}

glm::vec3 Scope::toWorld(glm::vec3 local) const
{
    return origin + rotation * local;
}

glm::vec3 Scope::axis(ScopeAxis a) const
{
    glm::vec3 v(0.0f);
    v[axisIndex(a)] = 1.0f;
    return glm::normalize(rotation * v);
}

glm::vec3 Scope::center() const
{
    return toWorld(0.5f * size);
}

// ---------------------------------------------------------------------------------------------
// Shape

Shape::Shape(Context &context, Scope scope, std::string symbol, int depth, std::uint32_t seed)
    : m_context(&context), m_scope(scope), m_symbol(std::move(symbol)), m_depth(depth), m_seed(seed),
      m_random(seed, 0x73686170ULL) // stream "shap"
{}

float Shape::attribute(const std::string &name, float fallback) const
{
    for (auto it = m_attributes.rbegin(); it != m_attributes.rend(); ++it)
        if (it->first == name)
            return it->second;
    return fallback;
}

void Shape::setAttribute(const std::string &name, float value)
{
    for (auto &[key, v] : m_attributes)
        if (key == name)
        {
            v = value;
            return;
        }
    m_attributes.emplace_back(name, value);
}

void Shape::push(const Scope &scope, const std::string &symbol, int index, int count, std::vector<glm::vec2> outline)
{
    if (symbol.empty())
        return;
    Context::Pending p;
    p.scope = scope;
    if (!outline.empty() && !fitOutline(p.scope, outline))
        return;
    p.outline = std::move(outline);
    p.symbol = symbol;
    p.index = index;
    p.count = count;
    p.depth = m_depth + 1;
    p.seed = hashCombine(m_seed, m_children++);
    p.attributes = m_attributes;
    m_context->queue.push_back(std::move(p));
}

ivf::MeshData &Shape::mesh(const std::string &material)
{
    return m_context->result->meshes[material];
}

void Shape::extrude(float height, const std::string &symbol)
{
    Scope s = m_scope;
    s.size.y = std::max(height, 0.0f);
    push(s, symbol, 0, 1, m_outline);
}

void Shape::split(ScopeAxis axis, const std::vector<SplitPart> &parts)
{
    const int a = axisIndex(axis);
    const float extent = m_scope.size[a];
    float fixed = 0.0f, weights = 0.0f;
    for (const auto &p : parts)
    {
        if (p.size.kind == SplitSize::Kind::Units)
            fixed += std::max(p.size.value, 0.0f);
        else if (p.size.kind == SplitSize::Kind::Fraction)
            fixed += std::max(p.size.value, 0.0f) * extent;
        else
            weights += std::max(p.size.value, 0.0f);
    }
    // Fill parts share what is left; if the fixed parts do not fit, they shrink to fit
    const float left = extent - fixed;
    const float fixedScale = (left < 0.0f && fixed > 0.0f) ? extent / fixed : 1.0f;
    const float fillUnit = (left > 0.0f && weights > 0.0f) ? left / weights : 0.0f;

    float offset = 0.0f;
    const int count = static_cast<int>(parts.size());
    std::vector<glm::vec2> outline;
    for (int i = 0; i < count; ++i)
    {
        const SplitPart &p = parts[static_cast<std::size_t>(i)];
        const float value = std::max(p.size.value, 0.0f);
        float size = 0.0f;
        switch (p.size.kind)
        {
        case SplitSize::Kind::Units:
            size = value * fixedScale;
            break;
        case SplitSize::Kind::Fraction:
            size = value * extent * fixedScale;
            break;
        case SplitSize::Kind::Fill:
            size = value * fillUnit;
            break;
        }
        if (size > 0.0f && partOutline(m_scope, m_outline, a, offset, offset + size, outline))
        {
            Scope s = m_scope;
            glm::vec3 shift(0.0f);
            shift[a] = offset;
            s.origin = m_scope.toWorld(shift);
            s.size[a] = size;
            push(s, p.symbol, i, count, outline);
        }
        offset += size;
    }
}

void Shape::repeat(ScopeAxis axis, float size, const std::string &symbol)
{
    const int a = axisIndex(axis);
    const float extent = m_scope.size[a];
    if (extent <= 0.0f)
        return;
    const int n = std::max(1, static_cast<int>(std::floor(extent / std::max(size, 1e-4f) + 0.5f)));
    const float tile = extent / static_cast<float>(n);
    std::vector<glm::vec2> outline;
    for (int i = 0; i < n; ++i)
    {
        const float offset = tile * static_cast<float>(i);
        if (!partOutline(m_scope, m_outline, a, offset, offset + tile, outline))
            continue;
        Scope s = m_scope;
        glm::vec3 shift(0.0f);
        shift[a] = offset;
        s.origin = m_scope.toWorld(shift);
        s.size[a] = tile;
        push(s, symbol, i, n, outline);
    }
}

void Shape::faces(const BoxFaces &f)
{
    auto side = [&](const std::string &own) -> const std::string & { return own.empty() ? f.sides : own; };
    if (m_outline.empty() || isFace(m_scope))
    {
        const auto scopes = faceScopes(m_scope);
        const std::array<const std::string *, 6> symbols = {&side(f.front), &side(f.right), &side(f.back),
                                                            &side(f.left),  &f.top,         &f.bottom};
        for (std::size_t i = 0; i < 6; ++i)
            push(scopes[i], *symbols[i], static_cast<int>(i), 6);
        return;
    }
    // A prism: a side per outline edge (front/right/back/left by the direction it faces), then top, bottom
    const int n = static_cast<int>(m_outline.size());
    for (int i = 0; i < n; ++i)
    {
        const Scope s = prismSide(m_scope, m_outline, static_cast<std::size_t>(i));
        const glm::vec3 out = glm::conjugate(m_scope.rotation) * s.axis(ScopeAxis::Z);
        const std::string *symbol = nullptr;
        if (std::abs(out.z) >= std::abs(out.x))
            symbol = out.z >= 0.0f ? &side(f.front) : &side(f.back);
        else
            symbol = out.x >= 0.0f ? &side(f.right) : &side(f.left);
        push(s, *symbol, i, n + 2);
    }
    auto [top, topOutline] = prismCap(m_scope, m_outline, true);
    push(top, f.top, n, n + 2, std::move(topOutline));
    auto [bottom, bottomOutline] = prismCap(m_scope, m_outline, false);
    push(bottom, f.bottom, n + 1, n + 2, std::move(bottomOutline));
}

void Shape::part(glm::vec3 offset, glm::vec3 size, const std::string &symbol)
{
    Scope s = m_scope;
    s.origin = m_scope.toWorld(offset);
    s.size = glm::max(size, glm::vec3(0.0f));
    std::vector<glm::vec2> outline;
    if (!m_outline.empty())
    {
        const PlaneAxes axes = planeOf(m_scope);
        outline = clipSlab(clipSlab(m_outline, 0, offset[axes.u], offset[axes.u] + s.size[axes.u]), 1, offset[axes.v],
                           offset[axes.v] + s.size[axes.v]);
        for (auto &x : outline)
            x -= glm::vec2(offset[axes.u], offset[axes.v]);
        if (outline.size() < 3)
            return;
    }
    push(s, symbol, 0, 1, std::move(outline));
}

void Shape::inset(float amount, const std::string &symbol)
{
    if (!m_outline.empty())
    {
        auto outline = offsetPolygon(m_outline, amount);
        if (!outline.empty())
            push(m_scope, symbol, 0, 1, std::move(outline));
        return;
    }
    glm::vec3 offset(0.0f), size = m_scope.size;
    for (int a = 0; a < 3; ++a)
        if (size[a] > 0.0f && !(a == 1 && size.y > 0.0f && size.x > 0.0f && size.z > 0.0f))
        {
            const float d = std::min(amount, 0.5f * size[a]);
            offset[a] = d;
            size[a] -= 2.0f * d;
        }
    part(offset, size, symbol);
}

void Shape::derive(const std::string &symbol)
{
    push(m_scope, symbol, m_index, m_count, m_outline);
}

void Shape::outline(std::span<const glm::vec2> points, const std::string &symbol)
{
    std::vector<glm::vec2> outline(points.begin(), points.end());
    if (outline.size() >= 3)
        push(m_scope, symbol, 0, 1, std::move(outline));
}

void Shape::fill(const std::string &material)
{
    auto &target = mesh(material);
    const glm::vec3 s = m_scope.size;
    if (s.x > 0.0f && s.y > 0.0f && s.z > 0.0f)
    {
        if (m_outline.empty())
        {
            for (const auto &face : faceScopes(m_scope))
                fillFace(target, face);
            return;
        }
        for (std::size_t i = 0; i < m_outline.size(); ++i)
            fillFace(target, prismSide(m_scope, m_outline, i));
        for (const bool top : {true, false})
        {
            const auto [face, outline] = prismCap(m_scope, m_outline, top);
            fillFaceOutline(target, face, outline);
        }
    }
    else if (s.z <= 0.0f)
        fillFaceOutline(target, m_scope, m_outline);
    else if (s.y <= 0.0f && s.x > 0.0f)
    {
        // A footprint: facing local +Y
        if (!m_outline.empty())
        {
            addPlanar(target, m_outline, m_scope.origin, m_scope.axis(ScopeAxis::X), m_scope.axis(ScopeAxis::Z),
                      m_scope.axis(ScopeAxis::Y));
            return;
        }
        addQuad(target,
                {m_scope.toWorld({0.0f, 0.0f, 0.0f}), m_scope.toWorld({0.0f, 0.0f, s.z}),
                 m_scope.toWorld({s.x, 0.0f, s.z}), m_scope.toWorld({s.x, 0.0f, 0.0f})},
                m_scope.axis(ScopeAxis::Y),
                {glm::vec2(0.0f, 0.0f), glm::vec2(0.0f, s.z), glm::vec2(s.x, s.z), glm::vec2(s.x, 0.0f)});
    }
}

void Shape::roof(RoofType type, float pitchDegrees, float overhang, const std::string &material,
                 const std::string &gableMaterial)
{
    // The flat scope's plane: u along local x, v along local z (footprint) or y (top face)
    const bool footprint = m_scope.size.y <= 0.0f;
    const glm::vec3 U = m_scope.axis(ScopeAxis::X);
    const glm::vec3 V = footprint ? m_scope.axis(ScopeAxis::Z) : m_scope.axis(ScopeAxis::Y);
    const glm::vec3 N = footprint ? m_scope.axis(ScopeAxis::Y) : m_scope.axis(ScopeAxis::Z);
    float a = m_scope.size.x;
    float b = footprint ? m_scope.size.z : m_scope.size.y;
    if (a <= 0.0f || b <= 0.0f)
        return;
    const float o = std::max(overhang, 0.0f);
    const float slope = std::tan(glm::radians(std::clamp(pitchDegrees, 0.0f, 80.0f)));
    auto at = [&](float u, float v, float h) { return m_scope.origin + U * u + V * v + N * h; };
    auto &roofMesh = mesh(material);
    auto &gableMesh = mesh(gableMaterial.empty() ? material : gableMaterial);

    if (!m_outline.empty())
    {
        // Outlines: hip roofs on convex outlines, flat ones otherwise
        const std::vector<glm::vec2> &p = m_outline;
        std::vector<glm::vec2> eaves = o > 0.0f ? offsetPolygon(p, -o) : p;
        if (eaves.empty())
            eaves = p;
        if (type == RoofType::Hip && isConvex(p))
        {
            // The roof is the lower envelope of one plane per edge rising at the slope from it:
            // edge i's face is where its distance d_i is the smallest (a convex straight skeleton)
            const std::size_t n = p.size();
            std::vector<glm::vec2> normals(n);
            std::vector<float> offsets(n);
            for (std::size_t i = 0; i < n; ++i)
            {
                normals[i] = inwardNormal(p, i);
                offsets[i] = glm::dot(normals[i], p[i]); // d_i(x) = dot(n_i, x) - offsets[i]
            }
            const glm::vec3 below = at(0.5f * a, 0.5f * b, -std::max(a, b));
            for (std::size_t i = 0; i < n; ++i)
            {
                std::vector<glm::vec2> face = eaves;
                for (std::size_t j = 0; j < n && face.size() >= 3; ++j)
                    if (j != i) // d_i - d_j <= 0
                        face = clipHalfPlane(face, normals[i] - normals[j], offsets[i] - offsets[j]);
                if (face.size() < 3)
                    continue;
                std::vector<glm::vec3> points;
                points.reserve(face.size());
                for (const auto &x : face)
                    points.push_back(at(x.x, x.y, slope * (glm::dot(normals[i], x) - offsets[i])));
                addPolygon(roofMesh, points, below);
            }
            return;
        }
        // A slab over the eaves' outline
        const float t = std::max(0.15f, 0.5f * o);
        addPlanar(roofMesh, eaves, at(0.0f, 0.0f, t), U, V, N);
        addPlanar(roofMesh, eaves, at(0.0f, 0.0f, 0.0f), U, V, -N);
        for (std::size_t i = 0; i < eaves.size(); ++i)
        {
            const glm::vec2 q = eaves[i], r = eaves[(i + 1) % eaves.size()];
            const glm::vec2 inner = 0.5f * (q + r) + 0.01f * inwardNormal(eaves, i); // concave: not the centre
            addPolygon(roofMesh, {at(q.x, q.y, 0.0f), at(r.x, r.y, 0.0f), at(r.x, r.y, t), at(q.x, q.y, t)},
                       at(inner.x, inner.y, 0.5f * t));
        }
        return;
    }

    if (type == RoofType::Flat)
    {
        // A slab, thicker with a larger overhang
        const float t = std::max(0.15f, 0.5f * o);
        const glm::vec3 below = at(0.5f * a, 0.5f * b, -1.0f);
        const glm::vec3 c[8] = {at(-o, -o, 0), at(a + o, -o, 0), at(a + o, b + o, 0), at(-o, b + o, 0),
                                at(-o, -o, t), at(a + o, -o, t), at(a + o, b + o, t), at(-o, b + o, t)};
        const glm::vec3 inside = at(0.5f * a, 0.5f * b, 0.5f * t);
        addPolygon(roofMesh, {c[4], c[5], c[6], c[7]}, below);
        addPolygon(roofMesh, {c[0], c[1], c[2], c[3]}, inside);
        for (int i = 0; i < 4; ++i)
            addPolygon(roofMesh, {c[i], c[(i + 1) % 4], c[4 + (i + 1) % 4], c[4 + i]}, inside);
        return;
    }

    const glm::vec3 below = at(0.5f * a, 0.5f * b, -std::max(a, b));
    const float eave = -o * slope; // the slopes continue down to the overhanging eaves
    if (type == RoofType::Shed)
    {
        const float h = b * slope;
        addPolygon(roofMesh, {at(-o, -o, eave), at(a + o, -o, eave), at(a + o, b + o, h + o * slope), at(-o, b + o, h + o * slope)},
                   below);
        // Walls under the slope: two triangles at the sides, a rectangle at the high end
        addPolygon(gableMesh, {at(0, 0, 0), at(0, b, 0), at(0, b, h)}, below);
        addPolygon(gableMesh, {at(a, 0, 0), at(a, b, 0), at(a, b, h)}, below);
        addPolygon(gableMesh, {at(0, b, 0), at(a, b, 0), at(a, b, h), at(0, b, h)}, at(0.5f * a, 0.0f, -1.0f));
        return;
    }

    // Gable and hip: computed with the ridge along u; swapped for scopes deeper than wide
    const bool swap = b > a;
    auto p = [&](float u, float v, float h) { return swap ? at(v, u, h) : at(u, v, h); };
    if (swap)
        std::swap(a, b);
    const float h = 0.5f * b * slope;
    if (type == RoofType::Gable)
    {
        addPolygon(roofMesh, {p(-o, -o, eave), p(a + o, -o, eave), p(a + o, 0.5f * b, h), p(-o, 0.5f * b, h)}, below);
        addPolygon(roofMesh, {p(-o, b + o, eave), p(a + o, b + o, eave), p(a + o, 0.5f * b, h), p(-o, 0.5f * b, h)},
                   below);
        addPolygon(gableMesh, {p(0, 0, 0), p(0, b, 0), p(0, 0.5f * b, h)}, below);
        addPolygon(gableMesh, {p(a, 0, 0), p(a, b, 0), p(a, 0.5f * b, h)}, below);
        return;
    }
    // Hip: the ridge is shorter by the depth (a point on a square)
    const float r0 = 0.5f * b, r1 = a - 0.5f * b;
    const glm::vec3 s0 = p(r0, 0.5f * b, h), s1 = p(r1, 0.5f * b, h);
    addPolygon(roofMesh, {p(-o, -o, eave), p(a + o, -o, eave), s1, s0}, below);
    addPolygon(roofMesh, {p(a + o, b + o, eave), p(-o, b + o, eave), s0, s1}, below);
    addPolygon(roofMesh, {p(a + o, -o, eave), p(a + o, b + o, eave), s1}, below);
    addPolygon(roofMesh, {p(-o, b + o, eave), p(-o, -o, eave), s0}, below);
}

void Shape::insert(const std::string &name)
{
    ScatterInstance instance;
    instance.position = m_scope.origin;
    instance.rotation = m_scope.rotation;
    instance.normal = m_scope.axis(ScopeAxis::Z);
    const glm::vec3 s = m_scope.size;
    instance.scale = glm::vec3(s.x > 0.0f ? s.x : 1.0f, s.y > 0.0f ? s.y : 1.0f, s.z > 0.0f ? s.z : 1.0f);
    instance.random = toUnitFloat(hash32(m_seed));
    m_context->result->modules[name].push_back(instance);
}

void Shape::occluder()
{
    const glm::vec3 s = m_scope.size;
    if (s.x > 0.0f && s.y > 0.0f && s.z > 0.0f)
        m_context->occluders.push_back({m_scope, m_outline, m_serial});
}

Occlusion Shape::occlusion(float distance) const
{
    // Sample points: 3 x 3 over a flat shape (moved @p distance out of it), 3 x 3 x 3 in a box
    const glm::vec3 s = m_scope.size;
    const bool box = s.x > 0.0f && s.y > 0.0f && s.z > 0.0f;
    const PlaneAxes axes = planeOf(m_scope);
    const int normalAxis = isFace(m_scope) ? 2 : 1;
    constexpr std::array<float, 3> fractions = {1.0f / 6.0f, 0.5f, 5.0f / 6.0f};
    std::vector<glm::vec3> samples;
    for (const float fu : fractions)
        for (const float fv : fractions)
        {
            const glm::vec2 uv(fu * s[axes.u], fv * s[axes.v]);
            if (!m_outline.empty() && !insidePolygon(m_outline, uv))
                continue;
            glm::vec3 local(0.0f);
            local[axes.u] = uv.x;
            local[axes.v] = uv.y;
            if (box)
                for (const float fy : fractions)
                {
                    local.y = fy * s.y;
                    samples.push_back(m_scope.toWorld(local));
                }
            else
            {
                local[normalAxis] = distance;
                samples.push_back(m_scope.toWorld(local));
            }
        }
    if (samples.empty())
        return Occlusion::None;

    std::size_t inside = 0;
    for (const glm::vec3 &x : samples)
        for (const auto &occluder : m_context->occluders)
        {
            if (occluder.shape == m_serial)
                continue; // not itself
            const glm::vec3 local = glm::conjugate(occluder.scope.rotation) * (x - occluder.scope.origin);
            constexpr float eps = 1e-4f;
            const glm::vec3 size = occluder.scope.size;
            if (local.x <= eps || local.y <= eps || local.z <= eps || local.x >= size.x - eps ||
                local.y >= size.y - eps || local.z >= size.z - eps)
                continue;
            if (!occluder.outline.empty() && !insidePolygon(occluder.outline, {local.x, local.z}))
                continue;
            ++inside;
            break;
        }
    if (inside == 0)
        return Occlusion::None;
    return inside == samples.size() ? Occlusion::Full : Occlusion::Partial;
}

// ---------------------------------------------------------------------------------------------
// ShapeGrammar

void ShapeGrammar::rule(const std::string &symbol, Rule rule)
{
    m_rules[symbol] = std::move(rule);
}

bool ShapeGrammar::hasRule(const std::string &symbol) const
{
    return m_rules.contains(symbol);
}

GrammarResult ShapeGrammar::derive(const Scope &axiom, const std::string &symbol, std::uint32_t seed, int maxDepth,
                                   std::size_t maxShapes) const
{
    return derive(axiom, {}, symbol, seed, maxDepth, maxShapes);
}

GrammarResult ShapeGrammar::derive(const Scope &axiom, std::span<const glm::vec2> outline, const std::string &symbol,
                                   std::uint32_t seed, int maxDepth, std::size_t maxShapes) const
{
    GrammarResult result;
    Shape::Context context;
    context.result = &result;
    Shape::Context::Pending first;
    first.scope = axiom;
    first.symbol = symbol;
    first.seed = hash32(seed);
    if (!outline.empty())
    {
        first.outline.assign(outline.begin(), outline.end());
        if (!fitOutline(first.scope, first.outline))
            return result;
    }
    context.queue.push_back(std::move(first));
    while (!context.queue.empty())
    {
        Shape::Context::Pending pending = std::move(context.queue.front());
        context.queue.pop_front();
        if (result.shapes >= maxShapes)
        {
            result.truncated = true;
            break;
        }
        ++result.shapes;
        const auto rule = m_rules.find(pending.symbol);
        if (rule == m_rules.end())
            continue;
        if (pending.depth > maxDepth)
        {
            result.truncated = true;
            continue;
        }
        Shape shape(context, pending.scope, std::move(pending.symbol), pending.depth, pending.seed);
        shape.m_index = pending.index;
        shape.m_count = pending.count;
        shape.m_attributes = std::move(pending.attributes);
        shape.m_outline = std::move(pending.outline);
        shape.m_serial = result.shapes;
        rule->second(shape);
    }
    return result;
}

// ---------------------------------------------------------------------------------------------
// Rules from JSON

namespace {

using Json = nlohmann::ordered_json;
using detail::ExprParser;
using detail::Pool;

// Names expressions can use besides constants and attributes
constexpr std::array<std::string_view, 7> BuiltinNames = {"sx", "sy", "sz", "index", "count", "depth", "occlusion"};
constexpr std::size_t OcclusionParam = 6;

struct JsonOp {
    enum class Kind {
        Extrude,
        Split,
        Repeat,
        Faces,
        Part,
        Inset,
        Derive,
        Fill,
        Roof,
        Insert,
        Outline,
        Occluder,
        Set,
        If,
        Choose
    };
    Kind kind{Kind::Derive};
    ScopeAxis axis{ScopeAxis::X};
    std::vector<int> exprs;                      // the operation's numbers (roots in the pool)
    std::string symbol;                          // or the material / module name
    std::string material2;                       // roof: gable material
    std::vector<std::pair<SplitSize::Kind, std::string>> parts; // split: kinds and symbols (sizes in exprs)
    BoxFaces faces;
    RoofType roof{RoofType::Flat};
    std::vector<std::size_t> slots;              // set: parameter slots of the attributes
    std::vector<std::vector<JsonOp>> branches;   // if: then, else; choose: the options (weights in exprs)
    bool occlusion{false};                       // exprs use "occlusion" (computed when first needed)
};

bool usesParam(const Pool &pool, int root, int param)
{
    if (root < 0)
        return false;
    const detail::Node &n = pool.nodes[static_cast<std::size_t>(root)];
    if (n.op == detail::Op::Param)
        return n.a == param;
    if (n.op == detail::Op::Number)
        return false;
    return usesParam(pool, n.a, param) || usesParam(pool, n.b, param);
}

void markOcclusion(const Pool &pool, std::vector<JsonOp> &ops)
{
    for (auto &op : ops)
    {
        for (const int e : op.exprs)
            op.occlusion = op.occlusion || usesParam(pool, e, static_cast<int>(OcclusionParam));
        for (auto &branch : op.branches)
            markOcclusion(pool, branch);
    }
}

struct JsonGrammar {
    Pool pool;
    std::vector<std::string> names; // BuiltinNames, then the attributes
};

class JsonCompiler {
public:
    JsonCompiler(JsonGrammar &grammar, const std::map<std::string, float> &constants)
        : m_grammar(grammar), m_constants(constants)
    {}

    std::string error;

    int expr(const Json &value, std::string_view where)
    {
        if (value.is_number())
            return m_grammar.pool.add({detail::Op::Number, detail::Fn::Sin, value.get<float>(), -1, -1});
        if (value.is_boolean())
            return m_grammar.pool.add({detail::Op::Number, detail::Fn::Sin, value.get<bool>() ? 1.0f : 0.0f, -1, -1});
        if (!value.is_string())
            return fail(std::format("{}: expected a number or an expression", where));
        return exprText(value.get<std::string>(), where);
    }

    int exprText(const std::string &text, std::string_view where)
    {
        ExprParser parser(text, m_grammar.pool, m_grammar.names, m_constants);
        const int root = parser.parseAll();
        if (root < 0)
            return fail(std::format("{}: '{}': {}", where, text, parser.error()));
        return root;
    }

    bool ops(const Json &list, std::vector<JsonOp> &out, const std::string &where)
    {
        if (list.is_object())
            return op(list, out, where);
        if (!list.is_array())
            return fail(std::format("{}: expected a list of operations", where)) >= 0;
        for (std::size_t i = 0; i < list.size(); ++i)
            if (!op(list[i], out, std::format("{}[{}]", where, i)))
                return false;
        return true;
    }

private:
    JsonGrammar &m_grammar;
    const std::map<std::string, float> &m_constants;

    int fail(std::string message)
    {
        if (error.empty())
            error = std::move(message);
        return -1;
    }

    std::string text(const Json &o, const char *key, const std::string &fallback = "")
    {
        const auto it = o.find(key);
        if (it == o.end() || it->is_null())
            return fallback;
        if (!it->is_string())
        {
            fail(std::format("'{}' must be a string", key));
            return fallback;
        }
        return it->get<std::string>();
    }

    bool axis(const Json &value, ScopeAxis &out, const std::string &where)
    {
        const std::string a = value.is_string() ? value.get<std::string>() : "";
        if (a == "x" || a == "X")
            out = ScopeAxis::X;
        else if (a == "y" || a == "Y")
            out = ScopeAxis::Y;
        else if (a == "z" || a == "Z")
            out = ScopeAxis::Z;
        else
            return fail(std::format("{}: axis must be \"x\", \"y\" or \"z\"", where)) >= 0;
        return true;
    }

    bool add(std::vector<int> &exprs, const Json &o, const char *key, const Json &fallback, const std::string &where)
    {
        const auto it = o.find(key);
        const int e = expr(it == o.end() ? fallback : *it, std::format("{}.{}", where, key));
        exprs.push_back(e);
        return e >= 0;
    }

    bool vec3(std::vector<int> &exprs, const Json &o, const char *key, const std::string &where)
    {
        const auto it = o.find(key);
        if (it == o.end() || !it->is_array() || it->size() != 3)
            return fail(std::format("{}: '{}' must be a list of three numbers", where, key)) >= 0;
        for (const auto &v : *it)
            if (const int e = expr(v, std::format("{}.{}", where, key)); e >= 0)
                exprs.push_back(e);
            else
                return false;
        return true;
    }

    std::size_t attributeSlot(const std::string &name)
    {
        auto &names = m_grammar.names;
        for (std::size_t i = BuiltinNames.size(); i < names.size(); ++i)
            if (names[i] == name)
                return i;
        names.push_back(name);
        return names.size() - 1;
    }

    bool op(const Json &o, std::vector<JsonOp> &out, const std::string &where)
    {
        if (!o.is_object())
            return fail(std::format("{}: an operation must be an object", where)) >= 0;
        JsonOp op;
        const std::string symbol = text(o, "symbol");
        if (o.contains("extrude"))
        {
            op.kind = JsonOp::Kind::Extrude;
            op.symbol = symbol;
            if (!add(op.exprs, o, "extrude", 0, where))
                return false;
        }
        else if (o.contains("split"))
        {
            op.kind = JsonOp::Kind::Split;
            if (!axis(o["split"], op.axis, where))
                return false;
            const auto parts = o.find("parts");
            if (parts == o.end() || !parts->is_array())
                return fail(std::format("{}: split needs \"parts\": [[size, symbol], ...]", where)) >= 0;
            for (const auto &part : *parts)
            {
                if (!part.is_array() || part.size() != 2 || !(part[1].is_string() || part[1].is_null()))
                    return fail(std::format("{}: a part is [size, \"symbol\"]", where)) >= 0;
                // Sizes: a number or expression (units), "~expr" (fill weight), "'expr" (fraction)
                SplitSize::Kind kind = SplitSize::Kind::Units;
                int e = -1;
                if (part[0].is_string())
                {
                    std::string t = part[0].get<std::string>();
                    if (!t.empty() && (t[0] == '~' || t[0] == '\''))
                    {
                        kind = t[0] == '~' ? SplitSize::Kind::Fill : SplitSize::Kind::Fraction;
                        t.erase(0, 1);
                        if (t.empty())
                            t = "1";
                    }
                    e = exprText(t, where + ".parts");
                }
                else
                    e = expr(part[0], where + ".parts");
                if (e < 0)
                    return false;
                op.exprs.push_back(e);
                op.parts.emplace_back(kind, part[1].is_string() ? part[1].get<std::string>() : "");
            }
        }
        else if (o.contains("repeat"))
        {
            op.kind = JsonOp::Kind::Repeat;
            op.symbol = symbol;
            if (!axis(o["repeat"], op.axis, where) || !add(op.exprs, o, "size", 1, where))
                return false;
        }
        else if (o.contains("faces"))
        {
            op.kind = JsonOp::Kind::Faces;
            const Json &f = o["faces"];
            if (!f.is_object())
                return fail(std::format("{}: faces needs an object of symbols", where)) >= 0;
            op.faces = {.sides = text(f, "sides"), .front = text(f, "front"), .back = text(f, "back"),
                        .left = text(f, "left"), .right = text(f, "right"), .top = text(f, "top"),
                        .bottom = text(f, "bottom")};
        }
        else if (o.contains("part"))
        {
            op.kind = JsonOp::Kind::Part;
            op.symbol = symbol;
            const Json &part = o["part"];
            if (!part.is_object() || !vec3(op.exprs, part, "offset", where) || !vec3(op.exprs, part, "size", where))
                return false;
        }
        else if (o.contains("inset"))
        {
            op.kind = JsonOp::Kind::Inset;
            op.symbol = symbol;
            if (!add(op.exprs, o, "inset", 0, where))
                return false;
        }
        else if (o.contains("derive"))
        {
            op.kind = JsonOp::Kind::Derive;
            op.symbol = text(o, "derive");
        }
        else if (o.contains("fill"))
        {
            op.kind = JsonOp::Kind::Fill;
            op.symbol = text(o, "fill");
        }
        else if (o.contains("roof"))
        {
            op.kind = JsonOp::Kind::Roof;
            static const std::map<std::string, RoofType> types = {
                {"flat", RoofType::Flat}, {"gable", RoofType::Gable}, {"hip", RoofType::Hip}, {"shed", RoofType::Shed}};
            const auto type = types.find(text(o, "roof"));
            if (type == types.end())
                return fail(std::format("{}: roof must be \"flat\", \"gable\", \"hip\" or \"shed\"", where)) >= 0;
            op.roof = type->second;
            op.symbol = text(o, "material", "roof");
            op.material2 = text(o, "gable");
            if (!add(op.exprs, o, "pitch", 30, where) || !add(op.exprs, o, "overhang", 0, where))
                return false;
        }
        else if (o.contains("insert"))
        {
            op.kind = JsonOp::Kind::Insert;
            op.symbol = text(o, "insert");
        }
        else if (o.contains("outline"))
        {
            op.kind = JsonOp::Kind::Outline;
            op.symbol = symbol;
            const Json &points = o["outline"];
            if (!points.is_array() || points.size() < 3)
                return fail(std::format("{}: outline needs at least three [u, v] points", where)) >= 0;
            for (const auto &point : points)
            {
                if (!point.is_array() || point.size() != 2)
                    return fail(std::format("{}: an outline point is [u, v]", where)) >= 0;
                for (const auto &v : point)
                    if (const int e = expr(v, where + ".outline"); e >= 0)
                        op.exprs.push_back(e);
                    else
                        return false;
            }
        }
        else if (o.contains("occluder"))
            op.kind = JsonOp::Kind::Occluder;
        else if (o.contains("set"))
        {
            op.kind = JsonOp::Kind::Set;
            const Json &set = o["set"];
            if (!set.is_object())
                return fail(std::format("{}: set needs an object of name: value", where)) >= 0;
            for (const auto &[name, value] : set.items())
            {
                const int e = expr(value, where + ".set." + name);
                if (e < 0)
                    return false;
                op.exprs.push_back(e);
                op.slots.push_back(attributeSlot(name));
            }
        }
        else if (o.contains("if"))
        {
            op.kind = JsonOp::Kind::If;
            if (!add(op.exprs, o, "if", 0, where))
                return false;
            op.branches.resize(2);
            if (o.contains("then") && !ops(o["then"], op.branches[0], where + ".then"))
                return false;
            if (o.contains("else") && !ops(o["else"], op.branches[1], where + ".else"))
                return false;
        }
        else if (o.contains("choose"))
        {
            op.kind = JsonOp::Kind::Choose;
            const Json &options = o["choose"];
            if (!options.is_array() || options.empty())
                return fail(std::format("{}: choose needs a list of {{\"weight\": w, \"do\": [...]}}", where)) >= 0;
            for (std::size_t i = 0; i < options.size(); ++i)
            {
                const Json &option = options[i];
                const std::string at = std::format("{}.choose[{}]", where, i);
                if (!option.is_object() || !add(op.exprs, option, "weight", 1, at))
                    return error.empty() ? fail(at + ": an option is an object") >= 0 : false;
                op.branches.emplace_back();
                if (option.contains("do") && !ops(option["do"], op.branches.back(), at + ".do"))
                    return false;
            }
        }
        else
            return fail(std::format("{}: unknown operation {}", where, o.dump())) >= 0;
        if (!error.empty())
            return false;
        out.push_back(std::move(op));
        return true;
    }
};

struct JsonRule {
    std::shared_ptr<const JsonGrammar> grammar;
    std::vector<JsonOp> ops;

    void operator()(Shape &shape) const
    {
        std::vector<float> params(grammar->names.size(), 0.0f);
        params[0] = shape.size().x;
        params[1] = shape.size().y;
        params[2] = shape.size().z;
        params[3] = static_cast<float>(shape.index());
        params[4] = static_cast<float>(shape.count());
        params[5] = static_cast<float>(shape.depth());
        for (std::size_t i = BuiltinNames.size(); i < params.size(); ++i)
            params[i] = shape.attribute(grammar->names[i]);
        bool occlusion = false;
        run(ops, shape, params, occlusion);
    }

    void run(const std::vector<JsonOp> &list, Shape &shape, std::vector<float> &params, bool &occlusion) const
    {
        for (const JsonOp &op : list)
        {
            if (op.occlusion && !occlusion)
            {
                params[OcclusionParam] = static_cast<float>(shape.occlusion());
                occlusion = true;
            }
            auto value = [&](std::size_t i) {
                return grammar->pool.eval(op.exprs[i], params.data(), shape.random());
            };
            switch (op.kind)
            {
            case JsonOp::Kind::Extrude:
                shape.extrude(value(0), op.symbol);
                break;
            case JsonOp::Kind::Split: {
                std::vector<SplitPart> parts;
                parts.reserve(op.parts.size());
                for (std::size_t i = 0; i < op.parts.size(); ++i)
                    parts.push_back({{op.parts[i].first, value(i)}, op.parts[i].second});
                shape.split(op.axis, parts);
                break;
            }
            case JsonOp::Kind::Repeat:
                shape.repeat(op.axis, value(0), op.symbol);
                break;
            case JsonOp::Kind::Faces:
                shape.faces(op.faces);
                break;
            case JsonOp::Kind::Part:
                shape.part({value(0), value(1), value(2)}, {value(3), value(4), value(5)}, op.symbol);
                break;
            case JsonOp::Kind::Inset:
                shape.inset(value(0), op.symbol);
                break;
            case JsonOp::Kind::Derive:
                shape.derive(op.symbol);
                break;
            case JsonOp::Kind::Fill:
                shape.fill(op.symbol);
                break;
            case JsonOp::Kind::Roof:
                shape.roof(op.roof, value(0), value(1), op.symbol, op.material2);
                break;
            case JsonOp::Kind::Insert:
                shape.insert(op.symbol);
                break;
            case JsonOp::Kind::Outline: {
                std::vector<glm::vec2> points;
                for (std::size_t i = 0; i + 1 < op.exprs.size(); i += 2)
                    points.emplace_back(value(i), value(i + 1));
                shape.outline(points, op.symbol);
                break;
            }
            case JsonOp::Kind::Occluder:
                shape.occluder();
                break;
            case JsonOp::Kind::Set:
                for (std::size_t i = 0; i < op.slots.size(); ++i)
                {
                    const float v = value(i);
                    shape.setAttribute(grammar->names[op.slots[i]], v);
                    params[op.slots[i]] = v;
                }
                break;
            case JsonOp::Kind::If:
                run(op.branches[value(0) != 0.0f ? 0 : 1], shape, params, occlusion);
                break;
            case JsonOp::Kind::Choose: {
                float total = 0.0f;
                std::vector<float> weights(op.branches.size());
                for (std::size_t i = 0; i < weights.size(); ++i)
                    total += weights[i] = std::max(value(i), 0.0f);
                float pick = shape.random().uniform() * total;
                std::size_t chosen = weights.size() - 1;
                for (std::size_t i = 0; i < weights.size(); ++i)
                {
                    if (pick < weights[i])
                    {
                        chosen = i;
                        break;
                    }
                    pick -= weights[i];
                }
                if (total > 0.0f)
                    run(op.branches[chosen], shape, params, occlusion);
                break;
            }
            }
        }
    }
};

} // namespace

ivf::Result<ShapeGrammar> ShapeGrammar::parseJson(std::string_view json, const std::map<std::string, float> &overrides)
{
    const Json doc = Json::parse(json, nullptr, false, true); // no exceptions, comments allowed
    if (doc.is_discarded() || !doc.is_object())
        return ivf::makeError(ivf::ErrorCode::InvalidData, "Shape grammar: not a JSON object", "ShapeGrammar");

    auto grammar = std::make_shared<JsonGrammar>();
    for (const auto name : BuiltinNames)
        grammar->names.emplace_back(name);

    // Constants in order (later ones may use earlier ones); the caller's replace the file's
    std::map<std::string, float> constants = overrides;
    if (const auto it = doc.find("constants"); it != doc.end())
    {
        if (!it->is_object())
            return ivf::makeError(ivf::ErrorCode::InvalidData, "Shape grammar: \"constants\" must be an object",
                                  "ShapeGrammar");
        for (const auto &[name, value] : it->items())
        {
            if (overrides.contains(name))
                continue;
            if (value.is_number())
            {
                constants[name] = value.get<float>();
                continue;
            }
            Pool pool;
            const std::vector<std::string> none;
            const std::string text = value.is_string() ? value.get<std::string>() : std::string("?");
            ExprParser parser(text, pool, none, constants);
            const int root = parser.parseAll();
            if (root < 0 || pool.nodes[static_cast<std::size_t>(root)].op != detail::Op::Number)
                return ivf::makeError(ivf::ErrorCode::InvalidData,
                                      std::format("Shape grammar: constant '{}': {}", name,
                                                  root < 0 ? parser.error() : "must not use rand()"),
                                      "ShapeGrammar");
            constants[name] = pool.nodes[static_cast<std::size_t>(root)].value;
        }
    }

    const auto rules = doc.find("rules");
    if (rules == doc.end() || !rules->is_object())
        return ivf::makeError(ivf::ErrorCode::InvalidData, "Shape grammar: \"rules\" must be an object of symbol: [operations]",
                              "ShapeGrammar");

    // Attributes are named by "set" anywhere; compile twice so that a rule can read an attribute
    // that a later rule sets (the first pass collects the names)
    std::vector<std::pair<std::string, JsonRule>> compiled;
    for (int pass = 0; pass < 2; ++pass)
    {
        compiled.clear();
        grammar->pool.nodes.clear();
        JsonCompiler compiler(*grammar, constants);
        for (const auto &[symbol, list] : rules->items())
        {
            JsonRule rule;
            if (!compiler.ops(list, rule.ops, symbol))
            {
                if (pass == 1 || compiler.error.find("unknown name") == std::string::npos)
                    return ivf::makeError(ivf::ErrorCode::InvalidData, "Shape grammar: rule " + compiler.error,
                                          "ShapeGrammar");
                compiler.error.clear();
                continue;
            }
            markOcclusion(grammar->pool, rule.ops);
            compiled.emplace_back(symbol, std::move(rule));
        }
    }

    ShapeGrammar result;
    for (auto &[symbol, rule] : compiled)
    {
        rule.grammar = grammar;
        result.rule(symbol, std::move(rule));
    }
    if (const auto it = doc.find("axiom"); it != doc.end() && it->is_string())
        result.m_axiom = it->get<std::string>();
    return result;
}

ivf::Result<ShapeGrammar> ShapeGrammar::loadJson(const std::string &path, const std::map<std::string, float> &constants)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return ivf::makeError(ivf::ErrorCode::FileNotFound, "Could not open shape grammar '" + path + "'",
                              "ShapeGrammar");
    std::ostringstream text;
    text << file.rdbuf();
    auto grammar = parseJson(text.str(), constants);
    if (!grammar)
        return ivf::silentError(grammar.error().code, path + ": " + grammar.error().message); // logged by parseJson()
    return grammar;
}
