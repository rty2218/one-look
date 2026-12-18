// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QMap>
#include <QSet>
#include <QStringList>
#include <atomic>

class OfficeFonts
{
public:
    OfficeFonts() = default;
    ~OfficeFonts();
    Q_DISABLE_COPY(OfficeFonts)

    static QSet<QString> requested(const QString &fileName, const std::atomic_bool &stop);
    void resolve(const QString &fileName, const QString &program, const std::atomic_bool &stop);
    QByteArray substitutions;
    QMap<QString, QString> replacements;
    QByteArray fingerprint;
    QStringList missing;
    bool downloading = false;

private:
    bool stage(const QString &source);
    QString fontDir;
    QStringList staged;
};
