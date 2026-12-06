#pragma once

// Internal to ivfproc (not installed): arithmetic expressions compiled to a flat pool of nodes,
// shared by the L-system rules and the JSON shape grammar. Constants are folded at compile
// time; names are parameters (looked up by index when evaluated) or constants.

#include <ivfproc/random.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ivfproc::detail {

// ---------------------------------------------------------------------------------------------
// Expressions: compiled to a flat pool of nodes, constants folded at compile time
// ---------------------------------------------------------------------------------------------

enum class Op : std::uint8_t {
    Number,
    Param,
    Neg,
    Not,
    Add,
    Sub,
    Mul,
    Div,
    Mod,
    Pow,
    Lt,
    Gt,
    Le,
    Ge,
    Eq,
    Ne,
    And,
    Or,
    Call
};

enum class Fn : std::uint8_t {
    Sin,
    Cos,
    Tan,
    Sqrt,
    Abs,
    Floor,
    Min,
    Max,
    PowFn,
    Rand
};

struct Node {
    Op op{Op::Number};
    Fn fn{Fn::Sin};
    float value{0.0f};
    int a{-1};
    int b{-1};
};

struct Pool {
    std::vector<Node> nodes;

    int add(Node node)
    {
        nodes.push_back(node);
        return static_cast<int>(nodes.size()) - 1;
    }

    float eval(int i, const float *params, Random &rng) const
    {
        const Node &n = nodes[static_cast<std::size_t>(i)];
        switch (n.op)
        {
        case Op::Number:
            return n.value;
        case Op::Param:
            return params[n.a];
        case Op::Neg:
            return -eval(n.a, params, rng);
        case Op::Not:
            return eval(n.a, params, rng) == 0.0f ? 1.0f : 0.0f;
        case Op::And:
            return (eval(n.a, params, rng) != 0.0f && eval(n.b, params, rng) != 0.0f) ? 1.0f : 0.0f;
        case Op::Or:
            return (eval(n.a, params, rng) != 0.0f || eval(n.b, params, rng) != 0.0f) ? 1.0f : 0.0f;
        case Op::Call: {
            const float x = eval(n.a, params, rng);
            const float y = n.b >= 0 ? eval(n.b, params, rng) : 0.0f;
            switch (n.fn)
            {
            case Fn::Sin:
                return std::sin(x);
            case Fn::Cos:
                return std::cos(x);
            case Fn::Tan:
                return std::tan(x);
            case Fn::Sqrt:
                return std::sqrt(std::max(x, 0.0f));
            case Fn::Abs:
                return std::abs(x);
            case Fn::Floor:
                return std::floor(x);
            case Fn::Min:
                return std::min(x, y);
            case Fn::Max:
                return std::max(x, y);
            case Fn::PowFn:
                return std::pow(x, y);
            case Fn::Rand:
                return rng.uniform(x, y);
            }
            return 0.0f;
        }
        default:
            break;
        }
        const float x = eval(n.a, params, rng);
        const float y = eval(n.b, params, rng);
        switch (n.op)
        {
        case Op::Add:
            return x + y;
        case Op::Sub:
            return x - y;
        case Op::Mul:
            return x * y;
        case Op::Div:
            return y != 0.0f ? x / y : 0.0f;
        case Op::Mod:
            return y != 0.0f ? std::fmod(x, y) : 0.0f;
        case Op::Pow:
            return std::pow(x, y);
        case Op::Lt:
            return x < y ? 1.0f : 0.0f;
        case Op::Gt:
            return x > y ? 1.0f : 0.0f;
        case Op::Le:
            return x <= y ? 1.0f : 0.0f;
        case Op::Ge:
            return x >= y ? 1.0f : 0.0f;
        case Op::Eq:
            return x == y ? 1.0f : 0.0f;
        case Op::Ne:
            return x != y ? 1.0f : 0.0f;
        default:
            return 0.0f;
        }
    }
};

// Recursive descent: or > and > comparison > sum > product > unary > power > primary
class ExprParser {
public:
    ExprParser(std::string_view text, Pool &pool, const std::vector<std::string> &params,
               const std::map<std::string, float> &constants)
        : m_text(text), m_pool(pool), m_params(params), m_constants(constants)
    {}

    // Parses the whole text as one expression; returns the root or -1 (error() says why)
    int parseAll()
    {
        const int root = parseOr();
        skipSpace();
        if (root >= 0 && m_pos < m_text.size())
            return fail(std::format("unexpected '{}'", m_text.substr(m_pos)));
        return root;
    }

    [[nodiscard]] const std::string &error() const
    {
        return m_error;
    }

private:
    std::string_view m_text;
    std::size_t m_pos{0};
    Pool &m_pool;
    const std::vector<std::string> &m_params;
    const std::map<std::string, float> &m_constants;
    std::string m_error;

    int fail(std::string message)
    {
        if (m_error.empty())
            m_error = std::move(message);
        return -1;
    }

    void skipSpace()
    {
        while (m_pos < m_text.size() && std::isspace(static_cast<unsigned char>(m_text[m_pos])))
            ++m_pos;
    }

    bool accept(std::string_view token)
    {
        skipSpace();
        if (m_text.substr(m_pos, token.size()) == token)
        {
            m_pos += token.size();
            return true;
        }
        return false;
    }

    // Folds operations on numbers into a number
    int binary(Op op, int a, int b)
    {
        if (a < 0 || b < 0)
            return -1;
        const Node &na = m_pool.nodes[static_cast<std::size_t>(a)];
        const Node &nb = m_pool.nodes[static_cast<std::size_t>(b)];
        Node node{op, Fn::Sin, 0.0f, a, b};
        if (na.op == Op::Number && nb.op == Op::Number && op != Op::Call)
        {
            Random unused;
            const int tmp = m_pool.add(node);
            const float value = m_pool.eval(tmp, nullptr, unused);
            m_pool.nodes.resize(static_cast<std::size_t>(a < b ? a : b)); // drop a, b and tmp
            return m_pool.add(Node{Op::Number, Fn::Sin, value, -1, -1});
        }
        return m_pool.add(node);
    }

    int parseOr()
    {
        int left = parseAnd();
        while (left >= 0 && accept("||"))
            left = binary(Op::Or, left, parseAnd());
        return left;
    }

    int parseAnd()
    {
        int left = parseComparison();
        while (left >= 0 && accept("&&"))
            left = binary(Op::And, left, parseComparison());
        return left;
    }

    int parseComparison()
    {
        int left = parseSum();
        if (left < 0)
            return -1;
        static constexpr std::pair<std::string_view, Op> ops[] = {{"<=", Op::Le}, {">=", Op::Ge}, {"==", Op::Eq},
                                                                  {"!=", Op::Ne}, {"<", Op::Lt},  {">", Op::Gt}};
        for (const auto &[token, op] : ops)
            if (accept(token))
                return binary(op, left, parseSum());
        return left;
    }

    int parseSum()
    {
        int left = parseProduct();
        while (left >= 0)
        {
            if (accept("+"))
                left = binary(Op::Add, left, parseProduct());
            else if (accept("-"))
                left = binary(Op::Sub, left, parseProduct());
            else
                break;
        }
        return left;
    }

    int parseProduct()
    {
        int left = parseUnary();
        while (left >= 0)
        {
            if (accept("*"))
                left = binary(Op::Mul, left, parseUnary());
            else if (accept("/"))
                left = binary(Op::Div, left, parseUnary());
            else if (accept("%"))
                left = binary(Op::Mod, left, parseUnary());
            else
                break;
        }
        return left;
    }

    int parseUnary()
    {
        if (accept("-"))
        {
            const int a = parseUnary();
            if (a < 0)
                return -1;
            Node &n = m_pool.nodes[static_cast<std::size_t>(a)];
            if (n.op == Op::Number)
            {
                n.value = -n.value;
                return a;
            }
            return m_pool.add(Node{Op::Neg, Fn::Sin, 0.0f, a, -1});
        }
        if (accept("+"))
            return parseUnary();
        if (m_text.substr(m_pos, 2) != "!=" && accept("!"))
        {
            const int a = parseUnary();
            if (a < 0)
                return -1;
            Node &n = m_pool.nodes[static_cast<std::size_t>(a)];
            if (n.op == Op::Number)
            {
                n.value = n.value == 0.0f ? 1.0f : 0.0f;
                return a;
            }
            return m_pool.add(Node{Op::Not, Fn::Sin, 0.0f, a, -1});
        }
        return parsePower();
    }

    int parsePower()
    {
        const int base = parsePrimary();
        if (base >= 0 && accept("^"))
            return binary(Op::Pow, base, parseUnary()); // right associative
        return base;
    }

    int parsePrimary()
    {
        skipSpace();
        if (m_pos >= m_text.size())
            return fail("expression ends too early");
        const char c = m_text[m_pos];
        if (accept("("))
        {
            const int inner = parseOr();
            if (inner >= 0 && !accept(")"))
                return fail("missing ')'");
            return inner;
        }
        if (std::isdigit(static_cast<unsigned char>(c)) || c == '.')
        {
            std::size_t end = m_pos;
            while (end < m_text.size() &&
                   (std::isdigit(static_cast<unsigned char>(m_text[end])) || m_text[end] == '.' ||
                    ((m_text[end] == 'e' || m_text[end] == 'E') && end + 1 < m_text.size() &&
                     (std::isdigit(static_cast<unsigned char>(m_text[end + 1])) || m_text[end + 1] == '-'))))
                end += (m_text[end] == 'e' || m_text[end] == 'E') ? 2 : 1;
            // strtof (libc++ has no floating-point from_chars); "C" locale digits only reach here
            const std::string digits(m_text.substr(m_pos, end - m_pos));
            char *parsed = nullptr;
            const float value = std::strtof(digits.c_str(), &parsed);
            if (parsed != digits.c_str() + digits.size())
                return fail(std::format("bad number '{}'", digits));
            m_pos = end;
            return m_pool.add(Node{Op::Number, Fn::Sin, value, -1, -1});
        }
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_')
        {
            std::size_t end = m_pos;
            while (end < m_text.size() && (std::isalnum(static_cast<unsigned char>(m_text[end])) || m_text[end] == '_'))
                ++end;
            const std::string name(m_text.substr(m_pos, end - m_pos));
            m_pos = end;
            if (accept("("))
                return parseCall(name);
            for (std::size_t i = 0; i < m_params.size(); ++i)
                if (m_params[i] == name)
                    return m_pool.add(Node{Op::Param, Fn::Sin, 0.0f, static_cast<int>(i), -1});
            if (const auto it = m_constants.find(name); it != m_constants.end())
                return m_pool.add(Node{Op::Number, Fn::Sin, it->second, -1, -1});
            if (name == "pi")
                return m_pool.add(Node{Op::Number, Fn::Sin, 3.14159265358979f, -1, -1});
            return fail(std::format("unknown name '{}'", name));
        }
        return fail(std::format("unexpected '{}'", m_text.substr(m_pos)));
    }

    int parseCall(const std::string &name)
    {
        static const std::map<std::string, std::pair<Fn, int>> functions = {
            {"sin", {Fn::Sin, 1}},     {"cos", {Fn::Cos, 1}},     {"tan", {Fn::Tan, 1}},  {"sqrt", {Fn::Sqrt, 1}},
            {"abs", {Fn::Abs, 1}},     {"floor", {Fn::Floor, 1}}, {"min", {Fn::Min, 2}},  {"max", {Fn::Max, 2}},
            {"pow", {Fn::PowFn, 2}},   {"rand", {Fn::Rand, 2}}};
        const auto it = functions.find(name);
        if (it == functions.end())
            return fail(std::format("unknown function '{}'", name));
        const auto [fn, arity] = it->second;
        const int a = parseOr();
        int b = -1;
        if (a >= 0 && arity == 2)
        {
            if (!accept(","))
                return fail(std::format("{}() takes two arguments", name));
            b = parseOr();
        }
        if (a < 0 || (arity == 2 && b < 0))
            return -1;
        if (!accept(")"))
            return fail(std::format("missing ')' after the arguments of {}()", name));
        const Node &na = m_pool.nodes[static_cast<std::size_t>(a)];
        const bool constant = fn != Fn::Rand && na.op == Op::Number &&
                              (b < 0 || m_pool.nodes[static_cast<std::size_t>(b)].op == Op::Number);
        const int call = m_pool.add(Node{Op::Call, fn, 0.0f, a, b});
        if (constant)
        {
            Random unused;
            const float value = m_pool.eval(call, nullptr, unused);
            m_pool.nodes.resize(static_cast<std::size_t>(a)); // drop the arguments and the call
            return m_pool.add(Node{Op::Number, Fn::Sin, value, -1, -1});
        }
        return call;
    }
};

} // namespace ivfproc::detail
