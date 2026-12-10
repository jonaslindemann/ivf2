#include <ivf/capped_cylinder.h>

#include <ivf/geometry_builders.h>

using namespace ivf;

CappedCylinder::CappedCylinder(double radius, double size, int slices, int segments, int rings, double start,
                               double sweep)
    : m_radius(radius), m_size(size), m_slices(slices), m_segments(segments), m_rings(rings), m_start(start),
      m_sweep(sweep)
{
    this->doSetup();
    this->setName("CappedCylinder");
}

std::shared_ptr<CappedCylinder> CappedCylinder::create(double radius, double size, int slices, int segments, int rings,
                                                       double start, double sweep)
{
    return std::make_shared<CappedCylinder>(radius, size, slices, segments, rings, start, sweep);
}

void ivf::CappedCylinder::set(double radius, double size, int slices, int segments, int rings, double start,
                              double sweep)
{
    m_radius = radius;
    m_size = size;
    m_slices = slices;
    m_segments = segments;
    m_rings = rings;
    m_start = start;
    m_sweep = sweep;
    this->refresh();
}

void CappedCylinder::doSetup()
{
    this->createFromMeshData(geometry::cylinder(m_radius, m_size / 2.0, m_slices, m_segments, m_start, m_sweep, true, m_rings)); // also sets the bounding box
}

void ivf::CappedCylinder::setupProperties()
{
    MeshNode::setupProperties();
    addProperty("Radius", &m_radius, "Geometry");
    addProperty("Height", &m_size, "Geometry");
    addProperty("Slices", &m_slices, "Geometry");
    addProperty("Segments", &m_segments, "Geometry");
    addProperty("Rings", &m_rings, "Geometry");
    addProperty("Start angle", &m_start, "Geometry");
    addProperty("Sweep angle", &m_sweep, "Geometry");
}

void ivf::CappedCylinder::onPropertyChanged(const std::string &/*name*/)
{
    this->refresh();
}
