#pragma once

/**
 * @file input.h
 * @brief Keyboard and mouse codes used by ivf2's input API.
 *
 * Window event functions (ivfui::GLFWWindow::onKey(), onMouseButton(), ...) take these types
 * instead of the windowing system's integer codes. The values are the same as GLFW's, so a
 * host built on GLFW converts with a cast; other hosts (Qt, SDL, the web) translate their own
 * codes.
 *
 * @code
 * void onKey(ivf::Key key, int scancode, ivf::InputAction action, ivf::Modifiers mods) override
 * {
 *     if (action != ivf::InputAction::Press)
 *         return;
 *     if (key == ivf::Key::R && mods.control())
 *         reset();
 * }
 * @endcode
 */

namespace ivf {

/**
 * @brief A key on the keyboard, named after its position on a US layout.
 *
 * Letters and digits are keys, not characters: on another layout Key::Z may be labelled Y.
 * Use GLFWWindow::onChar() for typed characters.
 */
enum class Key : int {
    Unknown = -1,

    Space = 32,
    Apostrophe = 39,
    Comma = 44,
    Minus = 45,
    Period = 46,
    Slash = 47,
    Digit0 = 48,
    Digit1 = 49,
    Digit2 = 50,
    Digit3 = 51,
    Digit4 = 52,
    Digit5 = 53,
    Digit6 = 54,
    Digit7 = 55,
    Digit8 = 56,
    Digit9 = 57,
    Semicolon = 59,
    Equal = 61,
    A = 65,
    B = 66,
    C = 67,
    D = 68,
    E = 69,
    F = 70,
    G = 71,
    H = 72,
    I = 73,
    J = 74,
    K = 75,
    L = 76,
    M = 77,
    N = 78,
    O = 79,
    P = 80,
    Q = 81,
    R = 82,
    S = 83,
    T = 84,
    U = 85,
    V = 86,
    W = 87,
    X = 88,
    Y = 89,
    Z = 90,
    LeftBracket = 91,
    Backslash = 92,
    RightBracket = 93,
    GraveAccent = 96,
    World1 = 161,
    World2 = 162,

    Escape = 256,
    Enter = 257,
    Tab = 258,
    Backspace = 259,
    Insert = 260,
    Delete = 261,
    Right = 262,
    Left = 263,
    Down = 264,
    Up = 265,
    PageUp = 266,
    PageDown = 267,
    Home = 268,
    End = 269,
    CapsLock = 280,
    ScrollLock = 281,
    NumLock = 282,
    PrintScreen = 283,
    Pause = 284,
    F1 = 290,
    F2 = 291,
    F3 = 292,
    F4 = 293,
    F5 = 294,
    F6 = 295,
    F7 = 296,
    F8 = 297,
    F9 = 298,
    F10 = 299,
    F11 = 300,
    F12 = 301,
    F13 = 302,
    F14 = 303,
    F15 = 304,
    F16 = 305,
    F17 = 306,
    F18 = 307,
    F19 = 308,
    F20 = 309,
    F21 = 310,
    F22 = 311,
    F23 = 312,
    F24 = 313,
    F25 = 314,
    Keypad0 = 320,
    Keypad1 = 321,
    Keypad2 = 322,
    Keypad3 = 323,
    Keypad4 = 324,
    Keypad5 = 325,
    Keypad6 = 326,
    Keypad7 = 327,
    Keypad8 = 328,
    Keypad9 = 329,
    KeypadDecimal = 330,
    KeypadDivide = 331,
    KeypadMultiply = 332,
    KeypadSubtract = 333,
    KeypadAdd = 334,
    KeypadEnter = 335,
    KeypadEqual = 336,
    LeftShift = 340,
    LeftControl = 341,
    LeftAlt = 342,
    LeftSuper = 343,
    RightShift = 344,
    RightControl = 345,
    RightAlt = 346,
    RightSuper = 347,
    Menu = 348,
};

/** @brief A mouse button. */
enum class MouseButton : int {
    None = -1, ///< No button (for example before the first click).
    Left = 0,
    Right = 1,
    Middle = 2,
    Button4 = 3,
    Button5 = 4,
    Button6 = 5,
    Button7 = 6,
    Button8 = 7,
};

/** @brief What happened to a key or mouse button. */
enum class InputAction : int {
    Release = 0, ///< Released.
    Press = 1,   ///< Pressed.
    Repeat = 2,  ///< Held down until it repeated (keys only).
};

/**
 * @brief The modifier keys held during a key or mouse button event.
 */
class Modifiers {
public:
    static constexpr int Shift = 0x01;    ///< Bit of either Shift key.
    static constexpr int Control = 0x02;  ///< Bit of either Control key.
    static constexpr int Alt = 0x04;      ///< Bit of either Alt key.
    static constexpr int Super = 0x08;    ///< Bit of either Super (Windows, Command) key.
    static constexpr int CapsLock = 0x10; ///< Bit set while Caps Lock is on.
    static constexpr int NumLock = 0x20;  ///< Bit set while Num Lock is on.

    constexpr Modifiers() = default;
    /** @brief Modifiers from a bit mask (the constants above, the same bits as GLFW's). */
    constexpr explicit Modifiers(int bits) : m_bits(bits) {}

    constexpr int bits() const { return m_bits; }
    constexpr bool shift() const { return (m_bits & Shift) != 0; }
    constexpr bool control() const { return (m_bits & Control) != 0; }
    constexpr bool alt() const { return (m_bits & Alt) != 0; }
    constexpr bool super() const { return (m_bits & Super) != 0; }
    constexpr bool capsLock() const { return (m_bits & CapsLock) != 0; }
    constexpr bool numLock() const { return (m_bits & NumLock) != 0; }

    /** @brief True if no Shift, Control, Alt or Super key is held (lock keys do not count). */
    constexpr bool none() const { return (m_bits & (Shift | Control | Alt | Super)) == 0; }

    constexpr bool operator==(const Modifiers &) const = default;

private:
    int m_bits{0};
};

} // namespace ivf
