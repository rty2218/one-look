// SPDX-License-Identifier: GPL-2.0-or-later
#include "officefonts.h"
#include "fontdownload.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFontDatabase>
#include <QRawFont>
#include <QRegularExpression>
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
    static const QRegularExpression separators(QStringLiteral("[\\s_.-]+"));
    return name.normalized(QString::NormalizationForm_KC).toCaseFolded().remove(separators);
}

using Catalog = QHash<QString, QList<FontAsset>>;

Catalog catalog()
{
    const QString root = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/one-look/office-fonts/");
    Catalog result;
    QFile index(QStringLiteral(":/office/font-catalog.tsv"));
    if (!index.open(QIODevice::ReadOnly)) {
        return {};
    }
    QString base;
    while (!index.atEnd()) {
        const auto line = index.readLine().trimmed();
        if (line.startsWith('@')) {
            base = QStringLiteral("https://raw.githubusercontent.com/") + QString::fromLatin1(line.mid(1)) + QLatin1Char('/');
            continue;
        }
        auto row = line.split('\t');
        if (row.size() < 4 || base.isEmpty()) {
            continue;
        }
        const auto key = QString::fromLatin1(row.takeFirst());
        const QString folder = QString::fromLatin1(row.takeFirst()) + QLatin1Char('/');
        QList<FontAsset> family;
        for (const auto &file : row) {
            const auto fields = file.split(':');
            if (fields.size() != 3) {
                break;
            }
            const auto name = QString::fromLatin1(fields[0]);
            const auto ext = family.isEmpty() ? QStringLiteral("txt") : QFileInfo(name).suffix();
            const QString url = base + (family.isEmpty() ? QString() : folder) + name;
            family.append({url, root + QString::fromLatin1(fields[2]) + QLatin1Char('.') + ext, fields[2], fields[1].toInt()});
        }
        if (family.size() > 1) {
            result.insert(key, family);
        }
    }
    return result;
}

// Prefer the requested static face or a variable font. Avoid pulling every
// weight of a large CJK family just to display one heading.
QList<FontAsset> selectFaces(const QList<FontAsset> &family, const QString &style, const FontHints &hints, bool legacy)
{
    if (family.size() < 2) {
        return {};
    }
    QList<FontAsset> files {family.first()};
    for (int i = 1; i < family.size(); ++i) {
        const auto &asset = family.at(i);
        const auto file = QFileInfo(asset.url).completeBaseName().section(QLatin1Char('['), 0, 0);
        const auto face = normalized(file.section(QLatin1Char('-'), 1));
        if (i == 1 || (!style.isEmpty() && face == style) || ((legacy || hints.bold) && face == QLatin1String("bold")) || ((legacy || hints.italic) && face == QLatin1String("italic")) ||
            ((legacy || (hints.bold && hints.italic)) && face == QLatin1String("bolditalic"))) {
            files.append(asset);
        }
    }
    return files;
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

QString OfficeFonts::substitute(const QString &name, const FontHints &hints, const QMap<QString, QString> &installed)
{
    const auto key = normalized(name);
    // First prefer known metric-compatible families, then use the source
    // document's pitch, family and PANOSE proportions to rank similar faces.
    static const QHash<QString, QString> equivalents = {{QStringLiteral("arial"), QStringLiteral("Liberation Sans")},
                                                        {QStringLiteral("timesnewroman"), QStringLiteral("Liberation Serif")},
                                                        {QStringLiteral("couriernew"), QStringLiteral("Liberation Mono")},
                                                        {QStringLiteral("calibri"), QStringLiteral("Carlito")},
                                                        {QStringLiteral("cambria"), QStringLiteral("Caladea")},
                                                        {QStringLiteral("carlito"), QStringLiteral("Calibri")},
                                                        {QStringLiteral("caladea"), QStringLiteral("Cambria")},
                                                        {QStringLiteral("liberationsans"), QStringLiteral("Arial")},
                                                        {QStringLiteral("liberationserif"), QStringLiteral("Times New Roman")},
                                                        {QStringLiteral("liberationmono"), QStringLiteral("Courier New")},
                                                        {QStringLiteral("aptos"), QStringLiteral("Calibri")},
                                                        {QStringLiteral("aptosdisplay"), QStringLiteral("Calibri Light")},
                                                        {QStringLiteral("helvetica"), QStringLiteral("Arial")},
                                                        {QStringLiteral("helveticaneue"), QStringLiteral("Arial")},
                                                        {QStringLiteral("times"), QStringLiteral("Times New Roman")},
                                                        {QStringLiteral("courier"), QStringLiteral("Courier New")}};
    if (hints.embedded) {
        return {};
    }
    if (!hints.alternate.isEmpty() && installed.contains(normalized(hints.alternate))) {
        return installed.value(normalized(hints.alternate));
    }
    const auto exact = equivalents.value(key);
    if (!exact.isEmpty() && installed.contains(normalized(exact))) {
        return installed.value(normalized(exact));
    }
    const auto contains = [&](std::initializer_list<const char *> terms) {
        for (const auto *term : terms) {
            if (key.contains(QString::fromUtf8(term))) {
                return true;
            }
        }
        return false;
    };
    if (contains({"symbol", "dingbat", "wingding", "webding", "math", "emoji", "icon", "awesome", "符号", "图标", "数学"}) || hints.family == QLatin1String("decorative")) {
        return {}; // Leave symbol encodings and special glyphs to the renderer.
    }
    QStringList choices;
    // A localized name and its English equivalent may both resolve to the
    // same face. Use the name actually reported by the system.
    if (contains({"仿宋", "fangsong", "fzfs"})) {
        choices = QStringLiteral("FangSong|仿宋|STFangsong|华文仿宋|Fangsong SC|Songti SC|SimSun|宋体").split(QLatin1Char('|'));
    } else if (contains({"楷", "手写", "书法", "行书", "行書", "kaiti", "wenkai", "fzkt"})) {
        choices = QStringLiteral("KaiTi|楷体|STKaiti|华文楷体|Kaiti SC|FangSong|仿宋|SimSun|宋体").split(QLatin1Char('|'));
    } else if (contains({"小标宋", "小標宋", "中宋", "fzxbs"})) {
        choices = QStringLiteral("STZhongsong|华文中宋|Songti SC|SimSun|宋体|STSong|华文宋体").split(QLatin1Char('|'));
    } else if (contains({"明朝", "mincho", "serifcjkjp", "serifjp"})) {
        choices = QStringLiteral("Yu Mincho|MS Mincho|游明朝|SimSun|宋体").split(QLatin1Char('|'));
    } else if (contains({"cjkjp", "gothicjp", "sansjp", "メイリオ", "ゴシック"})) {
        choices = QStringLiteral("Yu Gothic|MS Gothic|Meiryo|Microsoft YaHei|微软雅黑").split(QLatin1Char('|'));
    } else if (contains({"cjkkr", "malgun", "gulim", "batang"})) {
        choices = QStringLiteral("Malgun Gothic|Gulim|Batang").split(QLatin1Char('|'));
    } else if (contains({"宋", "明體", "明体", "simsun", "songti", "sourcehanserif", "notoserifsc", "notoseriftc", "notoserifhk", "serifcjk", "mingliu", "fzss"})) {
        choices = QStringLiteral("SimSun|宋体|STSong|华文宋体|NSimSun|新宋体|Songti SC|Noto Serif SC").split(QLatin1Char('|'));
    } else if (contains({"黑", "圆体", "圓體", "苹方", "蘋方", "等线", "pingfang", "heiti", "yahei", "dengxian", "harmonyos", "sourcehansans", "notosanssc", "notosanstc", "notosanshk", "sanscjk", "fzht", "方正", "汉仪"}) ||
               std::any_of(name.cbegin(), name.cend(), [](QChar ch) { return ch.script() == QChar::Script_Han; })) {
        choices = QStringLiteral("Microsoft YaHei|微软雅黑|DengXian|等线|SimHei|黑体|PingFang SC|Heiti SC|Noto Sans SC|SimSun|宋体").split(QLatin1Char('|'));
    }
    if (!choices.isEmpty()) {
        for (const auto &family : choices) {
            if (installed.contains(normalized(family))) {
                return installed.value(normalized(family));
            }
        }
        return {};
    }
    const auto &panose = hints.panose;
    const bool latin = panose.size() == 10 && panose[0] == 2;
    if (hints.fixed || (latin && panose[3] == 9) || contains({"mono", "courier", "console", "code", "typewriter", "fixed"})) {
        choices = QStringLiteral("Consolas|Courier New|Cascadia Mono|Menlo|Monaco|Liberation Mono|DejaVu Sans Mono").split(QLatin1Char('|'));
    } else if (contains({"condensed", "narrow", "compressed"}) || (latin && (panose[3] == 6 || panose[3] == 8))) {
        choices = QStringLiteral("Arial Narrow|Liberation Sans Narrow|Arial|Calibri").split(QLatin1Char('|'));
    } else if (hints.family == QLatin1String("script") || contains({"script", "handwriting", "cursive"})) {
        choices = QStringLiteral("Segoe Script|Comic Sans MS|Segoe Print|Calibri").split(QLatin1Char('|'));
    } else if (hints.family == QLatin1String("roman") || (latin && panose[1] >= 2 && panose[1] <= 10) ||
               (!key.contains(QLatin1String("sans")) && contains({"serif", "times", "roman", "garamond", "baskerville", "bookman", "palatino", "bodoni", "georgia", "minion"}))) {
        choices = QStringLiteral("Times New Roman|Cambria|Georgia|Liberation Serif|Book Antiqua|DejaVu Serif").split(QLatin1Char('|'));
    } else {
        choices = QStringLiteral("Arial|Calibri|Segoe UI|Helvetica Neue|Liberation Sans|Verdana|DejaVu Sans").split(QLatin1Char('|'));
    }
    // A missing roman/sans face can often be matched more closely by a
    // locally installed face outside the standard fallback list.
    if (latin && !hints.fixed && panose[3] != 9 && !contains({"mono", "narrow", "condensed", "script"})) {
        const auto western = QFontDatabase::families(QFontDatabase::Latin);
        for (const auto &family : western) {
            if (!family.startsWith(QLatin1Char('@')) && !QFontDatabase::isFixedPitch(family) && !choices.contains(family)) {
                choices.append(family);
            }
        }
    }
    int bestScore = -1;
    QString best;
    for (const auto &candidate : choices) {
        const auto family = installed.value(normalized(candidate));
        if (family.isEmpty()) {
            continue;
        }
        int score = 0;
        if (latin) {
            // Keep only the ten-byte signature, never whole font tables.
            static thread_local QHash<QString, QByteArray> signatures;
            if (!signatures.contains(family)) {
                const auto face = QRawFont::fromFont(QFont(family));
                signatures.insert(family, face.fontTable("OS/2").mid(32, 10));
            }
            const auto data = signatures.value(family);
            if (data.size() == 10 && data[0] == 2) {
                if (panose[1] > 1 && data[1] > 1 && (panose[1] <= 10) != (data[1] <= 10)) {
                    continue;
                }
                for (int i = 1; i < 10; ++i) {
                    if (panose[i] > 1 && panose[i] == data[i]) {
                        score += i == 3 ? 5 : i == 1 || i == 2 ? 3 : 1;
                    }
                }
            }
        }
        if (score > bestScore) {
            best = family;
            bestScore = score;
        }
    }
    return best;
}

#ifdef Q_OS_MACOS
// Mirror only the directory chain leading to the private font lookup folder.
// All other Office resources are read through symlinks. Never change a signed
// bundle or install document fonts into the user's system-wide font library.
static bool makeFontOverlay(const QString &contents, const QString &overlay)
{
    const QStringList chain{QStringLiteral("Resources"), QStringLiteral("fonts"), QStringLiteral("truetype")};
    QString source = contents;
    QString target = overlay;
    for (int depth = 0; depth <= chain.size(); ++depth) {
        if (!QDir().mkpath(target)) {
            return false;
        }
        const auto entries = QDir(source).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
        for (const auto &entry : entries) {
            if (depth < chain.size() && entry.fileName() == chain[depth]) {
                continue;
            }
            if (!QFile::link(entry.absoluteFilePath(), QDir(target).filePath(entry.fileName()))) {
                return false;
            }
        }
        if (depth < chain.size()) {
            source = QDir(source).filePath(chain[depth]);
            target = QDir(target).filePath(chain[depth]);
        }
    }
    return true;
}
#endif

void OfficeFonts::resolve(const QString &fileName, const QString &program, const std::atomic_bool &stop)
{
    const QString base = QFileInfo(program).absoluteDir().absoluteFilePath(QStringLiteral(".."));
#ifdef Q_OS_MACOS
    const auto overlay = QFileInfo(fileName).absoluteDir().filePath(QStringLiteral("brand"));
    if (QFileInfo(QDir::cleanPath(base)).fileName() == QLatin1String("Contents") && makeFontOverlay(QDir::cleanPath(base), overlay)) {
        privateBrand = overlay;
        fontDir = QDir(overlay).filePath(QStringLiteral("Resources/fonts/truetype/"));
    }
#else
    // Only add transient fonts to our own runtime, never a system installation.
    QStringList bins{QCoreApplication::applicationDirPath()};
#ifdef OFFICE_BINDIR
    bins << QStringLiteral(OFFICE_BINDIR);
#endif
    for (const auto &dir : bins) {
        if (QFileInfo(base) == QFileInfo(dir + QStringLiteral("/../LibreOffice")) && QDir(base).mkpath(QStringLiteral("share/fonts/truetype"))) {
            fontDir = QDir::cleanPath(base) + QStringLiteral("/share/fonts/truetype/");
        }
    }
#endif
    static const auto assets = catalog();
    static const QHash<QString, QString> aliases = {{QStringLiteral("思源黑体"), QStringLiteral("Source Han Sans SC")},
                                                    {QStringLiteral("思源宋体"), QStringLiteral("Source Han Serif SC")},
                                                    {QStringLiteral("思源黑体cn"), QStringLiteral("Source Han Sans SC")},
                                                    {QStringLiteral("思源宋体cn"), QStringLiteral("Source Han Serif SC")},
                                                    {QStringLiteral("思源黑体sc"), QStringLiteral("Source Han Sans SC")},
                                                    {QStringLiteral("思源宋体sc"), QStringLiteral("Source Han Serif SC")},
                                                    {QStringLiteral("思源黑體"), QStringLiteral("Source Han Sans TC")},
                                                    {QStringLiteral("思源宋體"), QStringLiteral("Source Han Serif TC")},
                                                    {QStringLiteral("霞鹜文楷"), QStringLiteral("LXGW WenKai")},
                                                    {QStringLiteral("霞鹜文楷gb"), QStringLiteral("LXGW WenKai GB")},
                                                    {QStringLiteral("霞鶩文楷"), QStringLiteral("LXGW WenKai TC")},
                                                    {QStringLiteral("霞鹜文楷等宽"), QStringLiteral("LXGW WenKai Mono")},
                                                    {QStringLiteral("霞鹜文楷等宽gb"), QStringLiteral("LXGW WenKai Mono GB")},
                                                    {QStringLiteral("站酷小薇体"), QStringLiteral("ZCOOL XiaoWei")},
                                                    {QStringLiteral("站酷快乐体"), QStringLiteral("ZCOOL KuaiLe")},
                                                    {QStringLiteral("站酷庆科黄油体"), QStringLiteral("ZCOOL QingKe HuangYou")},
                                                    {QStringLiteral("马善政毛笔楷书"), QStringLiteral("Ma Shan Zheng")}};
    QCryptographicHash env(QCryptographicHash::Sha256);
    QMap<QString, QString> installed;
    for (const auto &family : QFontDatabase::families()) {
        installed.insert(normalized(family), family);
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
    QMap<QString, FontHints> hints;
    auto names = requested(fileName, stop, &hints).values();
    names.sort();
    int count = 0;
    int budget = 192 * 1024 * 1024;
    QSet<QByteArray> scheduled;
    QSet<QString> files;
    static const QRegularExpression variant(QStringLiteral("(?:[ _-]?)(extrabold|extralight|semibold|semilight|demibold|bolditalic|italic|bold|regular|medium|light|black|thin|heavy)$"), QRegularExpression::CaseInsensitiveOption);
    QSet<QString> loaded;
    for (const auto &name : names) {
        const auto original = normalized(name);
        if (stop) {
            return;
        }
        const auto hint = hints.value(name);
        if (hint.embedded || installed.contains(original) || QFontDatabase::hasFamily(name)) {
            continue;
        }
        auto alias = aliases.value(original, name);
        auto key = normalized(alias);
        QString style;
        const auto match = variant.match(alias);
        if (!assets.contains(key) && !local.contains(key) && match.hasMatch()) {
            const auto baseName = alias.left(match.capturedStart()).trimmed();
            const auto family = aliases.value(normalized(baseName), baseName);
            const auto familyKey = normalized(family);
            if (assets.contains(familyKey) || local.contains(familyKey) || installed.contains(familyKey)) {
                style = normalized(match.captured(1));
                alias = family;
                key = familyKey;
            }
        }
        if (!loaded.contains(key) && !installed.contains(key)) {
            for (const auto &file : local.value(key)) {
                if (stage(file)) {
                    loaded.insert(key);
                    env.addData(file.toUtf8());
                    env.addData(QByteArray::number(QFileInfo(file).lastModified().toMSecsSinceEpoch()));
                }
            }
        }
        if (!installed.contains(key) && !local.contains(key) && !fontDir.isEmpty()) {
            bool licensed = false;
            for (const auto &asset : selectFaces(assets.value(key), style, hint, !fileName.endsWith(QLatin1Char('x')))) {
                if (stop) {
                    return;
                }
                if (asset.verified()) {
                    if (asset.path.endsWith(QLatin1String(".txt"))) {
                        licensed = true;
                    } else if (licensed && !files.contains(asset.path) && stage(asset.path)) {
                        files.insert(asset.path);
                        loaded.insert(key);
                        env.addData(asset.id);
                    }
                } else if (budget >= asset.size && !scheduled.contains(asset.id) && !qEnvironmentVariableIntValue("ONE_LOOK_OFFLINE")) {
                    budget -= asset.size;
                    scheduled.insert(asset.id);
                    downloads.append(asset);
                }
            }
        }
        if (installed.contains(key) || loaded.contains(key)) {
            if (alias != name) {
                replacements.insert(name, alias);
            }
        } else {
            const auto replacement = substitute(name, hint, installed);
            if (!replacement.isEmpty() && normalized(replacement) != original) {
                replacements.insert(name, replacement);
                missing.append(name);
            }
        }
    }
    for (auto it = replacements.cbegin(); it != replacements.cend(); ++it) {
        pair(xml, count++, it.key(), it.value());
    }
    substitutions += pairs;
    substitutions += "</item>";
    env.addData(substitutions);
#ifdef Q_OS_MACOS
    if (staged.isEmpty()) {
        privateBrand.clear();
    }
#endif
    fingerprint = env.result();
}
