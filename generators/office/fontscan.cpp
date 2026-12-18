// SPDX-License-Identifier: GPL-2.0-or-later
#include "officefonts.h"

#include <QFile>
#include <QFileInfo>
#include <QXmlStreamReader>
#include <QtEndian>
#ifdef HAVE_OFFICE_LIBZIP
#include <zip.h>
#endif

namespace
{
void add(QSet<QString> &fonts, const QString &name)
{
    if (fonts.size() < 128 && !name.isEmpty() && name.size() <= 96 && !name.startsWith(QLatin1Char('+')) && !name.contains(QChar::Null)) {
        fonts.insert(name.trimmed());
    }
}

// Bounded best-effort scan for FFN, FontEntityAtom and BIFF8 FONT records.
// No arbitrary text or URL from a document is used to construct a download.
void legacyFonts(const QString &path, QSet<QString> &fonts, const std::atomic_bool &stop)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }
    const auto suffix = QFileInfo(path).suffix().toLower();
    QByteArray tail;
    while (file.pos() < 32 * 1024 * 1024 && !file.atEnd() && !stop) {
        const QByteArray data = tail + file.read(256 * 1024);
        if (data.size() == tail.size()) {
            break;
        }
        const auto *bytes = reinterpret_cast<const uchar *>(data.constData());
        for (int i = 0; i + 20 < data.size() && fonts.size() < 128; ++i) {
            const auto *p = bytes + i;
            int start = 0;
            int length = 0;
            if (suffix == QLatin1String("ppt") && p[0] == 0xb7 && p[1] == 0x0f && qFromLittleEndian<quint32>(p + 2) == 68) {
                start = 6;
                length = 32;
            } else if (suffix == QLatin1String("xls") && p[0] == 0x31 && !p[1] && p[18] && p[19] <= 1 && qFromLittleEndian<quint16>(p + 2) == 16 + p[18] * (1 + p[19])) {
                if (!p[19] && i + 20 + p[18] <= data.size()) {
                    add(fonts, QString::fromLatin1(reinterpret_cast<const char *>(p + 20), p[18]));
                    continue;
                }
                start = 20;
                length = p[18];
            } else if (suffix == QLatin1String("doc") && p[0] >= 43 && p[0] % 2 && p[1] <= 0x7f && (qFromLittleEndian<quint16>(p + 2) == 400 || qFromLittleEndian<quint16>(p + 2) == 700)) {
                start = 40;
                length = (p[0] + 1 - start) / 2;
            }
            if (!length || length > 96 || i + start + length * 2 > data.size()) {
                continue;
            }
            QString name;
            for (int j = 0; j < length; ++j) {
                const QChar ch(qFromLittleEndian<quint16>(p + start + 2 * j));
                if (!ch.isPrint()) {
                    if (ch.isNull() && suffix == QLatin1String("doc")) {
                        add(fonts, name);
                    }
                    break;
                }
                name.append(ch);
            }
            if (suffix != QLatin1String("doc")) {
                add(fonts, name);
            }
        }
        tail = data.right(300);
    }
}
}

QSet<QString> OfficeFonts::requested(const QString &path, const std::atomic_bool &stop)
{
    QSet<QString> fonts;
    if (!path.endsWith(QLatin1Char('x'), Qt::CaseInsensitive)) {
        legacyFonts(path, fonts, stop);
        return fonts;
    }
#ifdef HAVE_OFFICE_LIBZIP
    std::unique_ptr<zip_t, decltype(&zip_discard)> zip(zip_open(path.toUtf8().constData(), ZIP_RDONLY, nullptr), zip_discard);
    if (!zip) {
        return fonts;
    }
    int budget = 12 * 1024 * 1024;
    const auto entries = qMin<zip_int64_t>(zip_get_num_entries(zip.get(), 0), 50000);
    for (int i = 0; i < entries && budget > 0 && !stop && fonts.size() < 128; ++i) {
        const QByteArray name(zip_get_name(zip.get(), i, 0));
        if (!name.endsWith(".xml") ||
            !(name == "word/fontTable.xml" || name == "word/styles.xml" || name == "word/document.xml" || name.startsWith("word/header") || name.startsWith("word/footer") || name == "xl/styles.xml" || name == "xl/sharedStrings.xml" ||
              name.startsWith("ppt/slides/slide") || name.startsWith("ppt/slideMasters/") || name.contains("/charts/") || name.contains("/theme/theme"))) {
            continue;
        }
        std::unique_ptr<zip_file_t, decltype(&zip_fclose)> input(zip_fopen_index(zip.get(), i, 0), zip_fclose);
        if (!input) {
            continue;
        }
        QXmlStreamReader xml;
        while (budget && !stop && fonts.size() < 128) {
            char buffer[32768];
            const auto n = zip_fread(input.get(), buffer, qMin<int>(budget, sizeof(buffer)));
            if (n <= 0) {
                break;
            }
            budget -= n;
            xml.addData(QByteArray(buffer, n));
            while (!xml.atEnd()) {
                xml.readNext();
                if (xml.isDTD()) {
                    break;
                }
                if (!xml.isStartElement()) {
                    continue;
                }
                const auto tag = xml.name();
                const auto attributes = xml.attributes();
                for (const auto &attr : attributes) {
                    const auto key = attr.name();
                    if ((tag == u"rFonts" && (key == u"ascii" || key == u"hAnsi" || key == u"eastAsia" || key == u"cs")) || (tag == u"font" && key == u"name") ||
                        (name.startsWith("xl/") && (tag == u"name" || tag == u"rFont") && key == u"val") || (key == u"typeface" && (!name.contains("/theme/") || tag == u"latin" || tag == u"ea" || attributes.value(u"script") == u"Hans"))) {
                        add(fonts, attr.value().toString());
                    }
                }
            }
            if (xml.isDTD() || xml.error() != QXmlStreamReader::PrematureEndOfDocumentError) {
                break;
            }
        }
    }
#endif
    return fonts;
}
