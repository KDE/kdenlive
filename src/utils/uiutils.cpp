/*
    SPDX-FileCopyrightText: 2025 Julius Künzel <julius.kuenzel@kde.org>
    SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#include "uiutils.h"
#include "kdenlivesettings.h"

#include <KConfig>
#include <KConfigGroup>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QIcon>
#include <QMap>
#include <QPixmap>
#include <QStandardPaths>

QString lastAllowedProxyParam;
QString lastAllowedProxyExtension;

const QStringList UiUtils::getProxySafeParams()
{
    static QStringList allowedParams = {QStringLiteral("f"),        QStringLiteral("vf"),
                                        QStringLiteral("af"),       QStringLiteral("c:v"),
                                        QStringLiteral("c:a"),      QStringLiteral("codec:v"),
                                        QStringLiteral("codec:a"),  QStringLiteral("g"),
                                        QStringLiteral("qscale"),   QStringLiteral("filter_hw_device"),
                                        QStringLiteral("i"),        QStringLiteral("vsync"),
                                        QStringLiteral("fps_mode"), QStringLiteral("ab"),
                                        QStringLiteral("qp"),       QStringLiteral("bf"),
                                        QStringLiteral("crf"),      QStringLiteral("preset"),
                                        QStringLiteral("vendor"),   QStringLiteral("vb"),
                                        QStringLiteral("vprofile"), QStringLiteral("init_hw_device"),
                                        QStringLiteral("hwaccel"),  QStringLiteral("hwaccel_output_format"),
                                        QStringLiteral("resize"),   QStringLiteral("rc"),
                                        QStringLiteral("pix_fmt"),  QStringLiteral("vcodec"),
                                        QStringLiteral("acodec")};
    QStringList customList = KdenliveSettings::safeFFmpegParams();
    customList << allowedParams;
    customList.removeDuplicates();
    return customList;
}

const QStringList UiUtils::getProxyForbiddenParams()
{
    static QStringList forbiddenParams = {QStringLiteral("attach"), QStringLiteral("signature"), QStringLiteral("metadata"),
                                          QStringLiteral("null"),   QStringLiteral("dump"),      QStringLiteral("concat"),
                                          QStringLiteral("safe"),   QStringLiteral("ladspa"),    QStringLiteral("protocol_whitelist"),
                                          QStringLiteral("-ante "), QStringLiteral("-post ")};
    return forbiddenParams;
}

const QStringList UiUtils::getRenderForbiddenParams()
{
    static QStringList forbiddenParams = {QStringLiteral(" ante="), QStringLiteral(" post=")};
    return forbiddenParams;
}

UiUtils *UiUtils::instance()
{
    static UiUtils *instance;
    if (!instance) instance = new UiUtils;

    return instance;
}

UiUtils *UiUtils::create(QQmlEngine *, QJSEngine *)
{
    return instance();
}

QFont UiUtils::getFixedFont()
{
    return QFontDatabase::systemFont(QFontDatabase::FixedFont);
}

QFont UiUtils::getSmallestReadableFont()
{
    return QFontDatabase::systemFont(QFontDatabase::SmallestReadableFont);
}

qreal UiUtils::getBaseSizeMedium()
{
    QFontInfo fi(getFixedFont());
    return fi.pixelSize();
}

// static
bool UiUtils::containsNonLetter(const QString &str)
{
    return std::any_of(str.begin(), str.end(), [](const QChar &ch) { return !ch.isLetter() && !ch.isNumber(); });
}

bool UiUtils::isTrustedProxyProfile(const QString &originalProxyData, const QString &extension, QString *profileMessage)
{
    // FFmpeg option values can select file-writing filters and protocols, so
    // option-name validation alone is insufficient for project-supplied data.
    QString proxyData = originalProxyData.simplified().remove(QLatin1Char('\\'));
    if (lastAllowedProxyParam == proxyData && lastAllowedProxyExtension == extension) {
        return true;
    }
    KConfig config(QStringLiteral("encodingprofiles.rc"), KConfig::CascadeConfig, QStandardPaths::AppDataLocation);
    const KConfigGroup group(&config, QStringLiteral("proxy"));
    const QMap<QString, QString> profiles = group.entryMap();
    for (auto profile = profiles.cbegin(); profile != profiles.cend(); ++profile) {
        QString trustedParams = profile.value().section(QLatin1Char(';'), 0, 0).simplified().remove(QLatin1Char('\\'));
        const QString trustedExtension = profile.value().section(QLatin1Char(';'), 1, 1);
        if (proxyData == trustedParams && extension == trustedExtension) {
            lastAllowedProxyParam = proxyData;
            lastAllowedProxyExtension = extension;
            return true;
        }
    }
    // Check if extension contains non letter characters
    if (containsNonLetter(extension)) {
        qDebug() << ":::: Found unexpected proxy extension: " << extension;
        if (profileMessage) {
            *profileMessage = QStringLiteral("<span style=\"background-color:darkred;color:white\">%1</span>").arg(extension);
            ;
        }
        return false;
    }
    // Profile does not match an existing profile on the system. Check if it only contains trusted arguments
    static QRegularExpression regexp("[ =,:-]");
    const QStringList multipleArgs = {QStringLiteral("c"), QStringLiteral("vaapi"), QStringLiteral("vaapi0"), QStringLiteral("v"), QStringLiteral("a")};

    const QStringList singleArgs = {QStringLiteral("%frameSize"),
                                    QStringLiteral("%nvcodec"),
                                    QStringLiteral("%width"),
                                    QStringLiteral("128k"),
                                    QStringLiteral("256k"),
                                    QStringLiteral("30000k"),
                                    QStringLiteral("aac"),
                                    QStringLiteral("ab"),
                                    QStringLiteral("ac3"),
                                    QStringLiteral("acodec"),
                                    QStringLiteral("ap10"),
                                    QStringLiteral("bf"),
                                    QStringLiteral("cbr"),
                                    QStringLiteral("cfr"),
                                    QStringLiteral("codec"),
                                    QStringLiteral("connection_type"),
                                    QStringLiteral("copy"),
                                    QStringLiteral("crf"),
                                    QStringLiteral("f"),
                                    QStringLiteral("fast"),
                                    QStringLiteral("filter_hw_device"),
                                    QStringLiteral("format"),
                                    QStringLiteral("fps_mode"),
                                    QStringLiteral("g"),
                                    QStringLiteral("h"),
                                    QStringLiteral("h264_amf"),
                                    QStringLiteral("h264_nvenc"),
                                    QStringLiteral("h264_qsv"),
                                    QStringLiteral("h264_vaapi"),
                                    QStringLiteral("h264_videotoolbox"),
                                    QStringLiteral("hevc_nvenc"),
                                    QStringLiteral("hwaccel"),
                                    QStringLiteral("hwaccel_output_format"),
                                    QStringLiteral("hwupload"),
                                    QStringLiteral("i"),
                                    QStringLiteral("init_hw_device"),
                                    QStringLiteral("libx264"),
                                    QStringLiteral("mpeg2video"),
                                    QStringLiteral("mjpeg"),
                                    QStringLiteral("mjpeg_vaapi"),
                                    QStringLiteral("mp4"),
                                    QStringLiteral("nv12"),
                                    QStringLiteral("pcm_s16le"),
                                    QStringLiteral("preset"),
                                    QStringLiteral("prores_ks"),
                                    QStringLiteral("qp"),
                                    QStringLiteral("qscale"),
                                    QStringLiteral("rc"),
                                    QStringLiteral("resize"),
                                    QStringLiteral("scale"),
                                    QStringLiteral("scale_vaapi"),
                                    QStringLiteral("vb"),
                                    QStringLiteral("vcodec"),
                                    QStringLiteral("vendor"),
                                    QStringLiteral("veryfast"),
                                    QStringLiteral("vf"),
                                    QStringLiteral("vprofile"),
                                    QStringLiteral("w"),
                                    QStringLiteral("x11"),
                                    QStringLiteral("yadif")};

    QStringList documentParams = proxyData.split(regexp, Qt::SkipEmptyParts);
    for (auto &allowed : multipleArgs) {
        documentParams.removeAll(allowed);
    }
    for (auto &allowed : singleArgs) {
        documentParams.removeOne(allowed);
    }
    // Now check if remaining args are numbers only
    bool ok = true;
    QStringList unknownParams;
    for (auto &param : documentParams) {
        (void)param.toInt(&ok);
        if (!ok) {
            unknownParams << param;
            qDebug() << ":::: Found unexpected proxy param: " << param;
        }
    }
    if (unknownParams.isEmpty()) {
        lastAllowedProxyParam = proxyData;
        lastAllowedProxyExtension = extension;
        return true;
    }
    if (!profileMessage) {
        return false;
    }
    *profileMessage = originalProxyData;
    // Highlight problematic parameters
    unknownParams.removeDuplicates();
    const QList<QChar> separators = {QLatin1Char('='), QLatin1Char('-'), QLatin1Char(' '), QLatin1Char(','), QLatin1Char(':')};
    int maxPos = profileMessage->length() - 1;
    for (auto &p : unknownParams) {
        int ix = profileMessage->indexOf(p);
        while (ix > -1) {
            // Check that char before is a separator
            int nextPos = ix + p.size();
            if (ix == 0 || separators.contains(profileMessage->at(ix - 1))) {
                // Check that the char after is a separator
                if (nextPos >= maxPos || separators.contains(profileMessage->at(nextPos))) {
                    // Match, append highlight tags
                    profileMessage->insert(nextPos, QStringLiteral("</span>"));
                    profileMessage->insert(ix, QStringLiteral("<span style=\"background-color:darkred;color:white\">"));
                    nextPos += 59; // Length of the added string
                }
            }
            ix = profileMessage->indexOf(p, nextPos);
        }
    }
    return false;
}

QStringList UiUtils::checkUnknownProxyParams(QString proxyData)
{
    // Next check if all our params are in the safe list
    if (!proxyData.startsWith(QLatin1Char(' '))) {
        proxyData.prepend(QLatin1Char(' '));
    }
    const QStringList params = proxyData.split(QLatin1String(" -"), Qt::SkipEmptyParts);
    QStringList detectedParams;
    for (auto &p : params) {
        QString paramName = p.section(QLatin1Char(' '), 0, 0);
        if (paramName.contains(QLatin1Char('='))) {
            paramName = p.section(QLatin1Char('='), 0, 0);
        }
        detectedParams << paramName;
    }
    detectedParams.removeDuplicates();
    QStringList unknownParams;
    const QStringList safeList = getProxySafeParams();
    for (auto &d : detectedParams) {
        if (!safeList.contains(d)) {
            unknownParams << d;
        }
    }
    return unknownParams;
}

void UiUtils::addSafeParameters(QStringList unknownParams)
{
    unknownParams << KdenliveSettings::safeFFmpegParams();
    unknownParams.removeDuplicates();
    KdenliveSettings::setSafeFFmpegParams(unknownParams);
}

QIcon UiUtils::rotatedIcon(const QString &iconName, const QSize iconSize, qreal rotation)
{
    QIcon icon = QIcon::fromTheme(iconName);
    QPixmap pix = icon.pixmap(iconSize);
    QTransform trans;
    trans.rotate(rotation);
    pix = pix.transformed(trans);
    return QIcon(pix);
}

QString UiUtils::getSaveFileName(QWidget *parent, const QString &caption, const QString &dir, const QString &filter, const QString &extension)
{
    QString selectedFile = QFileDialog::getSaveFileName(parent, caption, dir, filter);
    if (!selectedFile.isEmpty() && QFileInfo(selectedFile).suffix().isEmpty()) {
        selectedFile.append(extension);
    }
    return selectedFile;
}
