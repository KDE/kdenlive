/*
    SPDX-FileCopyrightText: 2026 Ankit Kumar <ankitgia336@gmail.com>
    SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#include "wavfilewriter.h"

#include <QByteArray>
#include <QtEndian>

#include <algorithm>

namespace {
constexpr quint16 WaveFormatPcm = 1;
constexpr quint16 WaveFormatIeeeFloat = 3;
constexpr quint16 WaveFormatExtensible = 0xFFFE;
// The RIFF and data chunk sizes are 32-bit
constexpr qint64 MaxChunkSize = 0xFFFFFFFFLL;

void appendLE16(QByteArray &out, quint16 value)
{
    char bytes[2];
    qToLittleEndian(value, bytes);
    out.append(bytes, 2);
}

void appendLE32(QByteArray &out, quint32 value)
{
    char bytes[4];
    qToLittleEndian(value, bytes);
    out.append(bytes, 4);
}

bool writeLE32At(QFile &file, qint64 offset, quint32 value)
{
    char bytes[4];
    qToLittleEndian(value, bytes);
    return file.seek(offset) && file.write(bytes, 4) == 4;
}
} // namespace

WavFileWriter::~WavFileWriter()
{
    if (m_file.isOpen()) {
        close();
    }
}

bool WavFileWriter::open(const QString &path, const QAudioFormat &format)
{
    m_errorString.clear();
    if (m_file.isOpen()) {
        m_errorString = QStringLiteral("A file is already open");
        return false;
    }
    const QAudioFormat::SampleFormat sampleFormat = format.sampleFormat();
    const bool isFloat = sampleFormat == QAudioFormat::Float;
    if (!format.isValid() || format.channelCount() > 0xFFFF ||
        (sampleFormat != QAudioFormat::UInt8 && sampleFormat != QAudioFormat::Int16 && sampleFormat != QAudioFormat::Int32 && !isFloat)) {
        m_errorString = QStringLiteral("Unsupported audio format");
        return false;
    }
    const quint16 channels = quint16(format.channelCount());
    const quint16 bitsPerSample = quint16(format.bytesPerSample() * 8);
    const bool extensible = channels > 2;
    const quint16 formatTag = isFloat ? WaveFormatIeeeFloat : WaveFormatPcm;
    m_frameBytes = format.bytesPerFrame();

    QByteArray header;
    header.append("RIFF", 4);
    appendLE32(header, 0); // patched in close()
    header.append("WAVE", 4);
    header.append("fmt ", 4);
    appendLE32(header, extensible ? 40 : (isFloat ? 18 : 16));
    appendLE16(header, extensible ? WaveFormatExtensible : formatTag);
    appendLE16(header, channels);
    appendLE32(header, quint32(format.sampleRate()));
    appendLE32(header, quint32(format.sampleRate()) * quint32(m_frameBytes));
    appendLE16(header, quint16(m_frameBytes));
    appendLE16(header, bitsPerSample);
    if (extensible) {
        appendLE16(header, 22);            // size of the extension
        appendLE16(header, bitsPerSample); // valid bits per sample
        appendLE32(header, 0);             // channel mask: no speaker positions
        // SubFormat GUID: the format tag followed by the fixed part 0000-0010-8000-00AA00389B71
        appendLE16(header, formatTag);
        static const char guidTail[14] = {0x00, 0x00, 0x00, 0x00, 0x10, 0x00, char(0x80), 0x00, 0x00, char(0xAA), 0x00, 0x38, char(0x9B), 0x71};
        header.append(guidTail, sizeof(guidTail));
    } else if (isFloat) {
        appendLE16(header, 0); // no extension
    }
    m_factOffset = -1;
    if (isFloat) {
        // Non-PCM formats need a fact chunk with the number of frames
        header.append("fact", 4);
        appendLE32(header, 4);
        m_factOffset = header.size();
        appendLE32(header, 0); // patched in close()
    }
    header.append("data", 4);
    m_dataSizeOffset = header.size();
    appendLE32(header, 0); // patched in close()
    m_headerBytes = header.size();

    // RIFF size = file size - 8, and one pad byte may follow odd-sized data
    const qint64 limit = MaxChunkSize - (m_headerBytes - 8) - 1;
    m_maxDataBytes = limit - limit % m_frameBytes;
    if (m_requestedMaxDataBytes >= 0) {
        m_maxDataBytes = std::min(m_maxDataBytes, m_requestedMaxDataBytes - m_requestedMaxDataBytes % m_frameBytes);
    }

    m_finalPath = path;
    m_file.setFileName(path + QStringLiteral(".part"));
    if (!m_file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        m_errorString = m_file.errorString();
        return false;
    }
    if (m_file.write(header) != header.size()) {
        m_errorString = m_file.errorString();
        m_file.close();
        m_file.remove();
        return false;
    }
    m_dataBytes = 0;
    m_full = false;
    m_failed = false;
    return true;
}

qint64 WavFileWriter::write(const char *data, qint64 len)
{
    if (!m_file.isOpen() || m_failed || m_full || len <= 0) {
        return 0;
    }
    qint64 bytes = len - len % m_frameBytes;
    const qint64 room = m_maxDataBytes - m_dataBytes;
    if (bytes >= room) {
        bytes = room;
        m_full = true;
    }
    if (bytes <= 0) {
        return 0;
    }
    const qint64 written = m_file.write(data, bytes);
    if (written != bytes) {
        // close() drops a partially written frame
        m_failed = true;
        m_errorString = m_file.errorString();
        if (written > 0) {
            m_dataBytes += written;
        }
        return std::max<qint64>(written, 0);
    }
    m_dataBytes += bytes;
    return bytes;
}

qint64 WavFileWriter::close()
{
    if (!m_file.isOpen()) {
        return -1;
    }
    bool ok = m_file.flush();
    if (!ok && m_errorString.isEmpty()) {
        m_errorString = m_file.errorString();
    }
    // Only keep whole frames that really reached the file
    qint64 dataBytes = std::max<qint64>(0, std::min(m_dataBytes, m_file.size() - m_headerBytes));
    dataBytes -= dataBytes % m_frameBytes;
    ok = m_file.resize(m_headerBytes + dataBytes) && ok;
    const qint64 padBytes = dataBytes & 1;
    if (padBytes) {
        ok = m_file.seek(m_headerBytes + dataBytes) && m_file.putChar(0) && ok;
    }
    const qint64 frames = dataBytes / m_frameBytes;
    ok = writeLE32At(m_file, 4, quint32(m_headerBytes + dataBytes + padBytes - 8)) && ok;
    ok = writeLE32At(m_file, m_dataSizeOffset, quint32(dataBytes)) && ok;
    if (m_factOffset >= 0) {
        ok = writeLE32At(m_file, m_factOffset, quint32(frames)) && ok;
    }
    ok = m_file.flush() && ok;
    if (!ok && m_errorString.isEmpty()) {
        m_errorString = m_file.errorString();
    }
    m_file.close();
    m_dataBytes = 0;
    if (!ok) {
        return -1;
    }
    // After a write error (e.g. a full disk) the audio written until then is still a valid file: keep it
    if (QFile::exists(m_finalPath)) {
        m_errorString = QStringLiteral("%1 already exists").arg(m_finalPath);
        return -1;
    }
    if (!m_file.rename(m_finalPath)) {
        m_errorString = m_file.errorString();
        return -1;
    }
    return frames;
}

bool WavFileWriter::isOpen() const
{
    return m_file.isOpen();
}

bool WavFileWriter::isFull() const
{
    return m_full;
}

QString WavFileWriter::errorString() const
{
    return m_errorString;
}

qint64 WavFileWriter::maxDataBytes() const
{
    return m_maxDataBytes;
}

void WavFileWriter::setMaxDataBytes(qint64 bytes)
{
    m_requestedMaxDataBytes = std::max<qint64>(0, bytes);
    if (m_file.isOpen() && m_frameBytes > 0) {
        m_maxDataBytes = std::min(m_maxDataBytes, m_requestedMaxDataBytes - m_requestedMaxDataBytes % m_frameBytes);
    }
}
