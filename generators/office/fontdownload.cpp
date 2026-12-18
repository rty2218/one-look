// SPDX-License-Identifier: GPL-2.0-or-later
#include "fontdownload.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QQueue>
#include <QSaveFile>
#include <QSet>
#include <QTimer>

namespace
{
// The pinned catalog records Git blob IDs, including the object header.
QByteArray header(int size)
{
    return "blob " + QByteArray::number(size) + '\0';
}

class Downloads : public QNetworkAccessManager
{
public:
    using QNetworkAccessManager::QNetworkAccessManager;

    void add(const FontAsset &asset)
    {
        if (pending.contains(asset.id) || pending.size() >= 32 || asset.size <= 0 || asset.size > 64 * 1024 * 1024) {
            return;
        }
        pending.insert(asset.id);
        queue.enqueue(asset);
        next();
    }

private:
    void next()
    {
        if (queue.isEmpty() || active >= 3) {
            return;
        }
        ++active;
        const auto asset = queue.dequeue();
        QDir().mkpath(QFileInfo(asset.path).absolutePath());
        auto *out = new QSaveFile(asset.path, this);
        if (!out->open(QIODevice::WriteOnly)) {
            finish(asset, out);
            return;
        }
        auto hash = std::make_shared<QCryptographicHash>(QCryptographicHash::Sha1);
        hash->addData(header(asset.size));
        requestAsset(asset, out, hash, 0);
    }

    void requestAsset(const FontAsset &asset, QSaveFile *out, const std::shared_ptr<QCryptographicHash> &hash, int attempt)
    {
        QNetworkRequest request(QUrl(asset.url));
        const auto offset = out->pos();
        if (offset > 0) {
            request.setRawHeader("Range", "bytes=" + QByteArray::number(offset) + '-');
        }
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        request.setTransferTimeout(15000);
        auto *reply = get(request);
        reply->setReadBufferSize(128 * 1024);
        QTimer::singleShot(120000, reply, &QNetworkReply::abort);
        connect(reply, &QIODevice::readyRead, out, [reply, asset, out, hash]() {
            const auto data = reply->readAll();
            if (out->pos() + data.size() > asset.size || out->write(data) != data.size()) {
                reply->abort();
                return;
            }
            hash->addData(data);
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply, asset, out, hash, attempt, offset]() {
            if (reply->error() == QNetworkReply::NoError && out->pos() == asset.size && hash->result().toHex() == asset.id) {
                out->commit();
            } else if (attempt < 2 && out->pos() > offset && out->pos() < asset.size && reply->error() != QNetworkReply::OperationCanceledError) {
                reply->deleteLater();
                requestAsset(asset, out, hash, attempt + 1);
                return;
            }
            reply->deleteLater();
            finish(asset, out);
        });
    }

    void finish(const FontAsset &asset, QSaveFile *out)
    {
        out->deleteLater();
        pending.remove(asset.id);
        --active;
        next();
    }

    QSet<QByteArray> pending;
    QQueue<FontAsset> queue;
    int active = 0;
};
}

bool FontAsset::verified() const
{
    QFile file(path);
    if (file.size() != size || !file.open(QIODevice::ReadOnly)) {
        return false;
    }
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(header(size));
    return hash.addData(&file) && hash.result().toHex() == id;
}

void FontAsset::enqueue() const
{
    // Network progress is independent of the worker and cannot delay a preview.
    QMetaObject::invokeMethod(
        QCoreApplication::instance(),
        [asset = *this]() {
            static QPointer<Downloads> downloads;
            if (!downloads) {
                downloads = new Downloads(QCoreApplication::instance());
            }
            downloads->add(asset);
        },
        Qt::QueuedConnection);
}
