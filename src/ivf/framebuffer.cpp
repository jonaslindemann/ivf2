#include <ivf/framebuffer.h>
#include <ivf/gl_debug.h>

#include <ivf/texture.h>
#include <ivf/logger.h>
#include <ivf/render_context.h>
#include <ivf/shader_manager.h>

#include <iostream>

using namespace ivf;

FrameBuffer::FrameBuffer(int width, int height)
    : m_frameBuffer(0), m_multisampledFrameBuffer(0), m_depthBuffer(0), m_multisampledDepthBuffer(0), m_colorTexture(0),
      m_multisampledColorTexture(0), m_quadVAO(0), m_quadVBO(0), m_multisample(false), m_samples(4), m_width(width),
      m_height(height)
{}

FrameBuffer::~FrameBuffer()
{
    this->drop();
}

void ivf::FrameBuffer::initQuad()
{
    float quadVertices[] = {
        // positions        // texture coords
        -1.0f, 1.0f, 0.0f, 0.0f, 1.0f, -1.0f, -1.0f, 0.0f, 0.0f, 0.0f,
        1.0f,  1.0f, 0.0f, 1.0f, 1.0f, 1.0f,  -1.0f, 0.0f, 1.0f, 0.0f,
    };

    glGenVertexArrays(1, &m_quadVAO);
    glGenBuffers(1, &m_quadVBO);
    glBindVertexArray(m_quadVAO);
    glBindBuffer(GL_ARRAY_BUFFER, m_quadVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quadVertices), &quadVertices, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void *)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void *)(3 * sizeof(float)));
}

std::shared_ptr<FrameBuffer> FrameBuffer::create(int width, int height)
{
    return std::make_shared<FrameBuffer>(width, height);
}

void FrameBuffer::attachColorTexture(GLuint &texture)
{
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, m_width, m_height, 0, GL_RGBA, GL_FLOAT, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
}

void FrameBuffer::attachDepthBuffer(GLuint &buffer)
{
    // A texture rather than a renderbuffer, so effects can sample scene depth
    glGenTextures(1, &buffer);
    glBindTexture(GL_TEXTURE_2D, buffer);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, m_width, m_height, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT,
                 NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, buffer, 0);
}

void ivf::FrameBuffer::attachMultisampledColorTexture()
{
    // Multisampled color buffer: a renderbuffer, which OpenGL ES 3 (WebGL 2) supports too
    // (multisampled textures need GL 3.2 / ES 3.1). It is only read through the blit in end().
    glGenRenderbuffers(1, &m_multisampledColorTexture);
    glBindRenderbuffer(GL_RENDERBUFFER, m_multisampledColorTexture);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, m_samples, GL_RGBA16F, m_width, m_height);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, m_multisampledColorTexture);
}

void ivf::FrameBuffer::attachMultisampledDepthBuffer()
{
    // Multisampled depth buffer
    glGenRenderbuffers(1, &m_multisampledDepthBuffer);
    glBindRenderbuffer(GL_RENDERBUFFER, m_multisampledDepthBuffer);
    // Sized format must match the resolved depth texture for the depth blit in end()
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, m_samples, GL_DEPTH_COMPONENT24, m_width, m_height);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_multisampledDepthBuffer);
}

void ivf::FrameBuffer::initialize()
{
    this->drop();
    this->initQuad();

    if (m_multisample)
    {
        glGenFramebuffers(1, &m_multisampledFrameBuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, m_multisampledFrameBuffer);
        glLabel(GL_FRAMEBUFFER, m_multisampledFrameBuffer, "ivf scene (multisampled)");

        this->attachMultisampledColorTexture();
        this->attachMultisampledDepthBuffer();

        glGenFramebuffers(1, &m_frameBuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, m_frameBuffer);
        glLabel(GL_FRAMEBUFFER, m_frameBuffer, "ivf scene");

        this->attachColorTexture(m_colorTexture);
        this->attachDepthBuffer(m_depthBuffer);

        /*
        glBindFramebuffer(GL_FRAMEBUFFER, m_frameBuffer);
        glGenTextures(1, &m_currentColorTexture);
        glBindTexture(GL_TEXTURE_2D, m_currentColorTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, m_width, m_height, 0, GL_RGBA, GL_FLOAT, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_currentColorTexture, 0);
        */
    }
    else
    {
        glGenFramebuffers(1, &m_frameBuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, m_frameBuffer);
        glLabel(GL_FRAMEBUFFER, m_frameBuffer, "ivf scene");

        this->attachColorTexture(m_colorTexture);
        this->attachDepthBuffer(m_depthBuffer);
    }

    // Don't leave the new attachments bound to a texture unit: WebGL refuses draws into a
    // texture that a sampler of the program can see (feedback loop)
    glBindTexture(GL_TEXTURE_2D, 0);
    this->unbind();
}

void ivf::FrameBuffer::resize(int width, int height)
{
    if ((m_width == width) && (m_height == height))
        return;

    m_width = width;
    m_height = height;

    this->initialize();
}

void ivf::FrameBuffer::drop()
{
    // Everything that exists (deleting 0 is a no-op): the multisampled objects too when
    // multisampling has just been turned off
    glDeleteBuffers(1, &m_quadVBO);
    glDeleteVertexArrays(1, &m_quadVAO);
    glDeleteRenderbuffers(1, &m_multisampledColorTexture);
    glDeleteRenderbuffers(1, &m_multisampledDepthBuffer);
    glDeleteFramebuffers(1, &m_multisampledFrameBuffer);
    glDeleteTextures(1, &m_colorTexture);
    glDeleteTextures(1, &m_depthBuffer);
    glDeleteFramebuffers(1, &m_frameBuffer);

    m_quadVBO = m_quadVAO = 0;
    m_multisampledColorTexture = m_multisampledDepthBuffer = m_multisampledFrameBuffer = 0;
    m_colorTexture = m_depthBuffer = m_frameBuffer = 0;
}

void FrameBuffer::bind()
{
    if (m_multisample)
        glBindFramebuffer(GL_FRAMEBUFFER, m_multisampledFrameBuffer);
    else
        glBindFramebuffer(GL_FRAMEBUFFER, m_frameBuffer);
}

void FrameBuffer::unbind()
{
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void ivf::FrameBuffer::attachMultisampledStencilBuffer()
{}

void ivf::FrameBuffer::setMultisample(bool multisample)
{
    m_multisample = multisample;
    this->initialize();
}

void ivf::FrameBuffer::setSamples(int samples)
{
    m_samples = samples;
    this->initialize();
}

bool ivf::FrameBuffer::multisample() const
{
    return m_multisample;
}

int ivf::FrameBuffer::samples() const
{
    return m_samples;
}

void FrameBuffer::checkStatus()
{
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE)
    {
        logErrorfc("FrameBuffer", "Framebuffer is not complete!");
    }
}

void ivf::FrameBuffer::begin()
{
    if (m_multisample)
        glBindFramebuffer(GL_FRAMEBUFFER, m_multisampledFrameBuffer);
    else
        glBindFramebuffer(GL_FRAMEBUFFER, m_frameBuffer);
}

void ivf::FrameBuffer::end()
{
    if (m_multisample)
    {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, m_multisampledFrameBuffer);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_frameBuffer);
        glBlitFramebuffer(0, 0, m_width, m_height, 0, 0, m_width, m_height,
                          GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void ivf::FrameBuffer::draw()
{
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    glClear(GL_COLOR_BUFFER_BIT);

    glBindVertexArray(m_quadVAO);
    glDisable(GL_DEPTH_TEST);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_colorTexture);

    RenderContext::currentOrFallback()->shaders()->currentProgram()->uniformInt("screenTexture", 0);

    glViewport(0, 0, m_width, m_height);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    // The scene is drawn into this texture next frame: WebGL refuses that while a sampler
    // can see it (feedback loop)
    glBindTexture(GL_TEXTURE_2D, 0);

    glEnable(GL_DEPTH_TEST);
}

GLuint ivf::FrameBuffer::colorTexture() const
{
    return m_colorTexture;
}

GLuint ivf::FrameBuffer::depthTexture() const
{
    return m_depthBuffer;
}

GLuint ivf::FrameBuffer::id() const
{
    return m_frameBuffer;
}
