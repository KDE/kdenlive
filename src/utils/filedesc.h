/*
   SPDX-FileCopyrightText: 2026 Jean-Baptiste Mardelle <jb@kdenlive.org>
   SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#pragma once

/**
 * Checks the available file descriptors on the system
 */
namespace FileDesc {
int checkAvailableFileDescriptors(int *max);
}; // namespace FileDesc
