#include <ivf/cylinder.h>

#include <ivf/geometry_builders.h>

using namespace ivf;

Cylinder::Cylinder(double radius, double size, int slices, int segments, double start, double sweep)
    : m_radius(radius), m_size(size), m_slices(slices), m_segments(segments), m_start(start), m_sweep(sweep)
{
    this->doSetup();
    this->setName("Cylinder");
}

std::shared_ptr<Cylinder> Cylinder::create(double radius, double size, int slices, int segments, double start,
                                           double sweep)
{
    return std::make_shared<Cylinder>(radius, size, slices, segments, start, sweep);
}

void ivf::Cylinder::set(double radius, double size, int slices, int segments, double start, double sweep)
{
    m_radius = radius;
    m_size = size;
    m_slices = slices;
    m_segments = segments;
    m_start = start;
    m_sweep = sweep;
    this->refresh();
}

void ivf::Cylinder::setRadius(double radius)
{
    m_radius = radius;
    this->refresh();
}

double ivf::Cylinder::radius() const
{
    return m_radius;
}

void ivf::Cylinder::setHeight(double size)
{
    m_size = size;
    this->refresh();
}

double ivf::Cylinder::height() const
{
    return m_size;
}

void Cylinder::doSetup()
{
    this->createFromMeshData(geometry::cylinder(m_radius, m_size / 2.0, m_slices, m_segments, m_start, m_sweep)); // also sets the bounding box
}

void ivf::Cylinder::setupProperties()
{
    MeshNode::setupProperties();
    addProperty("Base radius", &m_radius, "Geometry");
    addProperty("Height", &m_size, "Geometry");
    addProperty("Slices", &m_slices, "Geometry");
    addProperty("Segments", &m_segments, "Geometry");
    addProperty("Start angle", &m_start, "Geometry");
    addProperty("Sweep angle", &m_sweep, "Geometry");
}

void ivf::Cylinder::onPropertyChanged(const std::string &/*name*/)
{
    this->refresh();
}
