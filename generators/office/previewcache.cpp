// SPDX-License-Identifier: GPL-2.0-or-later
#include "previewcache.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <memory>
#include <sqlite3.h>

namespace
{
constexpr int maxEntry = 256 * 1024 * 1024;
using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;

Statement prepare(sqlite3 *db, const char *sql, const QByteArray &key)
{
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_blob(stmt, 1, key.constData(), key.size(), SQLITE_TRANSIENT);
    }
    return {stmt, sqlite3_finalize};
}

// Incremental BLOB I/O keeps the memory cost independent of the PDF size.
QByteArray transfer(sqlite3 *db, sqlite3_int64 row, QIODevice &file, bool storing, const std::atomic_bool &stop)
{
    sqlite3_blob *raw = nullptr;
    if (sqlite3_blob_open(db, "main", "previews", "pdf", row, storing, &raw) != SQLITE_OK) {
        return {};
    }
    std::unique_ptr<sqlite3_blob, decltype(&sqlite3_blob_close)> blob(raw, sqlite3_blob_close);
    const int size = sqlite3_blob_bytes(raw);
    if (size < 5 || size > maxEntry) {
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray buffer(512 * 1024, Qt::Uninitialized);
    for (int offset = 0; offset < size;) {
        const int n = std::min<int>(buffer.size(), size - offset);
        if (stop ||
            (storing ? file.read(buffer.data(), n) != n || sqlite3_blob_write(raw, buffer.constData(), n, offset) != SQLITE_OK : sqlite3_blob_read(raw, buffer.data(), n, offset) != SQLITE_OK || file.write(buffer.constData(), n) != n)) {
            return {};
        }
        hash.addData(QByteArrayView(buffer.constData(), n));
        offset += n;
    }
    return hash.result();
}
}

PreviewCache::PreviewCache(const QString &directory)
{
    if (directory.isEmpty() || qEnvironmentVariableIntValue("ONE_LOOK_NO_CACHE") || !QDir().mkpath(directory)) {
        return;
    }
    const auto path = QDir(directory).filePath(QStringLiteral("previews.sqlite")).toUtf8();
    if (sqlite3_open_v2(path.constData(), &m_db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) != SQLITE_OK ||
        sqlite3_exec(m_db,
                     "PRAGMA trusted_schema=OFF; PRAGMA cache_size=-4096;"
                     "CREATE TABLE IF NOT EXISTS previews(id INTEGER PRIMARY KEY, key BLOB UNIQUE, touched INTEGER, digest BLOB, pdf BLOB);",
                     nullptr,
                     nullptr,
                     nullptr) != SQLITE_OK) {
        sqlite3_close(m_db);
        m_db = nullptr;
    }
}

PreviewCache::~PreviewCache()
{
    sqlite3_close(m_db);
}

bool PreviewCache::restore(const QByteArray &key, const QString &path, const std::atomic_bool &stop)
{
    if (!m_db || key.isEmpty() || stop) {
        return false;
    }
    auto stmt = prepare(m_db, "SELECT id,digest FROM previews WHERE key=? AND touched>=strftime('%s','now','-14 days')", key);
    QSaveFile target(path);
    if (!stmt || sqlite3_step(stmt.get()) != SQLITE_ROW || sqlite3_column_bytes(stmt.get(), 1) != 32 || !target.open(QIODevice::WriteOnly)) {
        return false;
    }
    const QByteArray expected(static_cast<const char *>(sqlite3_column_blob(stmt.get(), 1)), 32);
    const auto hash = transfer(m_db, sqlite3_column_int64(stmt.get(), 0), target, false, stop);
    stmt.reset();
    if (hash != expected || stop || !target.commit()) {
        return false;
    }
    auto touch = prepare(m_db, "UPDATE previews SET touched=strftime('%s','now') WHERE key=?", key);
    if (touch) {
        sqlite3_step(touch.get());
    }
    return true;
}

bool PreviewCache::store(const QByteArray &key, const QString &path, const std::atomic_bool &stop)
{
    QFile file(path);
    if (!m_db || key.isEmpty() || stop || !file.open(QIODevice::ReadOnly) || file.size() > maxEntry || !file.peek(5).startsWith("%PDF-") || sqlite3_exec(m_db, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) != SQLITE_OK) {
        return false;
    }
    auto insert = prepare(m_db, "INSERT OR REPLACE INTO previews(key,touched,pdf) VALUES(?,strftime('%s','now'),zeroblob(?))", key);
    if (insert && sqlite3_bind_int(insert.get(), 2, file.size()) == SQLITE_OK && sqlite3_step(insert.get()) == SQLITE_DONE) {
        const auto digest = transfer(m_db, sqlite3_last_insert_rowid(m_db), file, true, stop);
        auto update = prepare(m_db, "UPDATE previews SET digest=?2 WHERE key=?1", key);
        // Limit cached layouts to 512 MiB and evict the least recently opened first.
        if (!digest.isEmpty() && !stop && update && sqlite3_bind_blob(update.get(), 2, digest.constData(), digest.size(), SQLITE_TRANSIENT) == SQLITE_OK && sqlite3_step(update.get()) == SQLITE_DONE &&
            sqlite3_exec(m_db,
                         "DELETE FROM previews WHERE touched<strftime('%s','now','-14 days') OR id IN "
                         "(SELECT id FROM (SELECT id,sum(length(pdf)) OVER (ORDER BY touched DESC,id DESC) AS used FROM previews) WHERE used>536870912);"
                         "COMMIT",
                         nullptr,
                         nullptr,
                         nullptr) == SQLITE_OK) {
            return true;
        }
    }
    sqlite3_exec(m_db, "ROLLBACK", nullptr, nullptr, nullptr);
    return false;
}
