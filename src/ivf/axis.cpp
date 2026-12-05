#include <ivf/axis.h>
#include <ivf/render_context.h>

#include <ivf/light_manager.h>

using namespace ivf;

Axis::Axis(GLfloat size) : m_size(size)
{
    this->doSetup();
    this->setName("Axis");
}

Axis::~Axis()
{}

std::shared_ptr<Axis> ivf::Axis::create(GLfloat size)
{
    return std::make_shared<Axis>(size);
}

void Axis::setSize(GLfloat size)
{
    m_size = size;
    this->refresh();
}

GLfloat Axis::size() const
{
    return m_size;
}

void ivf::Axis::doSetup()
{
    this->clear();
    this->newMesh(6);

    mesh()->begin(GL_LINES);

    mesh()->vertex3d(0.0, 0.0, 0.0);
    mesh()->color3f(1.0, 0.0, 0.0);
    mesh()->vertex3d(m_size, 0.0, 0.0);
    mesh()->color3f(1.0, 0.0, 0.0);

    mesh()->vertex3d(0.0, 0.0, 0.0);
    mesh()->color3f(0.0, 1.0, 0.0);
    mesh()->vertex3d(0.0, m_size, 0.0);
    mesh()->color3f(0.0, 1.0, 0.0);

    mesh()->vertex3d(0.0, 0.0, 0.0);
    mesh()->color3f(0.0, 0.0, 1.0);
    mesh()->vertex3d(0.0, 0.0, m_size);
    mesh()->color3f(0.0, 0.0, 1.0);

    mesh()->end();
}

void Axis::doPreDraw()
{
    RenderContext::currentOrFallback()->lights()->saveState();
    RenderContext::currentOrFallback()->lights()->disableLighting();
}

void Axis::doPostDraw()
{
    RenderContext::currentOrFallback()->lights()->restoreState();
}
