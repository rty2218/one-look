// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QList>
#include <QString>
#include <functional>

class QObject;

struct FontAsset {
    QString url;
    QString path;
    QByteArray id;
    int size;

    bool verified() const;
};

// Called on the GUI thread. Completion is delivered once per document batch.
void downloadFonts(const QList<FontAsset> &assets, QObject *context, std::function<void(bool)> completed);
