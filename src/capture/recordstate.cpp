/*
    SPDX-FileCopyrightText: 2026 Ankit Kumar <ankitgia336@gmail.com>
    SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#include "recordstate.h"

RecordState::Status RecordState::status() const
{
    return m_status;
}

int RecordState::track() const
{
    return m_track;
}

bool RecordState::isCapturing() const
{
    return m_status == Recording || m_status == Paused;
}

bool RecordState::startMonitoring()
{
    if (m_status != Ready) {
        return false;
    }
    m_status = Monitoring;
    return true;
}

void RecordState::stopMonitoring()
{
    m_status = Ready;
    m_track = -1;
}

bool RecordState::startCountDown(int track)
{
    if (m_status != Monitoring) {
        return false;
    }
    m_status = CountDown;
    m_track = track;
    return true;
}

bool RecordState::cancelCountDown()
{
    if (m_status != CountDown) {
        return false;
    }
    m_status = Monitoring;
    m_track = -1;
    return true;
}

bool RecordState::startRecording(int track)
{
    if (m_status != Monitoring && m_status != CountDown) {
        return false;
    }
    m_status = Recording;
    m_track = track;
    return true;
}

bool RecordState::pause()
{
    if (m_status != Recording) {
        return false;
    }
    m_status = Paused;
    return true;
}

bool RecordState::resume()
{
    if (m_status != Paused) {
        return false;
    }
    m_status = Recording;
    return true;
}

int RecordState::stop()
{
    if (!isCapturing()) {
        return -1;
    }
    const int track = m_track;
    m_status = Monitoring;
    m_track = -1;
    return track;
}
