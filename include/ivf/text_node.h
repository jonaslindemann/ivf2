#pragma once

#include <ivf/font_manager.h>
#include <ivf/transform_node.h>

#include <glad/glad.h>
#include <glm/glm.hpp>

#include <map>
#include <string>

namespace ivf {

/**
 * @enum TextAlignX
 * @brief Horizontal text alignment options.
 */
enum class TextAlignX {
    Left,   ///< Align text to the left.
    Center, ///< Center text horizontally.
    Right,   ///< Align text to the right.
    // Names before 2.0
    LEFT [[deprecated("Use TextAlignX::Left")]] = Left,
    CENTER [[deprecated("Use TextAlignX::Center")]] = Center,
    RIGHT [[deprecated("Use TextAlignX::Right")]] = Right,
};

/**
 * @enum TextAlignY
 * @brief Vertical text alignment options.
 */
enum class TextAlignY {
    Bottom, ///< Align text to the bottom.
    Middle, ///< Center text vertically.
    Top,     ///< Align text to the top.
    // Names before 2.0
    BOTTOM [[deprecated("Use TextAlignY::Bottom")]] = Bottom,
    MIDDLE [[deprecated("Use TextAlignY::Middle")]] = Middle,
    TOP [[deprecated("Use TextAlignY::Top")]] = Top,
};

/**
 * @class TextNode
 * @brief TransformNode for rendering 2D/3D text with alignment and color options.
 *
 * The TextNode class manages and renders text using glyph textures, supporting
 * alignment, scaling, and color options. It provides methods to set the text string,
 * size, alignment, and color, and to query the rendered text's width and height.
 * Inherits from TransformNode for positioning and transformation in the scene.
 */
class TextNode : public TransformNode {
private:
    std::string m_text;                        ///< Text string to render.
    const GlyphMap *m_glyphs{nullptr};         ///< Glyphs (owned by the FontManager).

    bool m_textRendering;     ///< Whether text rendering is enabled.
    bool m_useFixedTextColor; ///< Whether to use a fixed text color.
    glm::vec3 m_textColor;    ///< Text color.

    int m_maxPixels; ///< Pixel size the glyphs are rasterised at (see setResolution()).
    float m_scale;   ///< Text scale factor.

    TextAlignX m_textAlignX; ///< Horizontal alignment.
    TextAlignY m_textAlignY; ///< Vertical alignment.

    float m_textWidth;  ///< Computed width of the rendered text.
    float m_textHeight; ///< Computed height of the rendered text.

    GLuint m_VAO{0};       ///< Vertex array object (0 until first drawn).
    GLuint m_vertexVBO{0}; ///< Vertex buffer object for vertices.
    GLuint m_texVBO{0};    ///< Vertex buffer object for texture coordinates.
    GLuint m_normalVBO{0}; ///< Vertex buffer object for normals.
    GLuint m_colorVBO{0};  ///< Vertex buffer object for colors.
    GLuint m_indexVBO{0};  ///< Index buffer object.

    bool m_warnedNoFont{false}; ///< The missing font has been logged.

    /**
     * @brief Get the glyphs of the current font, if there is one and they are not set yet.
     */
    void updateCharMap();

    /**
     * @brief Prepare OpenGL buffers for text rendering.
     */
    void prepareBuffers();

    /**
     * @brief Update the computed text width and height.
     */
    void updateTextSize();

    [[nodiscard]] const CharacterInfo &glyph(char c) const;

public:
    /**
     * @brief Constructor.
     */
    TextNode();

    /**
     * @brief Factory method to create a shared pointer to a TextNode instance.
     * @return std::shared_ptr<TextNode> New TextNode instance.
     */
    [[nodiscard]] static std::shared_ptr<TextNode> create();

    /**
     * @brief Set the text string to render.
     * @param text New text string.
     */
    void setText(const std::string &text);

    /**
     * @brief Get the current text string.
     * @return std::string Text string.
     */
    std::string text() const;

    /**
     * @brief Set the text size (scale).
     * @param size New text size.
     */
    void setSize(const float size);

    /**
     * @brief Get the current text size (scale).
     * @return float Text size.
     */
    float size() const;

    /**
     * @brief Pixel size the glyphs are rasterised at (default 400).
     *
     * Large values suit text scaled in 3D. For text drawn at a known pixel size (an
     * OverlayNode), set it to the same value as setSize(): glyphs are then drawn one texel
     * per pixel and stay sharp. Glyph textures are shared per font and size.
     */
    void setResolution(int pixels);

    /** @brief See setResolution(). */
    [[nodiscard]] int resolution() const;

    /**
     * @brief Draw the text in a fixed colour, independent of material and lighting.
     */
    void setColor(const glm::vec3 &color);

    /** @brief The fixed text colour (see setColor()). */
    [[nodiscard]] glm::vec3 color() const;

    /** @brief Use the fixed colour of setColor() (true) or the lit material colour (false, default). */
    void setUseColor(bool flag);

    /** @brief See setUseColor(). */
    [[nodiscard]] bool useColor() const;

    /**
     * @brief Set the horizontal text alignment.
     * @param align Alignment option.
     */
    void setAlignX(const TextAlignX align);

    /**
     * @brief Set the vertical text alignment.
     * @param align Alignment option.
     */
    void setAlignY(const TextAlignY align);

    /**
     * @brief Get the current horizontal text alignment.
     * @return TextAlignX Alignment option.
     */
    TextAlignX alignX() const;

    /**
     * @brief Get the current vertical text alignment.
     * @return TextAlignY Alignment option.
     */
    TextAlignY alignY() const;

    /**
     * @brief Get the computed width of the rendered text.
     * @return float Text width.
     */
    float textWidth();

    /**
     * @brief Get the computed height of the rendered text.
     * @return float Text height.
     */
    float textHeight();

protected:
    /**
     * @brief Internal draw method for rendering the text.
     */
    virtual void doDraw();

    virtual void setupProperties();
    virtual void onPropertyChanged(const std::string &propertyName);
};

/**
 * @typedef TextNodePtr
 * @brief Shared pointer type for TextNode.
 */
using TextNodePtr = std::shared_ptr<TextNode>;

} // namespace ivf
