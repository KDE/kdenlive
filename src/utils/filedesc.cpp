/*
    SPDX-FileCopyrightText: 2026 Jean-Baptiste Mardelle <jb@kdenlive.org>

    SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

/*

 This class allows checking the available file descriptors, since this can ba a source of crash on large projects.

*/

#include "filedesc.h"

#if defined(Q_OS_LINUX) || defined(Q_OS_MAC)
#include <QDir>
#include <sys/resource.h>
#elif defined(Q_OS_WIN)
#include <stdio.h>
#include <windows.h>
#endif

#if defined(Q_OS_LINUX) || defined(Q_OS_MAC)
static rlim_t maxDescriptors = 0;
#else
static int maxDescriptors = 0;
#endif

int FileDesc::checkAvailableFileDescriptors(int *max)
{
#if defined(Q_OS_LINUX) || defined(Q_OS_MAC)
    if (maxDescriptors == 0) {
        // Get the system limits for the current process
        struct rlimit rl;
        if (getrlimit(RLIMIT_NOFILE, &rl) == 0) {
            maxDescriptors = rl.rlim_cur;
        }
    }
    if (max) {
        *max = static_cast<int>(maxDescriptors);
    }

// Count currently open file descriptors
#ifdef Q_OS_LINUX
    static QDir fdDir("/proc/self/fd");
#elif defined(Q_OS_MACOS)
    static QDir fdDir("/dev/fd");
#endif

    // Subtract current QDir process
    int openCount = 0;
    if (fdDir.exists()) {
        openCount = fdDir.entryList(QDir::NoDotAndDotDot).count() - 1;
    }

    if (maxDescriptors >= static_cast<rlim_t>(openCount)) {
        return static_cast<int>(maxDescriptors - openCount);
    }
#elif defined(Q_OS_WIN) // Windows
    // Get the system limits
    if (maxDescriptors == 0) {
        maxDescriptors = _getmaxstdio();
    }
    DWORD handleCount = 0;
    GetProcessHandleCount(GetCurrentProcess(), &handleCount);
    if (max) {
        *max = maxDescriptors;
    }
    if (maxDescriptors >= static_cast<int>(handleCount)) {
        return static_cast<int>(maxDescriptors - handleCount);
    }
#endif

    // No valid data
    return -1;
}
