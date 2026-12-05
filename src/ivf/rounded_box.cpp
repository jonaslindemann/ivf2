#include <ivf/rounded_box.h>

#include <ivf/geometry_builders.h>

using namespace ivf;

RoundedBox::RoundedBox(glm::vec3 size, glm::vec3 segments, double radius, int slices)
    : m_size(size), m_segments(segments), m_radius(radius), m_slices(slices)
{
    this->doSetup();
    this->setName("RoundedBox");
}

std::shared_ptr<RoundedBox> RoundedBox::create(glm::vec3 size, glm::vec3 segments, double radius, int slices)
{
    return std::make_shared<RoundedBox>(size, segments, radius, slices);
}

void RoundedBox::set(glm::vec3 size, glm::vec3 segments, double radius, int slices)
{
    m_size = size;
    m_segments = segments;
    m_radius = radius;
    m_slices = slices;
    this->refresh();
}

void RoundedBox::setSize(double w, double h, double d)
{
    m_size.x = float(w);
    m_size.y = float(h);
    m_size.z = float(d);
}

void RoundedBox::setSize(glm::vec3 size)
{
    m_size = size;
}

glm::vec3 RoundedBox::size() const
{
    return glm::vec3();
}

void RoundedBox::setSegments(int i, int j, int k)
{
    m_segments.x = i;
    m_segments.y = j;
    m_segments.z = k;
}

void RoundedBox::setSegments(glm::uvec3 segments)
{
    m_segments = segments;
}

glm::uvec3 RoundedBox::segments() const
{
    return m_segments;
}

void RoundedBox::setRadius(double radius)
{
    m_radius = radius;
}

double RoundedBox::radius() const
{
    return m_radius;
}

void RoundedBox::setSlices(int slices)
{
    m_slices = slices;
}

int RoundedBox::slices() const
{
    return m_slices;
}

void RoundedBox::doSetup()
{
    this->createFromMeshData(geometry::roundedBox(glm::dvec3(m_size), m_radius, m_slices, glm::ivec3(m_segments))); // also sets the bounding box
}

void ivf::RoundedBox::setupProperties()
{
    MeshNode::setupProperties();
    addProperty("Size", &m_size, "Geometry");
    addProperty("Segments", &m_segments, "Geometry");
    addProperty("Rounding radius", &m_radius, "Geometry");
    addProperty("Slices", &m_slices, "Geometry");
}

void ivf::RoundedBox::onPropertyChanged(const std::string &/*name*/)
{
    this->refresh();
}
