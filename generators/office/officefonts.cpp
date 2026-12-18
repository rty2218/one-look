// SPDX-License-Identifier: GPL-2.0-or-later
#include "officefonts.h"
#include "fontdownload.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFontDatabase>
#include <QStandardPaths>
#include <QUuid>
#include <QXmlStreamWriter>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace
{
QString normalized(QString name)
{
    return name.toCaseFolded().remove(QLatin1Char(' ')).remove(QLatin1Char('-')).remove(QLatin1Char('_'));
}

using Catalog = QHash<QString, QList<FontAsset>>;

Catalog catalog()
{
    const QString root = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/one-look/office-fonts/");
    Catalog result;
    const auto add = [&](const QString &key, const QString &base, const QList<QByteArray> &files) {
        for (const auto &file : files) {
            const auto fields = file.split(':');
            if (fields.size() == 3) {
                const auto name = QString::fromLatin1(fields[0]);
                result[key].append({QStringLiteral("https://raw.githubusercontent.com/") + base + name, root + QString::fromLatin1(fields[2]) + QLatin1Char('.') + QFileInfo(name).suffix(), fields[2], fields[1].toInt()});
            }
        }
    };
    QFile index(QStringLiteral(":/office/font-catalog.tsv"));
    if (index.open(QIODevice::ReadOnly)) {
        const QString base = QStringLiteral("google/fonts/") + QString::fromLatin1(index.readLine().trimmed()) + QStringLiteral("/ofl/");
        while (!index.atEnd()) {
            auto row = index.readLine().trimmed().split('\t');
            const QString key = QString::fromLatin1(row.takeFirst());
            add(key, base + key + QLatin1Char('/'), row);
        }
    }
    add(QStringLiteral("sourcehansanssc"),
        QStringLiteral("adobe-fonts/source-han-sans/a4f7cf94edfb9d7ffbdfc4841de276358bd7e0f2/"),
        {"LICENSE.txt:4463:3ff0ccaba06857bf292ade9a50f16a0f02b3b8d4", "OTF/SimplifiedChinese/SourceHanSansSC-Regular.otf:16529832:8113ad53da18b6a08b133c6c460ae1d818a0f865"});
    add(QStringLiteral("sourcehanserifsc"),
        QStringLiteral("adobe-fonts/source-han-serif/7889f11bf31170b5d092a083b357c8c8130f89e0/"),
        {"LICENSE.txt:4463:07235a78b936958799812313565ba0d03e7cd7dd", "OTF/SimplifiedChinese/SourceHanSerifSC-Regular.otf:24543332:cb41635674be23029e98469f729eded6ebc54611"});
    return result;
}

void pair(QXmlStreamWriter &xml, int index, const QString &from, const QString &to)
{
    xml.writeStartElement(QStringLiteral("node"));
    xml.writeAttribute(QStringLiteral("oor:name"), QStringLiteral("_%1").arg(index));
    xml.writeAttribute(QStringLiteral("oor:op"), QStringLiteral("replace"));
    const auto prop = [&](const QString &key, const QString &value) {
        xml.writeStartElement(QStringLiteral("prop"));
        xml.writeAttribute(QStringLiteral("oor:name"), key);
        xml.writeAttribute(QStringLiteral("oor:op"), QStringLiteral("fuse"));
        xml.writeTextElement(QStringLiteral("value"), value);
        xml.writeEndElement();
    };
    prop(QStringLiteral("ReplaceFont"), from);
    prop(QStringLiteral("SubstituteFont"), to);
    prop(QStringLiteral("Always"), QStringLiteral("true"));
    xml.writeEndElement();
}
}

OfficeFonts::~OfficeFonts()
{
    for (const auto &file : staged) {
        QFile::remove(file);
    }
}

bool OfficeFonts::stage(const QString &source)
{
    if (fontDir.isEmpty()) {
        return false;
    }
    const QString path = fontDir + QUuid::createUuid().toString(QUuid::Id128) + QLatin1Char('.') + QFileInfo(source).suffix();
#ifdef Q_OS_WIN
    if (!CreateHardLinkW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(path).utf16()), reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(source).utf16()), nullptr))
#endif
    {
        if (!QFile::copy(source, path)) {
            return false;
        }
    }
    staged.append(path);
    return true;
}

void OfficeFonts::resolve(const QString &fileName, const QString &program, const std::atomic_bool &stop)
{
    const QString base = QFileInfo(program).absoluteDir().absoluteFilePath(QStringLiteral(".."));
    // Only add transient fonts to our own runtime, never a system installation.
    for (const auto &dir : {QCoreApplication::applicationDirPath(), QStringLiteral(OFFICE_BINDIR)}) {
        if (QFileInfo(base) == QFileInfo(dir + QStringLiteral("/../LibreOffice")) && QDir(base).mkpath(QStringLiteral("share/fonts/truetype"))) {
            fontDir = QDir::cleanPath(base) + QStringLiteral("/share/fonts/truetype/");
        }
    }
    static const auto assets = catalog();
    static const QHash<QString, QString> aliases = {{QStringLiteral("思源黑体"), QStringLiteral("Source Han Sans SC")},
                                                    {QStringLiteral("思源宋体"), QStringLiteral("Source Han Serif SC")},
                                                    {QStringLiteral("思源黑体cn"), QStringLiteral("Source Han Sans SC")},
                                                    {QStringLiteral("思源宋体cn"), QStringLiteral("Source Han Serif SC")},
                                                    {QStringLiteral("思源黑体sc"), QStringLiteral("Source Han Sans SC")},
                                                    {QStringLiteral("思源宋体sc"), QStringLiteral("Source Han Serif SC")}};
    static const QHash<QString, QString> fallback = {{QStringLiteral("仿宋gb2312"), QStringLiteral("FangSong")},
                                                     {QStringLiteral("楷体gb2312"), QStringLiteral("KaiTi")},
                                                     {QStringLiteral("方正小标宋简体"), QStringLiteral("STZhongsong")},
                                                     {QStringLiteral("方正小标宋gbk"), QStringLiteral("STZhongsong")},
                                                     {QStringLiteral("sourcehansanssc"), QStringLiteral("Microsoft YaHei")},
                                                     {QStringLiteral("sourcehanserifsc"), QStringLiteral("SimSun")},
                                                     {QStringLiteral("aptos"), QStringLiteral("Calibri")},
                                                     {QStringLiteral("aptosdisplay"), QStringLiteral("Calibri Light")}};
    QCryptographicHash env(QCryptographicHash::Sha256);
    QSet<QString> installed;
    for (const auto &family : QFontDatabase::families()) {
        installed.insert(normalized(family));
        env.addData(family.toUtf8());
    }
    QMap<QString, QStringList> local;
    const auto collect = [&](const QDir &dir, const QString &family) {
        for (const auto &file : dir.entryInfoList({QStringLiteral("*.ttf"), QStringLiteral("*.otf"), QStringLiteral("*.ttc")}, QDir::Files | QDir::NoSymLinks)) {
            const auto key = normalized(family.isEmpty() ? file.completeBaseName().section(QLatin1Char('-'), 0, 0) : family);
            local[key].append(file.absoluteFilePath());
        }
    };
    collect(QDir(base + QStringLiteral("/Fonts")), {});
#ifdef Q_OS_WIN
    const QString ms = qEnvironmentVariable("LOCALAPPDATA") + QStringLiteral("/Microsoft/");
    for (const auto &root : {ms + QStringLiteral("FontCache/4/CloudFonts"), ms + QStringLiteral("Office/16.0/CloudFonts")}) {
        for (const auto &folder : QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
            collect(QDir(folder.absoluteFilePath()), folder.fileName());
        }
    }
#endif
    substitutions = QByteArrayLiteral(
        "<item oor:path=\"/org.openoffice.Office.Common/Font/Substitution\"><prop oor:name=\"Replacement\" oor:op=\"fuse\"><value>true</value></prop></item>"
        "<item oor:path=\"/org.openoffice.Office.Common/Font/Substitution/FontPairs\">");
    QByteArray pairs;
    QXmlStreamWriter xml(&pairs);
    auto names = requested(fileName, stop).values();
    names.sort();
    int count = 0;
    int budget = 64 * 1024 * 1024;
    QSet<QString> loaded;
    for (const auto &name : names) {
        const auto original = normalized(name);
        if (stop || installed.contains(original)) {
            continue;
        }
        const auto alias = aliases.value(original, name);
        const auto key = normalized(alias);
        if (!loaded.contains(key) && !installed.contains(key)) {
            for (const auto &file : local.value(key)) {
                if (stage(file)) {
                    loaded.insert(key);
                    env.addData(file.toUtf8());
                    env.addData(QByteArray::number(QFileInfo(file).lastModified().toMSecsSinceEpoch()));
                }
            }
            if (!loaded.contains(key) && !fontDir.isEmpty()) {
                bool licensed = false;
                for (const auto &asset : assets.value(key)) {
                    if (asset.verified()) {
                        if (asset.path.endsWith(QLatin1String(".txt"))) {
                            licensed = true;
                        } else if (licensed && stage(asset.path)) {
                            loaded.insert(key);
                            env.addData(asset.id);
                        }
                    } else if (budget >= asset.size && !qEnvironmentVariableIntValue("ONE_LOOK_OFFLINE")) {
                        budget -= asset.size;
                        asset.enqueue();
                        downloading = true;
                    }
                }
            }
        }
        if (installed.contains(key) || loaded.contains(key)) {
            if (alias != name) {
                replacements.insert(name, alias);
            }
        } else if (fallback.contains(key)) {
            replacements.insert(name, fallback.value(key));
            missing.append(name);
        } else if (assets.contains(key)) {
            missing.append(name);
        }
    }
    for (auto it = replacements.cbegin(); it != replacements.cend(); ++it) {
        pair(xml, count++, it.key(), it.value());
    }
    substitutions += pairs;
    substitutions += "</item>";
    env.addData(substitutions);
    fingerprint = env.result();
}
