/*
    SPDX-FileCopyrightText: 2026 Ankit Kumar <ankitgia336@gmail.com>
    SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/
#include "test_utils.hpp"

#include "capture/mediacapture.h"
#include "capture/recordstate.h"
#include "doc/kdenlivedoc.h"
#include "timeline2/view/timelinecontroller.h"

TEST_CASE("Record state transitions", "[RecordState]")
{
    RecordState state;
    REQUIRE(state.status() == RecordState::Ready);
    REQUIRE(state.track() == -1);

    SECTION("Recording needs monitoring")
    {
        REQUIRE_FALSE(state.startCountDown(3));
        REQUIRE_FALSE(state.startRecording(3));
        REQUIRE(state.status() == RecordState::Ready);
        REQUIRE(state.track() == -1);
    }

    REQUIRE(state.startMonitoring());
    REQUIRE_FALSE(state.startMonitoring());

    SECTION("Countdown, recording, pause, resume and stop keep the recorded track")
    {
        REQUIRE(state.startCountDown(3));
        REQUIRE(state.status() == RecordState::CountDown);
        REQUIRE(state.track() == 3);
        REQUIRE_FALSE(state.isCapturing());
        REQUIRE(state.startRecording(3));
        REQUIRE(state.isCapturing());
        REQUIRE_FALSE(state.startCountDown(5));
        REQUIRE_FALSE(state.startRecording(5));
        REQUIRE(state.pause());
        REQUIRE(state.status() == RecordState::Paused);
        REQUIRE(state.resume());
        REQUIRE(state.status() == RecordState::Recording);
        REQUIRE(state.track() == 3);
        REQUIRE(state.stop() == 3);
        REQUIRE(state.status() == RecordState::Monitoring);
        REQUIRE(state.track() == -1);
        REQUIRE(state.stop() == -1);
    }

    SECTION("A cancelled countdown can't start a recording later")
    {
        REQUIRE(state.startCountDown(3));
        REQUIRE(state.cancelCountDown());
        REQUIRE(state.status() == RecordState::Monitoring);
        REQUIRE(state.track() == -1);
        REQUIRE_FALSE(state.cancelCountDown());
        REQUIRE_FALSE(state.resume());
        REQUIRE(state.stop() == -1);
        // A new start works right away
        REQUIRE(state.startCountDown(4));
        REQUIRE(state.track() == 4);
    }

    SECTION("Stop while paused goes straight back to monitoring")
    {
        REQUIRE(state.startRecording(2));
        REQUIRE(state.pause());
        REQUIRE(state.stop() == 2);
        REQUIRE(state.status() == RecordState::Monitoring);
        REQUIRE_FALSE(state.resume());
        REQUIRE_FALSE(state.pause());
    }

    SECTION("Stopping monitoring always returns to Ready")
    {
        REQUIRE(state.startRecording(2));
        state.stopMonitoring();
        REQUIRE(state.status() == RecordState::Ready);
        REQUIRE(state.track() == -1);
        REQUIRE(state.startMonitoring());
        REQUIRE(state.startCountDown(1));
        state.stopMonitoring();
        REQUIRE(state.status() == RecordState::Ready);
        REQUIRE(state.startMonitoring());
    }
}

TEST_CASE("Record calls without monitoring leave the capture ready", "[RecordState]")
{
    std::shared_ptr<MediaCapture> capture = pCore->getAudioDevice();
    REQUIRE(capture->recordStatus() == RecordState::Ready);

    // Stop and cancel requests when nothing records
    capture->recordAudio(QUuid(), 1, false);
    REQUIRE(capture->recordStatus() == RecordState::Ready);
    REQUIRE(capture->recordState() == QMediaRecorder::StoppedState);

    // A start request is refused (monitoring is off) and starts neither a countdown nor a recording
    capture->recordAudio(QUuid::createUuid(), 1, true);
    REQUIRE(capture->startCapture(true) == -1);
    REQUIRE(capture->startCapture(false) == -1);
    REQUIRE(capture->recordStatus() == RecordState::Ready);
    REQUIRE_FALSE(pCore->isMediaCapturing());
    REQUIRE_FALSE(pCore->captureShowsCountDown());
}

TEST_CASE("Recording on an invalid track is refused", "[RecordState]")
{
    pCore->projectItemModel()->clean();
    auto document = std::make_unique<KdenliveDoc>(std::make_shared<DocUndoStack>(nullptr));
    pCore->projectManager()->testSetDocument(document.get());
    REQUIRE(KdenliveTests::updateTimeline(false, QString(), QString(), QDateTime::currentDateTime(), false));
    std::shared_ptr<TimelineItemModel> timeline = document->getTimeline(document->uuid());
    pCore->projectManager()->testSetActiveTimeline(timeline);
    TimelineController controller(nullptr);
    controller.setModel(timeline, false);

    const int invalidTrack = 12345;
    REQUIRE_FALSE(timeline->isTrack(invalidTrack));
    controller.switchRecording(invalidTrack, true);
    REQUIRE_FALSE(pCore->isMediaCapturing());
    REQUIRE_FALSE(pCore->captureShowsCountDown());

    controller.prepareClose();
    timeline.reset();
    pCore->projectManager()->closeCurrentDocument(false, false);
}
