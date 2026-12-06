#include <ivfproc/shape_grammar.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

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
    };
    std::deque<Pending> queue;
    GrammarResult *result{nullptr};
};

namespace {

constexpr float Pi = std::numbers::pi_v<float>;

int axisIndex(ScopeAxis axis)
{
    return static_cast<int>(axis);
}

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

// A polygon's triangles (fan) with flat normals turned away from @p inside, texture projected
// along the normal's dominant axis (world units)
void addPolygon(ivf::MeshData &mesh, std::initializer_list<glm::vec3> points, glm::vec3 inside)
{
    const std::vector<glm::vec3> p(points);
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

void Shape::push(const Scope &scope, const std::string &symbol, int index, int count)
{
    if (symbol.empty())
        return;
    Context::Pending p;
    p.scope = scope;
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
    push(s, symbol, 0, 1);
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
        if (size > 0.0f)
        {
            Scope s = m_scope;
            glm::vec3 shift(0.0f);
            shift[a] = offset;
            s.origin = m_scope.toWorld(shift);
            s.size[a] = size;
            push(s, p.symbol, i, count);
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
    for (int i = 0; i < n; ++i)
    {
        Scope s = m_scope;
        glm::vec3 shift(0.0f);
        shift[a] = tile * static_cast<float>(i);
        s.origin = m_scope.toWorld(shift);
        s.size[a] = tile;
        push(s, symbol, i, n);
    }
}

void Shape::faces(const BoxFaces &f)
{
    const auto scopes = faceScopes(m_scope);
    auto side = [&](const std::string &own) -> const std::string & { return own.empty() ? f.sides : own; };
    const std::array<const std::string *, 6> symbols = {&side(f.front), &side(f.right), &side(f.back),
                                                        &side(f.left),  &f.top,         &f.bottom};
    for (std::size_t i = 0; i < 6; ++i)
        push(scopes[i], *symbols[i], static_cast<int>(i), 6);
}

void Shape::part(glm::vec3 offset, glm::vec3 size, const std::string &symbol)
{
    Scope s = m_scope;
    s.origin = m_scope.toWorld(offset);
    s.size = glm::max(size, glm::vec3(0.0f));
    push(s, symbol, 0, 1);
}

void Shape::inset(float amount, const std::string &symbol)
{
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
    push(m_scope, symbol, m_index, m_count);
}

void Shape::fill(const std::string &material)
{
    auto &target = mesh(material);
    const glm::vec3 s = m_scope.size;
    if (s.x > 0.0f && s.y > 0.0f && s.z > 0.0f)
    {
        for (const auto &face : faceScopes(m_scope))
            fillFace(target, face);
    }
    else if (s.z <= 0.0f)
        fillFace(target, m_scope);
    else if (s.y <= 0.0f && s.x > 0.0f)
    {
        // A footprint: a quad facing local +Y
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
    GrammarResult result;
    Shape::Context context;
    context.result = &result;
    Shape::Context::Pending first;
    first.scope = axiom;
    first.symbol = symbol;
    first.seed = hash32(seed);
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
        rule->second(shape);
    }
    return result;
}
