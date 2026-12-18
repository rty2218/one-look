// SPDX-License-Identifier: GPL-2.0-or-later
#include "fontdownload.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QHash>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QQueue>
#include <QSaveFile>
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

    void add(const FontAsset &asset, std::function<void(bool)> callback)
    {
        if (asset.url.count(QLatin1Char('/')) < 6 || asset.size <= 0 || asset.size > 64 * 1024 * 1024 || !asset.url.startsWith(QLatin1String("https://raw.githubusercontent.com/"))) {
            callback(false);
            return;
        }
        auto &subscribers = pending[asset.id];
        subscribers.append(std::move(callback));
        if (subscribers.size() > 1) {
            return;
        }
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
            finish(asset, out, false);
            return;
        }
        auto hash = std::make_shared<QCryptographicHash>(QCryptographicHash::Sha1);
        hash->addData(header(asset.size));
        requestAsset(asset, out, hash, 0);
    }

    void requestAsset(const FontAsset &asset, QSaveFile *out, const std::shared_ptr<QCryptographicHash> &hash, int attempt)
    {
        const auto offset = out->pos();
        QUrl url(asset.url);
        if (attempt == 1) {
            // Same pinned path, different transport. Both must pass the
            // catalog's byte count and Git object ID before publication.
            const auto path = url.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
            url.setHost(QStringLiteral("cdn.jsdelivr.net"));
            url.setPath(QStringLiteral("/gh/%1/%2@%3/%4").arg(path.at(0), path.at(1), path.at(2), path.mid(3).join(QLatin1Char('/'))));
        }
        QNetworkRequest request(url);
        request.setRawHeader("Accept-Encoding", "identity");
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
            if (out->pos() == asset.size && hash->result().toHex() == asset.id) {
                const bool saved = out->commit();
                reply->deleteLater();
                finish(asset, out, saved);
                return;
            } else if (attempt < 2) {
                const bool resume = out->pos() > offset && out->pos() < asset.size && reply->error() != QNetworkReply::NoError;
                if (!resume) {
                    if (!out->resize(0) || !out->seek(0)) {
                        reply->deleteLater();
                        finish(asset, out, false);
                        return;
                    }
                    hash->reset();
                    hash->addData(header(asset.size));
                }
                reply->deleteLater();
                QTimer::singleShot(300 * (attempt + 1), out, [this, asset, out, hash, attempt]() { requestAsset(asset, out, hash, attempt + 1); });
                return;
            }
            qWarning() << "Font asset unavailable" << asset.id << reply->error() << out->pos();
            reply->deleteLater();
            finish(asset, out, false);
        });
    }

    void finish(const FontAsset &asset, QSaveFile *out, bool ok)
    {
        out->deleteLater();
        const auto callbacks = pending.take(asset.id);
        for (const auto &callback : callbacks) {
            callback(ok);
        }
        --active;
        next();
    }

    QHash<QByteArray, QList<std::function<void(bool)>>> pending;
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

void downloadFonts(const QList<FontAsset> &assets, QObject *context, std::function<void(bool)> completed)
{
    static QPointer<Downloads> downloads;
    if (!downloads) {
        downloads = new Downloads(QCoreApplication::instance());
    }
    struct Batch {
        qsizetype remaining;
        bool changed = false;
    };
    const auto batch = std::make_shared<Batch>(assets.size());
    for (const auto &asset : assets) {
        downloads->add(asset, [batch, target = QPointer<QObject>(context), completed](bool saved) {
            batch->changed |= saved;
            if (--batch->remaining == 0 && target) {
                QTimer::singleShot(0, target, [completed, batch]() { completed(batch->changed); });
            }
        });
    }
}
