/*
    SPDX-FileCopyrightText: 2026 Ankit Kumar <ankitgia336@gmail.com>
    SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#pragma once

#include <QAudioFormat>
#include <QFile>
#include <QString>

/**
 * @brief Writes raw audio frames to a WAV file.
 *
 * The audio goes to "<path>.part" while recording; close() completes the header and renames the file to its final
 * name, so a recording that never finished is never mistaken for a complete one.
 * UInt8, Int16 and Int32 are written as PCM (format tag 1), Float as IEEE float (format tag 3, with a fact chunk).
 * More than 2 channels use WAVE_FORMAT_EXTENSIBLE. Files are limited to 4 GB, the size limit of the RIFF header.
 * Not thread safe: the caller serializes access.
 */
class WavFileWriter
{
public:
    WavFileWriter() = default;
    /** @brief Closes the file if it is still open (keeping what was written, see close()) */
    ~WavFileWriter();
    WavFileWriter(const WavFileWriter &) = delete;
    WavFileWriter &operator=(const WavFileWriter &) = delete;

    /** @brief Creates "<path>.part" with a placeholder header. Returns false and sets errorString() on failure. */
    bool open(const QString &path, const QAudioFormat &format);
    /** @brief Appends audio. Only whole frames are written; a trailing partial frame is ignored.
     *  Returns the number of bytes written, which is less than len when the size limit is reached or on a write error. */
    qint64 write(const char *data, qint64 len);
    /** @brief Completes the header and renames "<path>.part" to path. Returns the number of frames in the file,
     *  or -1 if the file could not be completed or renamed (errorString() says why; the .part file is then kept).
     *  After a write error the frames written until then are kept and errorString() is set. */
    qint64 close();

    bool isOpen() const;
    /** @brief True once the size limit was reached: further audio is not written */
    bool isFull() const;
    QString errorString() const;
    /** @brief The maximum size of the audio data in bytes for the open file: whole frames that keep the file under 4 GB */
    qint64 maxDataBytes() const;
    /** @brief Lowers the maximum size of the audio data, in bytes (rounded down to whole frames). Mainly for tests. */
    void setMaxDataBytes(qint64 bytes);

private:
    QFile m_file;
    QString m_finalPath;
    QString m_errorString;
    qint64 m_headerBytes{0};
    qint64 m_dataSizeOffset{0};
    /** @brief Offset of the fact chunk's frame count, -1 if there is no fact chunk */
    qint64 m_factOffset{-1};
    qint64 m_dataBytes{0};
    qint64 m_maxDataBytes{0};
    qint64 m_requestedMaxDataBytes{-1};
    int m_frameBytes{0};
    bool m_full{false};
    bool m_failed{false};
};
