// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QByteArray>
#include <QString>
#include <atomic>

struct sqlite3;

// A short-lived connection on the conversion thread. The cache is optional:
// a lock, a full disk or a damaged database must never prevent opening a file.
class PreviewCache
{
public:
    explicit PreviewCache(const QString &directory);
    ~PreviewCache();
    Q_DISABLE_COPY(PreviewCache)

    bool restore(const QByteArray &key, const QString &path, const std::atomic_bool &stop);
    bool store(const QByteArray &key, const QString &path, const std::atomic_bool &stop);

private:
    sqlite3 *m_db = nullptr;
};
