// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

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
    bool prepare(const QString &fileName);
    QByteArray render(const QString &filter);
    bool view(int slide);

private:
    bool launch(QStringList options);
    QTemporaryDir m_dir;
    QString m_input;
#ifdef Q_OS_WIN
    void *m_job = nullptr;
#endif
};
