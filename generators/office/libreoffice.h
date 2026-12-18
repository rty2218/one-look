// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "officefonts.h"
#include <QProcess>
#include <QTemporaryDir>

// Each instance has its own document snapshot and LibreOffice profile.
// Keep both alive until the launcher and its office process have exited.
class LibreOffice : public QProcess
{
public:
    explicit LibreOffice(QObject *parent = nullptr);
    ~LibreOffice() override;

    static QString executable();
    bool prepare(const QString &fileName, const std::atomic_bool &stop = false);
    bool render(const QString &filter, const QString &directory, const std::atomic_bool &stop);
    QByteArray sourceHash() const
    {
        return m_hash;
    }
    QByteArray cacheKey(const QString &filter) const;
    OfficeFonts fonts;
    bool view(int slide);

private:
    bool launch(QStringList options);
    QTemporaryDir m_dir;
    QString m_input;
    QByteArray m_hash;
#ifdef Q_OS_WIN
    void *m_job = nullptr;
#endif
};
