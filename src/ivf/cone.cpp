#include <ivf/cone.h>

#include <ivf/geometry_builders.h>

using namespace ivf;

Cone::Cone(double radius, double size, int slices, int segments, double start, double sweep)
    : m_radius(radius), m_size(size), m_slices(slices), m_segments(segments), m_start(start), m_sweep(sweep)
{
    this->doSetup();
    this->setName("Cone");
}

std::shared_ptr<Cone> Cone::create(double radius, double size, int slices, int segments, double start, double sweep)
{
    return std::make_shared<Cone>(radius, size, slices, segments, start, sweep);
}

void ivf::Cone::set(double radius, double size, int slices, int segments, double start, double sweep)
{
    m_radius = radius;
    m_size = size;
    m_slices = slices;
    m_segments = segments;
    m_start = start;
    m_sweep = sweep;
    this->refresh();
}

void Cone::doSetup()
{
    this->createFromMeshData(geometry::cone(m_radius, m_size / 2.0, m_slices, m_segments, m_start, m_sweep)); // also sets the bounding box
}

void ivf::Cone::setupProperties()
{
    MeshNode::setupProperties();
    addProperty("Base radius", &m_radius, "Geometry");
    addProperty("Height", &m_size, "Geometry");
    addProperty("Slices", &m_slices, "Geometry");
    addProperty("Segments", &m_segments, "Geometry");
    addProperty("Start angle", &m_start, "Geometry");
    addProperty("Sweep angle", &m_sweep, "Geometry");
}

void ivf::Cone::onPropertyChanged(const std::string &/*name*/)
{
    this->refresh();
}
