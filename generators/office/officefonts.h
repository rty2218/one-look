// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "fontdownload.h"
#include <QMap>
#include <QSet>
#include <QStringList>
#include <atomic>

struct FontHints {
    QByteArray panose;
    QString family;
    QString alternate;
    bool fixed = false;
    bool bold = false;
    bool italic = false;
    bool embedded = false;
};

class OfficeFonts
{
public:
    OfficeFonts() = default;
    ~OfficeFonts();
    Q_DISABLE_COPY(OfficeFonts)

    static QSet<QString> requested(const QString &fileName, const std::atomic_bool &stop, QMap<QString, FontHints> *hints = nullptr);
    static QString substitute(const QString &name, const FontHints &hints, const QMap<QString, QString> &installed);
    void resolve(const QString &fileName, const QString &program, const std::atomic_bool &stop);
    QString privateBrand;
    QByteArray substitutions;
    QMap<QString, QString> replacements;
    QByteArray fingerprint;
    QStringList missing;
    QList<FontAsset> downloads;

private:
    bool stage(const QString &source);
    QString fontDir;
    QStringList staged;
};
