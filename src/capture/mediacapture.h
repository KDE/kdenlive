/*
SPDX-FileCopyrightText: 2019 Akhil K Gangadharan <akhilam512@gmail.com>
This file is part of Kdenlive. See www.kdenlive.org.

SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#pragma once

#include "wavfilewriter.h"

#include <KMessageWidget>
#include <QAudioBuffer>
#include <QAudioDevice>
#include <QAudioSource>
#include <QCamera>
#include <QElapsedTimer>
#include <QIODevice>
#include <QMediaFormat>
#include <QMediaRecorder>
#include <QMutex>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <QtQmlIntegration>
#include <memory>

class AudioDevInfo: public QIODevice
{
    Q_OBJECT
public:
    AudioDevInfo(const QAudioFormat &format, QObject *parent = nullptr);
    /** @brief Starts writing the incoming audio to a WAV file at path (see WavFileWriter) */
    bool startRecording(const QString &path);
    /** @brief While paused, the incoming audio is only used for the levels */
    void setRecordingPaused(bool paused);
    /** @brief Completes the WAV file. Returns the number of frames, or -1 on error */
    qint64 stopRecording();
    QString recordingError() const;

Q_SIGNALS:
    void levelChanged(const QVector<qreal> &dbLevels);
    void levelRecChanged(const QVector<qreal> &dbLevels);

protected:
    qint64 readData(char *data, qint64 maxSize) override;
    qint64 writeData(const char *data, qint64 maxSize) override;
private:
    const QAudioFormat m_format;
    /** @brief Protects the writer: writeData() may be called from the audio source's thread */
    mutable QMutex m_writerMutex;
    WavFileWriter m_writer;
    bool m_recordingPaused{false};
};

class MediaCapture : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("MediaCapture is owned by Core; obtain it via Core::getAudioDevice()")

    Q_PROPERTY(QVector<qreal> levels READ levels NOTIFY levelsChanged)
    Q_PROPERTY(int recordState READ recordState NOTIFY recordStateChanged)
    Q_PROPERTY(int recDuration READ recDuration NOTIFY recDurationChanged)

public:
    enum RECORDSTATUS { RecordReady, RecordBusy, RecordMonitoring, RecordRecording, RecordShowingCountDown };

    MediaCapture(QObject *parent);
    ~MediaCapture() override;
    void recordAudio(const QUuid &uuid, int tid, bool record);
    // TODO: fix video capture
    // void recordVideo(int tid, bool /*record*/);
    /** @brief Returns the audio record status **/
    MediaCapture::RECORDSTATUS recordStatus() const;
    /** @brief Sets m_path to selected output location **/
    void setCaptureOutputLocation();
    /** @brief Returns m_path **/
    QUrl getCaptureOutputLocation();
    /** @brief Sets m_audioDevice to selected audio capture device **/
    void setAudioCaptureDevice();
    /** @brief Returns list of audio devices available for capture **/
    QStringList getAudioCaptureDevices();
    /** @brief Sets currentState to QMediaRecorder::State value and returns it **/
    int getState();
    int currentState;
    Q_INVOKABLE QVector<qreal> levels() const;
    Q_INVOKABLE int recordState() const;
    Q_INVOKABLE int recDuration() const;
    bool changeMonitorState(int tid, bool run);
    const QVector<double> recLevels() const;
    /** @brief Start monitoring a track **/
    Q_INVOKABLE void switchMonitorState(int tid, bool run);
    void pauseRecording();
    void resumeRecording();
    /** @brief Start the real audio capture **/
    int startCapture(bool allowCountDown);
    void initializeAudioSetup();

public Q_SLOTS:
    /** @brief Sets m_volume to selected audio capture volume **/
    void setAudioVolume();

private:
    /** @brief The monitoring source; the recording is written from its audio (AudioDevInfo) */
    std::unique_ptr<QAudioSource> m_audioSource{nullptr};
    QAudioDevice m_audioDeviceInfo;
    QScopedPointer<AudioDevInfo> m_audioInfo{nullptr};
    QUuid m_recordingSequence;
    std::unique_ptr<QMediaRecorder> m_videoRecorder;
    std::unique_ptr<QCamera> m_camera;
    QElapsedTimer m_recTimer;
    QString m_audioDevice;
    QUrl m_path;
    QVector<qreal> m_levels;
    QVector<double> m_recLevels;
    RECORDSTATUS m_recordStatus{RecordReady};
    /** @brief QMediaRecorder::RecorderState value of the recording (monitor.cpp and recmanager.cpp use these values) */
    int m_recordState;
    /** @brief Last recorded frame */
    int m_lastPos;
    /** @brief Duration of pre-pause recording */
    int m_recOffset;
    int m_tid;
    /** @brief Track of the running recording, used for recordStateChanged; -1 when no recording runs */
    int m_recordingTid{-1};
    /** @brief true if we started the record countdown */
    bool m_readyForRecord;
    QMutex m_recMutex;
    /** @brief Starts writing the file, or resumes a paused recording */
    void recordOrResume();
    /** @brief Sets the recording state and status; on stop, clears the levels and finalizes the recording */
    void setRecordState(QMediaRecorder::RecorderState state);

Q_SIGNALS:
    void levelsChanged();
    void recordStateChanged(int tid, bool recording);
    void monitorFailed(int tid);
    void recordDone();
    void audioLevels(QVector<qreal> levels);
    void recDurationChanged();
    void displayMessage(const QString &message, KMessageWidget::MessageType type);
};
