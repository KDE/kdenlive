/*
    SPDX-FileCopyrightText: 2026 Ankit Kumar <ankitgia336@gmail.com>
    SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#include "catch.hpp"
#include "test_utils.hpp"
// test specific headers
#include "capture/wavfilewriter.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtEndian>

namespace {

struct WavInfo
{
    bool valid = false;
    quint32 riffSize = 0;
    quint16 formatTag = 0;
    quint16 subFormatTag = 0;
    quint16 channels = 0;
    quint32 sampleRate = 0;
    quint32 byteRate = 0;
    quint16 blockAlign = 0;
    quint16 bitsPerSample = 0;
    quint32 channelMask = 0;
    bool hasFact = false;
    quint32 factFrames = 0;
    quint32 dataSize = 0;
    QByteArray data;
};

quint16 le16(const QByteArray &b, int pos)
{
    return qFromLittleEndian<quint16>(b.constData() + pos);
}

quint32 le32(const QByteArray &b, int pos)
{
    return qFromLittleEndian<quint32>(b.constData() + pos);
}

WavInfo readWav(const QString &path)
{
    WavInfo info;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return info;
    }
    const QByteArray b = file.readAll();
    if (b.size() < 12 || b.left(4) != "RIFF" || b.mid(8, 4) != "WAVE") {
        return info;
    }
    info.riffSize = le32(b, 4);
    int pos = 12;
    bool haveFmt = false;
    while (pos + 8 <= b.size()) {
        const QByteArray id = b.mid(pos, 4);
        const quint32 size = le32(b, pos + 4);
        const int body = pos + 8;
        if (id == "fmt ") {
            info.formatTag = le16(b, body);
            info.channels = le16(b, body + 2);
            info.sampleRate = le32(b, body + 4);
            info.byteRate = le32(b, body + 8);
            info.blockAlign = le16(b, body + 12);
            info.bitsPerSample = le16(b, body + 14);
            if (info.formatTag == 0xFFFE && size >= 40) {
                info.channelMask = le32(b, body + 20);
                info.subFormatTag = le16(b, body + 24);
            }
            haveFmt = true;
        } else if (id == "fact") {
            info.hasFact = true;
            info.factFrames = le32(b, body);
        } else if (id == "data") {
            info.dataSize = size;
            info.data = b.mid(body, int(size));
            info.valid = haveFmt && body + qint64(size) <= b.size();
            break;
        }
        pos = body + int(size) + int(size & 1);
    }
    return info;
}

QAudioFormat makeFormat(QAudioFormat::SampleFormat sampleFormat, int channels, int rate = 48000)
{
    QAudioFormat format;
    format.setSampleFormat(sampleFormat);
    format.setChannelCount(channels);
    format.setSampleRate(rate);
    return format;
}

QByteArray pattern(qint64 bytes)
{
    QByteArray data(int(bytes), Qt::Uninitialized);
    for (int i = 0; i < data.size(); ++i) {
        data[i] = char((i * 7 + 3) & 0x7F);
    }
    return data;
}

} // namespace

TEST_CASE("WAV file writer", "[WavFileWriter]")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());

    SECTION("All sample formats and channel counts give a valid file with the written frames")
    {
        struct Case
        {
            QAudioFormat::SampleFormat format;
            quint16 tag;
        };
        const Case cases[] = {{QAudioFormat::UInt8, 1}, {QAudioFormat::Int16, 1}, {QAudioFormat::Int32, 1}, {QAudioFormat::Float, 3}};
        const int channelCounts[] = {1, 2, 6};
        for (const Case &c : cases) {
            for (int channels : channelCounts) {
                const QAudioFormat format = makeFormat(c.format, channels, 44100);
                const int frameBytes = format.bytesPerFrame();
                const QString path = dir.filePath(QStringLiteral("rec-%1-%2.wav").arg(int(c.format)).arg(channels));
                CAPTURE(int(c.format), channels);

                WavFileWriter writer;
                REQUIRE(writer.open(path, format));
                REQUIRE(QFile::exists(path + QStringLiteral(".part")));
                REQUIRE_FALSE(QFile::exists(path));

                // 1001 frames in uneven chunks, each with a trailing partial frame that must be ignored
                const qint64 frames = 1001;
                const QByteArray audio = pattern(frames * frameBytes);
                qint64 offset = 0;
                const qint64 chunkFrames[] = {1, 300, 250, 450};
                for (qint64 n : chunkFrames) {
                    const qint64 len = n * frameBytes;
                    QByteArray chunk = audio.mid(int(offset), int(len));
                    chunk.append(QByteArray(frameBytes > 1 ? frameBytes - 1 : 0, 'x'));
                    REQUIRE(writer.write(chunk.constData(), chunk.size()) == len);
                    offset += len;
                }
                REQUIRE(offset == frames * frameBytes);
                REQUIRE(writer.close() == frames);
                REQUIRE_FALSE(writer.isOpen());
                REQUIRE(QFile::exists(path));
                REQUIRE_FALSE(QFile::exists(path + QStringLiteral(".part")));

                const WavInfo info = readWav(path);
                REQUIRE(info.valid);
                REQUIRE(qint64(info.riffSize) == QFileInfo(path).size() - 8);
                REQUIRE(info.channels == channels);
                REQUIRE(info.sampleRate == 44100);
                REQUIRE(info.blockAlign == frameBytes);
                REQUIRE(info.byteRate == quint32(44100 * frameBytes));
                REQUIRE(info.bitsPerSample == format.bytesPerSample() * 8);
                if (channels > 2) {
                    REQUIRE(info.formatTag == 0xFFFE);
                    REQUIRE(info.subFormatTag == c.tag);
                } else {
                    REQUIRE(info.formatTag == c.tag);
                }
                REQUIRE(info.hasFact == (c.format == QAudioFormat::Float));
                if (info.hasFact) {
                    REQUIRE(info.factFrames == frames);
                }
                REQUIRE(info.dataSize == quint32(frames * frameBytes));
                REQUIRE(info.data == audio);
            }
        }
    }

    SECTION("Odd-sized data gets a pad byte")
    {
        const QString path = dir.filePath(QStringLiteral("odd.wav"));
        WavFileWriter writer;
        REQUIRE(writer.open(path, makeFormat(QAudioFormat::UInt8, 1)));
        const QByteArray audio = pattern(3);
        REQUIRE(writer.write(audio.constData(), audio.size()) == 3);
        REQUIRE(writer.close() == 3);
        const WavInfo info = readWav(path);
        REQUIRE(info.valid);
        REQUIRE(info.dataSize == 3);
        REQUIRE(QFileInfo(path).size() == 44 + 3 + 1);
        REQUIRE(qint64(info.riffSize) == QFileInfo(path).size() - 8);
    }

    SECTION("A recording without audio is a valid empty file")
    {
        const QString path = dir.filePath(QStringLiteral("empty.wav"));
        WavFileWriter writer;
        REQUIRE(writer.open(path, makeFormat(QAudioFormat::Float, 2)));
        REQUIRE(writer.close() == 0);
        const WavInfo info = readWav(path);
        REQUIRE(info.valid);
        REQUIRE(info.dataSize == 0);
        REQUIRE(info.factFrames == 0);
    }

    SECTION("Audio beyond the size limit is not written")
    {
        const QString path = dir.filePath(QStringLiteral("full.wav"));
        WavFileWriter writer;
        // 4-byte frames: a 1002-byte limit is rounded down to 250 frames
        writer.setMaxDataBytes(1002);
        REQUIRE(writer.open(path, makeFormat(QAudioFormat::Int16, 2)));
        const QByteArray audio = pattern(800);
        REQUIRE(writer.write(audio.constData(), audio.size()) == 800);
        REQUIRE_FALSE(writer.isFull());
        REQUIRE(writer.write(audio.constData(), audio.size()) == 200);
        REQUIRE(writer.isFull());
        REQUIRE(writer.write(audio.constData(), audio.size()) == 0);
        REQUIRE(writer.close() == 250);
        const WavInfo info = readWav(path);
        REQUIRE(info.valid);
        REQUIRE(info.dataSize == 1000);
        REQUIRE(info.data == audio + audio.left(200));
    }

    SECTION("The 4 GB limit keeps the RIFF sizes within 32 bits")
    {
        // Largest whole-frame data size with header + data + pad byte - 8 <= 0xFFFFFFFF.
        // PCM stereo 16-bit: 44-byte header; 6-channel float: 80-byte header (extensible fmt + fact)
        struct Case
        {
            QAudioFormat format;
            qint64 headerBytes;
        };
        const Case cases[] = {{makeFormat(QAudioFormat::Int16, 2), 44}, {makeFormat(QAudioFormat::Float, 6), 80}, {makeFormat(QAudioFormat::UInt8, 1), 44}};
        for (const Case &c : cases) {
            const QString path = dir.filePath(QStringLiteral("limit-%1.wav").arg(c.headerBytes + c.format.bytesPerFrame()));
            WavFileWriter writer;
            REQUIRE(writer.open(path, c.format));
            const qint64 frameBytes = c.format.bytesPerFrame();
            const qint64 maxData = writer.maxDataBytes();
            CAPTURE(frameBytes, maxData);
            REQUIRE(maxData % frameBytes == 0);
            REQUIRE(c.headerBytes + maxData + (maxData & 1) - 8 <= 0xFFFFFFFFLL);
            const qint64 next = maxData + frameBytes;
            REQUIRE(c.headerBytes + next + (next & 1) - 8 > 0xFFFFFFFFLL);
            REQUIRE(writer.close() == 0);
        }
    }

    SECTION("An existing file with the final name is not overwritten")
    {
        const QString path = dir.filePath(QStringLiteral("exists.wav"));
        {
            QFile existing(path);
            REQUIRE(existing.open(QIODevice::WriteOnly));
            existing.write("keep");
        }
        WavFileWriter writer;
        REQUIRE(writer.open(path, makeFormat(QAudioFormat::Int16, 1)));
        const QByteArray audio = pattern(100);
        writer.write(audio.constData(), audio.size());
        REQUIRE(writer.close() == -1);
        REQUIRE_FALSE(writer.errorString().isEmpty());
        QFile existing(path);
        REQUIRE(existing.open(QIODevice::ReadOnly));
        REQUIRE(existing.readAll() == "keep");
        REQUIRE(readWav(path + QStringLiteral(".part")).valid);
    }

    SECTION("Invalid formats and paths are rejected")
    {
        WavFileWriter writer;
        REQUIRE_FALSE(writer.open(dir.filePath(QStringLiteral("invalid.wav")), QAudioFormat()));
        REQUIRE_FALSE(writer.errorString().isEmpty());
        REQUIRE_FALSE(writer.open(dir.filePath(QStringLiteral("no/such/dir/x.wav")), makeFormat(QAudioFormat::Int16, 2)));
        REQUIRE_FALSE(writer.isOpen());
        REQUIRE(QDir(dir.path()).entryList({QStringLiteral("invalid.wav*")}).isEmpty());
    }

    SECTION("A writer destroyed while open keeps the recording")
    {
        const QString path = dir.filePath(QStringLiteral("destroyed.wav"));
        {
            WavFileWriter writer;
            REQUIRE(writer.open(path, makeFormat(QAudioFormat::Int16, 2)));
            const QByteArray audio = pattern(40);
            writer.write(audio.constData(), audio.size());
        }
        const WavInfo info = readWav(path);
        REQUIRE(info.valid);
        REQUIRE(info.dataSize == 40);
    }
}
