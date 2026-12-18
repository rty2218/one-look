// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QString>

struct FontAsset {
    QString url;
    QString path;
    QByteArray id;
    int size;

    bool verified() const;
    void enqueue() const;
};
