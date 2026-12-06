#include "process_runner.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#else
#include <cerrno>
#include <csignal>
#include <cstring>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;
#endif

namespace fs = std::filesystem;

namespace launcher {

#if defined(_WIN32)

struct ProcessRunner::Impl {
    HANDLE job{nullptr};
    PROCESS_INFORMATION pi{};

    void closeProcess()
    {
        if (pi.hProcess)
            CloseHandle(pi.hProcess);
        if (pi.hThread)
            CloseHandle(pi.hThread);
        pi = {};
    }
};

ProcessRunner::ProcessRunner() : m_impl(std::make_unique<Impl>())
{
    // Children die with the launcher, even if it crashes.
    m_impl->job = CreateJobObjectW(nullptr, nullptr);
    if (m_impl->job)
    {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(m_impl->job, JobObjectExtendedLimitInformation, &info, sizeof(info));
    }
}

ProcessRunner::~ProcessRunner()
{
    kill();
    m_impl->closeProcess();
    if (m_impl->job)
        CloseHandle(m_impl->job);
}

ivf::Result<void> ProcessRunner::start(const fs::path &exe, const fs::path &workDir, const Environment &env,
                                       const std::vector<std::string> &args)
{
    if (running())
        return ivf::makeError(ivf::ErrorCode::InvalidArgument, "An example is already running", "Launcher");
    m_impl->closeProcess();

    // The child inherits the environment block: set the variables for the call, then restore.
    std::vector<std::pair<std::string, std::string>> saved;
    std::vector<std::string> unset;
    for (const auto &[name, value] : env)
    {
        char buffer[4096];
        const DWORD n = GetEnvironmentVariableA(name.c_str(), buffer, sizeof(buffer));
        if (n > 0 && n < sizeof(buffer))
            saved.emplace_back(name, std::string(buffer, n));
        else
            unset.push_back(name);
        SetEnvironmentVariableA(name.c_str(), value.empty() ? nullptr : value.c_str());
    }

    std::wstring cmdLine = L"\"" + exe.wstring() + L"\"";
    for (const auto &arg : args)
        cmdLine += L" \"" + fs::path(arg).wstring() + L"\"";

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    const BOOL ok = CreateProcessW(exe.wstring().c_str(), cmdLine.data(), nullptr, nullptr, FALSE, 0, nullptr,
                                   workDir.wstring().c_str(), &si, &m_impl->pi);
    const DWORD error = GetLastError();

    for (const auto &[name, value] : saved)
        SetEnvironmentVariableA(name.c_str(), value.c_str());
    for (const auto &name : unset)
        SetEnvironmentVariableA(name.c_str(), nullptr);

    if (!ok)
        return ivf::makeError(ivf::ErrorCode::Unknown,
                              "Could not start '" + exe.string() + "' (error " + std::to_string(error) + ")",
                              "Launcher");

    if (m_impl->job)
        AssignProcessToJobObject(m_impl->job, m_impl->pi.hProcess);

    m_state = State::Running;
    m_exitCode = 0;
    m_killed = false;
    return {};
}

ProcessRunner::State ProcessRunner::poll()
{
    if (m_state != State::Running)
        return m_state;
    if (WaitForSingleObject(m_impl->pi.hProcess, 0) == WAIT_OBJECT_0)
    {
        DWORD code = 0;
        GetExitCodeProcess(m_impl->pi.hProcess, &code);
        m_exitCode = static_cast<int>(code);
        m_state = State::Exited;
        m_impl->closeProcess();
    }
    return m_state;
}

void ProcessRunner::kill()
{
    if (m_state != State::Running)
        return;
    TerminateProcess(m_impl->pi.hProcess, 1);
    WaitForSingleObject(m_impl->pi.hProcess, 2000);
    m_killed = true;
    poll();
}

#else // POSIX

struct ProcessRunner::Impl {
    pid_t pid{-1};
};

ProcessRunner::ProcessRunner() : m_impl(std::make_unique<Impl>())
{}

ProcessRunner::~ProcessRunner()
{
    kill();
}

ivf::Result<void> ProcessRunner::start(const fs::path &exe, const fs::path &workDir, const Environment &env,
                                       const std::vector<std::string> &args)
{
    if (running())
        return ivf::makeError(ivf::ErrorCode::InvalidArgument, "An example is already running", "Launcher");

    // Everything the child needs is prepared before fork(): after it, only chdir() and execve().
    std::vector<std::string> envStrings;
    for (char **e = environ; e && *e; ++e)
    {
        const std::string entry(*e);
        const auto eq = entry.find('=');
        const std::string name = entry.substr(0, eq);
        bool overridden = false;
        for (const auto &kv : env)
            overridden = overridden || kv.first == name;
        if (!overridden)
            envStrings.push_back(entry);
    }
    for (const auto &[name, value] : env)
        if (!value.empty())
            envStrings.push_back(name + "=" + value);

    std::vector<char *> envp;
    for (auto &s : envStrings)
        envp.push_back(s.data());
    envp.push_back(nullptr);

    std::string exeString = exe.string();
    std::vector<std::string> argStrings{exeString};
    argStrings.insert(argStrings.end(), args.begin(), args.end());
    std::vector<char *> argv;
    for (auto &s : argStrings)
        argv.push_back(s.data());
    argv.push_back(nullptr);

    const std::string dir = workDir.string();

    const pid_t pid = fork();
    if (pid < 0)
        return ivf::makeError(ivf::ErrorCode::Unknown, "Could not start '" + exeString + "': " + std::strerror(errno),
                              "Launcher");
    if (pid == 0)
    {
        if (chdir(dir.c_str()) != 0)
            _exit(126);
        execve(exeString.c_str(), argv.data(), envp.data());
        _exit(127); // exec failed
    }

    m_impl->pid = pid;
    m_state = State::Running;
    m_exitCode = 0;
    m_killed = false;
    return {};
}

ProcessRunner::State ProcessRunner::poll()
{
    if (m_state != State::Running)
        return m_state;
    int status = 0;
    const pid_t result = waitpid(m_impl->pid, &status, WNOHANG);
    if (result == m_impl->pid)
    {
        if (WIFEXITED(status))
            m_exitCode = WEXITSTATUS(status);
        else if (WIFSIGNALED(status))
            m_exitCode = 128 + WTERMSIG(status);
        m_state = State::Exited;
        m_impl->pid = -1;
    }
    else if (result < 0)
    {
        m_exitCode = -1;
        m_state = State::Exited;
        m_impl->pid = -1;
    }
    return m_state;
}

void ProcessRunner::kill()
{
    if (m_state != State::Running)
        return;
    ::kill(m_impl->pid, SIGTERM);
    for (int i = 0; i < 100 && poll() == State::Running; ++i)
        usleep(20000);
    if (m_state == State::Running)
    {
        ::kill(m_impl->pid, SIGKILL);
        waitpid(m_impl->pid, nullptr, 0);
        m_state = State::Exited;
        m_impl->pid = -1;
    }
    m_killed = true;
}

#endif

void openWithSystem(const std::string &target)
{
#if defined(_WIN32)
    const std::wstring wide = fs::path(target).wstring();
    ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
#if defined(__APPLE__)
    const char *opener = "open";
#else
    const char *opener = "xdg-open";
#endif
    // Double fork, so the opener is not left as a zombie of the launcher
    const pid_t pid = fork();
    if (pid == 0)
    {
        if (fork() == 0)
        {
            execlp(opener, opener, target.c_str(), static_cast<char *>(nullptr));
            _exit(127);
        }
        _exit(0);
    }
    if (pid > 0)
        waitpid(pid, nullptr, 0);
#endif
}

} // namespace launcher
