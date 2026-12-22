/*
    SPDX-FileCopyrightText: 2017 Nicolas Carion
    SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#include "keyframemodellist.hpp"
#include "assets/model/assetcommand.hpp"
#include "assets/model/assetparametermodel.hpp"
#include "core.h"
#include "doc/docundostack.hpp"
#include "doc/kdenlivedoc.h"
#include "keyframemodel.hpp"
#include "klocalizedstring.h"
#include "macros.hpp"
#include <kdenlivesettings.h>

#include <QDebug>
#include <utility>
KeyframeModelList::KeyframeModelList(std::weak_ptr<AssetParameterModel> model, const QModelIndex &index, std::weak_ptr<DocUndoStack> undo_stack, int in,
                                     int out)
    : m_model(std::move(model))
    , m_undoStack(std::move(undo_stack))
    , m_lock(QReadWriteLock::Recursive)
{
    qDebug() << "Construct keyframemodellist. Checking model:" << m_model.expired();
    addParameter(index, in, out);
}

ObjectId KeyframeModelList::getOwnerId() const
{
    if (auto ptr = m_model.lock()) {
        return ptr->getOwnerId();
    }
    return ObjectId();
}

const QString KeyframeModelList::getAssetId()
{
    if (auto ptr = m_model.lock()) {
        return ptr->getAssetId();
    }
    return {};
}

QVector<int> KeyframeModelList::selectedKeyframes() const
{
    if (auto ptr = m_model.lock()) {
        return ptr->m_selectedKeyframes;
    }
    return {};
}

int KeyframeModelList::activeKeyframe() const
{
    if (auto ptr = m_model.lock()) {
        return ptr->m_activeKeyframe;
    }
    return -1;
}

void KeyframeModelList::setActiveKeyframe(int ix)
{
    m_parameters.begin()->second->setActiveKeyframe(ix);
}

void KeyframeModelList::removeFromSelected(int ix)
{
    m_parameters.begin()->second->setSelectedKeyframe(ix, true);
}

void KeyframeModelList::setSelectedKeyframes(const QVector<int> &list)
{
    m_parameters.begin()->second->setSelectedKeyframes(list);
}

void KeyframeModelList::appendSelectedKeyframe(int ix)
{
    m_parameters.begin()->second->setSelectedKeyframe(ix, true);
}

const QString KeyframeModelList::getAssetRow()
{
    if (auto ptr = m_model.lock()) {
        return ptr->getAssetMltId();
    }
    return QString();
}

void KeyframeModelList::addParameter(const QModelIndex &index, int in, int out)
{
    std::shared_ptr<KeyframeModel> parameter(new KeyframeModel(m_model, index, m_undoStack, in, out));
    connect(parameter.get(), &KeyframeModel::modelChanged, this, &KeyframeModelList::modelChanged);
    connect(parameter.get(), &KeyframeModel::refreshModel, this, &KeyframeModelList::modelChanged);
    connect(parameter.get(), &KeyframeModel::requestModelUpdate, this, &KeyframeModelList::slotUpdateModels);
    m_parameters.insert({index, std::move(parameter)});
}

void KeyframeModelList::slotUpdateModels(const QModelIndex &ix1, const QModelIndex &ix2, const QVector<int> &roles)
{
    // Propagate change to all keyframe models
    for (const auto &param : m_parameters) {
        Q_EMIT param.second->dataChanged(ix1, ix2, roles);
    }
    Q_EMIT modelDisplayChanged();
}

bool KeyframeModelList::applyOperation(const std::function<bool(std::shared_ptr<KeyframeModel>, bool, Fun &, Fun &)> &op, Fun &undo, Fun &redo)
{
    QWriteLocker locker(&m_lock);
    Q_ASSERT(m_parameters.size() > 0);

    bool res = true;
    for (const auto &param : m_parameters) {
        res = op(param.second, false, undo, redo);
        if (!res) {
            bool undone = undo();
            Q_ASSERT(undone);
            return res;
        }
    }
    return res;
}

bool KeyframeModelList::addKeyframe(GenTime pos, KeyframeType::KeyframeEnum type)
{
    QWriteLocker locker(&m_lock);
    Q_ASSERT(m_parameters.size() > 0);
    bool update = (m_parameters.begin()->second->hasKeyframe(pos) > 0);
    auto op = [pos, type](std::shared_ptr<KeyframeModel> param, bool, Fun &undo, Fun &redo) {
        QVariant value = param->getInterpolatedValue(pos);
        return param->addKeyframe(pos, type, value, true, undo, redo);
    };
    const QString opText = update ? i18n("Change keyframe type") : i18n("Add keyframe");
    Fun undo = []() { return true; };
    Fun redo = []() { return true; };
    bool res = applyOperation(op, undo, redo);
    if (res && KdenliveSettings::applyEffectParamsToGroup()) {
        ObjectId id = getOwnerId();
        double fps = pCore->getCurrentFps();
        GenTime offset = pos - GenTime(pCore->getItemIn(id), fps);
        QList<std::shared_ptr<KeyframeModelList>> groupedKfrModels = pCore->getGroupKeyframeModels(id, getAssetId());
        for (auto km : std::as_const(groupedKfrModels)) {
            GenTime posWithOffset = GenTime(pCore->getItemIn(km->getOwnerId()), fps) + offset;
            if (posWithOffset > GenTime(pCore->getItemDuration(km->getOwnerId()), fps)) {
                // Keyframe is outside object, don't process
                continue;
            }
            auto op2 = [posWithOffset, type](std::shared_ptr<KeyframeModel> param, bool, Fun &undo, Fun &redo) {
                QVariant value = param->getInterpolatedValue(posWithOffset);
                return param->addKeyframe(posWithOffset, type, value, true, undo, redo);
            };
            res = res && km->applyOperation(op2, undo, redo);
        }
    }
    if (res) {
        PUSH_UNDO(undo, redo, opText);
        return true;
    } else {
        return false;
    }
}

std::shared_ptr<KeyframeModel> KeyframeModelList::modelInTimeline() const
{
    if (m_inTimelineIndex.isValid()) {
        return m_parameters.at(m_inTimelineIndex);
    }
    return nullptr;
}

bool KeyframeModelList::isFirstParameter(std::shared_ptr<KeyframeModel> param) const
{
    if (m_parameters.size() == 0) {
        return false;
    }
    return m_parameters.begin()->second == param;
}

bool KeyframeModelList::addKeyframe(int frame, double val)
{
    QWriteLocker locker(&m_lock);
    GenTime pos(frame, pCore->getCurrentFps());
    Q_ASSERT(m_parameters.size() > 0);
    bool update = (m_parameters.begin()->second->hasKeyframe(pos) > 0);
    ParamType pType = ParamType::Double;
    if (m_inTimelineIndex.isValid()) {
        if (auto ptr = m_model.lock()) {
            pType = ptr->data(m_inTimelineIndex, AssetParameterModel::TypeRole).value<ParamType>();
        }
    }
    auto op = [this, pos, val, pType](std::shared_ptr<KeyframeModel> param, bool, Fun &undo, Fun &redo) {
        QVariant value;
        std::shared_ptr<KeyframeModel> timelineModel = modelInTimeline();
        if (timelineModel) {
            if (timelineModel == param) {
                if (pType == ParamType::AnimatedRect || pType == ParamType::AnimatedPoint) {
                    value = param->getInterpolatedValue(pos);
                    value = param->updateInterpolated(value, val);
                } else if (pType == ParamType::Roto_spline) {
                    value = param->getInterpolatedValue(pos);
                } else {
                    value = param->getNormalizedValue(val);
                }
            } else {
                value = param->getInterpolatedValue(pos);
            }
        } else if (isFirstParameter(param)) {
            value = param->getNormalizedValue(val);
        } else {
            value = param->getInterpolatedValue(pos);
        }
        return param->addKeyframe(pos, KeyframeType::KeyframeEnum(KdenliveSettings::defaultkeyframeinterp()), value, true, undo, redo);
    };
    const QString opText = update ? i18n("Change keyframe type") : i18n("Add keyframe");
    Fun undo = []() { return true; };
    Fun redo = []() { return true; };
    bool res = applyOperation(op, undo, redo);
    if (res && KdenliveSettings::applyEffectParamsToGroup()) {
        ObjectId id = getOwnerId();
        double fps = pCore->getCurrentFps();
        GenTime offset = pos - GenTime(pCore->getItemIn(id), fps);
        QList<std::shared_ptr<KeyframeModelList>> groupedKfrModels = pCore->getGroupKeyframeModels(id, getAssetId());
        for (auto km : std::as_const(groupedKfrModels)) {
            GenTime posWithOffset = GenTime(pCore->getItemIn(km->getOwnerId()), fps) + offset;
            auto op2 = [km, posWithOffset, val, pType](std::shared_ptr<KeyframeModel> param, bool, Fun &undo, Fun &redo) {
                QVariant value;
                std::shared_ptr<KeyframeModel> timelineModel = km->modelInTimeline();
                if (timelineModel) {
                    if (timelineModel == param) {
                        if (pType == ParamType::AnimatedRect || pType == ParamType::AnimatedPoint) {
                            value = param->getInterpolatedValue(posWithOffset);
                            value = param->updateInterpolated(value, val);
                        } else if (pType == ParamType::Roto_spline) {
                            value = param->getInterpolatedValue(posWithOffset);
                        } else {
                            value = param->getNormalizedValue(val);
                        }
                    } else {
                        value = param->getInterpolatedValue(posWithOffset);
                    }
                } else if (km->isFirstParameter(param)) {
                    value = param->getNormalizedValue(val);
                } else {
                    value = param->getInterpolatedValue(posWithOffset);
                }
                return param->addKeyframe(posWithOffset, KeyframeType::KeyframeEnum(KdenliveSettings::defaultkeyframeinterp()), value, true, undo, redo);
            };
            res = res && km->applyOperation(op2, undo, redo);
        }
    }
    if (res) {
        PUSH_UNDO(undo, redo, opText);
        return true;
    } else {
        return false;
    }
}

bool KeyframeModelList::removeKeyframe(int frame)
{
    return removeKeyframe(GenTime(frame, pCore->getCurrentFps()));
}

bool KeyframeModelList::removeKeyframe(GenTime pos)
{
    QWriteLocker locker(&m_lock);
    Q_ASSERT(m_parameters.size() > 0);
    auto op = [pos](std::shared_ptr<KeyframeModel> param, bool allowedToFail, Fun &undo, Fun &redo) {
        return param->removeKeyframe(pos, undo, redo, true, true, allowedToFail);
    };
    const QString opText = i18n("Delete keyframe");
    Fun undo = []() { return true; };
    Fun redo = []() { return true; };
    bool res = applyOperation(op, undo, redo);
    if (res && KdenliveSettings::applyEffectParamsToGroup()) {
        ObjectId id = getOwnerId();
        double fps = pCore->getCurrentFps();
        GenTime offset = pos - GenTime(pCore->getItemIn(id), fps);
        QList<std::shared_ptr<KeyframeModelList>> groupedKfrModels = pCore->getGroupKeyframeModels(id, getAssetId());
        for (auto km : std::as_const(groupedKfrModels)) {
            GenTime posWithOffset = GenTime(pCore->getItemIn(km->getOwnerId()), fps) + offset;
            if (posWithOffset > GenTime(pCore->getItemDuration(km->getOwnerId()), fps)) {
                // Keyframe is outside object, don't process
                continue;
            }
            auto op2 = [posWithOffset](std::shared_ptr<KeyframeModel> param, bool allowedToFail, Fun &undo, Fun &redo) {
                return param->removeKeyframe(posWithOffset, undo, redo, true, true, allowedToFail);
            };
            res = res && km->applyOperation(op2, undo, redo);
        }
    }
    if (res) {
        PUSH_UNDO(undo, redo, opText);
        return true;
    } else {
        return false;
    }
}

bool KeyframeModelList::removeKeyframeWithUndo(GenTime pos, Fun &undo, Fun &redo)
{
    bool result = true;
    for (const auto &param : m_parameters) {
        result = result && param.second->removeKeyframe(pos, undo, redo);
    }
    if (result && KdenliveSettings::applyEffectParamsToGroup()) {
        ObjectId id = getOwnerId();
        double fps = pCore->getCurrentFps();
        GenTime offset = pos - GenTime(pCore->getItemIn(id), fps);
        const QList<std::shared_ptr<KeyframeModelList>> groupedKfrModels = pCore->getGroupKeyframeModels(id, getAssetId());
        for (auto &km : groupedKfrModels) {
            GenTime posWithOffset = GenTime(pCore->getItemIn(km->getOwnerId()), fps) + offset;
            if (posWithOffset > GenTime(pCore->getItemDuration(km->getOwnerId()), fps)) {
                // Keyframe is outside object, don't process
                continue;
            }
            for (const auto &param : km->getAllParameters()) {
                result = result && param.second->removeKeyframe(posWithOffset, undo, redo);
            }
        }
    }
    return result;
}

bool KeyframeModelList::duplicateKeyframeWithUndo(GenTime srcPos, GenTime destPos, Fun &undo, Fun &redo)
{
    bool result = true;
    for (const auto &param : m_parameters) {
        result = result && param.second->duplicateKeyframe(srcPos, destPos, undo, redo);
    }
    return result;
}

bool KeyframeModelList::removeAllKeyframes()
{
    QWriteLocker locker(&m_lock);
    Q_ASSERT(m_parameters.size() > 0);
    auto op = [](std::shared_ptr<KeyframeModel> param, bool, Fun &undo, Fun &redo) { return param->removeAllKeyframes(undo, redo); };
    const QString opText = i18n("Delete all keyframes");
    Fun undo = []() { return true; };
    Fun redo = []() { return true; };
    bool result = applyOperation(op, undo, redo);
    if (result && KdenliveSettings::applyEffectParamsToGroup()) {
        ObjectId id = getOwnerId();
        const QList<std::shared_ptr<KeyframeModelList>> groupedKfrModels = pCore->getGroupKeyframeModels(id, getAssetId());
        for (auto &km : groupedKfrModels) {
            result = result && km->applyOperation(op, undo, redo);
        }
    }
    if (result) {
        PUSH_UNDO(undo, redo, opText);
        return true;
    } else {
        return false;
    }
}

bool KeyframeModelList::removeNextKeyframes(GenTime pos)
{
    QWriteLocker locker(&m_lock);
    Q_ASSERT(m_parameters.size() > 0);
    auto op = [pos](std::shared_ptr<KeyframeModel> param, bool, Fun &undo, Fun &redo) { return param->removeNextKeyframes(pos, undo, redo); };
    const QString opText = i18n("Delete keyframes");
    Fun undo = []() { return true; };
    Fun redo = []() { return true; };
    bool res = applyOperation(op, undo, redo);
    if (res && KdenliveSettings::applyEffectParamsToGroup()) {
        ObjectId id = getOwnerId();
        double fps = pCore->getCurrentFps();
        GenTime offset = pos - GenTime(pCore->getItemIn(id), fps);
        const QList<std::shared_ptr<KeyframeModelList>> groupedKfrModels = pCore->getGroupKeyframeModels(id, getAssetId());
        for (auto &km : groupedKfrModels) {
            GenTime posWithOffset = GenTime(pCore->getItemIn(km->getOwnerId()), fps) + offset;
            auto op2 = [posWithOffset](std::shared_ptr<KeyframeModel> param, bool, Fun &undo, Fun &redo) {
                return param->removeNextKeyframes(posWithOffset, undo, redo);
            };
            res = res && km->applyOperation(op2, undo, redo);
        }
    }
    if (res) {
        PUSH_UNDO(undo, redo, opText);
        return true;
    } else {
        return false;
    }
}

bool KeyframeModelList::moveKeyframeByIndex(int index, int newPos, Fun &undo, Fun &redo, bool logUndo, bool updateView)
{
    QWriteLocker locker(&m_lock);
    Q_ASSERT(m_parameters.size() > 0);
    auto op = [index, newPos, logUndo, updateView](std::shared_ptr<KeyframeModel> param, bool allowedToFail, Fun &undo, Fun &redo) {
        return param->moveKeyframeByIndex(index, newPos, undo, redo, logUndo, updateView);
    };
    const QString opText = logUndo ? i18nc("@action", "Move keyframe") : QString();
    bool res = applyOperation(op, undo, redo);
    if (!logUndo) {
        return res;
    }
    if (res) {
        PUSH_UNDO(undo, redo, opText);
        return true;
    } else {
        return false;
    }
}

bool KeyframeModelList::moveKeyframe(int oldPos, int newPos, QVariant newVal, bool logUndo)
{
    QWriteLocker locker(&m_lock);
    Q_ASSERT(m_parameters.size() > 0);
    auto op = [oldPos, newPos, newVal, logUndo, this](std::shared_ptr<KeyframeModel> param, bool allowedToFail, Fun &undo, Fun &redo) {
        if (param == modelInTimeline()) {
            const GenTime oldTime(oldPos, pCore->getCurrentFps());
            return param->moveKeyframe(oldTime, GenTime(newPos, pCore->getCurrentFps()), param->valueFromTimeline(oldTime, newVal), logUndo, undo, redo, true,
                                       allowedToFail);
        } else {
            return param->moveKeyframe(GenTime(oldPos, pCore->getCurrentFps()), GenTime(newPos, pCore->getCurrentFps()), QVariant(), logUndo, undo, redo, true,
                                       allowedToFail);
        }
    };
    const QString opText = logUndo ? i18nc("@action", "Move keyframe") : QString();
    Fun undo = []() { return true; };
    Fun redo = []() { return true; };
    bool res = applyOperation(op, undo, redo);
    if (!logUndo) {
        return res;
    }
    if (res) {
        PUSH_UNDO(undo, redo, opText);
        return true;
    } else {
        return false;
    }
}

bool KeyframeModelList::offsetKeyframes(int oldPos, int pos, bool logUndo)
{
    if (oldPos == pos || m_parameters.empty()) return true;
    GenTime oldFrame(oldPos, pCore->getCurrentFps());
    GenTime diff(pos - oldPos, pCore->getCurrentFps());
    QWriteLocker locker(&m_lock);
    bool nextOk = false;
    auto kf = m_parameters.begin()->second->getNextKeyframe(GenTime(-1), &nextOk);
    QList<GenTime> times;
    GenTime current;
    while (nextOk) {
        current = kf.first;
        kf = m_parameters.begin()->second->getNextKeyframe(current, &nextOk);
        if (current < oldFrame) {
            // Only touch keyframes after oldPos
            continue;
        }
        times << current;
    }
    Fun undo = []() { return true; };
    Fun redo = []() { return true; };
    if (diff > GenTime()) {
        // Move to the right, start with last one to avoid collisions
        std::sort(times.rbegin(), times.rend());
    }
    bool res = true;
    for (const auto &t : std::as_const(times)) {
        auto op = [t, diff, logUndo](std::shared_ptr<KeyframeModel> param, bool allowedToFail, Fun &undo, Fun &redo) {
            return param->moveKeyframe(t, t + diff, QVariant(), logUndo, undo, redo, true, allowedToFail);
        };
        res = res && applyOperation(op, undo, redo);
    }
    if (!logUndo) {
        return res;
    }
    if (res) {
        PUSH_UNDO(undo, redo, i18nc("@action", "Move keyframes"));
        return true;
    } else {
        return false;
    }
}

bool KeyframeModelList::moveKeyframe(GenTime oldPos, GenTime pos, bool logUndo, bool updateView)
{
    QWriteLocker locker(&m_lock);
    Q_ASSERT(m_parameters.size() > 0);
    auto op = [oldPos, pos, updateView, logUndo](std::shared_ptr<KeyframeModel> param, bool allowedToFail, Fun &undo, Fun &redo) {
        return param->moveKeyframe(oldPos, pos, QVariant(), logUndo, undo, redo, updateView, allowedToFail);
    };
    const QString opText = logUndo ? i18nc("@action", "Move keyframe") : QString();
    Fun undo = []() { return true; };
    Fun redo = []() { return true; };
    bool res = applyOperation(op, undo, redo);
    if (res && KdenliveSettings::applyEffectParamsToGroup()) {
        ObjectId id = getOwnerId();
        double fps = pCore->getCurrentFps();
        GenTime offset = pos - GenTime(pCore->getItemIn(id), fps);
        GenTime oldOffset = oldPos - GenTime(pCore->getItemIn(id), fps);
        const QList<std::shared_ptr<KeyframeModelList>> groupedKfrModels = pCore->getGroupKeyframeModels(id, getAssetId());
        for (auto &km : groupedKfrModels) {
            GenTime oldPosWithOffset = GenTime(pCore->getItemIn(km->getOwnerId()), fps) + oldOffset;
            GenTime posWithOffset = GenTime(pCore->getItemIn(km->getOwnerId()), fps) + offset;
            GenTime maxPos(pCore->getItemDuration(km->getOwnerId()), fps);
            if (oldPosWithOffset > maxPos || posWithOffset > maxPos) {
                // Keyframe is outside object, don't process
                continue;
            }
            auto op2 = [oldPosWithOffset, posWithOffset, updateView, logUndo](std::shared_ptr<KeyframeModel> param, bool allowedToFail, Fun &undo, Fun &redo) {
                return param->moveKeyframe(oldPosWithOffset, posWithOffset, QVariant(), logUndo, undo, redo, updateView, allowedToFail);
            };
            res = res && km->applyOperation(op2, undo, redo);
        }
    }
    if (!logUndo) {
        return res;
    }
    if (res) {
        PUSH_UNDO(undo, redo, opText);
        return true;
    } else {
        return false;
    }
}

bool KeyframeModelList::moveKeyframeWithUndo(GenTime oldPos, GenTime pos, Fun &undo, Fun &redo)
{
    bool result = true;
    for (const auto &param : m_parameters) {
        result = result && param.second->moveKeyframe(oldPos, pos, QVariant(), true, undo, redo);
    }
    if (result && KdenliveSettings::applyEffectParamsToGroup()) {
        ObjectId id = getOwnerId();
        double fps = pCore->getCurrentFps();
        GenTime offset = pos - GenTime(pCore->getItemIn(id), fps);
        GenTime oldOffset = oldPos - GenTime(pCore->getItemIn(id), fps);
        const QList<std::shared_ptr<KeyframeModelList>> groupedKfrModels = pCore->getGroupKeyframeModels(id, getAssetId());
        for (auto &km : groupedKfrModels) {
            GenTime oldPosWithOffset = GenTime(pCore->getItemIn(km->getOwnerId()), fps) + oldOffset;
            GenTime posWithOffset = GenTime(pCore->getItemIn(km->getOwnerId()), fps) + offset;
            GenTime maxPos(pCore->getItemDuration(km->getOwnerId()), fps);
            if (oldPosWithOffset > maxPos || posWithOffset > maxPos) {
                // Keyframe is outside object, don't process
                continue;
            }
            for (const auto &param : km->getAllParameters()) {
                result = result && param.second->moveKeyframe(oldPosWithOffset, posWithOffset, QVariant(), true, undo, redo);
            }
        }
    }
    return result;
}

bool KeyframeModelList::updateKeyframe(GenTime oldPos, GenTime pos, const QVariant &normalizedVal, bool logUndo)
{
    QWriteLocker locker(&m_lock);
    Q_ASSERT(m_parameters.size() > 0);
    bool isRectParam = false;
    if (m_inTimelineIndex.isValid()) {
        if (auto ptr = m_model.lock()) {
            auto tp = ptr->data(m_inTimelineIndex, AssetParameterModel::TypeRole).value<ParamType>();
            if (tp == ParamType::AnimatedRect) {
                isRectParam = true;
            }
        }
    }
    auto op = [this, oldPos, pos, normalizedVal, isRectParam, logUndo](std::shared_ptr<KeyframeModel> param, bool allowedToFail, Fun &undo, Fun &redo) {
        QVariant value;
        std::shared_ptr<KeyframeModel> timelineModel = modelInTimeline();
        if (timelineModel) {
            if (timelineModel == param) {
                if (isRectParam) {
                    if (normalizedVal.isValid()) {
                        double newValue = normalizedVal.toDouble();
                        value = param->getInterpolatedValue(oldPos);
                        value = param->updateInterpolated(value, newValue);
                    }
                } else {
                    value = normalizedVal;
                }
            }
        } else if (isFirstParameter(param)) {
            value = normalizedVal;
        }
        return param->moveKeyframe(oldPos, pos, value, logUndo, undo, redo, true, allowedToFail);
    };
    const QString opText = logUndo ? i18nc("@action", "Move keyframe") : QString();
    Fun undo = []() { return true; };
    Fun redo = []() { return true; };
    bool res = applyOperation(op, undo, redo);
    if (res && KdenliveSettings::applyEffectParamsToGroup()) {
        ObjectId id = getOwnerId();
        double fps = pCore->getCurrentFps();
        GenTime offset = pos - GenTime(pCore->getItemIn(id), fps);
        GenTime oldOffset = oldPos - GenTime(pCore->getItemIn(id), fps);
        const QList<std::shared_ptr<KeyframeModelList>> groupedKfrModels = pCore->getGroupKeyframeModels(id, getAssetId());
        for (auto &km : groupedKfrModels) {
            GenTime oldPosWithOffset = GenTime(pCore->getItemIn(km->getOwnerId()), fps) + oldOffset;
            GenTime posWithOffset = GenTime(pCore->getItemIn(km->getOwnerId()), fps) + offset;
            GenTime maxPos(pCore->getItemDuration(km->getOwnerId()), fps);
            if (oldPosWithOffset > maxPos || posWithOffset > maxPos) {
                // Keyframe is outside object, don't process
                continue;
            }
            auto op2 = [km, oldPosWithOffset, posWithOffset, normalizedVal, isRectParam, logUndo](std::shared_ptr<KeyframeModel> param, bool allowedToFail,
                                                                                                  Fun &undo, Fun &redo) {
                QVariant value;
                std::shared_ptr<KeyframeModel> timelineModel = km->modelInTimeline();
                if (timelineModel) {
                    if (timelineModel == param) {
                        if (isRectParam) {
                            if (normalizedVal.isValid()) {
                                double newValue = normalizedVal.toDouble();
                                value = param->getInterpolatedValue(oldPosWithOffset);
                                value = param->updateInterpolated(value, newValue);
                            }
                        } else {
                            value = normalizedVal;
                        }
                    }
                } else if (km->isFirstParameter(param)) {
                    value = normalizedVal;
                }
                return param->moveKeyframe(oldPosWithOffset, posWithOffset, value, logUndo, undo, redo, true, allowedToFail);
            };
            res = res && km->applyOperation(op2, undo, redo);
        }
    }
    if (res) {
        PUSH_UNDO(undo, redo, opText);
        return true;
    } else {
        return false;
    }
}

bool KeyframeModelList::updateKeyframe(GenTime pos, const QVariant &value, int ix, const QPersistentModelIndex &index, QUndoCommand *parentCommand)
{
    if (singleKeyframe()) {
        bool ok = false;
        Keyframe kf = m_parameters.begin()->second->getNextKeyframe(GenTime(-1), &ok);
        pos = kf.first;
    }
    if (auto ptr = m_model.lock()) {
        const QVariant previousValue = getKeyModel(index)->getInterpolatedValue(pos);
        qDebug() << "::::: UPDATE KLMMODELLIST KEYFRAME AT: " << pos.frames(25);
        auto *command = new AssetKeyframeCommand(ptr, index, value, pos, parentCommand);
        pCore->groupAssetKeyframeCommand(ptr->getOwnerId(), ptr->getAssetId(), index, pos, previousValue, value, ix, command);
        if (parentCommand == nullptr) {
            pCore->pushUndo(command);
        } // clang-tidy: else "command" is leaked? no because is was pushed to parentCommand
    }
    return true; // NOLINT(clang-analyzer-cplusplus.NewDeleteLeaks)
}

bool KeyframeModelList::updateMultiKeyframe(GenTime pos, const QStringList &sourceValues, const QStringList &values, const QList<QModelIndex> &indexes,
                                            QUndoCommand *parentCommand)
{
    if (singleKeyframe()) {
        bool ok = false;
        Keyframe kf = m_parameters.begin()->second->getNextKeyframe(GenTime(-1), &ok);
        pos = kf.first;
    }
    if (auto ptr = m_model.lock()) {
        auto *command = new AssetMultiKeyframeCommand(ptr, indexes, sourceValues, values, pos, parentCommand);
        pCore->groupAssetMultiKeyframeCommand(ptr->getOwnerId(), ptr->getAssetId(), indexes, pos, sourceValues, values, command);
        if (parentCommand == nullptr) {
            pCore->pushUndo(command);
        } // clang-tidy: else "command" is leaked? no because is was pushed to parentCommand
    }
    return true; // NOLINT(clang-analyzer-cplusplus.NewDeleteLeaks)
}

bool KeyframeModelList::updateKeyframeType(GenTime pos, int type, const QPersistentModelIndex &index, Fun &undo, Fun &redo)
{
    QWriteLocker locker(&m_lock);
    Q_ASSERT(m_parameters.count(index) > 0);
    if (singleKeyframe()) {
        bool ok = false;
        Keyframe kf = m_parameters.begin()->second->getNextKeyframe(GenTime(-1), &ok);
        pos = kf.first;
    }
    // Update kf type in all parameters
    bool res = true;
    for (const auto &param : m_parameters) {
        res = res && param.second->updateKeyframeType(pos, type, undo, redo);
    }
    return res;
}

KeyframeType::KeyframeEnum KeyframeModelList::keyframeType(GenTime pos) const
{
    QWriteLocker locker(&m_lock);
    if (singleKeyframe()) {
        bool ok = false;
        Keyframe kf = m_parameters.begin()->second->getNextKeyframe(GenTime(-1), &ok);
        return kf.second;
    }
    bool ok = false;
    Keyframe kf = m_parameters.begin()->second->getKeyframe(pos, &ok);
    return kf.second;
}

Keyframe KeyframeModelList::getKeyframe(const GenTime &pos, bool *ok) const
{
    READ_LOCK();
    Q_ASSERT(m_parameters.size() > 0);
    return m_parameters.begin()->second->getKeyframe(pos, ok);
}

bool KeyframeModelList::singleKeyframe() const
{
    READ_LOCK();
    Q_ASSERT(m_parameters.size() > 0);
    return m_parameters.begin()->second->singleKeyframe();
}

bool KeyframeModelList::isEmpty() const
{
    READ_LOCK();
    return (m_parameters.size() == 0 || m_parameters.begin()->second->rowCount() == 0);
}

int KeyframeModelList::count() const
{
    READ_LOCK();
    if (m_parameters.size() > 0) return m_parameters.begin()->second->rowCount();
    return 0;
}

Keyframe KeyframeModelList::getNextKeyframe(const GenTime &pos, bool *ok) const
{
    READ_LOCK();
    Q_ASSERT(m_parameters.size() > 0);
    return m_parameters.begin()->second->getNextKeyframe(pos, ok);
}

Keyframe KeyframeModelList::getPrevKeyframe(const GenTime &pos, bool *ok) const
{
    READ_LOCK();
    Q_ASSERT(m_parameters.size() > 0);
    return m_parameters.begin()->second->getPrevKeyframe(pos, ok);
}

Keyframe KeyframeModelList::getClosestKeyframe(const GenTime &pos, bool *ok) const
{
    READ_LOCK();
    Q_ASSERT(m_parameters.size() > 0);
    return m_parameters.begin()->second->getClosestKeyframe(pos, ok);
}

bool KeyframeModelList::hasKeyframe(int frame) const
{
    READ_LOCK();
    Q_ASSERT(m_parameters.size() > 0);
    return m_parameters.begin()->second->hasKeyframe(frame);
}

KeyframeType::KeyframeEnum KeyframeModelList::getKeyframeTypeForPos(const GenTime pos)
{
    READ_LOCK();
    Q_ASSERT(m_parameters.size() > 0);
    return m_parameters.begin()->second->getKeyframeTypeForPos(pos);
}

bool KeyframeModelList::hasKeyframes(const QPersistentModelIndex index) const
{
    READ_LOCK();
    Q_ASSERT(m_parameters.count(index) > 0);
    return m_parameters.at(index)->keyframesCount() > 0;
}

void KeyframeModelList::refresh()
{
    QWriteLocker locker(&m_lock);
    for (const auto &param : m_parameters) {
        param.second->refresh();
    }
}

void KeyframeModelList::setParametersFromTask(const paramVector &params)
{
    paramVector previousParams;
    // Collect all parameters previous values for undo
    if (auto ptr = m_model.lock()) {
        READ_LOCK();
        for (const auto &param : m_parameters) {
            const QString paramName = ptr->data(param.first, AssetParameterModel::NameRole).toString();
            QPair<QString, QVariant> val(paramName, ptr->getParamFromName(paramName));
            previousParams.append(val);
        }
    }
    Fun redo = [this, params]() {
        if (auto ptr = m_model.lock()) {
            ptr->setParameters(params);
        }
        refresh();
        return true;
    };
    Fun undo = [this, previousParams]() {
        if (auto ptr = m_model.lock()) {
            ptr->setParameters(previousParams);
        }
        refresh();
        return true;
    };
    redo();
    pCore->pushUndo(undo, redo, i18n("Update effect"));
}

void KeyframeModelList::reset()
{
    QWriteLocker locker(&m_lock);
    for (const auto &param : m_parameters) {
        param.second->reset();
    }
}

QVariant KeyframeModelList::getInterpolatedValue(int pos, const QPersistentModelIndex &index) const
{
    READ_LOCK();
    Q_ASSERT(m_parameters.count(index) > 0);
    return m_parameters.at(index)->getInterpolatedValue(pos);
}

QVariant KeyframeModelList::getInterpolatedValue(const GenTime &pos, const QPersistentModelIndex &index) const
{
    READ_LOCK();
    Q_ASSERT(m_parameters.count(index) > 0);
    return m_parameters.at(index)->getInterpolatedValue(pos);
}

KeyframeModel *KeyframeModelList::getKeyModel()
{
    if (m_inTimelineIndex.isValid()) {
        return m_parameters.at(m_inTimelineIndex).get();
    }
    if (auto ptr = m_model.lock()) {
        for (const auto &param : m_parameters) {
            auto tp = ptr->data(param.first, AssetParameterModel::TypeRole).value<ParamType>();
            if (tp == ParamType::AnimatedRect) {
                // Check if we have an opacity
                if (ptr->data(param.first, AssetParameterModel::OpacityRole).toBool() == false) {
                    // Rect with no opacity, don't show timeline keyframes
                    continue;
                }
            } else if (tp == ParamType::AnimatedPoint || tp == ParamType::AnimatedFakePoint) {
                // A point has no single value that could be displayed or edited in the timeline
                continue;
            }
            if (ptr->data(param.first, AssetParameterModel::ShowInTimelineRole) == true) {
                m_inTimelineIndex = param.first;
                return param.second.get();
            }
        }
    }
    return nullptr;
}

KeyframeModel *KeyframeModelList::getKeyModel(const QPersistentModelIndex &index)
{
    if (m_parameters.size() > 0) {
        if (m_parameters.find(index) != m_parameters.end()) {
            return m_parameters.at(index).get();
        }
        if (auto ptr = m_model.lock()) {
            auto ix = ptr->index(index.row(), 0);
            if (m_parameters.find(ix) != m_parameters.end()) {
                return m_parameters.at(ix).get();
            }
        }
    }
    return nullptr;
}

void KeyframeModelList::moveKeyframes(int oldIn, int in, Fun &undo, Fun &redo)
{
    // Get list of keyframes positions
    QList<GenTime> positions = m_parameters.begin()->second->getKeyframePos();
    GenTime offset(in - oldIn, pCore->getCurrentFps());
    if (in > oldIn) {
        // Moving to the right, process in reverse order to prevent collisions
        std::sort(positions.begin(), positions.end(), std::greater<>());
    } else {
        std::sort(positions.begin(), positions.end());
    }
    for (const auto &param : m_parameters) {
        for (auto frame : std::as_const(positions)) {
            param.second->moveKeyframe(frame, frame + offset, QVariant(), true, undo, redo);
        }
    }
}

void KeyframeModelList::resizeKeyframes(int oldIn, int oldOut, int in, int out, int offset, bool adjustFromEnd, Fun &undo, Fun &redo)
{
    bool ok = false, ok2 = false;
    QList<GenTime> positions;
    if (!adjustFromEnd) {
        if (offset != 0) {
            // this is an endless resize clip
            GenTime old_in(oldIn, pCore->getCurrentFps());
            GenTime new_in(in + offset, pCore->getCurrentFps());
            getKeyframe(new_in, &ok2);
            positions = m_parameters.begin()->second->getKeyframePos();
            std::sort(positions.begin(), positions.end());
            for (const auto &param : m_parameters) {
                if (offset > 0) {
                    QVariant value = param.second->getInterpolatedValue(new_in);
                    param.second->updateKeyframe(old_in, value, true, undo, redo);
                }
                for (auto frame : std::as_const(positions)) {
                    if (new_in > GenTime()) {
                        if (frame > new_in) {
                            param.second->moveKeyframe(frame, frame - new_in, QVariant(), true, undo, redo);
                            continue;
                        }
                    } else if (frame > GenTime()) {
                        param.second->moveKeyframe(frame, frame - new_in, QVariant(), true, undo, redo);
                        continue;
                    }
                    if (frame != GenTime()) {
                        param.second->removeKeyframe(frame, undo, redo);
                    }
                }
            }
        } else if (oldIn != in) {
            GenTime old_in(oldIn, pCore->getCurrentFps());
            GenTime new_in(in, pCore->getCurrentFps());
            Keyframe kf = getKeyframe(old_in, &ok);
            KeyframeType::KeyframeEnum type = kf.second;
            getKeyframe(new_in, &ok2);
            if (!ok2) {
                // Add new in point
                for (const auto &param : m_parameters) {
                    QVariant value = param.second->getInterpolatedValue(new_in);
                    param.second->addKeyframe(new_in, type, value, true, undo, redo);
                }
            }
            if (ok) {
                // Remove previous in point
                for (const auto &param : m_parameters) {
                    param.second->removeKeyframe(old_in, undo, redo);
                }
            }
            // Remove all keyframes before in
            bool nextOk = false;
            kf = m_parameters.begin()->second->getNextKeyframe(GenTime(-1), &nextOk);
            GenTime pos;
            while (nextOk) {
                pos = kf.first;
                if (pos < new_in) {
                    for (const auto &param : m_parameters) {
                        param.second->removeKeyframe(pos, undo, redo);
                    }
                    kf = m_parameters.begin()->second->getNextKeyframe(pos, &nextOk);
                } else {
                    break;
                }
            }
        }
    } else {
        // Adjusting clip end
        GenTime old_out(oldOut, pCore->getCurrentFps());
        GenTime new_out(out, pCore->getCurrentFps());
        Keyframe kf = getKeyframe(old_out, &ok);
        KeyframeType::KeyframeEnum type = kf.second;
        getKeyframe(new_out, &ok2);
        // Check keyframes after last position
        bool ok3;
        Keyframe toDel = getNextKeyframe(new_out, &ok3);
        if (ok && !ok2) {
            // Check if we have only 2 keyframes (in/out), in which case we move the out keyframe to new position
            bool ok4;
            kf = getPrevKeyframe(old_out, &ok4);
            if (ok4) {
                GenTime current_in(oldIn, pCore->getCurrentFps());
                qDebug() << " = = = = = = = \n\nGOT 2 KF SITUATION: " << current_in.frames(25) << " = " << kf.first.frames(25);
                if (kf.first == current_in) {
                    // We have a 2 keyframes situation, move last one to new out
                    for (const auto &param : m_parameters) {
                        param.second->moveKeyframe(old_out, new_out, QVariant(), true, undo, redo);
                    }
                    return;
                }
            }
            positions << old_out;
        }
        if (toDel.first == GenTime()) {
            // No keyframes
            return;
        }
        while (ok3) {
            if (!positions.contains(toDel.first)) {
                positions << toDel.first;
            }
            toDel = getNextKeyframe(toDel.first, &ok3);
        }
        if ((ok || positions.size() > 0) && !ok2 && !singleKeyframe()) {
            for (const auto &param : m_parameters) {
                QVariant value = param.second->getInterpolatedValue(new_out);
                param.second->addKeyframe(new_out, type, value, true, undo, redo);
                for (auto frame : std::as_const(positions)) {
                    param.second->removeKeyframe(frame, undo, redo);
                }
            }
        }
    }
}

void KeyframeModelList::checkConsistency()
{
    if (m_parameters.size() < 2) {
        return;
    }
    // Check keyframes in all parameters
    QList<GenTime> fullList;
    for (const auto &param : m_parameters) {
        QList<GenTime> list = param.second->getKeyframePos();
        for (auto &time : list) {
            if (!fullList.contains(time)) {
                fullList << time;
            }
        }
    }
    Fun local_update = []() { return true; };
    auto type = KeyframeType::KeyframeEnum(KdenliveSettings::defaultkeyframeinterp());
    for (const auto &param : m_parameters) {
        QList<GenTime> list = param.second->getKeyframePos();
        for (auto &time : fullList) {
            if (!list.contains(time)) {
                qDebug() << " = = = \n\n = = = = \n\nWARNING; MISSING KF DETECTED AT: " << time.seconds() << "\n\n= = = \n\n= = =";
                pCore->displayMessage(i18n("Missing keyframe detected at %1, automatically re-added", time.seconds()), ErrorMessage);
                QVariant missingVal = param.second->getInterpolatedValue(time);
                local_update = param.second->addKeyframe_lambda(time, type, missingVal, false);
                local_update();
            }
        }
    }
}

GenTime KeyframeModelList::getPosAtIndex(int ix)
{
    return m_parameters.begin()->second->getPosAtIndex(ix);
}

int KeyframeModelList::getIndexForPos(GenTime pos)
{
    return m_parameters.begin()->second->getIndexForPos(pos);
}

QModelIndex KeyframeModelList::getIndexAtRow(int row)
{
    for (auto &w : m_parameters) {
        if (w.first.row() == row) {
            return w.first;
        }
    }
    return QModelIndex();
}

std::vector<QPersistentModelIndex> KeyframeModelList::getIndexes()
{
    std::vector<QPersistentModelIndex> keys;
    keys.reserve(m_parameters.size());

    for (const auto &kv : m_parameters) {
        keys.push_back(kv.first);
    }
    return keys;
}

void KeyframeModelList::setScaledInfo(int sourcePos)
{
    if (m_parameters.empty()) {
        return;
    }
    m_scaledKFInfo.clear();
    // m_scaledRange.second = sourcePos;
    m_scaledRange = {-1, -1};
    m_scaledLimits = {0, 0};
    if (auto ptr = m_model.lock()) {
        auto owner = ptr->getOwnerId();
        m_scaledLimits.second = pCore->getItemDuration(owner);
    }
    QVector<int> selection = selectedKeyframes();
    std::sort(selection.begin(), selection.end());
    auto km = m_parameters.begin()->second;
    bool ok;
    auto prevKf = km->getPrevKeyframe(km->getPosAtIndex(selection.first()), &ok);
    if (ok) {
        int previousFrame = prevKf.first.frames(pCore->getCurrentFps()) + 1;
        if (previousFrame > m_scaledLimits.first) {
            m_scaledLimits.first = previousFrame;
        }
    }
    auto nextKf = km->getNextKeyframe(km->getPosAtIndex(selection.last()), &ok);
    if (ok) {
        int nextFrame = nextKf.first.frames(pCore->getCurrentFps()) - 1;
        if (nextFrame < m_scaledLimits.second) {
            m_scaledLimits.second = nextFrame;
        }
    }

    // A map of initial {index, frame position}
    QList<std::pair<int, int>> kfMap;
    for (auto &k : selection) {
        int frame = km->getPosAtIndex(k).frames(pCore->getCurrentFps());
        if (frame < m_scaledRange.first || m_scaledRange.first < 0) {
            m_scaledRange.first = frame;
        }
        m_scaledRange.second = qMax(frame, m_scaledRange.second);
        std::pair<int, int> kfValue(k, frame);
        kfMap << kfValue;
    }
    m_scaledKFInfo.insert(QModelIndex(), kfMap);
    m_resizeFromStart = m_scaledRange.first == sourcePos;
    m_lastResizePercentage = 1.;
}

void KeyframeModelList::moveScaledKeyframe(int updatedPos, bool logUndo, bool updateView)
{
    Fun undo = []() { return true; };
    Fun redo = []() { return true; };
    bool success = true;
    double percentage;
    int kfrCount = 1;
    qDebug() << "1111111111111111111\n\n::: SCALED MOVING TO: " << updatedPos << ", LOGUNDO: " << logUndo << "\n\n1111111111111111111111";
    for (auto i = m_scaledKFInfo.cbegin(), end = m_scaledKFInfo.cend(); i != end; ++i) {
        int cnt = i.value().size();
        kfrCount = qMax(cnt, kfrCount);
    }
    if (m_resizeFromStart) {
        updatedPos = qMin(m_scaledLimits.second - kfrCount, updatedPos);
        percentage = double(m_scaledRange.second - updatedPos) / (m_scaledRange.second - m_scaledRange.first);
    } else {
        updatedPos = qMax(m_scaledLimits.first + kfrCount, updatedPos);
        percentage = double(updatedPos - m_scaledRange.first) / (m_scaledRange.second - m_scaledRange.first);
    }
    if (percentage < 0.01 || percentage == m_lastResizePercentage) {
        return;
    }
    GenTime firstKeyframe;
    // Check first / last keyframes for scaling
    for (auto i = m_scaledKFInfo.cbegin(), end = m_scaledKFInfo.cend(); i != end; ++i) {
        QList<std::pair<int, int>> indexes = i.value();
        if (!m_resizeFromStart) {
            if (percentage > m_lastResizePercentage) {
                // When expanding, process outer keyframes first to avoid collisions
                std::sort(indexes.begin(), indexes.end(), [](const std::pair<int, int> &a, const std::pair<int, int> &b) { return a.first > b.first; });
                indexes.removeLast();
            } else {
                indexes.removeFirst();
            }
        } else {
            if (percentage < m_lastResizePercentage) {
                // When compressing form  start, process outer keyframes first to avoid collisions
                std::sort(indexes.begin(), indexes.end(), [](const std::pair<int, int> &a, const std::pair<int, int> &b) { return a.first > b.first; });
                indexes.removeFirst();
            } else {
                indexes.removeLast();
            }
        }
        for (auto &j : std::as_const(indexes)) {
            int updatedFrame = m_resizeFromStart ? m_scaledRange.second - (m_scaledRange.second - j.second) * percentage
                                                 : m_scaledRange.first + (j.second - m_scaledRange.first) * percentage;
            // qBound returns random numbers
            // updatedFrame = qBound(m_scaledLimits.first, updatedFrame, m_scaledLimits.second);
            if (updatedFrame == j.first) {
                continue;
            }
            if (hasKeyframe(updatedFrame)) {
                if (getPosAtIndex(j.first).frames(pCore->getCurrentFps()) == updatedFrame) {
                    // No move
                    continue;
                }
                qDebug() << "::: KEYFRAME COLLISION ON SCALE AT: " << updatedFrame;
                success = false;
                break;
            }
            success = success && moveKeyframeByIndex(j.first, updatedFrame, undo, redo, logUndo, updateView);
        }
    }
    if (success) {
        m_lastResizePercentage = percentage;
        if (logUndo) {
            pCore->pushUndo(undo, redo, i18n("Scale keyframes"));
        }
    } else {
        qDebug() << ":::: SCALED MOVE ABORTED\n\n______________";
        undo();
        if (logUndo) {
            pCore->displayMessage(i18n("Failed to move keyframe"), InformationMessage);
        }
    }
}

void KeyframeModelList::resetScaledInfo()
{
    m_scaledKFInfo.clear();
}
