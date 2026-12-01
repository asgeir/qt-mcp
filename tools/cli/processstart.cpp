/// @file processstart.cpp
/// @brief Starting the application in a process group of its own (design 0030).

#include "processes.h"

#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#endif

namespace Sonde::Cli {

#ifdef Q_OS_WIN

namespace {

/// @brief sonde's standard input, output and error.
std::array<HANDLE, 3> stdHandles()
{
    return { GetStdHandle(STD_INPUT_HANDLE), GetStdHandle(STD_OUTPUT_HANDLE),
             GetStdHandle(STD_ERROR_HANDLE) };
}

} // namespace

void startInOwnGroup(QProcess &process)
{
    // Ctrl+C in sonde's console doesn't reach it, as a new session on POSIX.
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
        args->flags |= CREATE_NEW_PROCESS_GROUP;
    });
}

StdHandlesNotInherited::StdHandlesNotInherited()
{
    const auto handles = stdHandles();
    for (size_t i = 0; i < handles.size(); ++i) {
        DWORD flags = 0;
        if (handles.at(i) != nullptr && handles.at(i) != INVALID_HANDLE_VALUE
            && GetHandleInformation(handles.at(i), &flags)) {
            m_flags.at(i) = flags;
            SetHandleInformation(handles.at(i), HANDLE_FLAG_INHERIT, 0);
        }
    }
}

StdHandlesNotInherited::~StdHandlesNotInherited()
{
    const auto handles = stdHandles();
    for (size_t i = 0; i < handles.size(); ++i) {
        if ((m_flags.at(i) & HANDLE_FLAG_INHERIT) != 0)
            SetHandleInformation(handles.at(i), HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    }
}

#else

void startInOwnGroup(QProcess &process)
{
    // A session of its own: it keeps running when sonde exits, isn't stopped by Ctrl+C in
    // sonde's terminal, and its process group is its pid, which stop() signals.
    process.setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession
                                     | QProcess::UnixProcessFlag::ResetSignalHandlers);
}

StdHandlesNotInherited::StdHandlesNotInherited() = default;

#endif

} // namespace Sonde::Cli
