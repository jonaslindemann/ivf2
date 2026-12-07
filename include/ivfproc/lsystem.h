#pragma once

/**
 * @file lsystem.h
 * @brief L-systems: parametric, stochastic string rewriting, with rules written as text.
 *
 * An L-system rewrites a string of modules (a symbol with up to Module::MaxParams numeric
 * parameters) in parallel: every module with a matching rule is replaced by the rule's
 * successor. Rules are written in the notation of "The Algorithmic Beauty of Plants":
 *
 * @code
 * # A tree with decreasing lengths and widths
 * iterations = 7
 * angle = 28
 * r = 0.72                                  # constants: name = expression
 * axiom: !(0.12) F(1.6) A(1, 0.12)
 * A(l, w) : l > 0.15 -> !(w) F(l) [&(angle) A(l*r, w*r)] /(137.5) [&(angle) A(l*r, w*r)]
 * A(l, w) ~2 -> L(0.3)                      # weights choose between rules (stochastic)
 * A(l, w) ~1 -> F(l*0.5) L(0.25)
 * @endcode
 *
 * A rule is `[left <] predecessor [> right] [: condition] [~weight] -> successor`. The
 * predecessor is a symbol with optional parameter names; the condition and the successor's
 * parameters are expressions of those names and the constants: numbers, + - * / % ^, comparisons, && || !, parentheses and the
 * functions sin, cos, tan, sqrt, abs, floor, min, max, pow (radians) and rand(lo, hi) (random per
 * derivation, from the seed). When several rules match a module, one is chosen with probability
 * proportional to the weights (default 1). Modules without a matching rule stay as they are.
 *
 * Context-sensitive rules apply only where the predecessor has the given neighbours, e.g.
 * `A(a) < B(b) > C(c) : a < c -> B(a + b)` (the contexts' parameter names can be used too).
 * Contexts are matched along the branch: to the left, side branches (`[...]`) are skipped and a
 * branch's start leads to the module it grows from; to the right, side branches are skipped and
 * a branch's end stops the match. Symbols listed in an `ignore:` line (e.g. `ignore: +-F`) are
 * skipped by contexts. Where rules with a matching context exist, rules without one are not
 * used. `<` and `>` cannot be used as symbols in a rule's head.
 *
 * The symbols mean nothing to the L-system; ivfproc::interpret() (plant.h) reads them as turtle
 * commands. Lines starting with `#` (and text after `#`) are comments.
 */

#include <ivf/result.h>

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ivfproc {

/** @brief One module of an L-system string: a symbol and its parameters. */
struct Module {
    static constexpr int MaxParams = 6;

    char symbol{0};
    std::uint8_t count{0}; ///< Number of parameters used.
    std::array<float, MaxParams> params{};

    /** @brief Parameter @p i, or @p fallback if the module has fewer parameters. */
    [[nodiscard]] float param(int i, float fallback) const
    {
        return i < count ? params[static_cast<std::size_t>(i)] : fallback;
    }
};

/** @brief The modules as text, e.g. `F(1.5)[+A(0.7)]`. */
[[nodiscard]] std::string toString(const std::vector<Module> &modules);

/**
 * @brief A parametric, stochastic L-system (see the file description).
 *
 * @code
 * auto plant = ivfproc::LSystem::parse(text);
 * if (!plant)
 *     return; // plant.error().message says which line is wrong
 * auto modules = plant->derive(plant->constant("iterations", 5), seed);
 * @endcode
 */
class LSystem {
public:
    LSystem();
    ~LSystem();
    LSystem(const LSystem &other);
    LSystem &operator=(const LSystem &other);
    LSystem(LSystem &&) noexcept;
    LSystem &operator=(LSystem &&) noexcept;

    /** @brief An L-system from text: constants, `axiom:` and rules, one per line. */
    [[nodiscard]] static ivf::Result<LSystem> parse(std::string_view text);

    /** @brief Define a constant (before parse()-ing more rules with addRule()). */
    void setConstant(const std::string &name, float value);

    /** @brief A constant's value, or @p fallback if it is not defined. */
    [[nodiscard]] float constant(const std::string &name, float fallback = 0.0f) const;

    /** @brief The constants by name. */
    [[nodiscard]] const std::map<std::string, float> &constants() const;

    /** @brief Set the axiom from text (parameters may use the constants). */
    [[nodiscard]] ivf::Result<void> setAxiom(std::string_view text);

    /** @brief Add a rule written as text (see the file description). */
    [[nodiscard]] ivf::Result<void> addRule(std::string_view text);

    /** @brief Symbols that contexts skip (as an `ignore:` line). */
    void setIgnored(std::string_view symbols);

    /** @brief Number of rules. */
    [[nodiscard]] std::size_t ruleCount() const;

    /** @brief The axiom's modules. */
    [[nodiscard]] const std::vector<Module> &axiom() const;

    /**
     * @brief Rewrite the axiom @p iterations times. Fails if the string grows beyond
     * @p maxModules (rules that explode).
     */
    [[nodiscard]] ivf::Result<std::vector<Module>> derive(int iterations, std::uint32_t seed = 1,
                                                          std::size_t maxModules = 4'000'000) const;

    /** @brief One rewriting step of @p modules (rand() and rule choices from @p seed). */
    [[nodiscard]] std::vector<Module> step(const std::vector<Module> &modules, std::uint32_t seed) const;

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

} // namespace ivfproc
