/*
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "windowsdocumentserver.h"
#include "shell.h"
#include "shellutils.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QLockFile>
#include <QStandardPaths>
#include <QTimer>
#include <qt_windows.h>

static constexpr int maxRequestSize = 1024 * 1024;

bool WindowsDocumentServer::forwardToExisting(const QStringList &paths, const QString &options)
{
    // Keep private command-line jobs (especially --print-and-exit) isolated.
    if (ShellUtils::unique(options) || ShellUtils::showPrintDialogAndExit(options) || !ShellUtils::editorCmd(options).isEmpty() || paths.contains(QStringLiteral("-"))) {
        return false;
    }
    const QString page = ShellUtils::page(options);
    if (paths.size() > 1 && (!page.isEmpty() || !ShellUtils::find(options).isEmpty() || ShellUtils::startInPresentation(options) || ShellUtils::showPrintDialog(options))) {
        return false; // Let the normal command-line validation report the error.
    }

    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    const QDir dir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation));
    const auto identity = dir.path() + QLatin1Char('/') + QCoreApplication::applicationFilePath().toCaseFolded();
    const auto hash = QCryptographicHash::hash(identity.toUtf8(), QCryptographicHash::Sha256).toHex();
    const auto name = QStringLiteral("okular-%1-%2").arg(session).arg(QString::fromLatin1(hash));

    // Windows permits multiple listeners on a pipe. Serialize only the
    // connect/listen decision, never the potentially slow loading of a PDF.
    QLockFile startup(dir.filePath(name + QStringLiteral(".lock")));
    if (!dir.mkpath(QStringLiteral(".")) || !startup.tryLock(5000)) {
        return false;
    }
    QLocalSocket socket;
    socket.connectToServer(name);
    if (!socket.waitForConnected(1500)) {
        setSocketOptions(QLocalServer::UserAccessOption);
        if (!listen(name)) {
            qWarning() << "Cannot listen for documents:" << errorString();
        }
        return false;
    }
    startup.unlock();

    QJsonArray urls;
    for (const QString &path : paths) {
        // Resolve relative paths in the caller's working directory.
        urls.append(ShellUtils::urlFromArg(path, ShellUtils::qfileExistFunc(), page).toString(QUrl::FullyEncoded));
    }
    const QJsonObject message{{QStringLiteral("urls"), urls}, {QStringLiteral("options"), options}};
    const QByteArray request = QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n';
    if (request.size() > maxRequestSize) {
        return false;
    }
    ULONG pid = 0;
    if (!ShellUtils::noRaise(options) && GetNamedPipeServerProcessId(reinterpret_cast<HANDLE>(socket.socketDescriptor()), &pid)) {
        AllowSetForegroundWindow(pid);
    }
    if (socket.write(request) != request.size()) {
        return false;
    }
    return (socket.bytesAvailable() || socket.waitForReadyRead(10000)) && socket.read(1) == "1";
}

void WindowsDocumentServer::serve()
{
    if (isListening()) {
        connect(this, &QLocalServer::newConnection, this, &WindowsDocumentServer::acceptRequests);
        acceptRequests();
    }
}

void WindowsDocumentServer::acceptRequests()
{
    while (auto *socket = nextPendingConnection()) {
        socket->setReadBufferSize(maxRequestSize);
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        QTimer::singleShot(10000, socket, &QLocalSocket::abort);
        connect(socket, &QLocalSocket::readyRead, this, [this, socket]() { readRequest(socket); });
        readRequest(socket);
    }
}

void WindowsDocumentServer::readRequest(QLocalSocket *socket)
{
    if (!socket->canReadLine()) {
        if (socket->bytesAvailable() >= maxRequestSize) {
            socket->abort();
        }
        return;
    }
    socket->disconnect(this);
    const auto request = QJsonDocument::fromJson(socket->readLine()).object();
    const auto urls = request.value(QStringLiteral("urls")).toArray();
    const auto options = request.value(QStringLiteral("options")).toString();
    if (request.value(QStringLiteral("urls")).isArray() && !ShellUtils::showPrintDialogAndExit(options) && ShellUtils::editorCmd(options).isEmpty()) {
        const auto windows = QApplication::topLevelWidgets();
        for (QWidget *window : windows) {
            auto *shell = qobject_cast<Shell *>(window);
            if (!shell || !shell->isVisible() || (!urls.isEmpty() && !shell->canOpenDocs(urls.size(), 0))) {
                continue;
            }
            // Acknowledge before opening: a password prompt can block indefinitely.
            socket->write("1");
            socket->disconnectFromServer();
            if (!ShellUtils::noRaise(options)) {
                shell->setWindowState(shell->windowState() & ~Qt::WindowMinimized);
                shell->raise();
                shell->activateWindow();
            }
            for (const auto &url : urls) {
                shell->openDocument(QUrl(url.toString()), options);
            }
            return;
        }
    }
    socket->write("0");
    socket->disconnectFromServer();
}
