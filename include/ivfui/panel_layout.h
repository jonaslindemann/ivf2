#pragma once

/**
 * @file panel_layout.h
 * @brief Where ImGui panels open, so that every application lays them out the same way.
 */

#include <imgui.h>

namespace ivfui {

/**
 * @brief Standard places for panels.
 *
 * The layout every ivf2 window and example follows:
 * - TopLeft: the application's panels, below the menu button; several stack as title bars.
 * - TopRight: the built-in tools (camera, scene and effect inspectors, render statistics).
 * - BottomLeft: status lines, transport and timeline bars, hints.
 * - BottomRight: performance (the FPS window).
 * - Center: dialogs and the keyboard shortcuts.
 */
enum class PanelPlacement {
    Free,        ///< No position: ImGui's default.
    TopLeft,     ///< Application panels, below the menu button (the default of UiWindow).
    TopRight,    ///< Built-in tools.
    BottomLeft,  ///< Status, transport and hints.
    BottomRight, ///< Performance.
    Center,      ///< Dialogs.
};

/**
 * @brief Position the next ImGui window (call before ImGui::Begin()).
 *
 * @param placement Where it opens.
 * @param index Position among panels at the same place: 0 is the corner, each step moves one
 *              title bar away from it (down at the top, up at the bottom), so collapsed panels
 *              form a list of title bars.
 * @param cond When the position applies: ImGuiCond_FirstUseEver (default) lets the user move
 *             the panel and keeps it there (also across runs through imgui.ini);
 *             ImGuiCond_Always pins it, e.g. for a status line that follows the window size.
 *
 * Positions are relative to the main viewport's work area (below a visible menu bar) and
 * scale with the font size, so they suit high-DPI displays.
 *
 * @code
 * ivfui::placeNextWindow(ivfui::PanelPlacement::TopLeft);
 * ImGui::SetNextWindowSize({320, 0}, ImGuiCond_FirstUseEver);
 * ImGui::Begin("Settings");
 * @endcode
 */
void placeNextWindow(PanelPlacement placement, int index = 0, ImGuiCond cond = ImGuiCond_FirstUseEver);

/** @brief Gap between panels and the window edges (pixels, from the font size). */
[[nodiscard]] float panelMargin();

/** @brief Height kept free at the top left for the menu button (pixels, from the font size). */
[[nodiscard]] float menuButtonReserve();

} // namespace ivfui
