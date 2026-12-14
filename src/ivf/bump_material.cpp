#include <ivf/bump_material.h>
#include <ivf/render_context.h>

#include <ivf/light_manager.h>
#include <ivf/selection_manager.h>
#include <ivf/shader_manager.h>
#include <ivf/transform_manager.h>

using namespace ivf;

std::shared_ptr<BumpMaterial> BumpMaterial::create()
{
    return std::make_shared<BumpMaterial>();
}

void BumpMaterial::apply(RenderContext &context)
{
    context.shaders()->setCurrentProgram("bump");

    refreshManagers(context);

    // Upload base Phong uniforms (diffuse/specular/ambient/shininess/alpha) via LightManager.
    Material::apply(context);

    // Forward the material's useTexture flag to the bump shader directly, because
    // TextureManager's cached uniform IDs belong to the basic program and are stale here.
    context.shaders()->currentProgram()->uniformBool("useTexture", useTexture());

    bindMaps(context);

    context.lights()->apply();
}

void BumpMaterial::unapply(RenderContext &context)
{
    unbindMaps();

    context.shaders()->setCurrentProgram("basic");
    refreshManagers(context);
}

void BumpMaterial::refreshManagers(RenderContext &context)
{
    context.transforms()->refreshForProgram();
    context.lights()->refreshForProgram();
    context.selection()->refreshForProgram();
}

void BumpMaterial::bindMaps(RenderContext &context)
{
    auto prog = context.shaders()->currentProgram();

    if (m_normalMap)
    {
        m_normalMap->setTexUnit(1);
        m_normalMap->bind();
        prog->uniformInt("normalMap", 1);
        prog->uniformBool("useNormalMap", true);
    }
    else
    {
        prog->uniformBool("useNormalMap", false);
    }
}

void BumpMaterial::unbindMaps()
{
    if (m_normalMap)
        m_normalMap->unbind();
}
