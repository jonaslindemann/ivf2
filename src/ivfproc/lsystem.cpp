#include <ivfproc/lsystem.h>
#include <ivfproc/random.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cmath>
#include <format>

using namespace ivfproc;

namespace {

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

// A successor's module: its symbol and an expression per parameter
struct ModuleTemplate {
    char symbol{0};
    std::uint8_t count{0};
    std::array<int, Module::MaxParams> params{};
};

struct Rule {
    char symbol{0};
    int arity{-1}; // -1: matches any number of parameters
    Pool pool;
    int condition{-1};
    int weight{-1};
    std::vector<ModuleTemplate> successor;
};

std::string_view trim(std::string_view s)
{
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())))
        s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())))
        s.remove_suffix(1);
    return s;
}

bool isSymbol(char c)
{
    return std::isgraph(static_cast<unsigned char>(c)) && c != '(' && c != ')' && c != ',';
}

// Parses a module string ("F(l*0.5)[+A(l)]") into templates with compiled parameters
ivf::Result<void> parseModules(std::string_view text, Pool &pool, const std::vector<std::string> &params,
                               const std::map<std::string, float> &constants, std::vector<ModuleTemplate> &out)
{
    std::size_t i = 0;
    while (i < text.size())
    {
        const char c = text[i];
        if (std::isspace(static_cast<unsigned char>(c)))
        {
            ++i;
            continue;
        }
        if (!isSymbol(c))
            return ivf::makeError(ivf::ErrorCode::InvalidData, std::format("'{}' is not a module symbol", c), "LSystem");
        ModuleTemplate module;
        module.symbol = c;
        ++i;
        std::size_t j = i;
        while (j < text.size() && std::isspace(static_cast<unsigned char>(text[j])))
            ++j;
        if (j < text.size() && text[j] == '(')
        {
            // Arguments: split at commas outside nested parentheses
            int depth = 0;
            std::size_t start = j + 1;
            std::size_t k = j;
            for (; k < text.size(); ++k)
            {
                const char d = text[k];
                if (d == '(')
                    ++depth;
                else if (d == ')' || (d == ',' && depth == 1))
                {
                    if (d == ')')
                        --depth;
                    if (depth == 0 || d == ',')
                    {
                        if (module.count >= Module::MaxParams)
                            return ivf::makeError(ivf::ErrorCode::InvalidData,
                                                  std::format("module '{}' has more than {} parameters", c,
                                                              Module::MaxParams),
                                                  "LSystem");
                        ExprParser parser(text.substr(start, k - start), pool, params, constants);
                        const int root = parser.parseAll();
                        if (root < 0)
                            return ivf::makeError(ivf::ErrorCode::InvalidData,
                                                  std::format("in '{}': {}", text.substr(start, k - start),
                                                              parser.error()),
                                                  "LSystem");
                        module.params[module.count++] = root;
                        start = k + 1;
                    }
                    if (depth == 0)
                        break;
                }
            }
            if (depth != 0)
                return ivf::makeError(ivf::ErrorCode::InvalidData, std::format("missing ')' after '{}'", c), "LSystem");
            i = k + 1;
        }
        out.push_back(module);
    }
    return {};
}

void instantiate(const Rule &rule, const ModuleTemplate &t, const float *params, Random &rng, std::vector<Module> &out)
{
    Module m;
    m.symbol = t.symbol;
    m.count = t.count;
    for (std::uint8_t p = 0; p < t.count; ++p)
        m.params[p] = rule.pool.eval(t.params[p], params, rng);
    out.push_back(m);
}

} // namespace

struct LSystem::Impl {
    std::map<std::string, float> constants;
    std::vector<Module> axiom;
    std::vector<Rule> rules;
    std::array<std::vector<int>, 256> bySymbol;
};

LSystem::LSystem() : m(std::make_unique<Impl>())
{}

LSystem::~LSystem() = default;

LSystem::LSystem(const LSystem &other) : m(std::make_unique<Impl>(*other.m))
{}

LSystem &LSystem::operator=(const LSystem &other)
{
    if (this != &other)
        m = std::make_unique<Impl>(*other.m);
    return *this;
}

LSystem::LSystem(LSystem &&) noexcept = default;
LSystem &LSystem::operator=(LSystem &&) noexcept = default;

std::string ivfproc::toString(const std::vector<Module> &modules)
{
    std::string s;
    for (const auto &m : modules)
    {
        s += m.symbol;
        if (m.count > 0)
        {
            s += '(';
            for (std::uint8_t p = 0; p < m.count; ++p)
            {
                if (p > 0)
                    s += ',';
                s += std::format("{:g}", m.params[p]);
            }
            s += ')';
        }
    }
    return s;
}

ivf::Result<LSystem> LSystem::parse(std::string_view text)
{
    LSystem system;
    int lineNumber = 0;
    bool haveAxiom = false;
    while (!text.empty())
    {
        ++lineNumber;
        const auto eol = text.find('\n');
        std::string_view line = text.substr(0, eol);
        text = eol == std::string_view::npos ? std::string_view{} : text.substr(eol + 1);
        if (const auto hash = line.find('#'); hash != std::string_view::npos)
            line = line.substr(0, hash);
        line = trim(line);
        if (line.empty())
            continue;

        auto lineError = [&](const ivf::Error &e) {
            return ivf::makeError(e.code, std::format("line {}: {}", lineNumber, e.message), "LSystem");
        };
        if (line.starts_with("axiom:"))
        {
            if (auto r = system.setAxiom(line.substr(6)); !r)
                return lineError(r.error());
            haveAxiom = true;
        }
        else if (line.find("->") != std::string_view::npos)
        {
            if (auto r = system.addRule(line); !r)
                return lineError(r.error());
        }
        else if (const auto eq = line.find('='); eq != std::string_view::npos)
        {
            const std::string name(trim(line.substr(0, eq)));
            const bool valid = !name.empty() && (std::isalpha(static_cast<unsigned char>(name[0])) || name[0] == '_') &&
                               std::all_of(name.begin(), name.end(), [](char c) {
                                   return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
                               });
            if (!valid)
                return ivf::makeError(ivf::ErrorCode::InvalidData,
                                      std::format("line {}: '{}' is not a constant's name", lineNumber, name),
                                      "LSystem");
            Pool pool;
            const std::vector<std::string> noParams;
            ExprParser parser(line.substr(eq + 1), pool, noParams, system.m->constants);
            const int root = parser.parseAll();
            if (root < 0)
                return ivf::makeError(ivf::ErrorCode::InvalidData,
                                      std::format("line {}: {}", lineNumber, parser.error()), "LSystem");
            Random unused;
            system.setConstant(name, pool.eval(root, nullptr, unused));
        }
        else
            return ivf::makeError(ivf::ErrorCode::InvalidData,
                                  std::format("line {}: expected 'axiom:', a rule with '->' or 'name = value': '{}'",
                                              lineNumber, line),
                                  "LSystem");
    }
    if (!haveAxiom)
        return ivf::makeError(ivf::ErrorCode::InvalidData, "no 'axiom:' line", "LSystem");
    return system;
}

void LSystem::setConstant(const std::string &name, float value)
{
    m->constants[name] = value;
}

float LSystem::constant(const std::string &name, float fallback) const
{
    const auto it = m->constants.find(name);
    return it != m->constants.end() ? it->second : fallback;
}

const std::map<std::string, float> &LSystem::constants() const
{
    return m->constants;
}

ivf::Result<void> LSystem::setAxiom(std::string_view text)
{
    Rule holder;
    std::vector<ModuleTemplate> templates;
    const std::vector<std::string> noParams;
    if (auto r = parseModules(text, holder.pool, noParams, m->constants, templates); !r)
        return std::unexpected(r.error());
    m->axiom.clear();
    Random rng(0x6178696fULL); // rand() in an axiom: fixed
    for (const auto &t : templates)
        instantiate(holder, t, nullptr, rng, m->axiom);
    return {};
}

ivf::Result<void> LSystem::addRule(std::string_view text)
{
    const auto arrow = text.find("->");
    if (arrow == std::string_view::npos)
        return ivf::makeError(ivf::ErrorCode::InvalidData, "a rule needs '->'", "LSystem");
    std::string_view head = trim(text.substr(0, arrow));
    const std::string_view successor = text.substr(arrow + 2);

    Rule rule;
    // Weight: "~expression" at the end of the head
    std::string_view weightText;
    if (const auto tilde = head.rfind('~'); tilde != std::string_view::npos)
    {
        weightText = trim(head.substr(tilde + 1));
        head = trim(head.substr(0, tilde));
    }
    // Condition: after the first ':'
    std::string_view conditionText;
    if (const auto colon = head.find(':'); colon != std::string_view::npos)
    {
        conditionText = trim(head.substr(colon + 1));
        head = trim(head.substr(0, colon));
    }
    // Predecessor: a symbol and optional parameter names
    if (head.empty() || !isSymbol(head[0]))
        return ivf::makeError(ivf::ErrorCode::InvalidData, std::format("'{}' is not a predecessor", head), "LSystem");
    rule.symbol = head[0];
    std::vector<std::string> names;
    std::string_view rest = trim(head.substr(1));
    if (!rest.empty())
    {
        if (rest.front() != '(' || rest.back() != ')')
            return ivf::makeError(ivf::ErrorCode::InvalidData,
                                  std::format("expected parameter names in parentheses after '{}'", rule.symbol),
                                  "LSystem");
        rest = rest.substr(1, rest.size() - 2);
        while (true)
        {
            const auto comma = rest.find(',');
            const std::string name(trim(rest.substr(0, comma)));
            if (name.empty() || !(std::isalpha(static_cast<unsigned char>(name[0])) || name[0] == '_'))
                return ivf::makeError(ivf::ErrorCode::InvalidData,
                                      std::format("'{}' is not a parameter name", name), "LSystem");
            names.push_back(name);
            if (comma == std::string_view::npos)
                break;
            rest = rest.substr(comma + 1);
        }
        if (names.size() > static_cast<std::size_t>(Module::MaxParams))
            return ivf::makeError(ivf::ErrorCode::InvalidData,
                                  std::format("more than {} parameters", Module::MaxParams), "LSystem");
        rule.arity = static_cast<int>(names.size());
    }
    auto compile = [&](std::string_view expression, int &root) -> ivf::Result<void> {
        ExprParser parser(expression, rule.pool, names, m->constants);
        root = parser.parseAll();
        if (root < 0)
            return ivf::makeError(ivf::ErrorCode::InvalidData, std::format("in '{}': {}", expression, parser.error()),
                                  "LSystem");
        return {};
    };
    if (!conditionText.empty())
        if (auto r = compile(conditionText, rule.condition); !r)
            return r;
    if (!weightText.empty())
        if (auto r = compile(weightText, rule.weight); !r)
            return r;
    if (auto r = parseModules(successor, rule.pool, names, m->constants, rule.successor); !r)
        return r;

    m->bySymbol[static_cast<unsigned char>(rule.symbol)].push_back(static_cast<int>(m->rules.size()));
    m->rules.push_back(std::move(rule));
    return {};
}

std::size_t LSystem::ruleCount() const
{
    return m->rules.size();
}

const std::vector<Module> &LSystem::axiom() const
{
    return m->axiom;
}

std::vector<Module> LSystem::step(const std::vector<Module> &modules, std::uint32_t seed) const
{
    std::vector<Module> out;
    out.reserve(modules.size() * 2);
    Random rng(seed, 0x6c737973ULL); // stream "lsys"
    std::vector<std::pair<int, float>> candidates;
    for (const auto &module : modules)
    {
        const auto &ids = m->bySymbol[static_cast<unsigned char>(module.symbol)];
        candidates.clear();
        float total = 0.0f;
        for (int id : ids)
        {
            const Rule &rule = m->rules[static_cast<std::size_t>(id)];
            if (rule.arity >= 0 && rule.arity != module.count)
                continue;
            if (rule.condition >= 0 && rule.pool.eval(rule.condition, module.params.data(), rng) == 0.0f)
                continue;
            const float weight =
                rule.weight >= 0 ? std::max(rule.pool.eval(rule.weight, module.params.data(), rng), 0.0f) : 1.0f;
            if (weight <= 0.0f)
                continue;
            candidates.emplace_back(id, weight);
            total += weight;
        }
        if (candidates.empty())
        {
            out.push_back(module);
            continue;
        }
        int chosen = candidates.front().first;
        if (candidates.size() > 1)
        {
            float pick = rng.uniform() * total;
            for (const auto &[id, weight] : candidates)
            {
                chosen = id;
                pick -= weight;
                if (pick < 0.0f)
                    break;
            }
        }
        const Rule &rule = m->rules[static_cast<std::size_t>(chosen)];
        for (const auto &t : rule.successor)
            instantiate(rule, t, module.params.data(), rng, out);
    }
    return out;
}

ivf::Result<std::vector<Module>> LSystem::derive(int iterations, std::uint32_t seed, std::size_t maxModules) const
{
    std::vector<Module> modules = m->axiom;
    for (int i = 0; i < iterations; ++i)
    {
        modules = step(modules, hashCombine(seed, static_cast<std::uint32_t>(i)));
        if (modules.size() > maxModules)
            return ivf::makeError(ivf::ErrorCode::InvalidArgument,
                                  std::format("the string grew beyond {} modules after {} of {} iterations",
                                              maxModules, i + 1, iterations),
                                  "LSystem");
    }
    return modules;
}
