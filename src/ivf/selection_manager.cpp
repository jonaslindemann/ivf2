#include <ivf/selection_manager.h>
#include <ivf/render_context.h>

#include <ivf/shader_manager.h>


using namespace ivf;

SelectionManager::SelectionManager()
    : m_objectId(0), m_savedObjectId(0), m_objectIdId(-1), m_selectionRendering(false),
      m_savedSelectionRendering(false), m_selectionRenderingId(-1)
{
    m_objectIdId = RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformLoc("objectId");
    m_selectionRenderingId = RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformLoc("selectionRendering");
}

void ivf::SelectionManager::setObjectId(uint32_t objectId)
{
    m_objectId = objectId;
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformUInt(m_objectIdId, m_objectId);
}

uint32_t ivf::SelectionManager::objectId() const
{
    return m_objectId;
}

void ivf::SelectionManager::setSelectionRendering(bool selectionRendering)
{
    m_selectionRendering = selectionRendering;
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformBool(m_selectionRenderingId, m_selectionRendering);
}

bool ivf::SelectionManager::selectionRendering() const
{
    return m_selectionRendering;
}

void ivf::SelectionManager::apply()
{
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformUInt(m_objectIdId, m_objectId);
    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformBool(m_selectionRenderingId, m_selectionRendering);
}

void SelectionManager::saveState()
{
    m_savedObjectId = m_objectId;
    m_savedSelectionRendering = m_selectionRendering;
}

void SelectionManager::restoreState()
{
    m_objectId = m_savedObjectId;
    m_selectionRendering = m_savedSelectionRendering;
    apply();
}

void SelectionManager::refreshForProgram()
{
    auto prog = RenderContext::currentOrFallback()->shaders()->currentProgram();
    m_objectIdId = prog->uniformLoc("objectId");
    m_selectionRenderingId = prog->uniformLoc("selectionRendering");
}
