// Signed distance fields. The primitive and operator formulas are the standard ones (I. Quilez,
// "distance functions"; polynomial smooth minimum); dual contouring after T. Ju, F. Losasso,
// S. Schaefer, J. Warren, "Dual Contouring of Hermite Data" (SIGGRAPH 2002), on a uniform grid
// with a regularised least-squares vertex. The GLSL that glsl() writes follows evaluate()
// case by case; keep them in step.

#include <ivfproc/mesh_ops.h>
#include <ivfproc/sdf.h>

#include <ivf/logger.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <sstream>

using namespace ivfproc;

namespace ivfproc {

enum class SdfKind {
    Empty,
    Sphere,
    Box,
    RoundedBox,
    Torus,
    Capsule,
    Cylinder,
    Cone,
    Plane,
    Metaballs,
    Union,
    Intersect,
    Subtract,
    SmoothUnion,
    SmoothIntersect,
    SmoothSubtract,
    Translate,
    Rotate,
    Scale,
    Twist,
    Bend,
    Repeat,
    RepeatLimited,
    Shell,
    Round,
    Displace,
};

struct SdfNode {
    SdfKind kind{SdfKind::Empty};
    glm::vec4 a{0.0f}; // parameters (meaning per kind)
    glm::vec4 b{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::ivec3 count{1};
    std::vector<Metaball> balls;
    std::shared_ptr<const SdfNode> left, right;
    Noise noise{0};
    FractalSettings fractal{};
    Bounds bounds{glm::vec3(0.0f), glm::vec3(0.0f)};
    bool unbounded{false};
    bool usesNoise{false};
    std::uint32_t noiseSeed{0};
};

} // namespace ivfproc

namespace {

constexpr float Huge = 1e6f;
constexpr float Infinity = std::numeric_limits<float>::infinity();

using NodePtr = std::shared_ptr<const SdfNode>;

Bounds unionBounds(const Bounds &x, const Bounds &y)
{
    return {glm::min(x.min, y.min), glm::max(x.max, y.max)};
}

Bounds intersectBounds(const Bounds &x, const Bounds &y)
{
    Bounds r{glm::max(x.min, y.min), glm::min(x.max, y.max)};
    r.max = glm::max(r.max, r.min);
    return r;
}

Bounds grow(const Bounds &x, float amount)
{
    return {x.min - glm::vec3(amount), x.max + glm::vec3(amount)};
}

bool emptyBounds(const Bounds &x)
{
    return glm::any(glm::greaterThanEqual(x.min, x.max));
}

// ---------------------------------------------------------------------------------------------
// Primitive distances

float sdBox(glm::vec3 p, glm::vec3 b)
{
    const glm::vec3 q = glm::abs(p) - b;
    return glm::length(glm::max(q, glm::vec3(0.0f))) + std::min(std::max(q.x, std::max(q.y, q.z)), 0.0f);
}

float sdCylinder(glm::vec3 p, float r, float h)
{
    const glm::vec2 d = glm::abs(glm::vec2(glm::length(glm::vec2(p.x, p.z)), p.y)) - glm::vec2(r, h);
    return std::min(std::max(d.x, d.y), 0.0f) + glm::length(glm::max(d, glm::vec2(0.0f)));
}

float sdCappedCone(glm::vec3 p, float h, float r1, float r2)
{
    const glm::vec2 q(glm::length(glm::vec2(p.x, p.z)), p.y);
    const glm::vec2 k1(r2, h);
    const glm::vec2 k2(r2 - r1, 2.0f * h);
    const glm::vec2 ca(q.x - std::min(q.x, q.y < 0.0f ? r1 : r2), std::abs(q.y) - h);
    const glm::vec2 cb = q - k1 + k2 * std::clamp(glm::dot(k1 - q, k2) / glm::dot(k2, k2), 0.0f, 1.0f);
    const float s = (cb.x < 0.0f && ca.y < 0.0f) ? -1.0f : 1.0f;
    return s * std::sqrt(std::min(glm::dot(ca, ca), glm::dot(cb, cb)));
}

float sdCapsule(glm::vec3 p, glm::vec3 a, glm::vec3 b, float r)
{
    const glm::vec3 pa = p - a, ba = b - a;
    const float h = std::clamp(glm::dot(pa, ba) / std::max(glm::dot(ba, ba), 1e-12f), 0.0f, 1.0f);
    return glm::length(pa - ba * h) - r;
}

float metaballFalloff(glm::vec3 p, const Metaball &ball)
{
    const float t2 = glm::dot(p - ball.center, p - ball.center) / (ball.radius * ball.radius);
    if (t2 >= 1.0f)
        return 0.0f;
    const float s = 1.0f - t2;
    return s * s * s;
}

float smin(float a, float b, float k)
{
    if (k <= 0.0f)
        return std::min(a, b);
    const float h = std::max(k - std::abs(a - b), 0.0f) / k;
    return std::min(a, b) - h * h * k * 0.25f;
}

float smax(float a, float b, float k)
{
    return -smin(-a, -b, k);
}

glm::vec3 repeatLimited(glm::vec3 p, glm::vec3 s, glm::ivec3 n)
{
    glm::vec3 q = p;
    for (int i = 0; i < 3; ++i)
        if (s[i] > 0.0f && n[i] > 1)
        {
            const float o = 0.5f * static_cast<float>(n[i] - 1);
            const float id = std::clamp(std::round(p[i] / s[i] + o), 0.0f, static_cast<float>(n[i] - 1));
            q[i] = p[i] - s[i] * (id - o);
        }
    return q;
}

float evaluate(const SdfNode &n, glm::vec3 p)
{
    switch (n.kind)
    {
    case SdfKind::Empty:
        return Infinity;
    case SdfKind::Sphere:
        return glm::length(p) - n.a.x;
    case SdfKind::Box:
        return sdBox(p, glm::vec3(n.a));
    case SdfKind::RoundedBox:
        return sdBox(p, glm::vec3(n.a) - n.a.w) - n.a.w;
    case SdfKind::Torus: {
        const glm::vec2 q(glm::length(glm::vec2(p.x, p.z)) - n.a.x, p.y);
        return glm::length(q) - n.a.y;
    }
    case SdfKind::Capsule:
        return sdCapsule(p, glm::vec3(n.a), glm::vec3(n.b), n.a.w);
    case SdfKind::Cylinder:
        return sdCylinder(p, n.a.x, n.a.y);
    case SdfKind::Cone:
        return sdCappedCone(p, 0.5f * n.a.y, n.a.x, 0.0f);
    case SdfKind::Plane:
        return glm::dot(p, glm::vec3(n.a)) - n.a.w;
    case SdfKind::Metaballs: {
        float f = 0.0f;
        for (const auto &ball : n.balls)
            f += metaballFalloff(p, ball);
        return (n.a.x - f) * n.a.y; // a.x threshold, a.y distance scale
    }
    case SdfKind::Union:
        return std::min(evaluate(*n.left, p), evaluate(*n.right, p));
    case SdfKind::Intersect:
        return std::max(evaluate(*n.left, p), evaluate(*n.right, p));
    case SdfKind::Subtract:
        return std::max(evaluate(*n.left, p), -evaluate(*n.right, p));
    case SdfKind::SmoothUnion:
        return smin(evaluate(*n.left, p), evaluate(*n.right, p), n.a.x);
    case SdfKind::SmoothIntersect:
        return smax(evaluate(*n.left, p), evaluate(*n.right, p), n.a.x);
    case SdfKind::SmoothSubtract:
        return smax(evaluate(*n.left, p), -evaluate(*n.right, p), n.a.x);
    case SdfKind::Translate:
        return evaluate(*n.left, p - glm::vec3(n.a));
    case SdfKind::Rotate:
        return evaluate(*n.left, glm::conjugate(n.rotation) * p);
    case SdfKind::Scale:
        return evaluate(*n.left, p / n.a.x) * n.a.x;
    case SdfKind::Twist: {
        const float angle = n.a.x * p.y;
        const float c = std::cos(angle), s = std::sin(angle);
        return evaluate(*n.left, glm::vec3(c * p.x - s * p.z, p.y, s * p.x + c * p.z));
    }
    case SdfKind::Bend: {
        const float angle = n.a.x * p.x;
        const float c = std::cos(angle), s = std::sin(angle);
        return evaluate(*n.left, glm::vec3(c * p.x - s * p.y, s * p.x + c * p.y, p.z));
    }
    case SdfKind::Repeat: {
        glm::vec3 q = p;
        for (int i = 0; i < 3; ++i)
            if (n.a[i] > 0.0f)
                q[i] = p[i] - n.a[i] * std::round(p[i] / n.a[i]);
        return evaluate(*n.left, q);
    }
    case SdfKind::RepeatLimited:
        return evaluate(*n.left, repeatLimited(p, glm::vec3(n.a), n.count));
    case SdfKind::Shell:
        return std::abs(evaluate(*n.left, p)) - 0.5f * n.a.x;
    case SdfKind::Round:
        return evaluate(*n.left, p) - n.a.x;
    case SdfKind::Displace:
        return evaluate(*n.left, p) - n.a.x * n.noise.fbm(p, n.fractal);
    }
    return Infinity;
}

// Box around the corners of @p b transformed by @p f
template <typename F> Bounds transformedBounds(const Bounds &b, F f)
{
    Bounds r{glm::vec3(Huge), glm::vec3(-Huge)};
    for (int c = 0; c < 8; ++c)
    {
        const glm::vec3 corner((c & 1) ? b.max.x : b.min.x, (c & 2) ? b.max.y : b.min.y, (c & 4) ? b.max.z : b.min.z);
        const glm::vec3 q = f(corner);
        r.min = glm::min(r.min, q);
        r.max = glm::max(r.max, q);
    }
    return r;
}

float maxCornerLength(const Bounds &b)
{
    float r = 0.0f;
    for (int c = 0; c < 8; ++c)
    {
        const glm::vec3 corner((c & 1) ? b.max.x : b.min.x, (c & 2) ? b.max.y : b.min.y, (c & 4) ? b.max.z : b.min.z);
        r = std::max(r, glm::length(corner));
    }
    return r;
}

// Node with its derived data (bounds, flags) filled in
NodePtr finish(SdfNode n)
{
    const SdfNode *l = n.left.get();
    const SdfNode *r = n.right.get();
    if (l)
    {
        n.unbounded = l->unbounded || (r && r->unbounded);
        n.usesNoise = l->usesNoise || (r && r->usesNoise);
        n.noiseSeed = l->usesNoise ? l->noiseSeed : (r && r->usesNoise ? r->noiseSeed : 0);
    }
    switch (n.kind)
    {
    case SdfKind::Empty:
        n.bounds = {glm::vec3(0.0f), glm::vec3(0.0f)};
        break;
    case SdfKind::Sphere:
        n.bounds = {glm::vec3(-n.a.x), glm::vec3(n.a.x)};
        break;
    case SdfKind::Box:
    case SdfKind::RoundedBox:
        n.bounds = {-glm::vec3(n.a), glm::vec3(n.a)};
        break;
    case SdfKind::Torus:
        n.bounds = {-glm::vec3(n.a.x + n.a.y, n.a.y, n.a.x + n.a.y), glm::vec3(n.a.x + n.a.y, n.a.y, n.a.x + n.a.y)};
        break;
    case SdfKind::Capsule:
        n.bounds = grow({glm::min(glm::vec3(n.a), glm::vec3(n.b)), glm::max(glm::vec3(n.a), glm::vec3(n.b))}, n.a.w);
        break;
    case SdfKind::Cylinder:
        n.bounds = {-glm::vec3(n.a.x, n.a.y, n.a.x), glm::vec3(n.a.x, n.a.y, n.a.x)};
        break;
    case SdfKind::Cone:
        n.bounds = {-glm::vec3(n.a.x, 0.5f * n.a.y, n.a.x), glm::vec3(n.a.x, 0.5f * n.a.y, n.a.x)};
        break;
    case SdfKind::Plane:
        n.bounds = {glm::vec3(-Huge), glm::vec3(Huge)};
        n.unbounded = true;
        break;
    case SdfKind::Metaballs:
        n.bounds = {glm::vec3(Huge), glm::vec3(-Huge)};
        for (const auto &ball : n.balls)
            n.bounds = unionBounds(n.bounds, {ball.center - ball.radius, ball.center + ball.radius});
        if (n.balls.empty())
            n.bounds = {glm::vec3(0.0f), glm::vec3(0.0f)};
        break;
    case SdfKind::Union:
        n.bounds = emptyBounds(l->bounds)   ? r->bounds
                   : emptyBounds(r->bounds) ? l->bounds
                                            : unionBounds(l->bounds, r->bounds);
        break;
    case SdfKind::SmoothUnion:
        n.bounds = grow(unionBounds(l->bounds, r->bounds), 0.25f * n.a.x);
        break;
    case SdfKind::Intersect:
    case SdfKind::SmoothIntersect:
        n.bounds = intersectBounds(l->bounds, r->bounds);
        n.unbounded = l->unbounded && r->unbounded;
        break;
    case SdfKind::Subtract:
    case SdfKind::SmoothSubtract:
        n.bounds = l->bounds;
        n.unbounded = l->unbounded;
        break;
    case SdfKind::Translate:
        n.bounds = {l->bounds.min + glm::vec3(n.a), l->bounds.max + glm::vec3(n.a)};
        break;
    case SdfKind::Rotate:
        n.bounds = transformedBounds(l->bounds, [&](glm::vec3 c) { return n.rotation * c; });
        break;
    case SdfKind::Scale:
        n.bounds = {l->bounds.min * n.a.x, l->bounds.max * n.a.x};
        break;
    case SdfKind::Twist: {
        // Anything within the child's radius around the Y axis
        float radius = 0.0f;
        for (int c = 0; c < 4; ++c)
            radius = std::max(radius, glm::length(glm::vec2((c & 1) ? l->bounds.max.x : l->bounds.min.x,
                                                            (c & 2) ? l->bounds.max.z : l->bounds.min.z)));
        n.bounds = {glm::vec3(-radius, l->bounds.min.y, -radius), glm::vec3(radius, l->bounds.max.y, radius)};
        break;
    }
    case SdfKind::Bend: {
        const float radius = maxCornerLength(l->bounds);
        n.bounds = {glm::vec3(-radius, -radius, l->bounds.min.z), glm::vec3(radius, radius, l->bounds.max.z)};
        break;
    }
    case SdfKind::Repeat:
        n.bounds = l->bounds;
        for (int i = 0; i < 3; ++i)
            if (n.a[i] > 0.0f)
            {
                n.bounds.min[i] = -Huge;
                n.bounds.max[i] = Huge;
                n.unbounded = true;
            }
        break;
    case SdfKind::RepeatLimited:
        n.bounds = l->bounds;
        for (int i = 0; i < 3; ++i)
            if (n.a[i] > 0.0f && n.count[i] > 1)
            {
                const float extent = 0.5f * n.a[i] * static_cast<float>(n.count[i] - 1);
                n.bounds.min[i] -= extent;
                n.bounds.max[i] += extent;
            }
        break;
    case SdfKind::Shell:
        n.bounds = grow(l->bounds, 0.5f * n.a.x);
        break;
    case SdfKind::Round:
        n.bounds = grow(l->bounds, std::max(n.a.x, 0.0f));
        break;
    case SdfKind::Displace:
        n.bounds = grow(l->bounds, std::abs(n.a.x));
        n.usesNoise = true;
        if (!l->usesNoise)
            n.noiseSeed = n.noise.seed();
        break;
    }
    return std::make_shared<const SdfNode>(std::move(n));
}

NodePtr unary(SdfKind kind, const NodePtr &child, glm::vec4 a = glm::vec4(0.0f))
{
    SdfNode n;
    n.kind = kind;
    n.left = child;
    n.a = a;
    return finish(std::move(n));
}

NodePtr binary(SdfKind kind, const NodePtr &l, const NodePtr &r, float k = 0.0f)
{
    SdfNode n;
    n.kind = kind;
    n.left = l;
    n.right = r;
    n.a.x = k;
    return finish(std::move(n));
}

// ---------------------------------------------------------------------------------------------
// GLSL

std::string glslFloat(float v)
{
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.9g", static_cast<double>(v));
    std::string s(buffer);
    if (s.find_first_of(".eEn") == std::string::npos)
        s += ".0";
    return s;
}

std::string glslVec3(glm::vec3 v)
{
    return "vec3(" + glslFloat(v.x) + ", " + glslFloat(v.y) + ", " + glslFloat(v.z) + ")";
}

const char *GlslHelpers = R"GLSL(
#ifndef IVF_SDF_HELPERS
#define IVF_SDF_HELPERS
float ivfSdBox(vec3 p, vec3 b)
{
    vec3 q = abs(p) - b;
    return length(max(q, vec3(0.0))) + min(max(q.x, max(q.y, q.z)), 0.0);
}
float ivfSdCylinder(vec3 p, float r, float h)
{
    vec2 d = abs(vec2(length(p.xz), p.y)) - vec2(r, h);
    return min(max(d.x, d.y), 0.0) + length(max(d, vec2(0.0)));
}
float ivfSdCappedCone(vec3 p, float h, float r1, float r2)
{
    vec2 q = vec2(length(p.xz), p.y);
    vec2 k1 = vec2(r2, h);
    vec2 k2 = vec2(r2 - r1, 2.0 * h);
    vec2 ca = vec2(q.x - min(q.x, (q.y < 0.0) ? r1 : r2), abs(q.y) - h);
    vec2 cb = q - k1 + k2 * clamp(dot(k1 - q, k2) / dot(k2, k2), 0.0, 1.0);
    float s = (cb.x < 0.0 && ca.y < 0.0) ? -1.0 : 1.0;
    return s * sqrt(min(dot(ca, ca), dot(cb, cb)));
}
float ivfSdCapsule(vec3 p, vec3 a, vec3 b, float r)
{
    vec3 pa = p - a, ba = b - a;
    float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-12), 0.0, 1.0);
    return length(pa - ba * h) - r;
}
float ivfMetaball(vec3 p, vec3 c, float r)
{
    float t2 = dot(p - c, p - c) / (r * r);
    if (t2 >= 1.0)
        return 0.0;
    float s = 1.0 - t2;
    return s * s * s;
}
float ivfSmin(float a, float b, float k)
{
    if (k <= 0.0)
        return min(a, b);
    float h = max(k - abs(a - b), 0.0) / k;
    return min(a, b) - h * h * k * 0.25;
}
float ivfSmax(float a, float b, float k)
{
    return -ivfSmin(-a, -b, k);
}
vec3 ivfQuatRotate(vec4 q, vec3 v)
{
    vec3 t = 2.0 * cross(q.xyz, v);
    return v + q.w * t + cross(q.xyz, t);
}
float ivfRepeatLimited(float p, float s, float n)
{
    float o = 0.5 * (n - 1.0);
    float id = clamp(floor(p / s + o + 0.5), 0.0, n - 1.0);
    return p - s * (id - o);
}
#endif
)GLSL";

struct GlslWriter {
    std::ostringstream out;
    int counter{0};

    std::string next(const char *prefix)
    {
        return std::string(prefix) + std::to_string(counter++);
    }

    // Statements for node n at point variable p; returns the variable holding its distance
    std::string emit(const SdfNode &n, const std::string &p)
    {
        auto distance = [&](const std::string &expr) {
            const std::string d = next("d");
            out << "    float " << d << " = " << expr << ";\n";
            return d;
        };
        auto point = [&](const std::string &expr) {
            const std::string q = next("p");
            out << "    vec3 " << q << " = " << expr << ";\n";
            return q;
        };
        switch (n.kind)
        {
        case SdfKind::Empty:
            return distance("1e20");
        case SdfKind::Sphere:
            return distance("length(" + p + ") - " + glslFloat(n.a.x));
        case SdfKind::Box:
            return distance("ivfSdBox(" + p + ", " + glslVec3(glm::vec3(n.a)) + ")");
        case SdfKind::RoundedBox:
            return distance("ivfSdBox(" + p + ", " + glslVec3(glm::vec3(n.a) - n.a.w) + ") - " + glslFloat(n.a.w));
        case SdfKind::Torus:
            return distance("length(vec2(length(" + p + ".xz) - " + glslFloat(n.a.x) + ", " + p + ".y)) - " +
                            glslFloat(n.a.y));
        case SdfKind::Capsule:
            return distance("ivfSdCapsule(" + p + ", " + glslVec3(glm::vec3(n.a)) + ", " + glslVec3(glm::vec3(n.b)) +
                            ", " + glslFloat(n.a.w) + ")");
        case SdfKind::Cylinder:
            return distance("ivfSdCylinder(" + p + ", " + glslFloat(n.a.x) + ", " + glslFloat(n.a.y) + ")");
        case SdfKind::Cone:
            return distance("ivfSdCappedCone(" + p + ", " + glslFloat(0.5f * n.a.y) + ", " + glslFloat(n.a.x) +
                            ", 0.0)");
        case SdfKind::Plane:
            return distance("dot(" + p + ", " + glslVec3(glm::vec3(n.a)) + ") - " + glslFloat(n.a.w));
        case SdfKind::Metaballs: {
            const std::string f = next("f");
            out << "    float " << f << " = 0.0;\n";
            for (const auto &ball : n.balls)
                out << "    " << f << " += ivfMetaball(" << p << ", " << glslVec3(ball.center) << ", "
                    << glslFloat(ball.radius) << ");\n";
            return distance("(" + glslFloat(n.a.x) + " - " + f + ") * " + glslFloat(n.a.y));
        }
        case SdfKind::Union:
        case SdfKind::Intersect:
        case SdfKind::Subtract:
        case SdfKind::SmoothUnion:
        case SdfKind::SmoothIntersect:
        case SdfKind::SmoothSubtract: {
            const std::string a = emit(*n.left, p);
            const std::string b = emit(*n.right, p);
            const std::string k = glslFloat(n.a.x);
            switch (n.kind)
            {
            case SdfKind::Union:
                return distance("min(" + a + ", " + b + ")");
            case SdfKind::Intersect:
                return distance("max(" + a + ", " + b + ")");
            case SdfKind::Subtract:
                return distance("max(" + a + ", -" + b + ")");
            case SdfKind::SmoothUnion:
                return distance("ivfSmin(" + a + ", " + b + ", " + k + ")");
            case SdfKind::SmoothIntersect:
                return distance("ivfSmax(" + a + ", " + b + ", " + k + ")");
            default:
                return distance("ivfSmax(" + a + ", -" + b + ", " + k + ")");
            }
        }
        case SdfKind::Translate:
            return emit(*n.left, point(p + " - " + glslVec3(glm::vec3(n.a))));
        case SdfKind::Rotate: {
            const glm::quat c = glm::conjugate(n.rotation);
            return emit(*n.left, point("ivfQuatRotate(vec4(" + glslFloat(c.x) + ", " + glslFloat(c.y) + ", " +
                                       glslFloat(c.z) + ", " + glslFloat(c.w) + "), " + p + ")"));
        }
        case SdfKind::Scale: {
            const std::string d = emit(*n.left, point(p + " / " + glslFloat(n.a.x)));
            return distance(d + " * " + glslFloat(n.a.x));
        }
        case SdfKind::Twist: {
            const std::string angle = next("a");
            out << "    float " << angle << " = " << glslFloat(n.a.x) << " * " << p << ".y;\n";
            return emit(*n.left, point("vec3(cos(" + angle + ") * " + p + ".x - sin(" + angle + ") * " + p + ".z, " +
                                       p + ".y, sin(" + angle + ") * " + p + ".x + cos(" + angle + ") * " + p + ".z)"));
        }
        case SdfKind::Bend: {
            const std::string angle = next("a");
            out << "    float " << angle << " = " << glslFloat(n.a.x) << " * " << p << ".x;\n";
            return emit(*n.left,
                        point("vec3(cos(" + angle + ") * " + p + ".x - sin(" + angle + ") * " + p + ".y, sin(" + angle +
                              ") * " + p + ".x + cos(" + angle + ") * " + p + ".y, " + p + ".z)"));
        }
        case SdfKind::Repeat: {
            const std::string q = next("p");
            out << "    vec3 " << q << " = " << p << ";\n";
            const char *axis = "xyz";
            for (int i = 0; i < 3; ++i)
                if (n.a[i] > 0.0f)
                {
                    const std::string s = glslFloat(n.a[i]);
                    // round() as floor(x + 0.5): the same as std::round away from halves
                    out << "    " << q << "." << axis[i] << " = " << p << "." << axis[i] << " - " << s << " * floor("
                        << p << "." << axis[i] << " / " << s << " + 0.5);\n";
                }
            return emit(*n.left, q);
        }
        case SdfKind::RepeatLimited: {
            const std::string q = next("p");
            out << "    vec3 " << q << " = " << p << ";\n";
            const char *axis = "xyz";
            for (int i = 0; i < 3; ++i)
                if (n.a[i] > 0.0f && n.count[i] > 1)
                    out << "    " << q << "." << axis[i] << " = ivfRepeatLimited(" << p << "." << axis[i] << ", "
                        << glslFloat(n.a[i]) << ", " << glslFloat(static_cast<float>(n.count[i])) << ");\n";
            return emit(*n.left, q);
        }
        case SdfKind::Shell: {
            const std::string d = emit(*n.left, p);
            return distance("abs(" + d + ") - " + glslFloat(0.5f * n.a.x));
        }
        case SdfKind::Round: {
            const std::string d = emit(*n.left, p);
            return distance(d + " - " + glslFloat(n.a.x));
        }
        case SdfKind::Displace: {
            const std::string d = emit(*n.left, p);
            const auto &f = n.fractal;
            return distance(d + " - " + glslFloat(n.a.x) + " * ivfFbm(" + p + ", " +
                            std::to_string(static_cast<int>(f.type)) + ", " + std::to_string(f.octaves) + ", " +
                            glslFloat(f.frequency) + ", " + glslFloat(f.lacunarity) + ", " + glslFloat(f.gain) + ")");
        }
        }
        return distance("1e20");
    }
};

// Round half away from zero in evaluate() vs floor(x + 0.5) in GLSL differ only at exact halves
// (cell borders), where both give the same distance by symmetry.

} // namespace

// ---------------------------------------------------------------------------------------------
// Sdf

Sdf::Sdf() : m_node(finish(SdfNode{}))
{}

Sdf::Sdf(std::shared_ptr<const SdfNode> node) : m_node(std::move(node))
{}

Sdf Sdf::sphere(float radius)
{
    SdfNode n;
    n.kind = SdfKind::Sphere;
    n.a.x = radius;
    return Sdf(finish(std::move(n)));
}

Sdf Sdf::box(glm::vec3 halfExtents)
{
    SdfNode n;
    n.kind = SdfKind::Box;
    n.a = glm::vec4(halfExtents, 0.0f);
    return Sdf(finish(std::move(n)));
}

Sdf Sdf::roundedBox(glm::vec3 halfExtents, float radius)
{
    SdfNode n;
    n.kind = SdfKind::RoundedBox;
    const float r = std::clamp(radius, 0.0f, std::min(halfExtents.x, std::min(halfExtents.y, halfExtents.z)));
    n.a = glm::vec4(halfExtents, r);
    return Sdf(finish(std::move(n)));
}

Sdf Sdf::torus(float major, float minor)
{
    SdfNode n;
    n.kind = SdfKind::Torus;
    n.a = glm::vec4(major, minor, 0.0f, 0.0f);
    return Sdf(finish(std::move(n)));
}

Sdf Sdf::capsule(glm::vec3 a, glm::vec3 b, float radius)
{
    SdfNode n;
    n.kind = SdfKind::Capsule;
    n.a = glm::vec4(a, radius);
    n.b = glm::vec4(b, 0.0f);
    return Sdf(finish(std::move(n)));
}

Sdf Sdf::cylinder(float radius, float halfHeight)
{
    SdfNode n;
    n.kind = SdfKind::Cylinder;
    n.a = glm::vec4(radius, halfHeight, 0.0f, 0.0f);
    return Sdf(finish(std::move(n)));
}

Sdf Sdf::cone(float radius, float height)
{
    SdfNode n;
    n.kind = SdfKind::Cone;
    n.a = glm::vec4(radius, height, 0.0f, 0.0f);
    return Sdf(finish(std::move(n)));
}

Sdf Sdf::plane(glm::vec3 normal, float offset)
{
    SdfNode n;
    n.kind = SdfKind::Plane;
    n.a = glm::vec4(glm::normalize(normal), offset);
    return Sdf(finish(std::move(n)));
}

Sdf Sdf::metaballs(std::vector<Metaball> balls, float threshold)
{
    SdfNode n;
    n.kind = SdfKind::Metaballs;
    float smallest = Huge;
    for (const auto &ball : balls)
        smallest = std::min(smallest, ball.radius);
    // The field is not a distance: scale it so that steps near the surface are about right
    n.a = glm::vec4(threshold, balls.empty() ? 1.0f : 0.5f * smallest, 0.0f, 0.0f);
    n.balls = std::move(balls);
    return Sdf(finish(std::move(n)));
}

Sdf Sdf::translated(glm::vec3 offset) const
{
    return Sdf(unary(SdfKind::Translate, m_node, glm::vec4(offset, 0.0f)));
}

Sdf Sdf::rotated(const glm::quat &rotation) const
{
    SdfNode n;
    n.kind = SdfKind::Rotate;
    n.left = m_node;
    n.rotation = glm::normalize(rotation);
    return Sdf(finish(std::move(n)));
}

Sdf Sdf::scaled(float factor) const
{
    return Sdf(unary(SdfKind::Scale, m_node, glm::vec4(std::max(factor, 1e-6f), 0.0f, 0.0f, 0.0f)));
}

Sdf Sdf::twisted(float radiansPerUnit) const
{
    return Sdf(unary(SdfKind::Twist, m_node, glm::vec4(radiansPerUnit, 0.0f, 0.0f, 0.0f)));
}

Sdf Sdf::bent(float curvature) const
{
    return Sdf(unary(SdfKind::Bend, m_node, glm::vec4(curvature, 0.0f, 0.0f, 0.0f)));
}

Sdf Sdf::repeated(glm::vec3 spacing) const
{
    return Sdf(unary(SdfKind::Repeat, m_node, glm::vec4(glm::max(spacing, glm::vec3(0.0f)), 0.0f)));
}

Sdf Sdf::repeated(glm::vec3 spacing, glm::ivec3 count) const
{
    SdfNode n;
    n.kind = SdfKind::RepeatLimited;
    n.left = m_node;
    n.a = glm::vec4(glm::max(spacing, glm::vec3(0.0f)), 0.0f);
    n.count = glm::max(count, glm::ivec3(1));
    return Sdf(finish(std::move(n)));
}

Sdf Sdf::shell(float thickness) const
{
    return Sdf(unary(SdfKind::Shell, m_node, glm::vec4(std::abs(thickness), 0.0f, 0.0f, 0.0f)));
}

Sdf Sdf::rounded(float radius) const
{
    return Sdf(unary(SdfKind::Round, m_node, glm::vec4(radius, 0.0f, 0.0f, 0.0f)));
}

Sdf Sdf::displaced(const Noise &noise, float amplitude, const FractalSettings &settings) const
{
    SdfNode n;
    n.kind = SdfKind::Displace;
    n.left = m_node;
    n.a.x = amplitude;
    n.noise = noise;
    n.fractal = settings;
    return Sdf(finish(std::move(n)));
}

float Sdf::operator()(glm::vec3 p) const
{
    return evaluate(*m_node, p);
}

glm::vec3 Sdf::gradient(glm::vec3 p, float h) const
{
    const glm::vec3 dx(h, 0.0f, 0.0f), dy(0.0f, h, 0.0f), dz(0.0f, 0.0f, h);
    return glm::vec3((*this)(p + dx) - (*this)(p - dx), (*this)(p + dy) - (*this)(p - dy),
                     (*this)(p + dz) - (*this)(p - dz)) /
           (2.0f * h);
}

glm::vec3 Sdf::normal(glm::vec3 p) const
{
    const glm::vec3 g = gradient(p);
    const float len = glm::length(g);
    return len > 0.0f ? g / len : glm::vec3(0.0f, 1.0f, 0.0f);
}

Bounds Sdf::bounds() const
{
    return m_node->bounds;
}

bool Sdf::valid() const
{
    return m_node->kind != SdfKind::Empty;
}

bool Sdf::unbounded() const
{
    return m_node->unbounded;
}

bool Sdf::usesNoise() const
{
    return m_node->usesNoise;
}

std::uint32_t Sdf::noiseSeed() const
{
    return m_node->noiseSeed;
}

std::string Sdf::glsl(const std::string &name) const
{
    GlslWriter writer;
    const std::string d = writer.emit(*m_node, "p");
    std::string code = GlslHelpers;
    code += "float " + name + "(vec3 p)\n{\n" + writer.out.str() + "    return " + d + ";\n}\n";
    return code;
}

Sdf ivfproc::operator|(const Sdf &a, const Sdf &b)
{
    return Sdf(binary(SdfKind::Union, a.m_node, b.m_node));
}

Sdf ivfproc::operator&(const Sdf &a, const Sdf &b)
{
    return Sdf(binary(SdfKind::Intersect, a.m_node, b.m_node));
}

Sdf ivfproc::operator-(const Sdf &a, const Sdf &b)
{
    return Sdf(binary(SdfKind::Subtract, a.m_node, b.m_node));
}

Sdf ivfproc::smoothUnion(const Sdf &a, const Sdf &b, float k)
{
    return Sdf(binary(SdfKind::SmoothUnion, a.m_node, b.m_node, std::max(k, 0.0f)));
}

Sdf ivfproc::smoothIntersect(const Sdf &a, const Sdf &b, float k)
{
    return Sdf(binary(SdfKind::SmoothIntersect, a.m_node, b.m_node, std::max(k, 0.0f)));
}

Sdf ivfproc::smoothSubtract(const Sdf &a, const Sdf &b, float k)
{
    return Sdf(binary(SdfKind::SmoothSubtract, a.m_node, b.m_node, std::max(k, 0.0f)));
}

// ---------------------------------------------------------------------------------------------
// Meshing

ivf::MeshData ivfproc::dualContour(const ScalarFunction &field, const std::function<glm::vec3(glm::vec3)> &gradient,
                                   const Bounds &bounds, glm::ivec3 resolution, float creaseAngle)
{
    const SampledField grid = sampleField(field, bounds, resolution, true); // callers pass thread-safe fields
    const glm::ivec3 dims = grid.dimensions;
    const glm::ivec3 cells = dims - 1;
    const auto index = [&](int i, int j, int k) {
        return static_cast<std::size_t>(i) +
               static_cast<std::size_t>(dims.x) *
                   (static_cast<std::size_t>(j) + static_cast<std::size_t>(dims.y) * static_cast<std::size_t>(k));
    };
    const auto value = [&](int i, int j, int k) { return grid.values[index(i, j, k)]; };
    const auto position = [&](int i, int j, int k) {
        return grid.origin +
               grid.spacing * glm::vec3(static_cast<float>(i), static_cast<float>(j), static_cast<float>(k));
    };
    const auto cellIndex = [&](int i, int j, int k) {
        return static_cast<std::size_t>(i) +
               static_cast<std::size_t>(cells.x) *
                   (static_cast<std::size_t>(j) + static_cast<std::size_t>(cells.y) * static_cast<std::size_t>(k));
    };

    ivf::MeshData mesh;
    std::vector<std::int32_t> vertexOf(
        static_cast<std::size_t>(cells.x) * static_cast<std::size_t>(cells.y) * static_cast<std::size_t>(cells.z), -1);

    // The 12 edges of a cell as pairs of corner offsets
    static constexpr int edgeCorners[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3},
                                               {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};

    // One vertex per cell the surface passes through: the least-squares point of the planes at
    // the edge crossings, pulled towards their mean so flat and degenerate cases stay stable
    for (int k = 0; k < cells.z; ++k)
        for (int j = 0; j < cells.y; ++j)
            for (int i = 0; i < cells.x; ++i)
            {
                float v[8];
                glm::vec3 p[8];
                int inside = 0;
                for (int c = 0; c < 8; ++c)
                {
                    const int ci = i + (c & 1), cj = j + ((c >> 1) & 1), ck = k + ((c >> 2) & 1);
                    v[c] = value(ci, cj, ck);
                    p[c] = position(ci, cj, ck);
                    inside += v[c] < 0.0f ? 1 : 0;
                }
                if (inside == 0 || inside == 8)
                    continue;

                glm::mat3 ata(0.0f);
                glm::vec3 atb(0.0f), mass(0.0f);
                int crossings = 0;
                for (const auto &edge : edgeCorners)
                {
                    const float va = v[edge[0]], vb = v[edge[1]];
                    if ((va < 0.0f) == (vb < 0.0f))
                        continue;
                    const float t = va / (va - vb);
                    const glm::vec3 x = glm::mix(p[edge[0]], p[edge[1]], t);
                    glm::vec3 n = gradient(x);
                    const float len = glm::length(n);
                    n = len > 0.0f ? n / len : glm::vec3(0.0f);
                    ata += glm::outerProduct(n, n);
                    atb += n * glm::dot(n, x);
                    mass += x;
                    ++crossings;
                }
                mass /= static_cast<float>(crossings);

                // Solve (A^T A + lambda I)(x - mass) = A^T b - A^T A mass
                const float lambda = 0.02f;
                const glm::mat3 m = ata + glm::mat3(lambda);
                glm::vec3 x = mass;
                if (std::abs(glm::determinant(m)) > 1e-12f)
                    x = mass + glm::inverse(m) * (atb - ata * mass);
                // Keep the vertex in (or very near) its cell
                const glm::vec3 lo = p[0] - grid.spacing * 0.01f, hi = p[7] + grid.spacing * 0.01f;
                if (glm::any(glm::lessThan(x, lo)) || glm::any(glm::greaterThan(x, hi)))
                    x = glm::clamp(x, lo, hi);

                vertexOf[cellIndex(i, j, k)] = static_cast<std::int32_t>(mesh.positions.size());
                mesh.positions.push_back(x);
            }

    // A quad around every grid edge that crosses the surface, from the four cells sharing it
    auto addQuad = [&](const std::array<glm::ivec3, 4> &quadCells, glm::vec3 outwards) {
        std::array<std::uint32_t, 4> ids{};
        for (int q = 0; q < 4; ++q)
        {
            const glm::ivec3 c = quadCells[static_cast<std::size_t>(q)];
            if (glm::any(glm::lessThan(c, glm::ivec3(0))) || glm::any(glm::greaterThanEqual(c, cells)))
                return;
            const std::int32_t id = vertexOf[cellIndex(c.x, c.y, c.z)];
            if (id < 0)
                return;
            ids[static_cast<std::size_t>(q)] = static_cast<std::uint32_t>(id);
        }
        glm::uvec3 t0(ids[0], ids[1], ids[2]), t1(ids[0], ids[2], ids[3]);
        const glm::vec3 n = glm::cross(mesh.positions[ids[1]] - mesh.positions[ids[0]],
                                       mesh.positions[ids[2]] - mesh.positions[ids[0]]) +
                            glm::cross(mesh.positions[ids[2]] - mesh.positions[ids[0]],
                                       mesh.positions[ids[3]] - mesh.positions[ids[0]]);
        if (glm::dot(n, outwards) < 0.0f)
        {
            std::swap(t0.y, t0.z);
            std::swap(t1.y, t1.z);
        }
        for (const auto &t : {t0, t1})
            if (t.x != t.y && t.y != t.z && t.x != t.z)
                mesh.indices.push_back(t);
    };

    for (int k = 0; k < dims.z; ++k)
        for (int j = 0; j < dims.y; ++j)
            for (int i = 0; i < dims.x; ++i)
            {
                const float v0 = value(i, j, k);
                // Edges in +x, +y and +z from point (i, j, k)
                if (i + 1 < dims.x)
                {
                    const float v1 = value(i + 1, j, k);
                    if ((v0 < 0.0f) != (v1 < 0.0f))
                        addQuad({glm::ivec3(i, j - 1, k - 1), glm::ivec3(i, j, k - 1), glm::ivec3(i, j, k),
                                 glm::ivec3(i, j - 1, k)},
                                glm::vec3(v0 < 0.0f ? 1.0f : -1.0f, 0.0f, 0.0f));
                }
                if (j + 1 < dims.y)
                {
                    const float v1 = value(i, j + 1, k);
                    if ((v0 < 0.0f) != (v1 < 0.0f))
                        addQuad({glm::ivec3(i - 1, j, k - 1), glm::ivec3(i, j, k - 1), glm::ivec3(i, j, k),
                                 glm::ivec3(i - 1, j, k)},
                                glm::vec3(0.0f, v0 < 0.0f ? 1.0f : -1.0f, 0.0f));
                }
                if (k + 1 < dims.z)
                {
                    const float v1 = value(i, j, k + 1);
                    if ((v0 < 0.0f) != (v1 < 0.0f))
                        addQuad({glm::ivec3(i - 1, j - 1, k), glm::ivec3(i, j - 1, k), glm::ivec3(i, j, k),
                                 glm::ivec3(i - 1, j, k)},
                                glm::vec3(0.0f, 0.0f, v0 < 0.0f ? 1.0f : -1.0f));
                }
            }

    ensureAttributes(mesh);
    computeNormals(mesh, creaseAngle);
    return mesh;
}

ivf::MeshData ivfproc::meshSdf(const Sdf &sdf, const SdfMeshOptions &options)
{
    if (!sdf.valid())
        return {};
    Bounds bounds = options.bounds;
    if (glm::all(glm::equal(bounds.min, bounds.max)))
    {
        bounds = sdf.bounds();
        if (sdf.unbounded())
        {
            ivf::logWarning("meshSdf: the shape repeats infinitely; meshing -10..10 (pass bounds)", "ivfproc");
            bounds = intersectBounds(bounds, {glm::vec3(-10.0f), glm::vec3(10.0f)});
        }
    }
    const glm::vec3 size = bounds.size();
    bounds = grow(bounds, std::max(size.x, std::max(size.y, size.z)) * options.padding);
    const glm::vec3 padded = bounds.size();
    const float longest = std::max(padded.x, std::max(padded.y, padded.z));
    if (longest <= 0.0f)
        return {};
    const float cell = longest / static_cast<float>(std::max(options.resolution, 2));
    const glm::ivec3 dims = glm::max(glm::ivec3(glm::ceil(padded / cell)) + 1, glm::ivec3(2));

    if (options.method == SdfMesher::DualContouring)
        return dualContour([&](glm::vec3 p) { return sdf(p); },
                           [&](glm::vec3 p) { return sdf.gradient(p, cell * 0.05f); }, bounds, dims,
                           options.creaseAngle);

    // Marching cubes; normals from the field's gradient at the vertices (sharper than the grid's)
    ivf::MeshData mesh = meshField([&](glm::vec3 p) { return sdf(p); }, bounds, dims, 0.0f, true);
    for (std::size_t i = 0; i < mesh.positions.size(); ++i)
    {
        const glm::vec3 g = sdf.gradient(mesh.positions[i], cell * 0.05f);
        const float len = glm::length(g);
        if (len > 0.0f)
            mesh.normals[i] = g / len;
    }
    return mesh;
}
