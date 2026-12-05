#include <ivf/plane.h>

#include <ivf/geometry_builders.h>

using namespace ivf;

Plane::Plane(double width, double depth, int rows, int cols)
    : m_width(width), m_depth(depth), m_rows(rows), m_cols(cols)
{
    this->doSetup();
    this->setName("Plane");
}

std::shared_ptr<Plane> Plane::create(double width, double depth, int rows, int cols)
{
    return std::make_shared<Plane>(width, depth, rows, cols);
}

void Plane::set(double width, double depth, int rows, int cols)
{
    m_width = width;
    m_depth = depth;
    m_rows = rows;
    m_cols = cols;
    this->refresh();
}

void Plane::doSetup()
{
    this->createFromMeshData(geometry::plane(m_width, m_depth, m_rows, m_cols)); // also sets the bounding box
}

void ivf::Plane::setupProperties()
{
    MeshNode::setupProperties();
    addProperty("Width", &m_width, "Geometry");
    addProperty("Depth", &m_depth, "Geometry");
    addProperty("Rows", &m_rows, "Geometry");
    addProperty("Columns", &m_cols, "Geometry");
}

void ivf::Plane::onPropertyChanged(const std::string &/*name*/)
{
    this->refresh();
}
