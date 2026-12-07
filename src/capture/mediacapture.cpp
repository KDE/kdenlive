/*
SPDX-FileCopyrightText: 2019 Akhil K Gangadharan <helloimakhil@gmail.com>
This file is part of Kdenlive. See www.kdenlive.org.

SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#include "mediacapture.h"
#include "audiomixer/iecscale.h"
#include "audiomixer/mixermanager.hpp"
#include "core.h"
#include "kdenlivesettings.h"
#include "monitor/monitor.h"
// TODO: fix video capture (Hint: QCameraInfo is not available in Qt6 anymore)
//#include <QCameraInfo>
#include <KLocalizedString>

#include <QApplication>
#include <QDir>
#include <QMediaDevices>
#include <QtEndian>

AudioDevInfo::AudioDevInfo(const QAudioFormat &format, QObject *parent)
    : QIODevice(parent)
    , m_format(format)
{
}

qint64 AudioDevInfo::readData(char *data, qint64 maxSize)
{
    Q_UNUSED(data)
    Q_UNUSED(maxSize)
    return 0;
}

bool AudioDevInfo::startRecording(const QString &path)
{
    QMutexLocker lk(&m_writerMutex);
    m_recordingPaused = false;
    return m_writer.open(path, m_format);
}

void AudioDevInfo::setRecordingPaused(bool paused)
{
    QMutexLocker lk(&m_writerMutex);
    m_recordingPaused = paused;
}

qint64 AudioDevInfo::stopRecording()
{
    QMutexLocker lk(&m_writerMutex);
    m_recordingPaused = false;
    return m_writer.close();
}

QString AudioDevInfo::recordingError() const
{
    QMutexLocker lk(&m_writerMutex);
    return m_writer.errorString();
}

qint64 AudioDevInfo::writeData(const char *data, qint64 len)
{
    Q_ASSERT(m_format.bytesPerSample() * 8 % 8 == 0);
    const int channelBytes = m_format.bytesPerSample();
    const int sampleBytes = m_format.channelCount() * channelBytes;
    Q_ASSERT(len % sampleBytes == 0);
    const int numSamples = len / sampleBytes;
    {
        QMutexLocker lk(&m_writerMutex);
        if (m_writer.isOpen() && !m_recordingPaused && !m_writer.isFull()) {
            m_writer.write(data, len);
            if (m_writer.isFull()) {
                qWarning() << "Audio recording reached the maximum WAV file size, the rest is not recorded";
            }
        }
    }

    const unsigned char *ptr = reinterpret_cast<const unsigned char *>(data);
    QVector<double> levels;
    for (int j = 0; j < m_format.channelCount(); ++j) {
        levels << 0;
    }
    for (int i = 0; i < numSamples; ++i) {
        for (int j = 0; j < m_format.channelCount(); ++j) {
            float value = qAbs(m_format.normalizedSampleValue(ptr));
            levels[j] = qMax(value, levels.at(j));
            ptr += channelBytes;
        }
    }
    QVector<qreal> dbLevels;
    QVector<qreal> recLevels;
    for (int j = 0; j < m_format.channelCount(); ++j) {
        qreal val = 20. * log10(levels.at(j));
        recLevels << val;
        dbLevels << IEC_ScaleMax(val, 0);
    }
    Q_EMIT levelRecChanged(recLevels);
    Q_EMIT levelChanged(dbLevels);

    return len;
}

MediaCapture::MediaCapture(QObject *parent)
    : QObject(parent)
    , currentState(-1)
    , m_audioDevice("default:")
    , m_path(QUrl())
    , m_recordState(QMediaRecorder::StoppedState)
    , m_recOffset(0)
    , m_tid(-1)
    , m_readyForRecord(false)
{
}

void MediaCapture::switchMonitorState(int tid, bool run)
{
    pCore->mixer()->monitorAudio(tid, run);
}

void MediaCapture::initializeAudioSetup()
{
    if (m_audioSource && m_audioInfo) {
        return;
    }
    setAudioCaptureDevice();
    QAudioDevice deviceInfo = QMediaDevices::defaultAudioInput();
    if (!m_audioDevice.isEmpty() && m_audioDevice != QLatin1String("default:")) {
        const auto deviceInfos = QMediaDevices::audioInputs();
        for (const QAudioDevice &devInfo : deviceInfos) {
            qDebug() << "Found device : " << devInfo.description();
            if (devInfo.description() == m_audioDevice) {
                deviceInfo = devInfo;
                qDebug() << "Monitoring using device : " << devInfo.description();
                break;
            }
        }
    }
    if (deviceInfo.isNull()) {
        // No audio device found
        qDebug() << "================\n\nNULL AUDIO DEVICE INFO!!!";
        Q_EMIT displayMessage(i18n("No audio device found"), KMessageWidget::Warning);
        return;
    }
    QAudioFormat format = deviceInfo.preferredFormat();
    format.setSampleRate(KdenliveSettings::audiocapturesamplerate());
    format.setChannelCount(KdenliveSettings::audiocapturechannels());
    format.setSampleFormat(static_cast<QAudioFormat::SampleFormat>(KdenliveSettings::audiocapturesampleformat()));
    if (!deviceInfo.isFormatSupported(format)) {
        qWarning() << "Default format not supported - trying to use preferred";
        format = deviceInfo.preferredFormat();
        pCore->displayMessage(i18n("Recording format adjusted to %1 channels, %2Hz.", format.channelCount(), format.sampleRate()), InformationMessage, 8000);
    }
    m_audioInfo.reset(new AudioDevInfo(format));
    m_audioDeviceInfo = deviceInfo;
    QObject::connect(m_audioInfo.data(), &AudioDevInfo::levelChanged, this, [&](const QVector<qreal> &level) {
        m_levels = level;
        if (m_recordState == QMediaRecorder::RecordingState) {
            // Get the frame number
            int currentPos = qRound(m_recTimer.elapsed() / 1000. * pCore->getCurrentFps());
            if (currentPos > m_lastPos) {
                // Only store 1 value per frame
                switch (level.count()) {
                case 2:
                    for (int i = 0; i < currentPos - m_lastPos; i++) {
                        m_recLevels << qMax(level.first(), level.last());
                    }
                    break;
                default:
                    for (int i = 0; i < currentPos - m_lastPos; i++) {
                        m_recLevels << level.first();
                    }
                    break;
                }
                m_lastPos = currentPos;
                Q_EMIT recDurationChanged();
            }
        }
        Q_EMIT levelsChanged();
    });
    m_audioSource = std::make_unique<QAudioSource>(deviceInfo, format, this);
}

bool MediaCapture::changeMonitorState(int tid, bool run)
{
    if (m_recordStatus == RecordBusy) {
        return true;
    }

    m_recordStatus = RecordBusy;
    if (run) {
        // Start monitoring audio
#ifdef Q_OS_MAC
        QMicrophonePermission microphonePermission;
        switch (qApp->checkPermission(microphonePermission)) {
        case Qt::PermissionStatus::Undetermined:
            m_recordStatus = RecordReady;
            qDebug() << ":::: REQUESTING MIC PERMISSION";
            qApp->requestPermission(microphonePermission, [this, tid](const QPermission &permission) {
                if (permission.status() == Qt::PermissionStatus::Granted) {
                    switchMonitorState(tid, true);
                }
            });
            return false;
        case Qt::PermissionStatus::Denied:
            qDebug() << ":::: REQUESTING MIC PERMISSION...DENIED";
            return false;
        case Qt::PermissionStatus::Granted:
            qDebug() << ":::: REQUESTING MIC PERMISSION...GRANTED";
            break;
        }
#endif
        initializeAudioSetup();
        if (m_audioInfo.isNull() || m_audioSource == nullptr) {
            m_recordStatus = RecordReady;
            return false;
        }
        qreal linearVolume =
            QtAudio::convertVolume(KdenliveSettings::audiocapturevolume() / 100.0, QtAudio::LogarithmicVolumeScale, QtAudio::LinearVolumeScale);
        m_audioSource->setVolume(linearVolume);
        m_audioInfo->open(QIODevice::WriteOnly);
        m_audioSource->start(m_audioInfo.data());
        if (tid > -1 && m_audioSource->error()) {
            Q_EMIT displayMessage(i18n("Error accessing %1", m_audioDeviceInfo.description()), KMessageWidget::Warning);
            m_audioInfo->close();
            m_audioInfo.reset();
            m_audioSource->reset();
            m_audioSource.reset(nullptr);
            m_recordStatus = RecordReady;
            Q_EMIT monitorFailed(tid);
            return false;
        }
        Q_EMIT displayMessage(i18n("Monitoring through %1", m_audioDeviceInfo.description()), KMessageWidget::Information);
        m_recordStatus = RecordMonitoring;
    } else {
        m_recordStatus = RecordReady;
        if (m_audioInfo) {
            m_audioInfo->close();
            m_audioInfo.reset();
        }
        m_audioDeviceInfo = QAudioDevice();
        if (m_audioSource) {
            m_audioSource->reset();
            m_audioSource.reset(nullptr);
        }
    }
    return true;
}

int MediaCapture::recDuration() const
{
    return m_recOffset + m_lastPos;
}

const QVector<double> MediaCapture::recLevels() const
{
    return m_recLevels;
}

MediaCapture::~MediaCapture()
{
    if (m_audioSource) {
        changeMonitorState(-1, false);
    }
}

void MediaCapture::setRecordState(QMediaRecorder::RecorderState state)
{
    m_recordState = state;
    if (m_recordState == QMediaRecorder::StoppedState) {
        m_recLevels.clear();
        m_lastPos = -1;
        m_recOffset = 0;
        Q_EMIT audioLevels(QVector<qreal>());
        // m_readyForRecord is true if we were only displaying the countdown but real recording didn't start yet
        if (!m_readyForRecord) {
            Q_EMIT pCore->finalizeRecording(m_recordingSequence, getCaptureOutputLocation().toLocalFile());
        }
        m_readyForRecord = false;
        m_recordStatus = RecordMonitoring;
    } else {
        m_recordStatus = RecordRecording;
    }
    if (m_recordingTid > -1) {
        Q_EMIT recordStateChanged(m_recordingTid, m_recordState == QMediaRecorder::RecordingState);
    }
    if (m_recordState == QMediaRecorder::StoppedState) {
        m_recordingTid = -1;
    }
}

void MediaCapture::recordOrResume()
{
    if (m_audioInfo.isNull()) {
        return;
    }
    if (m_recordState == QMediaRecorder::StoppedState) {
        // The file is written from the monitoring source (AudioDevInfo::writeData()): it has the monitoring device
        // and format, and starts with the audio that arrives after this call
        const QString path = m_path.toLocalFile();
        if (!m_audioInfo->startRecording(path)) {
            pCore->displayMessage(i18n("Cannot record to %1: %2", path, m_audioInfo->recordingError()), ErrorMessage);
            return;
        }
        m_recordingTid = m_tid;
        setRecordState(QMediaRecorder::RecordingState);
    } else if (m_recordState == QMediaRecorder::PausedState) {
        m_audioInfo->setRecordingPaused(false);
        setRecordState(QMediaRecorder::RecordingState);
    }
}

void MediaCapture::recordAudio(const QUuid &uuid, int tid, bool record)
{
    QMutexLocker lk(&m_recMutex);
    if (m_recordStatus == RecordBusy) {
        return;
    }
    m_recordStatus = RecordBusy;
    m_tid = tid;
    if (record) {
        m_recordingSequence = uuid;
        pCore->displayMessage(i18n("Monitoring audio. Press <b>Space</b> to start/pause recording, <b>Esc</b> to end."), InformationMessage, 8000);
    }

    if (record && m_recordState == QMediaRecorder::StoppedState) {
        // The recording is written from the monitoring source, so monitoring must be running
        if (m_audioInfo.isNull() || m_audioSource == nullptr) {
            pCore->displayMessage(i18n("Enable audio monitoring from the Mixer to record"), MessageType::ErrorMessage);
            m_recordStatus = RecordReady;
            return;
        }
        m_recTimer.invalidate();
        m_readyForRecord = true;
        setCaptureOutputLocation();
        qreal linearVolume =
            QtAudio::convertVolume(KdenliveSettings::audiocapturevolume() / 100.0, QtAudio::LogarithmicVolumeScale, QtAudio::LinearVolumeScale);
        m_audioSource->setVolume(linearVolume);
        m_recLevels.clear();
        m_recordStatus = RecordRecording;
    } else if (!record) {
        if (m_recordState != QMediaRecorder::StoppedState) {
            if (m_audioInfo && m_audioInfo->stopRecording() < 0) {
                pCore->displayMessage(i18n("Cannot record to %1: %2", m_path.toLocalFile(), m_audioInfo->recordingError()), ErrorMessage);
            }
            // Report the stop from the event loop, after the caller's stop sequence (switchRecording() still emits
            // stopAudioRecord and pauses the monitor)
            QMetaObject::invokeMethod(this, [this]() { setRecordState(QMediaRecorder::StoppedState); }, Qt::QueuedConnection);
        }
        m_recTimer.invalidate();
    } else {
        qDebug() << "::: RESTARTING RECORD\n\nBBBBBB";
        m_lastPos = -1;
        m_recTimer.start();
        recordOrResume();
        m_recordStatus = RecordRecording;
    }
}

int MediaCapture::startCapture(bool allowCountDown)
{
    if (allowCountDown && !KdenliveSettings::disablereccountdown()) {
        pCore->getMonitor(Kdenlive::ProjectMonitor)->startCountDown();
        m_recordStatus = RecordShowingCountDown;
        return -1;
    }
    if (m_audioInfo.isNull()) {
        qDebug() << "=== AUDIO MONITORING NOT RUNNING";
        return -1;
    }
    m_lastPos = -1;
    m_recOffset = 0;
    m_recTimer.start();
    recordOrResume();
    m_readyForRecord = false;
    return m_tid;
}

// TODO: fix video capture

/*void MediaCapture::recordVideo(int tid, bool record)
{
    Q_UNUSED(tid)
    if (!m_videoRecorder) {
        QList<QCameraInfo> availableCameras = QCameraInfo::availableCameras();
        foreach (const QCameraInfo &cameraInfo, availableCameras) {
            if (cameraInfo == QCameraInfo::defaultCamera()) {
                m_camera = std::make_unique<QCamera>(cameraInfo, this);
                break;
            }
        }
        m_videoRecorder = std::make_unique<QMediaRecorder>(m_camera.get(), this);
    }

    if (record && m_videoRecorder->state() == QMediaRecorder::StoppedState) {
        setCaptureOutputLocation();
        m_videoRecorder->setOutputLocation(m_path);
        // TODO: Qt6
        connect(m_videoRecorder.get(), static_cast<void (QMediaRecorder::*)(QMediaRecorder::Error)>(&QAudioRecorder::error), this,
                &MediaCapture::displayErrorMessage);
        m_camera->setCaptureMode(QCamera::CaptureVideo);
        m_camera->start();
        // QString container = "video/mpeg";
        // By default, Qt chooses appropriate parameters
        m_videoRecorder->record();
    } else {
        m_videoRecorder->stop();
        m_camera->stop();
        m_videoRecorder.reset();
        m_camera.reset();
    }
}*/

void MediaCapture::setCaptureOutputLocation()
{
    QDir captureFolder = QDir(pCore->getProjectCaptureFolderName());

    if (!captureFolder.exists()) {
        // This returns false if it fails, but we'll just let the whole recording fail instead
        captureFolder.mkpath(".");
    }

    QString extension;
    if (m_videoRecorder.get() != nullptr) {
        extension = QStringLiteral(".mpeg");
    } else {
        // extension = QStringLiteral(".flac");
        extension = QStringLiteral(".wav");
    }
    const QString baseName = i18nc("capture as a prefix to the filename of a recorded audio/video file", "capture");
    QString path = captureFolder.absoluteFilePath(baseName + QStringLiteral("-0000") + extension);
    int fileCount = 1;
    while (QFile::exists(path)) {
        QString num = QString::number(fileCount).rightJustified(4, '0', false);
        path = captureFolder.absoluteFilePath(QString("%1-%2%3").arg(baseName).arg(num).arg(extension));
        ++fileCount;
    }
    m_path = QUrl::fromLocalFile(path);
}

QUrl MediaCapture::getCaptureOutputLocation()
{
    return m_path;
}

QStringList MediaCapture::getAudioCaptureDevices()
{
    QStringList audioDevices = {};
    QList<QAudioDevice> audioInputs = QMediaDevices::audioInputs();
    std::transform(audioInputs.begin(), audioInputs.end(), std::back_inserter(audioDevices),
                   [](const QAudioDevice &audioDevice) -> QString { return audioDevice.description(); });
    return audioDevices;
}

void MediaCapture::setAudioCaptureDevice()
{
    QString deviceName = KdenliveSettings::defaultaudiocapture();
    if (!deviceName.isNull()) {
        m_audioDevice = deviceName;
    }
}

void MediaCapture::setAudioVolume()
{
    if ((m_recordStatus != RecordMonitoring && m_recordStatus != RecordRecording) || m_audioSource == nullptr) {
        return;
    }
    qreal linearVolume = QtAudio::convertVolume(KdenliveSettings::audiocapturevolume() / 100.0, QtAudio::LogarithmicVolumeScale, QtAudio::LinearVolumeScale);
    m_audioSource->setVolume(linearVolume);
}

int MediaCapture::getState()
{
    currentState = m_recordState;
    /*} else if (m_videoRecorder != nullptr) {
        currentState = m_videoRecorder->state();
    }*/
    return currentState;
}

QVector<qreal> MediaCapture::levels() const
{
    return m_levels;
}

int MediaCapture::recordState() const
{
    return m_recordState;
}

MediaCapture::RECORDSTATUS MediaCapture::recordStatus() const
{
    return m_recordStatus;
}

void MediaCapture::pauseRecording()
{
    if (m_recordState != QMediaRecorder::RecordingState || m_audioInfo.isNull()) {
        return;
    }
    m_audioInfo->setRecordingPaused(true);
    setRecordState(QMediaRecorder::PausedState);
    qDebug() << ":::: MEDIA CAPTURE PAUSED!!!!";
}

void MediaCapture::resumeRecording()
{
    if (m_recordState == QMediaRecorder::PausedState) {
        m_recOffset += m_lastPos;
        m_lastPos = -1;
        m_recTimer.start();
        recordOrResume();
    }
}
