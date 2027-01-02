/*
    SPDX-FileCopyrightText: 2026 Kyle Maclean <kyle@maclean.co.za>
    SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#include "test_utils.hpp"
// test specific headers
#include "bin/projectfolder.h"
#include "doc/kdenlivedoc.h"
#include "jobs/proxytask.h"
#include "kdenlivesettings.h"

#include <KConfig>
#include <KConfigGroup>
#include <QApplication>
#include <QElapsedTimer>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

TEST_CASE("NVIDIA proxy of a clip the GPU cannot decode", "[Proxy]")
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    QString encoders;
    if (!ffmpeg.isEmpty()) {
        QProcess probe;
        probe.start(ffmpeg, {QStringLiteral("-hide_banner"), QStringLiteral("-encoders")});
        probe.waitForFinished();
        encoders = QString::fromUtf8(probe.readAllStandardOutput());
    }
    if (!encoders.contains(QStringLiteral(" ffv1 ")) || !encoders.contains(QStringLiteral(" mpeg4 ")) ||
        QStandardPaths::findExecutable(QStringLiteral("ffprobe")).isEmpty()) {
        WARN("FFmpeg with the ffv1 and mpeg4 encoders, or FFprobe, not found: test skipped");
        return;
    }
    QTemporaryDir dir;
    REQUIRE(dir.isValid());

    KConfig profiles(sourcesPath + QStringLiteral("/../data/encodingprofiles.rc"), KConfig::SimpleConfig);
    QString automaticParams = KConfigGroup(&profiles, QStringLiteral("proxy")).readEntry(QStringLiteral("x264-nvenc")).section(QLatin1Char(';'), 0, 0);
    REQUIRE(automaticParams.contains(QStringLiteral("-resize %frameSize")));
    automaticParams.replace(QStringLiteral("h264_nvenc"), QStringLiteral("mpeg4"));
    QString customParams;
    QString pixelFormat = QStringLiteral("yuv420p10le");
    QString expected = QStringLiteral("mpeg4x320x180");
    SECTION("The discarded decoder resize is replaced") {}
    SECTION("An explicit video filter is kept")
    {
        automaticParams.replace(QStringLiteral("-i "), QStringLiteral("-i -filter:v scale=160:90 "));
        expected = QStringLiteral("mpeg4x160x90");
    }
    SECTION("A custom profile without resize keeps stream copy")
    {
        // FFV1 itself is unsupported by the GPU path, so an 8-bit clip still falls back to software.
        pixelFormat = QStringLiteral("yuv420p");
        customParams = QStringLiteral("-c:v %nvcodec -i -c:v copy");
        expected = QStringLiteral("ffv1x640x360");
    }
    SECTION("A decoder resize does not add a filter to stream copy")
    {
        pixelFormat = QStringLiteral("yuv420p");
        customParams = QStringLiteral("-c:v %nvcodec -resize %frameSize -i -c:v copy");
        expected = QStringLiteral("ffv1x640x360");
    }

    const QString source = dir.filePath(QStringLiteral("source.mkv"));
    QProcess encoder;
    encoder.start(ffmpeg, {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                           QStringLiteral("testsrc2=size=640x360:rate=25:duration=1"), QStringLiteral("-c:v"), QStringLiteral("ffv1"),
                           QStringLiteral("-pix_fmt"), pixelFormat, source});
    REQUIRE(encoder.waitForFinished(60000));
    REQUIRE(encoder.exitCode() == 0);

    auto binModel = pCore->projectItemModel();
    std::shared_ptr<DocUndoStack> undoStack = std::make_shared<DocUndoStack>(nullptr);
    KdenliveDoc document(undoStack);
    pCore->projectManager()->testSetDocument(&document);
    KdenliveTests::updateTimeline(false, QString(), QString(), QDateTime::currentDateTime(), 0);
    pCore->projectManager()->testSetActiveTimeline(document.getTimeline(document.uuid()));

    // The automatic proxy profile of an NVIDIA machine, with a software encoder in place of NVENC so it runs anywhere
    KdenliveTests::setAutoProxyProfile(&document, automaticParams, QStringLiteral("mov"));
    const QString proxyExtension = customParams.isEmpty() ? QStringLiteral("mov") : QStringLiteral("mkv");
    document.setDocumentProperty(QStringLiteral("proxyparams"), customParams);
    document.setDocumentProperty(QStringLiteral("proxyextension"), proxyExtension);
    document.setDocumentProperty(QStringLiteral("proxyresize"), QStringLiteral("320"));
    const QString ffmpegPath = KdenliveSettings::ffmpegpath();
    KdenliveSettings::setFfmpegpath(ffmpeg);

    // Request the proxy as the bin does, and wait for its task, serving the calls it makes to the main thread
    QString binId;
    const QString proxyPath = dir.filePath(QStringLiteral("proxy.%1").arg(proxyExtension));
    {
        std::shared_ptr<Mlt::Producer> producer = std::make_shared<Mlt::Producer>(pCore->getProjectProfile(), source.toUtf8().constData());
        REQUIRE(producer->is_valid());
        Fun undo = []() { return true; };
        Fun redo = []() { return true; };
        REQUIRE(binModel->requestAddBinClip(binId, producer, binModel->getRootFolder()->clipId(), undo, redo));
        auto binClip = binModel->getClipByBinID(binId);
        REQUIRE(binClip != nullptr);
        REQUIRE(binClip->videoCodecProperty(QStringLiteral("pix_fmt")) == pixelFormat);
        binClip->setProperties({{QStringLiteral("kdenlive:proxy"), proxyPath}});
    }
    const ObjectId owner(KdenliveObjectType::BinClip, binId.toInt(), QUuid());
    QElapsedTimer timer;
    timer.start();
    while (pCore->taskManager.hasPendingJob(owner, AbstractTask::PROXYJOB) && timer.elapsed() < 60000) {
        qApp->processEvents();
    }

    CHECK_FALSE(pCore->taskManager.hasPendingJob(owner, AbstractTask::PROXYJOB));
    QProcess ffprobe;
    ffprobe.start(QStandardPaths::findExecutable(QStringLiteral("ffprobe")),
                  {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-select_streams"), QStringLiteral("v:0"), QStringLiteral("-show_entries"),
                   QStringLiteral("stream=codec_name,width,height"), QStringLiteral("-of"), QStringLiteral("csv=s=x:p=0"), proxyPath});
    CHECK(ffprobe.waitForFinished(60000));
    CHECK(ffprobe.exitCode() == 0);
    CHECK(QString::fromUtf8(ffprobe.readAllStandardOutput()).trimmed() == expected);

    // Let the clip reload from its proxy before closing the document
    timer.restart();
    while (pCore->taskManager.hasPendingJob(owner, AbstractTask::NOJOBTYPE) && timer.elapsed() < 60000) {
        qApp->processEvents();
    }
    KdenliveSettings::setFfmpegpath(ffmpegPath);
    pCore->taskManager.slotCancelJobs();
    pCore->projectManager()->closeCurrentDocument(false, false);
}
