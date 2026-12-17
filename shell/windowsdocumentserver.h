/*
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QLocalServer>

// Windows builds without a session bus use a per-user named pipe.
class WindowsDocumentServer : public QLocalServer
{
public:
    bool forwardToExisting(const QStringList &paths, const QString &options);
    void serve();

private:
    void acceptRequests();
    void readRequest(QLocalSocket *socket);
};
