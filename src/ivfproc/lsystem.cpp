#include "expression.h"

#include <ivfproc/lsystem.h>
#include <ivfproc/random.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cmath>
#include <format>

using namespace ivfproc;
using ivfproc::detail::ExprParser;
using ivfproc::detail::Pool;

namespace {

// A successor's module: its symbol and an expression per parameter
struct ModuleTemplate {
    char symbol{0};
    std::uint8_t count{0};
    std::array<int, Module::MaxParams> params{};
};

// A module of a rule's context: its symbol, the number of parameters it must have (-1: any)
// and the number of names the rule gives them
struct ContextModule {
    char symbol{0};
    int arity{-1};
};

// Parameters of the context modules and the predecessor, laid out one after another
constexpr std::size_t MaxContext = 8;
using ParamBuffer = std::array<float, (MaxContext + 1) * Module::MaxParams>;

struct Rule {
    char symbol{0};
    int arity{-1}; // -1: matches any number of parameters
    std::vector<ContextModule> left;  // left context, nearest module last
    std::vector<ContextModule> right; // right context, nearest module first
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
    std::array<bool, 256> ignored{};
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
        if (line.starts_with("ignore:"))
            system.setIgnored(trim(line.substr(7)));
        else if (line.starts_with("axiom:"))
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
    // Contexts: "left < predecessor > right", '<' and '>' outside parentheses
    std::string_view leftText, rightText;
    {
        int depth = 0;
        std::size_t lt = std::string_view::npos, gt = std::string_view::npos;
        for (std::size_t i = 0; i < head.size(); ++i)
        {
            if (head[i] == '(')
                ++depth;
            else if (head[i] == ')')
                --depth;
            else if (depth == 0 && head[i] == '<' && lt == std::string_view::npos)
                lt = i;
            else if (depth == 0 && head[i] == '>')
                gt = i;
        }
        if (gt != std::string_view::npos && (lt == std::string_view::npos || gt > lt))
        {
            rightText = trim(head.substr(gt + 1));
            head = trim(head.substr(0, gt));
        }
        if (lt != std::string_view::npos)
        {
            leftText = trim(head.substr(0, lt));
            head = trim(head.substr(lt + 1));
        }
    }

    // A pattern: modules with optional parameter names, e.g. "A(x) B"
    std::vector<std::string> names;
    auto pattern = [&](std::string_view text, std::vector<ContextModule> &out) -> ivf::Result<void> {
        std::size_t i = 0;
        while (i < text.size())
        {
            if (std::isspace(static_cast<unsigned char>(text[i])))
            {
                ++i;
                continue;
            }
            if (!isSymbol(text[i]))
                return ivf::makeError(ivf::ErrorCode::InvalidData, std::format("'{}' is not a module symbol", text[i]),
                                      "LSystem");
            ContextModule module{text[i], -1};
            ++i;
            std::size_t j = i;
            while (j < text.size() && std::isspace(static_cast<unsigned char>(text[j])))
                ++j;
            if (j < text.size() && text[j] == '(')
            {
                const auto close = text.find(')', j);
                if (close == std::string_view::npos)
                    return ivf::makeError(ivf::ErrorCode::InvalidData,
                                          std::format("missing ')' after '{}'", module.symbol), "LSystem");
                std::string_view list = text.substr(j + 1, close - j - 1);
                module.arity = 0;
                while (true)
                {
                    const auto comma = list.find(',');
                    const std::string name(trim(list.substr(0, comma)));
                    if (name.empty() || !(std::isalpha(static_cast<unsigned char>(name[0])) || name[0] == '_'))
                        return ivf::makeError(ivf::ErrorCode::InvalidData,
                                              std::format("'{}' is not a parameter name", name), "LSystem");
                    if (std::find(names.begin(), names.end(), name) != names.end())
                        return ivf::makeError(ivf::ErrorCode::InvalidData,
                                              std::format("parameter name '{}' used twice", name), "LSystem");
                    names.push_back(name);
                    ++module.arity;
                    if (comma == std::string_view::npos)
                        break;
                    list = list.substr(comma + 1);
                }
                if (module.arity > Module::MaxParams)
                    return ivf::makeError(ivf::ErrorCode::InvalidData,
                                          std::format("more than {} parameters", Module::MaxParams), "LSystem");
                i = close + 1;
            }
            out.push_back(module);
        }
        return {};
    };
    std::vector<ContextModule> predecessor;
    if (auto r = pattern(leftText, rule.left); !r)
        return r;
    if (auto r = pattern(head, predecessor); !r)
        return r;
    if (predecessor.size() != 1)
        return ivf::makeError(ivf::ErrorCode::InvalidData,
                              std::format("'{}': the predecessor must be one module", head), "LSystem");
    if (auto r = pattern(rightText, rule.right); !r)
        return r;
    if (rule.left.size() + rule.right.size() > MaxContext)
        return ivf::makeError(ivf::ErrorCode::InvalidData,
                              std::format("contexts of more than {} modules", MaxContext), "LSystem");
    rule.symbol = predecessor.front().symbol;
    rule.arity = predecessor.front().arity;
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

void LSystem::setIgnored(std::string_view symbols)
{
    m->ignored.fill(false);
    for (char c : symbols)
        if (!std::isspace(static_cast<unsigned char>(c)))
            m->ignored[static_cast<unsigned char>(c)] = true;
}

std::vector<Module> LSystem::step(const std::vector<Module> &modules, std::uint32_t seed) const
{
    std::vector<Module> out;
    out.reserve(modules.size() * 2);
    Random rng(seed, 0x6c737973ULL); // stream "lsys"
    std::vector<std::pair<int, float>> candidates;
    std::vector<ParamBuffer> buffers;

    // Matching brackets, for contexts that skip side branches
    const auto n = static_cast<long long>(modules.size());
    std::vector<long long> match;
    bool contexts = false;
    for (const auto &rule : m->rules)
        contexts = contexts || !rule.left.empty() || !rule.right.empty();
    if (contexts)
    {
        match.assign(modules.size(), -1);
        std::vector<long long> open;
        for (long long i = 0; i < n; ++i)
        {
            if (modules[static_cast<std::size_t>(i)].symbol == '[')
                open.push_back(i);
            else if (modules[static_cast<std::size_t>(i)].symbol == ']' && !open.empty())
            {
                match[static_cast<std::size_t>(i)] = open.back();
                match[static_cast<std::size_t>(open.back())] = i;
                open.pop_back();
            }
        }
    }
    auto ignored = [&](char c) { return m->ignored[static_cast<unsigned char>(c)]; };
    auto fits = [](const ContextModule &pattern, const Module &module) {
        return pattern.symbol == module.symbol && (pattern.arity < 0 || pattern.arity == module.count);
    };
    auto copyParams = [](const ContextModule &pattern, const Module &module, ParamBuffer &buffer, std::size_t &at) {
        for (int p = 0; p < std::max(pattern.arity, 0); ++p)
            buffer[at++] = module.params[static_cast<std::size_t>(p)];
    };
    // Left context: walk back on the same branch (side branches skipped, a '[' leads to the
    // module the branch grows from)
    auto matchLeft = [&](long long i, const Rule &rule, ParamBuffer &buffer, std::size_t &at) {
        std::vector<const Module *> found(rule.left.size());
        long long j = i - 1;
        for (std::size_t k = rule.left.size(); k-- > 0;)
        {
            for (;; --j)
            {
                if (j < 0)
                    return false;
                const char c = modules[static_cast<std::size_t>(j)].symbol;
                if (c == ']')
                {
                    j = match[static_cast<std::size_t>(j)];
                    if (j < 0)
                        return false;
                }
                else if (c != '[' && !ignored(c))
                    break;
            }
            const Module &candidate = modules[static_cast<std::size_t>(j)];
            if (!fits(rule.left[k], candidate))
                return false;
            found[k] = &candidate;
            --j;
        }
        for (std::size_t k = 0; k < rule.left.size(); ++k)
            copyParams(rule.left[k], *found[k], buffer, at);
        return true;
    };
    // Right context: walk forward on the same branch (side branches skipped, the branch's end stops)
    auto matchRight = [&](long long i, const Rule &rule, ParamBuffer &buffer, std::size_t &at) {
        long long j = i + 1;
        for (const auto &pattern : rule.right)
        {
            for (;; ++j)
            {
                if (j >= n)
                    return false;
                const char c = modules[static_cast<std::size_t>(j)].symbol;
                if (c == ']')
                    return false;
                if (c == '[')
                {
                    j = match[static_cast<std::size_t>(j)];
                    if (j < 0)
                        return false;
                }
                else if (!ignored(c))
                    break;
            }
            const Module &candidate = modules[static_cast<std::size_t>(j)];
            if (!fits(pattern, candidate))
                return false;
            copyParams(pattern, candidate, buffer, at);
            ++j;
        }
        return true;
    };

    for (long long i = 0; i < n; ++i)
    {
        const Module &module = modules[static_cast<std::size_t>(i)];
        const auto &ids = m->bySymbol[static_cast<unsigned char>(module.symbol)];
        candidates.clear();
        buffers.resize(std::max(buffers.size(), ids.size()));
        float total = 0.0f;
        bool withContext = false; // rules with a matching context win over those without
        for (std::size_t r = 0; r < ids.size(); ++r)
        {
            const int id = ids[r];
            const Rule &rule = m->rules[static_cast<std::size_t>(id)];
            if (rule.arity >= 0 && rule.arity != module.count)
                continue;
            const bool hasContext = !rule.left.empty() || !rule.right.empty();
            if (withContext && !hasContext)
                continue;
            ParamBuffer &buffer = buffers[r];
            std::size_t at = 0;
            if (!rule.left.empty() && !matchLeft(i, rule, buffer, at))
                continue;
            for (int p = 0; p < std::max(rule.arity, 0); ++p)
                buffer[at++] = module.params[static_cast<std::size_t>(p)];
            if (!rule.right.empty() && !matchRight(i, rule, buffer, at))
                continue;
            if (rule.condition >= 0 && rule.pool.eval(rule.condition, buffer.data(), rng) == 0.0f)
                continue;
            const float weight =
                rule.weight >= 0 ? std::max(rule.pool.eval(rule.weight, buffer.data(), rng), 0.0f) : 1.0f;
            if (weight <= 0.0f)
                continue;
            if (hasContext && !withContext)
            {
                candidates.clear(); // drop the context-free rules found so far
                total = 0.0f;
                withContext = true;
            }
            candidates.emplace_back(static_cast<int>(r), weight);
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
            for (const auto &[r, weight] : candidates)
            {
                chosen = r;
                pick -= weight;
                if (pick < 0.0f)
                    break;
            }
        }
        const Rule &rule = m->rules[static_cast<std::size_t>(ids[static_cast<std::size_t>(chosen)])];
        for (const auto &t : rule.successor)
            instantiate(rule, t, buffers[static_cast<std::size_t>(chosen)].data(), rng, out);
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
