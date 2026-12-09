/*
    SPDX-FileCopyrightText: 2026 Ankit Kumar <ankitgia336@gmail.com>
    SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#pragma once

/**
 * @brief Record state of MediaCapture: the status and the track of the countdown or recording.
 *
 * Ready -> Monitoring -> [CountDown ->] Recording <-> Paused -> Monitoring -> Ready
 * Each transition returns false and changes nothing when it is not allowed from the current status.
 */
class RecordState
{
public:
    enum Status { Ready, Monitoring, CountDown, Recording, Paused };

    Status status() const;
    /** @brief Track of the countdown or recording, -1 when neither runs */
    int track() const;
    /** @brief True while a recording runs, paused or not */
    bool isCapturing() const;

    /** @brief Ready -> Monitoring */
    bool startMonitoring();
    /** @brief Any status -> Ready. Stop the recording first: a running recording is dropped */
    void stopMonitoring();
    /** @brief Monitoring -> CountDown on track */
    bool startCountDown(int track);
    /** @brief CountDown -> Monitoring */
    bool cancelCountDown();
    /** @brief Monitoring or CountDown -> Recording on track */
    bool startRecording(int track);
    /** @brief Recording -> Paused */
    bool pause();
    /** @brief Paused -> Recording */
    bool resume();
    /** @brief Recording or Paused -> Monitoring. Returns the recorded track, or -1 if no recording ran */
    int stop();

private:
    Status m_status{Ready};
    int m_track{-1};
};
