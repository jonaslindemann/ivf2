#include <ivf/shader_watcher.h>
#include <ivf/logger.h>
#include <ivf/render_context.h>
#include <ivf/resource_watcher.h>

#include <ivf/vertex_shader.h>
#include <ivf/fragment_shader.h>

#include <iostream>
#include <algorithm>

namespace ivf {

Result<void> ShaderWatcher::watch(ProgramPtr program, std::string vertPath, std::string fragPath)
{
    if (!program)
        return makeError(ErrorCode::InvalidArgument, "watch(): no program", "ShaderWatcher");
    for (const auto &path : {vertPath, fragPath})
        if (!std::filesystem::exists(path))
            return makeError(ErrorCode::FileNotFound, "Cannot watch '" + path + "': file not found", "ShaderWatcher");

    // Don't double-register the same program
    for (auto &e : m_entries)
        if (e.program == program)
            return {};

    Entry entry;
    entry.program  = program;
    entry.vertPath = std::move(vertPath);
    entry.fragPath = std::move(fragPath);
    entry.watchId = RenderContext::currentOrFallback()->resourceWatcher()->watch(
        {entry.vertPath, entry.fragPath}, [entry] { return tryReload(entry); },
        entry.vertPath + " / " + entry.fragPath);
    m_entries.push_back(std::move(entry));
    return {};
}

void ShaderWatcher::unwatch(ProgramPtr program)
{
    for (auto& e : m_entries)
        if (e.program == program)
            RenderContext::currentOrFallback()->resourceWatcher()->unwatch(e.watchId);
    m_entries.erase(
        std::remove_if(m_entries.begin(), m_entries.end(),
                       [&](const Entry& e){ return e.program == program; }),
        m_entries.end());
}

void ShaderWatcher::clear()
{
    for (auto& e : m_entries)
        RenderContext::currentOrFallback()->resourceWatcher()->unwatch(e.watchId);
    m_entries.clear();
}

void ShaderWatcher::update(float dt, float checkInterval)
{
    RenderContext::currentOrFallback()->resourceWatcher()->update(dt, checkInterval);
}

Result<void> ShaderWatcher::tryReload(const Entry &e)
{
    // Errors are logged by ResourceWatcher (with the message) and passed to its callback
    auto vert = std::make_shared<VertexShader>(e.vertPath);
    if (!vert->read())
        return silentError(ErrorCode::ReadFailed, "cannot read " + e.vertPath);
    if (!vert->compile())
        return silentError(ErrorCode::CompileFailed, e.vertPath + ": " + vert->infoLog());

    auto frag = std::make_shared<FragmentShader>(e.fragPath);
    if (!frag->read())
        return silentError(ErrorCode::ReadFailed, "cannot read " + e.fragPath);
    if (!frag->compile())
        return silentError(ErrorCode::CompileFailed, e.fragPath + ": " + frag->infoLog());

    // Link a separate program first: Program::link() replaces the GL program, so a failed link
    // of the watched one would leave it without a working program
    auto test = Program::create();
    test->setName(e.program->name() + " (reload test)");
    test->addShader(vert);
    test->addShader(frag);
    if (!test->link())
        return silentError(ErrorCode::LinkFailed, e.vertPath + " / " + e.fragPath + ": " + test->infoLog());

    e.program->clear();
    e.program->addShader(vert);
    e.program->addShader(frag);
    if (!e.program->link())
        return silentError(ErrorCode::LinkFailed, e.vertPath + " / " + e.fragPath + ": " + e.program->infoLog());

    return {};
}

} // namespace ivf
