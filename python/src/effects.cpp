// Post-processing effects: BloomEffect(threshold=0.8), window.add_effect(effect).

#include "bindings.h"

#include <ivf/bloom_effect.h>
#include <ivf/blur_effect.h>
#include <ivf/chromatic_effect.h>
#include <ivf/color_grading_effect.h>
#include <ivf/depth_of_field_effect.h>
#include <ivf/dithering_effect.h>
#include <ivf/fade_effect.h>
#include <ivf/feedback_effect.h>
#include <ivf/filmgrain_effect.h>
#include <ivf/fog_effect.h>
#include <ivf/glitch_effect.h>
#include <ivf/halftone_effect.h>
#include <ivf/kaleidoscope_effect.h>
#include <ivf/mip_bloom_effect.h>
#include <ivf/motion_blur_effect.h>
#include <ivf/night_vision_effect.h>
#include <ivf/pixelation_effect.h>
#include <ivf/posterize_effect.h>
#include <ivf/scanline_effect.h>
#include <ivf/screen_space_reflection_effect.h>
#include <ivf/ssao_effect.h>
#include <ivf/swirl_effect.h>
#include <ivf/tint_effect.h>
#include <ivf/vignette_effect.h>
#include <ivf/wave_distortion_effect.h>

using namespace ivfpy;

namespace {

template <typename E, typename... F> void defEffect(nb::module_ &m, const char *name, const char *doc, const F &...f)
{
    const auto fields = std::make_tuple(f...);
    nb::class_<E, ivf::Effect> cls(m, name, doc);
    defConstructor(cls, [] { return E::create(); }, fields);
    defProperties(cls, fields);
}

void bindLightEffects(nb::module_ &m)
{
    {
        using E = ivf::BloomEffect;
        defEffect<E>(m, "BloomEffect", "Bright areas glow.", IVFPY_FIELD(E, "threshold", threshold, setThreshold),
                     IVFPY_FIELD(E, "intensity", intensity, setIntensity));
    }
    {
        using E = ivf::MipBloomEffect;
        defEffect<E>(m, "MipBloomEffect",
                     "A wide bloom with its own tone mapping; add it last, or use tone_mapping=False with the window's "
                     "tone mapping.",
                     IVFPY_FIELD(E, "threshold", threshold, setThreshold),
                     IVFPY_FIELD(E, "intensity", intensity, setIntensity), IVFPY_FIELD(E, "spread", spread, setSpread),
                     IVFPY_FIELD(E, "exposure", exposure, setExposure),
                     IVFPY_FIELD(E, "tone_mapping", toneMapping, setToneMapping));
    }
    {
        using E = ivf::SsaoEffect;
        defEffect<E>(m, "SsaoEffect", "Ambient occlusion: darker corners and creases.",
                     IVFPY_FIELD(E, "radius", radius, setRadius), IVFPY_FIELD(E, "bias", bias, setBias),
                     IVFPY_FIELD(E, "intensity", intensity, setIntensity), IVFPY_FIELD(E, "power", power, setPower),
                     IVFPY_FIELD(E, "samples", samples, setSamples),
                     IVFPY_FIELD(E, "blur_radius", blurRadius, setBlurRadius),
                     IVFPY_FIELD(E, "show_occlusion", showOcclusion, setShowOcclusion));
    }
    {
        using E = ivf::ScreenSpaceReflectionEffect;
        defEffect<E>(m, "ScreenSpaceReflectionEffect", "Reflections on surfaces facing up, from the image itself.",
                     IVFPY_FIELD(E, "strength", strength, setStrength),
                     IVFPY_FIELD(E, "max_distance", maxDistance, setMaxDistance),
                     IVFPY_FIELD(E, "steps", steps, setSteps), IVFPY_FIELD(E, "thickness", thickness, setThickness),
                     IVFPY_FIELD(E, "roughness", roughness, setRoughness),
                     IVFPY_FIELD(E, "fresnel", fresnel, setFresnel), IVFPY_FIELD(E, "edge_fade", edgeFade, setEdgeFade),
                     IVFPY_FIELD(E, "surface_angle", surfaceAngle, setSurfaceAngle),
                     IVFPY_FIELD(E, "up_direction", upDirection, setUpDirection),
                     IVFPY_FIELD(E, "show_reflections", showReflections, setShowReflections));
    }
    {
        using E = ivf::FogEffect;
        defEffect<E>(m, "FogEffect", "Fog that thickens with the distance and towards the ground.",
                     IVFPY_FIELD(E, "color", color, setColor), IVFPY_FIELD(E, "density", density, setDensity),
                     IVFPY_FIELD(E, "start", start, setStart),
                     IVFPY_FIELD(E, "height_falloff", heightFalloff, setHeightFalloff),
                     IVFPY_FIELD(E, "base_height", baseHeight, setBaseHeight),
                     IVFPY_FIELD(E, "max_opacity", maxOpacity, setMaxOpacity),
                     IVFPY_FIELD(E, "sky_amount", skyAmount, setSkyAmount),
                     IVFPY_FIELD(E, "ground_below_horizon", groundBelowHorizon, setGroundBelowHorizon),
                     IVFPY_FIELD(E, "horizon_blend", horizonBlend, setHorizonBlend));
    }
    {
        using E = ivf::DepthOfFieldEffect;
        defEffect<E>(m, "DepthOfFieldEffect", "What is out of focus is blurred, as with a camera.",
                     IVFPY_FIELD(E, "focus_distance", focusDistance, setFocusDistance),
                     IVFPY_FIELD(E, "focus_range", focusRange, setFocusRange),
                     IVFPY_FIELD(E, "blur_range", blurRange, setBlurRange),
                     IVFPY_FIELD(E, "max_blur", maxBlur, setMaxBlur),
                     IVFPY_FIELD(E, "radius_step", radiusStep, setRadiusStep),
                     IVFPY_FIELD(E, "auto_focus", autoFocus, setAutoFocus),
                     IVFPY_FIELD(E, "show_blur", showBlur, setShowBlur));
    }
}

void bindColorEffects(nb::module_ &m)
{
    {
        using E = ivf::ColorGradingEffect;
        defEffect<E>(m, "ColorGradingEffect", "Colors of shadows, midtones and highlights, contrast, saturation.",
                     IVFPY_FIELD(E, "shadows", shadows, setShadows), IVFPY_FIELD(E, "midtones", midtones, setMidtones),
                     IVFPY_FIELD(E, "highlights", highlights, setHighlights),
                     IVFPY_FIELD(E, "contrast", contrast, setContrast),
                     IVFPY_FIELD(E, "saturation", saturation, setSaturation));
    }
    {
        using E = ivf::TintEffect;
        defEffect<E>(m, "TintEffect", "One color over the whole image.",
                     IVFPY_FIELD(E, "tint_color", tintColor, setTintColor),
                     IVFPY_FIELD(E, "tint_strength", tintStrength, setTintStrength),
                     IVFPY_FIELD(E, "gray_scale_weights", grayScaleWeights, setGrayScaleWeights));
    }
    {
        using E = ivf::FadeEffect;
        defEffect<E>(m, "FadeEffect", "Fade the image to a color.", IVFPY_FIELD(E, "fade_color", fadeColor, setFadeColor),
                     IVFPY_FIELD(E, "fade_amount", fadeAmount, setFadeAmount));
    }
    {
        using E = ivf::VignetteEffect;
        defEffect<E>(m, "VignetteEffect", "Darker towards the corners.", IVFPY_FIELD(E, "size", size, setSize),
                     IVFPY_FIELD(E, "smoothness", smoothness, setSmoothness));
    }
    {
        using E = ivf::FilmgrainEffect;
        defEffect<E>(m, "FilmGrainEffect", "Grain, as on film.",
                     IVFPY_FIELD(E, "noise_intensity", noiseIntensity, setNoiseIntensity),
                     IVFPY_FIELD(E, "grain_blending", grainBlending, setGrainBlending));
    }
    {
        using E = ivf::PosterizeEffect;
        defEffect<E>(m, "PosterizeEffect", "Few colors.", IVFPY_FIELD(E, "levels", levels, setLevels));
    }
    {
        using E = ivf::NightVisionEffect;
        defEffect<E>(m, "NightVisionEffect", "A green image intensifier.",
                     IVFPY_FIELD(E, "noise_intensity", noiseIntensity, setNoiseIntensity),
                     IVFPY_FIELD(E, "glow_strength", glowStrength, setGlowStrength),
                     IVFPY_FIELD(E, "phosphor_color", phosphorColor, setPhosphorColor));
    }
    defEffect<ivf::DitheringEffect>(m, "DitheringEffect", "Few colors with a dither pattern.");
}

void bindImageEffects(nb::module_ &m)
{
    {
        using E = ivf::BlurEffect;
        defEffect<E>(m, "BlurEffect", "A blurred image.", IVFPY_FIELD(E, "blur_radius", blurRadius, setBlurRadius));
    }
    {
        using E = ivf::MotionBlurEffect;
        defEffect<E>(m, "MotionBlurEffect", "Earlier frames stay for a while.",
                     IVFPY_FIELD(E, "blend_factor", blendFactor, setBlendFactor));
    }
    {
        using E = ivf::ChromaticEffect;
        defEffect<E>(m, "ChromaticEffect", "Color fringes, as of a lens.", IVFPY_FIELD(E, "offset", offset, setOffset));
    }
    {
        using E = ivf::PixelationEffect;
        defEffect<E>(m, "PixelationEffect", "Large pixels.", IVFPY_FIELD(E, "pixel_size", pixelSize, setPixelSize));
    }
    {
        using E = ivf::HalftoneEffect;
        defEffect<E>(m, "HalftoneEffect", "Dots, as in print.", IVFPY_FIELD(E, "dot_size", dotSize, setDotSize),
                     IVFPY_FIELD(E, "angle", angle, setAngle), IVFPY_FIELD(E, "grayscale", grayscale, setGrayscale));
    }
    {
        using E = ivf::ScanlineEffect;
        defEffect<E>(m, "ScanlineEffect", "The lines of a tube screen.",
                     IVFPY_FIELD(E, "line_spacing", lineSpacing, setLineSpacing),
                     IVFPY_FIELD(E, "line_intensity", lineIntensity, setLineIntensity),
                     IVFPY_FIELD(E, "scroll_speed", scrollSpeed, setScrollSpeed));
    }
    {
        using E = ivf::GlitchEffect;
        defEffect<E>(m, "GlitchEffect", "Blocks of the image jump.",
                     IVFPY_FIELD(E, "intensity", intensity, setIntensity),
                     IVFPY_FIELD(E, "block_size", blockSize, setBlockSize), IVFPY_FIELD(E, "speed", speed, setSpeed));
    }
    {
        using E = ivf::KaleidoscopeEffect;
        defEffect<E>(m, "KaleidoscopeEffect", "Mirrored segments around the center.",
                     IVFPY_FIELD(E, "segments", segments, setSegments),
                     IVFPY_FIELD(E, "rotation", rotation, setRotation));
    }
    {
        using E = ivf::SwirlEffect;
        defEffect<E>(m, "SwirlEffect", "The image turns around its center.", IVFPY_FIELD(E, "radius", radius, setRadius),
                     IVFPY_FIELD(E, "angle", angle, setAngle));
    }
    {
        using E = ivf::WaveDistortionEffect;
        defEffect<E>(m, "WaveDistortionEffect", "The image ripples.",
                     IVFPY_FIELD(E, "frequency", frequency, setFrequency),
                     IVFPY_FIELD(E, "amplitude", amplitude, setAmplitude), IVFPY_FIELD(E, "speed", speed, setSpeed));
    }
    {
        using E = ivf::FeedbackEffect;
        defEffect<E>(m, "FeedbackEffect", "The last image comes back, zoomed and turned.",
                     IVFPY_FIELD(E, "feedback_amount", feedbackAmount, setFeedbackAmount),
                     IVFPY_FIELD(E, "zoom", zoom, setZoom), IVFPY_FIELD(E, "rotation", rotation, setRotation),
                     IVFPY_FIELD(E, "color_decay", colorDecay, setColorDecay));
    }
}

} // namespace

void bindEffects(nb::module_ &m)
{
    nb::class_<ivf::Effect> effect(m, "Effect", "Changes the image after the scene is drawn; see SceneWindow.add_effect().");
    effect
        .def_prop_rw(
            "name", [](const ivf::Effect &self) { return self.name(); },
            [](ivf::Effect &self, const std::string &name) { self.setName(name); })
        .def_prop_rw(
            "enabled", [](const ivf::Effect &self) { return self.program() && self.program()->enabled(); },
            [](ivf::Effect &self, bool enabled) {
                if (!self.program())
                    throw std::runtime_error("Add the effect to a window first");
                self.program()->setEnabled(enabled);
            },
            "Whether a window draws the effect; it has to be added first.");
    defInspectable(effect);

    bindLightEffects(m);
    bindColorEffects(m);
    bindImageEffects(m);
}
