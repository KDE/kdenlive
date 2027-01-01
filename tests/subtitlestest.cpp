/*
    SPDX-FileCopyrightText: 2022 Jean-Baptiste Mardelle <jb@kdenlive.org>
    SPDX-FileCopyrightText: 2022 Eric Jiang
    SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/
#include "catch.hpp"
#include "test_utils.hpp"
// test specific headers
#include "core.h"
#include "definitions.h"
#include "doc/docundostack.hpp"
#include "doc/kdenlivedoc.h"
#include "timeline2/model/timelinefunctions.hpp"
#include <QTemporaryDir>
#include <qjsonarray.h>

using namespace fakeit;

TEST_CASE("Read subtitle file", "[Subtitles]")
{
    // Create timeline
    auto binModel = pCore->projectItemModel();
    binModel->clean();
    std::shared_ptr<DocUndoStack> undoStack = std::make_shared<DocUndoStack>(nullptr);

    // Here we do some trickery to enable testing.
    // We mock the project class so that the undoStack function returns our undoStack
    pCore->setCurrentProfile(QStringLiteral("dv_pal"));
    KdenliveDoc document(undoStack);
    pCore->projectManager()->testSetDocument(&document);
    QDateTime documentDate = QDateTime::currentDateTime();
    KdenliveTests::updateTimeline(false, QString(), QString(), documentDate, 0);
    auto timeline = document.getTimeline(document.uuid());
    pCore->projectManager()->testSetActiveTimeline(timeline);
    KdenliveTests::resetNextId();
    QDir dir = QDir::temp();

    QString documentId = QString::number(QDateTime::currentMSecsSinceEpoch());
    document.setDocumentProperty(QStringLiteral("documentid"), documentId);

    // Initialize subtitle model
    std::shared_ptr<SubtitleModel> subtitleModel = timeline->createSubtitleModel();

    SECTION("Load a subtitle file")
    {
        QString subtitleFile = sourcesPath + "/dataset/01.srt";
        bool ok;
        QByteArray guessedEncoding = SubtitleModel::guessFileEncoding(subtitleFile, &ok);
        CHECK(guessedEncoding == "UTF-8");
        subtitleModel->importSubtitle(subtitleFile, 0, false, 30.00, 30.00, guessedEncoding);
        // Ensure the 3 dialogues are loaded
        REQUIRE(subtitleModel->rowCount() == 3);
        QList<std::pair<std::pair<int, GenTime>, SubtitleEvent>> allSubs = subtitleModel->getAllSubtitles();
        QList<GenTime> sTime;
        QList<GenTime> controleTime;
        controleTime << GenTime(140, 25) << GenTime(265, 25) << GenTime(503, 25) << GenTime(628, 25) << GenTime(628, 25) << GenTime(875, 25);
        QStringList subtitlesText;
        QStringList control = {QStringLiteral("J'hésite à vérifier"), QStringLiteral("Ce test de sous-titres"), QStringLiteral("!! Quand même !!")};
        for (const auto &s : std::as_const(allSubs)) {
            subtitlesText << s.second.text();
            sTime << s.first.second;
            sTime << s.second.endTime();
        }
        // Ensure the texts are read correctly
        REQUIRE(subtitlesText == control);
        // Ensure timing is correct
        REQUIRE(sTime == controleTime);
        subtitleModel->removeAllSubtitles();
        REQUIRE(subtitleModel->rowCount() == 0);
    }

    // TODO: qt6 fix
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    SECTION("Load a non-UTF-8 subtitle")
    {
        QString subtitleFile = sourcesPath + "/dataset/01-iso-8859-1.srt";
        bool ok;
        QByteArray guessedEncoding = SubtitleModel::guessFileEncoding(subtitleFile, &ok);
        qDebug() << "Guessed encoding: " << guessedEncoding;
        subtitleModel->importSubtitle(subtitleFile, 0, false, 30.00, 30.00, guessedEncoding);
        // Ensure the 3 dialogues are loaded
        REQUIRE(subtitleModel->rowCount() == 3);
        QList<std::pair<std::pair<int, GenTime>, SubtitleEvent>> allSubs = subtitleModel->getAllSubtitles();
        QStringList subtitlesText;
        QStringList control = {QStringLiteral("J'hésite à vérifier"), QStringLiteral("Ce test de sous-titres"), QStringLiteral("!! Quand même !!")};
        for (const auto &s : std::as_const(allSubs)) {
            subtitlesText << s.second.text();
        }
        // Ensure that non-ASCII characters are read correctly
        CHECK(subtitlesText == control);
        subtitleModel->removeAllSubtitles();
        REQUIRE(subtitleModel->rowCount() == 0);
    }
#endif

    SECTION("Load ASS file with commas")
    {
        QString subtitleFile = sourcesPath + "/dataset/subs-with-commas.ass";
        bool ok;
        QByteArray guessedEncoding = SubtitleModel::guessFileEncoding(subtitleFile, &ok);
        qDebug() << "Guessed encoding: " << guessedEncoding;
        subtitleModel->importSubtitle(subtitleFile, 0, false, 30.00, 30.00, guessedEncoding);
        // Ensure all 2 lines are loaded
        REQUIRE(subtitleModel->rowCount() == 2);
        QList<std::pair<std::pair<int, GenTime>, SubtitleEvent>> allSubs = subtitleModel->getAllSubtitles();
        QStringList subtitlesText;
        QStringList control = {QStringLiteral("Line with one comma, second part."), QStringLiteral("Line with two commas, second part, third part.")};
        for (const auto &s : std::as_const(allSubs)) {
            subtitlesText << s.second.text();
        }
        // Ensure that non-ASCII characters are read correctly
        CHECK(subtitlesText == control);
        subtitleModel->removeAllSubtitles();
        REQUIRE(subtitleModel->rowCount() == 0);
    }

    SECTION("Load a broken subtitle file")
    {
        QString subtitleFile = sourcesPath + "/dataset/02.srt";
        subtitleModel->importSubtitle(subtitleFile);
        // Ensure the 2 dialogues are loaded
        REQUIRE(subtitleModel->rowCount() == 2);
        QList<std::pair<std::pair<int, GenTime>, SubtitleEvent>> allSubs = subtitleModel->getAllSubtitles();
        QList<GenTime> sTime;
        QList<GenTime> controleTime;
        controleTime << GenTime(140, 25) << GenTime(265, 25) << GenTime(628, 25) << GenTime(875, 25);
        QStringList subtitlesText;
        QStringList control = {QStringLiteral("J'hésite à vérifier"), QStringLiteral("!! Quand même !!")};
        for (const auto &s : allSubs) {
            subtitlesText << s.second.text();
            sTime << s.first.second;
            sTime << s.second.endTime();
        }
        // Ensure the texts are read correctly
        REQUIRE(subtitlesText == control);
        // Ensure timing is correct
        REQUIRE(sTime == controleTime);
        subtitleModel->removeAllSubtitles();
        REQUIRE(subtitleModel->rowCount() == 0);
    }

    SECTION("Preserve multiple spaces in subtitles")
    {
        QString subtitleFile = sourcesPath + "/dataset/multiple-spaces.srt";
        subtitleModel->importSubtitle(subtitleFile);
        const QList<std::pair<std::pair<int, GenTime>, SubtitleEvent>> allSubs = subtitleModel->getAllSubtitles();
        CHECK(allSubs.at(0).second.text().toStdString() == "three   spaces");
        subtitleModel->removeAllSubtitles();
        REQUIRE(subtitleModel->rowCount() == 0);
    }

    SECTION("Load SBV subtitle file")
    {
        QString subtitleFile = sourcesPath + "/dataset/01.sbv";
        subtitleModel->importSubtitle(subtitleFile);
        // Ensure the 3 dialogues are loaded
        REQUIRE(subtitleModel->rowCount() == 3);
        subtitleModel->removeAllSubtitles();
        REQUIRE(subtitleModel->rowCount() == 0);
    }

    SECTION("Load VTT subtitle file")
    {
        QString subtitleFile = sourcesPath + "/dataset/01.vtt";
        subtitleModel->importSubtitle(subtitleFile);
        // Ensure the 2 dialogues are loaded
        REQUIRE(subtitleModel->rowCount() == 2);
        subtitleModel->removeAllSubtitles();
        REQUIRE(subtitleModel->rowCount() == 0);
    }

    SECTION("Load VTT subtitle file with cue identifiers")
    {
        QTemporaryDir dir;
        REQUIRE(dir.isValid());
        const QString subtitleFile = dir.filePath(QStringLiteral("cue-ids.vtt"));
        QFile file(subtitleFile);
        REQUIRE(file.open(QIODevice::WriteOnly | QIODevice::Text));
        file.write("WEBVTT\n\n1\n00:00:00.600 --> 00:00:02.000\nThis is the first title\n\nintro-2\n00:00:02.400 --> 00:00:04.400\nThis is the end\n");
        file.close();
        subtitleModel->importSubtitle(subtitleFile);
        // Ensure the 2 dialogues are loaded, without their identifier
        REQUIRE(subtitleModel->rowCount() == 2);
        const auto allSubs = subtitleModel->getAllSubtitles();
        CHECK(allSubs.at(0).second.text() == QStringLiteral("This is the first title"));
        CHECK(allSubs.at(1).second.text() == QStringLiteral("This is the end"));
        subtitleModel->removeAllSubtitles();
        REQUIRE(subtitleModel->rowCount() == 0);
    }

    SECTION("Subtitle file of a render zone")
    {
        // At 25 fps: "one" from frame 0 to 50, "two" from 50 to 100, "three" from 75 to 150
        REQUIRE(subtitleModel->addSubtitle(KdenliveTests::getNextId(), {0, GenTime(0, 25)},
                                           SubtitleEvent(true, GenTime(50, 25), "Default", "", 0, 0, 0, "", QStringLiteral("one")), false, false));
        REQUIRE(subtitleModel->addSubtitle(KdenliveTests::getNextId(), {0, GenTime(50, 25)},
                                           SubtitleEvent(true, GenTime(100, 25), "Default", "", 0, 0, 0, "", QStringLiteral("two")), false, false));
        REQUIRE(subtitleModel->addSubtitle(KdenliveTests::getNextId(), {0, GenTime(75, 25)},
                                           SubtitleEvent(true, GenTime(150, 25), "Default", "", 0, 0, 0, "", QStringLiteral("three")), false, false));
        QTemporaryDir dir;
        REQUIRE(dir.isValid());
        const QString subtitleFile = dir.filePath(QStringLiteral("zone.srt"));
        auto zoneFile = [&](int in, int out) {
            subtitleModel->subtitleFileFromZone(in, out, subtitleFile);
            QFile file(subtitleFile);
            REQUIRE(file.open(QIODevice::ReadOnly));
            return file.readAll().toStdString();
        };
        // Zone of the frames 50 to 99, like a render section between guides at 50 and 100: the times are relative to the zone
        // and the subtitles end with the zone
        CHECK(zoneFile(50, 99) == R"(1
00:00:00,000 --> 00:00:02,000
two

2
00:00:01,000 --> 00:00:02,000
three

)");
        CHECK(zoneFile(100, 149) == R"(1
00:00:00,000 --> 00:00:02,000
three

)");
        subtitleModel->removeAllSubtitles();
        REQUIRE(subtitleModel->rowCount() == 0);
    }

    SECTION("Load subtitle files with an uppercase extension")
    {
        QTemporaryDir dir;
        REQUIRE(dir.isValid());
        const QString srtFile = dir.filePath(QStringLiteral("Movie.SRT"));
        REQUIRE(QFile::copy(sourcesPath + "/dataset/01.srt", srtFile));
        subtitleModel->importSubtitle(srtFile);
        // Ensure the 3 dialogues are loaded
        REQUIRE(subtitleModel->rowCount() == 3);
        subtitleModel->removeAllSubtitles();
        REQUIRE(subtitleModel->rowCount() == 0);

        const QString assFile = dir.filePath(QStringLiteral("Movie.ASS"));
        REQUIRE(QFile::copy(sourcesPath + "/dataset/subs-with-commas.ass", assFile));
        subtitleModel->importSubtitle(assFile);
        // Ensure the 2 lines are loaded
        REQUIRE(subtitleModel->rowCount() == 2);
        subtitleModel->removeAllSubtitles();
        REQUIRE(subtitleModel->rowCount() == 0);
    }

    SECTION("Load SRT subtitle file with two dots")
    {
        QString subtitleFile = sourcesPath + "/dataset/subs-with-two-dots.srt";
        subtitleModel->importSubtitle(subtitleFile);
        // Ensure the 2 dialogues are loaded
        REQUIRE(subtitleModel->rowCount() == 2);
        subtitleModel->removeAllSubtitles();
        REQUIRE(subtitleModel->rowCount() == 0);
    }

    SECTION("Subtitles get whitespace removed at start and end of comment")
    {
        const QString subtitleFile = sourcesPath + "/dataset/extra-whitespace.srt";
        subtitleModel->importSubtitle(subtitleFile);

        // Add another subtitle starting with a newline, which would be invalid in an SRT
        const int subId = KdenliveTests::getNextId();
        REQUIRE(subtitleModel->addSubtitle(subId, {0, GenTime(60)},
                                           SubtitleEvent(true, GenTime(80), "Default", "", 0, 0, 0, "", QStringLiteral("\n   some more whitespaces  \n")),
                                           false, false));
        REQUIRE(subtitleModel->rowCount() == 2);

        const auto allSubs = subtitleModel->getAllSubtitles();
        CHECK(allSubs.at(0).second.text() == "surrounded by whitespace");
        CHECK(allSubs.at(1).second.text() == "some more whitespaces");

        subtitleModel->removeAllSubtitles();
        REQUIRE(subtitleModel->rowCount() == 0);
    }

    SECTION("Comments in SRT export have no leading or trailing whitespace")
    {
        const int subId = KdenliveTests::getNextId();
        REQUIRE(subtitleModel->addSubtitle(subId, {0, GenTime(60)},
                                           SubtitleEvent(true, GenTime(80), "Default", "", 0, 0, 0, "", QStringLiteral("\n   surrounded by whitespace  \n")),
                                           false, false));
        REQUIRE(subtitleModel->rowCount() == 1);

        QTemporaryFile tmp;
        REQUIRE(tmp.open());
        tmp.close();

        subtitleModel->saveSubtitleData(subtitleModel->toJson(), tmp.fileName());

        REQUIRE(tmp.open());
        CHECK(tmp.readAll().toStdString() == R"(1
00:01:00,000 --> 00:01:20,000
surrounded by whitespace

)");

        subtitleModel->removeAllSubtitles();
        REQUIRE(subtitleModel->rowCount() == 0);
    }

    SECTION("Subtitle snap points are registered once")
    {
        int subId = KdenliveTests::getNextId();
        double fps = pCore->getCurrentFps();
        REQUIRE(subtitleModel->addSubtitle(subId, {0, GenTime(50, fps)},
                                           SubtitleEvent(true, GenTime(70, fps), "Default", "", 0, 0, 0, "", QStringLiteral("Hello")), false, false));
        // The timeline snaps hold the subtitle start and end exactly once
        REQUIRE(timeline->checkConsistency({50, 70}));
        subtitleModel->removeAllSubtitles();
        REQUIRE(timeline->checkConsistency());
    }

    SECTION("Ensure 2 subtitles cannot be place at same frame position")
    {
        // In our current implementation, having 2 subtitles at same start time is not allowed
        int subId = KdenliveTests::getNextId();
        int subId2 = KdenliveTests::getNextId();
        int subId3 = KdenliveTests::getNextId();
        double fps = pCore->getCurrentFps();
        REQUIRE(subtitleModel->addSubtitle(subId, {0, GenTime(50, fps)},
                                           SubtitleEvent(true, GenTime(70, fps), "Default", "", 0, 0, 0, "", QStringLiteral("Hello")), false, false));
        REQUIRE(subtitleModel->addSubtitle(subId2, {0, GenTime(50, fps)},
                                           SubtitleEvent(true, GenTime(90, fps), "Default", "", 0, 0, 0, "", QStringLiteral("Hello2")), false, false) == false);
        REQUIRE(subtitleModel->addSubtitle(subId3, {0, GenTime(100, fps)},
                                           SubtitleEvent(true, GenTime(140, fps), "Default", "", 0, 0, 0, "", QStringLiteral("Second")), false, false));
        REQUIRE(subtitleModel->rowCount() == 2);
        REQUIRE(subtitleModel->moveSubtitle(subId, 0, GenTime(100, fps), false, false) == false);
        REQUIRE(subtitleModel->moveSubtitle(subId, 0, GenTime(300, fps), false, false));
        subtitleModel->removeAllSubtitles();
        REQUIRE(subtitleModel->rowCount() == 0);
    }

    SECTION("Ensure we cannot cut overlapping subtitles (it would create 2 subtitles at same frame position")
    {
        // In our current implementation, having 2 subtitles at same start time is not allowed
        int subId = KdenliveTests::getNextId();
        int subId2 = KdenliveTests::getNextId();
        double fps = pCore->getCurrentFps();
        REQUIRE(subtitleModel->addSubtitle(subId, {0, GenTime(50, fps)},
                                           SubtitleEvent(true, GenTime(70, fps), "Default", "", 0, 0, 0, "", QStringLiteral("Hello")), false, false));
        REQUIRE(subtitleModel->addSubtitle(subId2, {0, GenTime(60, fps)},
                                           SubtitleEvent(true, GenTime(90, fps), "Default", "", 0, 0, 0, "", QStringLiteral("Hello2")), false, false));
        REQUIRE(subtitleModel->rowCount() == 2);
        REQUIRE(timeline->requestClipsGroup({subId, subId2}));
        REQUIRE_FALSE(TimelineFunctions::requestClipCut(timeline, subId, 65));
        subtitleModel->removeAllSubtitles();
        REQUIRE(subtitleModel->rowCount() == 0);
    }

    SECTION("Cut all clips also cuts subtitles on every layer")
    {
        int subId = KdenliveTests::getNextId();
        double fps = pCore->getCurrentFps();
        REQUIRE(subtitleModel->addSubtitle(subId, {0, GenTime(50, fps)},
                                           SubtitleEvent(true, GenTime(70, fps), "Default", "", 0, 0, 0, "", QStringLiteral("Hello")), false, false));
        REQUIRE(subtitleModel->getMaxLayer() == 0);
        REQUIRE(TimelineFunctions::requestClipCutAll(timeline, 60));
        REQUIRE(subtitleModel->rowCount() == 2);
        undoStack->undo();
        REQUIRE(subtitleModel->rowCount() == 1);

        // Add a subtitle on a second layer
        subtitleModel->requestCreateLayer();
        int subId2 = KdenliveTests::getNextId();
        REQUIRE(subtitleModel->addSubtitle(subId2, {1, GenTime(55, fps)},
                                           SubtitleEvent(true, GenTime(80, fps), "Default", "", 0, 0, 0, "", QStringLiteral("Hello2")), false, false));
        REQUIRE(subtitleModel->getMaxLayer() == 1);
        REQUIRE(TimelineFunctions::requestClipCutAll(timeline, 60));
        REQUIRE(subtitleModel->rowCount() == 4);
        subtitleModel->removeAllSubtitles();
        REQUIRE(subtitleModel->rowCount() == 0);
    }

    SECTION("Delete a subtitle layer with overlapping starts in ID order")
    {
        const double fps = pCore->getCurrentFps();
        subtitleModel->setMaxLayer(3);
        std::vector<int> ids(4);
        // Higher layers have lower IDs, so an ID-ordered move would encounter occupied destinations.
        for (int layer = 3; layer >= 0; --layer) {
            ids[layer] = KdenliveTests::getNextId();
            REQUIRE(subtitleModel->addSubtitle(ids[layer], {layer, GenTime(10, fps)},
                                               SubtitleEvent(true, GenTime(30, fps), "Default", "", 0, 0, 0, "", QString::number(layer)), false, false));
        }
        subtitleModel->requestDeleteLayer(1);
        REQUIRE(subtitleModel->getMaxLayer() == 2);
        REQUIRE(subtitleModel->rowCount() == 3);
        CHECK_FALSE(subtitleModel->hasSubtitle(ids[1]));
        CHECK(subtitleModel->getLayerForId(ids[0]) == 0);
        CHECK(subtitleModel->getLayerForId(ids[2]) == 1);
        CHECK(subtitleModel->getLayerForId(ids[3]) == 2);
        for (int layer : {0, 2, 3}) {
            CHECK(subtitleModel->getStartPosForId(ids[layer]) == GenTime(10, fps));
            CHECK(subtitleModel->getText(ids[layer]) == QString::number(layer));
        }
        undoStack->undo();
        REQUIRE(subtitleModel->rowCount() == 4);
        CHECK(subtitleModel->getMaxLayer() == 3);
        for (int layer = 0; layer < 4; ++layer) {
            CHECK(subtitleModel->getLayerForId(ids[layer]) == layer);
            CHECK(subtitleModel->getText(ids[layer]) == QString::number(layer));
        }
        undoStack->redo();
        REQUIRE(subtitleModel->rowCount() == 3);
        CHECK(subtitleModel->getMaxLayer() == 2);
        CHECK_FALSE(subtitleModel->hasSubtitle(ids[1]));
        CHECK(subtitleModel->getLayerForId(ids[2]) == 1);
        CHECK(subtitleModel->getLayerForId(ids[3]) == 2);
        undoStack->clear();
        subtitleModel->removeAllSubtitles();
    }

    SECTION("Query subtitle ranges across layers")
    {
        const double fps = pCore->getCurrentFps();
        subtitleModel->setMaxLayer(1);
        auto add = [&](int layer, int start, int end) {
            int id = KdenliveTests::getNextId();
            REQUIRE(subtitleModel->addSubtitle(id, {layer, GenTime(start, fps)},
                                               SubtitleEvent(true, GenTime(end, fps), "Default", "", 0, 0, 0, "", QStringLiteral("Subtitle")), false, false));
            return id;
        };
        // Insert out of time order, including equal starts and overlapping events on different layers.
        const int later = add(0, 100, 150);
        const int first = add(0, 10, 20);
        const int overlapping = add(1, 10, 40);
        const int boundary = add(0, 30, 50);

        CHECK(subtitleModel->getItemsInRange(-1, 0, -1) == std::unordered_set<int>{later, first, overlapping, boundary});
        CHECK(subtitleModel->getItemsInRange(0, 0, -1) == std::unordered_set<int>{later, first, boundary});
        CHECK(subtitleModel->getItemsInRange(1, 0, -1) == std::unordered_set<int>{overlapping});
        CHECK(subtitleModel->getItemsInRange(-1, 20, 30) == std::unordered_set<int>{overlapping, boundary});
        CHECK(subtitleModel->getItemsInRange(-1, 20, 20) == std::unordered_set<int>{overlapping});
        CHECK(subtitleModel->getItemsInRange(-1, 10, 10) == std::unordered_set<int>{first, overlapping});
        CHECK(subtitleModel->getItemsInRange(-1, 40, 40) == std::unordered_set<int>{boundary});
        CHECK(subtitleModel->getItemsInRange(-1, 50, 99).empty());
        CHECK(subtitleModel->getItemsInRange(2, 0, -1).empty());

        REQUIRE(subtitleModel->moveSubtitle(overlapping, 1, GenTime(200, fps), false, false));
        CHECK(subtitleModel->getItemsInRange(-1, 20, 30) == std::unordered_set<int>{boundary});
        CHECK(subtitleModel->getItemsInRange(1, 200, -1) == std::unordered_set<int>{overlapping});
        subtitleModel->switchLocked();
        CHECK(subtitleModel->getItemsInRange(-1, 0, -1).empty());
        subtitleModel->switchLocked();
        subtitleModel->removeAllSubtitles();
        CHECK(subtitleModel->getItemsInRange(-1, 0, -1).empty());
    }

    SECTION("Groups containing a subtitle are restored from saved data")
    {
        const double fps = pCore->getCurrentFps();
        const QString binId = KdenliveTests::createProducer(pCore->getProjectProfile(), "red", binModel);
        int clip = -1;
        REQUIRE(timeline->requestClipInsertion(binId, timeline->getTrackIndexFromPosition(2), 0, clip, true, true, false));
        const int layer = GENERATE(0, 1);
        subtitleModel->setMaxLayer(1);
        const int subtitle = KdenliveTests::getNextId();
        REQUIRE(subtitleModel->addSubtitle(subtitle, {layer, GenTime(100, fps)},
                                           SubtitleEvent(true, GenTime(120, fps), "Default", "", 0, 0, 0, "", QStringLiteral("Grouped")), false, false));
        REQUIRE(timeline->requestClipsGroup({clip, subtitle}, true, GroupType::Normal) > 0);
        timeline->requestClearSelection();
        const std::unordered_set<int> expected = timeline->getGroupElements(clip);
        REQUIRE(expected == std::unordered_set<int>{clip, subtitle});
        const QString saved = timeline->groupsData();
        REQUIRE(timeline->requestClipUngroup(clip, true));
        REQUIRE(timeline->getGroupElements(clip).size() == 1);
        // Opening a project loads the groups from this data, once the subtitles are there
        timeline->loadGroups(saved);
        CHECK(timeline->getGroupElements(clip) == expected);
    }

    SECTION("Pasting a group where a subtitle already exists")
    {
        const double fps = pCore->getCurrentFps();
        const QString binId = KdenliveTests::createProducer(pCore->getProjectProfile(), "red", binModel);
        const int track = timeline->getTrackIndexFromPosition(2);
        const int otherTrack = timeline->getTrackIndexFromPosition(3);
        int clip = -1;
        REQUIRE(timeline->requestClipInsertion(binId, track, 0, clip, true, true, false));
        const int subtitle = KdenliveTests::getNextId();
        REQUIRE(subtitleModel->addSubtitle(subtitle, {0, GenTime(5, fps)},
                                           SubtitleEvent(true, GenTime(15, fps), "Default", "", 0, 0, 0, "", QStringLiteral("Grouped")), false, false));
        REQUIRE(timeline->requestClipsGroup({clip, subtitle}, true, GroupType::Normal) > 0);
        timeline->requestClearSelection();
        const std::unordered_set<int> group = timeline->getGroupElements(clip);
        REQUIRE(group.size() == 2);
        const QString copied = TimelineFunctions::copyClips(timeline, {clip, subtitle});

        // The subtitle cannot be added at the same position, so nothing is pasted and the existing group is not changed
        CHECK_FALSE(TimelineFunctions::pasteClips(timeline, copied, otherTrack, 0));
        CHECK(timeline->getClipsCount() == 1);
        CHECK(subtitleModel->rowCount() == 1);
        CHECK(timeline->getGroupElements(clip) == group);

        // At a free position the copy gets its own group
        REQUIRE(TimelineFunctions::pasteClips(timeline, copied, otherTrack, 100));
        CHECK(timeline->getClipsCount() == 2);
        CHECK(subtitleModel->rowCount() == 2);
        CHECK(timeline->getGroupElements(clip) == group);
        const int pastedClip = timeline->getClipByStartPosition(otherTrack, 100);
        REQUIRE(pastedClip > -1);
        CHECK(timeline->getGroupElements(pastedClip).size() == 2);
    }

    SECTION("Read start/end time of the subtitles")
    {
        // srt
        QString subtitleFile = sourcesPath + "/dataset/01.srt";
        subtitleModel->importSubtitle(subtitleFile);
        // Ensure the 3 dialogues are loaded
        REQUIRE(subtitleModel->rowCount() == 3);
        QList<std::pair<std::pair<int, GenTime>, SubtitleEvent>> allSubs = subtitleModel->getAllSubtitles();
        REQUIRE(allSubs.at(0).first.second.ms() - 5600 < 40);
        REQUIRE(allSubs.at(0).second.endTime().ms() - 10600 < 40);
        REQUIRE(allSubs.at(1).first.second.ms() - 20120 < 40);
        REQUIRE(allSubs.at(1).second.endTime().ms() - 25120 < 40);
        REQUIRE(allSubs.at(2).first.second.ms() - 25120 < 40);
        REQUIRE(allSubs.at(2).second.endTime().ms() - 35000 < 40);
        subtitleModel->removeAllSubtitles();
        REQUIRE(subtitleModel->rowCount() == 0);

        // sbv
        subtitleFile = sourcesPath + "/dataset/01.sbv";
        subtitleModel->importSubtitle(subtitleFile);
        // Ensure the 3 dialogues are loaded
        REQUIRE(subtitleModel->rowCount() == 3);
        allSubs = subtitleModel->getAllSubtitles();
        REQUIRE(allSubs.at(0).first.second.ms() - 150000 < 40);
        REQUIRE(allSubs.at(0).second.endTime().ms() - 286000 < 40);
        REQUIRE(allSubs.at(1).first.second.ms() - 342000 < 40);
        REQUIRE(allSubs.at(1).second.endTime().ms() - 353000 < 40);
        REQUIRE(allSubs.at(2).first.second.ms() - 411000 < 40);
        REQUIRE(allSubs.at(2).first.second.ms() - 415000 < 40);
        subtitleModel->removeAllSubtitles();
        REQUIRE(subtitleModel->rowCount() == 0);

        // vtt
        subtitleFile = sourcesPath + "/dataset/01.vtt";
        subtitleModel->importSubtitle(subtitleFile);
        // Ensure the 2 dialogues are loaded
        REQUIRE(subtitleModel->rowCount() == 2);
        allSubs = subtitleModel->getAllSubtitles();
        REQUIRE(allSubs.at(0).first.second.ms() - 600 < 40);
        REQUIRE(allSubs.at(0).second.endTime().ms() - 2000 < 40);
        REQUIRE(allSubs.at(1).first.second.ms() - 2400 < 40);
        REQUIRE(allSubs.at(1).second.endTime().ms() - 4400 < 40);
        subtitleModel->removeAllSubtitles();
        REQUIRE(subtitleModel->rowCount() == 0);

        // ASS
        subtitleFile = sourcesPath + "/dataset/subs-with-commas.ass";
        subtitleModel->importSubtitle(subtitleFile);
        // Ensure the 2 dialogues are loaded
        REQUIRE(subtitleModel->rowCount() == 2);
        allSubs = subtitleModel->getAllSubtitles();
        REQUIRE(allSubs.at(0).first.second.ms() - 580 < 40);
        REQUIRE(allSubs.at(0).second.endTime().ms() - 2980 < 40);
        REQUIRE(allSubs.at(1).first.second.ms() - 4330 < 40);
        REQUIRE(allSubs.at(1).second.endTime().ms() - 9100 < 40);
        subtitleModel->removeAllSubtitles();
        REQUIRE(subtitleModel->rowCount() == 0);
    }

    binModel->clean();
    pCore->projectManager()->closeCurrentDocument(false, false);
}
