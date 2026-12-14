#include <ivf/node.h>

#include <ivf/render_context.h>
#include <ivf/renderer.h>
#include <ivf/selection_manager.h>
#include <ivf/transform_manager.h>
#include <ivf/shader_manager.h>
#include <ivf/texture_manager.h>

using namespace ivf;

std::shared_ptr<Node> Node::parent() const
{
    return m_parent.lock();
}

void Node::setParent(std::shared_ptr<Node> parent)
{
    m_parent = parent;
}

void Node::draw()
{
    draw(*RenderContext::currentOrFallback());
}

void Node::draw(RenderContext &context)
{
    auto *xfm = context.transforms();
    RenderQueue queue;
    CollectState state;
    state.world = xfm->modelMatrix();
    collect(queue, state);
    queue.sortForView(xfm->viewPos());
    Renderer renderer(context);
    renderer.setTransparencyBlending(true);
    renderer.execute(queue);
}

void Node::collect(RenderQueue &queue, const CollectState &state)
{
    if (!m_visible)
        return;
    queue.add(drawItem(state));
}

DrawItem Node::drawItem(const CollectState &state) const
{
    DrawItem item;
    item.node = const_cast<Node *>(this);
    item.parentWorld = state.world;
    item.world = childState(state).world;
    item.material = state.material;
    item.textureSource = state.textureSource;
    item.castShadows = state.castShadows && m_castShadows;

    // Explicit layer, else the layer of the material actually used
    const Material *material = (m_material && m_useMaterial) ? m_material.get() : state.material.get();
    if (m_renderLayer)
        item.layer = *m_renderLayer;
    else if (material != nullptr)
        item.layer = material->renderLayer();
    return item;
}

void Node::setRenderLayer(RenderLayer layer)
{
    m_renderLayer = layer;
}

void Node::clearRenderLayer()
{
    m_renderLayer.reset();
}

std::optional<RenderLayer> Node::renderLayer() const
{
    return m_renderLayer;
}

CollectState Node::childState(const CollectState &state) const
{
    CollectState child = state;
    if (m_material && m_useMaterial)
        child.material = m_material;
    if (m_useTexture)
        child.textureSource = const_cast<Node *>(this);
    child.castShadows = state.castShadows && m_castShadows;
    return child;
}

void ivf::Node::drawSelection()
{
    if (m_visible)
        doDrawSelection();
}

void ivf::Node::setMaterial(std::shared_ptr<Material> material)
{
    m_material = material;
}

std::shared_ptr<Material> ivf::Node::material() const
{
    return m_material;
}

void Node::setTexture(std::shared_ptr<Texture> texture)
{
    m_texture = texture;
    
    // Backward compatibility: also set as first texture in multitexture array
    if (m_textures.empty()) {
        m_textures.push_back(texture);
    } else {
        m_textures[0] = texture;
    }
    
    if (m_material != nullptr)
        m_material->setUseTexture(true);

    m_useTexture = true;
}

std::shared_ptr<Texture> ivf::Node::texture() const
{
    return m_texture;
}

void ivf::Node::addTexture(std::shared_ptr<Texture> texture)
{
    if (m_textures.size() >= 8) {
        // Maximum of 8 textures supported - silently ignore
        return;
    }
    m_textures.push_back(texture);
    
    // Keep the primary texture pointer in sync with first texture for backward compatibility
    if (m_textures.size() == 1) {
        m_texture = texture;
    }
    
    m_useMultiTexturing = m_textures.size() > 1;
    m_useTexture = true;
}

void ivf::Node::setTexture(size_t index, std::shared_ptr<Texture> texture)
{
    if (index >= 8) {
        // Texture index exceeds maximum - silently ignore
        return;
    }
    
    if (index >= m_textures.size()) {
        m_textures.resize(index + 1);
    }
    m_textures[index] = texture;
    
    // Update primary texture if index 0
    if (index == 0) {
        m_texture = texture;
    }
    
    m_useMultiTexturing = m_textures.size() > 1;
    m_useTexture = true;
}

void ivf::Node::removeTexture(size_t index)
{
    if (index < m_textures.size()) {
        m_textures.erase(m_textures.begin() + index);
        m_useMultiTexturing = m_textures.size() > 1;
        
        // Update primary texture if we removed index 0
        if (index == 0 && !m_textures.empty()) {
            m_texture = m_textures[0];
        } else if (m_textures.empty()) {
            m_texture = nullptr;
            m_useTexture = false;
        }
    }
}

void ivf::Node::clearTextures()
{
    m_textures.clear();
    m_texture = nullptr;
    m_useMultiTexturing = false;
    m_useTexture = false;
}

std::shared_ptr<Texture> ivf::Node::texture(size_t index)
{
    if (index < m_textures.size()) {
        return m_textures[index];
    }
    return nullptr;
}

void ivf::Node::bindTextures()
{
    auto context = RenderContext::currentOrFallback();
    auto program = context->shaders()->currentProgram();
    auto textureManager = context->textures();

    // The stock shader's texture switch and blend state are uniforms of the program, shared by
    // all draws: set them for this node's draw, so nothing drawn before (a TextNode turns
    // texturing off, a texture with its own blend mode) leaks into it. The blend mode comes from
    // the first texture if it has its own (Texture::setUseLocalBlendMode()), else from the
    // TextureManager; TextureManager::setUseTexture(false) turns texturing off everywhere.
    const std::shared_ptr<Texture> first = m_textures.empty() ? m_texture : m_textures.front();
    const bool local = first && first->useLocalBlendMode() != 0;
    program->uniformBool("useTexture", first != nullptr && textureManager->useTexture());
    program->uniformInt("blendMode",
                        static_cast<int>(local ? first->blendMode() : textureManager->textureBlendMode()));
    program->uniformFloat("blendFactor", local ? first->blendFactor() : textureManager->blendFactor());

    if (m_useMultiTexturing && m_textures.size() > 1) {
        // Multitexture path - using span for safe access
        program->uniformBool("useMultiTexturing", true);
        program->uniformInt("activeTextureCount", static_cast<int>(m_textures.size()));
        
        auto textureSpan = textures();
        const size_t maxTextures = std::min(textureSpan.size(), size_t(8));
        
        for (size_t i = 0; i < maxTextures; ++i) {
            if (textureSpan[i]) {
                textureSpan[i]->setTexUnit(static_cast<GLint>(i));
                textureSpan[i]->bind();
                
                // Set per-texture blend mode and factor using array uniforms
                std::string indexStr = std::to_string(i);
                program->uniformInt("textureBlendModes[" + indexStr + "]", 
                                   static_cast<int>(textureSpan[i]->blendMode()));
                program->uniformFloat("textureBlendFactors[" + indexStr + "]", 
                                     textureSpan[i]->blendFactor());
            }
        }
        
        // Bind texture array samplers
        for (size_t i = 0; i < maxTextures; ++i) {
            std::string samplerName = "textures[" + std::to_string(i) + "]";
            program->uniformInt(samplerName, static_cast<int>(i));
        }
    } else {
        // Single texture path (backward compatible)
        program->uniformBool("useMultiTexturing", false);
        program->uniformInt("activeTextureCount", 1);

        if (m_texture) {
            m_texture->bind();
            program->uniformInt("texture0", 0);
        }
    }
}

void ivf::Node::setName(std::string_view name)
{
    m_name = name;
}

std::string ivf::Node::name() const
{
    return m_name;
}

uint32_t ivf::Node::enumerateIds(uint32_t startId)
{
    return this->doEnumerateIds(startId);
}

void ivf::Node::accept(NodeVisitor *visitor)
{
    visitor->visit(this);
}

void Node::doPreDraw()
{
    // doPreDraw() has no context parameter: the renderer draws with its context current
    RenderContext &context = *RenderContext::currentOrFallback();
    context.selection()->setObjectId(m_objectId);

    if ((m_material != nullptr) && (m_useMaterial))
    {
        m_material->apply(context);
        context.countMaterialApply();
    }
    
    // Use bindTextures instead of single texture bind
    if (m_useTexture)
        bindTextures();
}

void ivf::Node::doDraw()
{}

std::optional<bool> ivf::Node::intersectRay(const Ray & /*ray*/, const glm::mat4 & /*world*/, float /*maxDistance*/,
                                           RayHit & /*hit*/) const
{
    return std::nullopt;
}

void ivf::Node::doDrawPass(const DrawContext & /*context*/)
{
    doDraw();
}

void ivf::Node::unbindTextures()
{
    if (m_useMultiTexturing && m_textures.size() > 1) {
        // Use span view for safe iteration
        for (const auto& tex : textures()) {
            if (tex) {
                tex->unbind();
            }
        }
    } else if (m_texture) {
        m_texture->unbind();
    }
}

void ivf::Node::doPostDraw()
{
    if (m_useTexture)
        unbindTextures();
    if (m_material && m_useMaterial)
        m_material->unapply(*RenderContext::currentOrFallback());
    onPostDraw();
}

void ivf::Node::doDrawSelection()
{}

void ivf::Node::doSetup()
{}

uint32_t ivf::Node::doEnumerateIds(uint32_t startId)
{
    m_objectId = startId;
    return startId + 1;
}

void ivf::Node::setupProperties()
{
    addProperty("Name", &m_name, "Node");
    addProperty("Visible", &m_visible, "Node");
    addProperty("Use Material", &m_useMaterial, "Node");
    addProperty("Use Texture", &m_useTexture, "Node");
    addProperty("Use MultiTexturing", &m_useMultiTexturing, "Node");
}
