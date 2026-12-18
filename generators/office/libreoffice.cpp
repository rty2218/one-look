// SPDX-License-Identifier: GPL-2.0-or-later
#include "libreoffice.h"

#include <KLocalizedString>
#include <QApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDomDocument>
#include <QElapsedTimer>
#include <QLocale>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>

#ifdef HAVE_OFFICE_LIBZIP
#include <zip.h>
#endif

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

QString LibreOffice::executable()
{
    const QString overridePath = qEnvironmentVariable("ONE_LOOK_SOFFICE");
    if (!overridePath.isEmpty()) {
        const QFileInfo file(overridePath);
        return file.isAbsolute() && file.isFile() && file.isExecutable() ? file.absoluteFilePath() : QString();
    }
    QStringList locations;
    QStringList bins{QCoreApplication::applicationDirPath()};
#ifdef OFFICE_BINDIR
    bins << QStringLiteral(OFFICE_BINDIR);
#endif
    for (const auto &dir : bins) {
        locations << QDir(dir).absoluteFilePath(QStringLiteral("../LibreOffice/program"));
    }
#ifdef Q_OS_WIN
    for (const auto &base : {"ProgramW6432", "ProgramFiles", "ProgramFiles(x86)"}) {
        const auto root = qEnvironmentVariable(base);
        if (!root.isEmpty()) {
            locations << root + QStringLiteral("/LibreOffice/program");
        }
    }
#elif defined(Q_OS_MACOS)
    locations << QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(QStringLiteral("../Helpers/LibreOffice.app/Contents/MacOS"))
              << QStringLiteral("/Applications/LibreOffice.app/Contents/MacOS");
#endif
#ifdef Q_OS_WIN
    const auto name = QStringLiteral("soffice.exe");
#else
    const auto name = QStringLiteral("soffice");
#endif
    const auto installed = QStandardPaths::findExecutable(name, locations);
    return installed.isEmpty() ? QStandardPaths::findExecutable(name) : installed;
}

LibreOffice::LibreOffice(QObject *parent)
    : QProcess(parent)
{
    setProgram(executable());
    setStandardOutputFile(QProcess::nullDevice());
    setStandardErrorFile(QProcess::nullDevice());
    // Do not load the reader's Qt plugins in a different Qt installation.
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("QT_PLUGIN_PATH"));
    env.remove(QStringLiteral("QML_IMPORT_PATH"));
    setProcessEnvironment(env);
}

LibreOffice::~LibreOffice()
{
#ifdef Q_OS_WIN
    if (m_job) {
        CloseHandle(m_job);
    }
#endif
    if (state() != NotRunning) {
        kill();
        waitForFinished(5000);
    }
}

#ifdef HAVE_OFFICE_LIBZIP
// Writer drops drawings inside Office Math runs. Preserve these as inline
// pictures next to the equation in the private copy, leaving other runs intact.
static bool preserveEquationPictures(QDomDocument &doc, const std::atomic_bool &stop)
{
    const auto drawings = doc.elementsByTagName(QStringLiteral("w:drawing"));
    bool changed = false;
    if (drawings.count() > 2048) {
        return false;
    }
    // Walk backwards to preserve order when several pictures share an equation.
    for (int i = drawings.count() - 1; i >= 0 && !stop; --i) {
        auto drawing = drawings.at(i);
        auto run = drawing.parentNode();
        if (run.nodeName() != QLatin1String("m:r")) {
            continue;
        }
        auto equation = run.parentNode();
        while (!equation.isNull() && equation.nodeName() != QLatin1String("m:oMath")) {
            equation = equation.parentNode();
        }
        if (equation.parentNode().nodeName() == QLatin1String("m:oMathPara")) {
            equation = equation.parentNode();
        }
        auto paragraph = equation.parentNode();
        if (paragraph.nodeName() == QLatin1String("w:p")) {
            auto picture = doc.createElement(QStringLiteral("w:r"));
            picture.appendChild(drawing);
            paragraph.insertAfter(picture, equation);
            changed = true;
        }
    }
    return changed;
}

// Some PowerPoint runs specify a CJK font only as a:latin. Give Impress
// the corresponding East Asian face without overriding an explicit a:ea.
static bool applyFontNames(QDomDocument &doc, const QMap<QString, QString> &replacements, bool slides)
{
    const auto nodes = doc.elementsByTagName(slides ? QStringLiteral("a:latin") : QStringLiteral("name"));
    const auto key = slides ? QStringLiteral("typeface") : QStringLiteral("val");
    bool changed = false;
    QList<QDomElement> latin;
    for (int i = 0; i < nodes.count(); ++i) {
        const auto font = nodes.at(i).toElement();
        const auto parent = font.parentNode().nodeName();
        if ((slides ? parent == QLatin1String("a:rPr") : parent == QLatin1String("font")) && replacements.contains(font.attribute(key))) {
            latin.append(font);
        }
    }
    for (auto font : latin) {
        const auto original = font.attribute(key);
        const auto target = replacements.value(original);
        font.setAttribute(key, target);
        changed = true;
        if (slides && !original.isEmpty() && original.at(0).script() == QChar::Script_Han && font.parentNode().firstChildElement(QStringLiteral("a:ea")).isNull()) {
            auto ea = doc.createElement(QStringLiteral("a:ea"));
            ea.setAttribute(key, target);
            font.parentNode().insertAfter(ea, font);
        }
    }
    return changed;
}

static bool adaptSnapshot(const QString &copy, const OfficeFonts &fonts, const std::atomic_bool &stop)
{
    const auto ext = QFileInfo(copy).suffix();
    const bool word = ext == QLatin1String("docx");
    const bool slides = ext == QLatin1String("pptx");
    if (!word && (fonts.replacements.isEmpty() || (!slides && ext != QLatin1String("xlsx")))) {
        return true;
    }
    QList<QByteArray> buffers; // Must outlive libzip, including on error.
    std::unique_ptr<zip_t, decltype(&zip_discard)> zip(zip_open(copy.toUtf8().constData(), 0, nullptr), zip_discard);
    if (!zip || zip_name_locate(zip.get(), "_xmlsignatures/origin.sigs", 0) >= 0) {
        return true;
    }
    int budget = 16 * 1024 * 1024;
    const auto entries = qMin<zip_int64_t>(zip_get_num_entries(zip.get(), 0), 50000);
    for (int i = 0; i < entries && budget && !stop; ++i) {
        const QByteArray name(zip_get_name(zip.get(), i, 0));
        if (word ? name != "word/document.xml" : slides ? !name.startsWith("ppt/slides/slide") || !name.endsWith(".xml") : name != "xl/styles.xml") {
            continue;
        }
        zip_stat_t info;
        if (zip_stat_index(zip.get(), i, 0, &info) != 0 || info.size > unsigned(budget)) {
            continue;
        }
        budget -= info.size;
        QByteArray xml(info.size, Qt::Uninitialized);
        {
            std::unique_ptr<zip_file_t, decltype(&zip_fclose)> file(zip_fopen_index(zip.get(), i, 0), zip_fclose);
            if (!file || zip_fread(file.get(), xml.data(), info.size) != xml.size()) {
                continue;
            }
        }
        QDomDocument doc;
        if (xml.contains("<!DOCTYPE") || (word && (!xml.contains("<m:oMath") || !xml.contains("<w:drawing"))) || !doc.setContent(xml, QDomDocument::ParseOption::PreserveSpacingOnlyNodes)) {
            continue;
        }
        if (!(word ? preserveEquationPictures(doc, stop) : applyFontNames(doc, fonts.replacements, slides))) {
            continue;
        }
        buffers.append(doc.toByteArray(-1));
        const auto &updated = buffers.constLast();
        auto *source = zip_source_buffer(zip.get(), updated.constData(), updated.size(), 0);
        if (!source) {
            return false;
        }
        if (zip_file_replace(zip.get(), i, source, 0) != 0) {
            zip_source_free(source);
            return false;
        }
    }
    if (buffers.isEmpty() || stop) {
        return !stop;
    }
    if (zip_close(zip.get()) != 0) {
        return false;
    }
    zip.release(); // zip_close freed the handle.
    return true;
}
#endif

bool LibreOffice::prepare(const QString &fileName, const std::atomic_bool &stop)
{
    if (!m_dir.isValid() || program().isEmpty()) {
        return false;
    }
    setWorkingDirectory(m_dir.path());
    m_input = m_dir.filePath(QStringLiteral("document.") + QFileInfo(fileName).suffix().toLower());
    QFile input(fileName);
    QFile output(m_input);
    if (!input.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly) || !QDir(m_dir.path()).mkpath(QStringLiteral("profile/user"))) {
        return false;
    }
    const auto free = QStorageInfo(m_dir.path()).bytesAvailable();
    const auto size = input.size();
    if (free >= 0 && free < size + 64 * 1024 * 1024) {
        return false;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray chunk(1024 * 1024, Qt::Uninitialized);
    while (!input.atEnd()) {
        const auto n = input.read(chunk.data(), chunk.size());
        if (stop || n <= 0 || output.write(chunk.constData(), n) != n) {
            return false;
        }
        hash.addData(QByteArrayView(chunk.constData(), n));
    }
    if (!output.flush() || output.size() != size || stop) {
        return false;
    }
    output.close();
    input.close();
    m_hash = hash.result();
    fonts.resolve(m_input, program(), stop);
    if (stop) {
        return false;
    }
#ifdef HAVE_OFFICE_LIBZIP
    if (!adaptSnapshot(m_input, fonts, stop)) {
        return false;
    }
#endif
    // Use the same restrictions for PDF export and interactive viewing.
    const QByteArray settings = QByteArrayLiteral(R"xml(<?xml version="1.0" encoding="UTF-8"?>
<oor:items xmlns:oor="http://openoffice.org/2001/registry">
 <item oor:path="/org.openoffice.Office.Common/Security/Scripting">
  <prop oor:name="DisableMacrosExecution" oor:op="fuse"><value>true</value></prop>
  <prop oor:name="DisableOLEAutomation" oor:op="fuse"><value>true</value></prop>
  <prop oor:name="BlockUntrustedRefererLinks" oor:op="fuse"><value>true</value></prop>
 </item>
 <item oor:path="/org.openoffice.Office.Calc/Content/Update">
  <prop oor:name="Link" oor:op="fuse"><value>1</value></prop>
 </item>
)xml") + fonts.substitutions +
        "</oor:items>";
    QFile profile(m_dir.filePath(QStringLiteral("profile/user/registrymodifications.xcu")));
    return profile.open(QIODevice::WriteOnly) && profile.write(settings) == settings.size() && profile.flush();
}

bool LibreOffice::launch(QStringList options)
{
    const auto profile = QUrl::fromLocalFile(m_dir.filePath(QStringLiteral("profile"))).toString(QUrl::FullyEncoded);
    if (!fonts.privateBrand.isEmpty()) {
        options.prepend(QStringLiteral("-env:BRAND_BASE_DIR=") + QUrl::fromLocalFile(fonts.privateBrand).toString(QUrl::FullyEncoded));
    }
    options.prepend(QStringLiteral("--norestore"));
    options.prepend(QStringLiteral("--nologo"));
    options.prepend(QStringLiteral("-env:UserInstallation=") + profile);
    options.append(QDir::toNativeSeparators(m_input));
    setArguments(options);
    start(QIODevice::ReadOnly);
    if (!waitForStarted(5000)) {
        return false;
    }
#ifdef Q_OS_WIN
    // soffice.exe launches soffice.bin. Kill both on cancellation or shutdown.
    m_job = CreateJobObjectW(nullptr, nullptr);
    if (m_job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info {};
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (options.contains(QStringLiteral("--headless"))) {
            MEMORYSTATUSEX memory {};
            memory.dwLength = sizeof(memory);
            if (GlobalMemoryStatusEx(&memory)) {
                info.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_JOB_MEMORY;
                info.JobMemoryLimit = qBound<quint64>(512ULL << 20, memory.ullAvailPhys / 2, 4ULL << 30);
            }
        }
        SetInformationJobObject(m_job, JobObjectExtendedLimitInformation, &info, sizeof(info));
        if (HANDLE child = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, processId())) {
            AssignProcessToJobObject(m_job, child);
            CloseHandle(child);
        }
    }
#endif
    return true;
}

QByteArray LibreOffice::cacheKey(const QString &filter) const
{
    QCryptographicHash key(QCryptographicHash::Sha256);
    key.addData("office-preview-v3");
    key.addData(m_hash);
    key.addData(fonts.fingerprint);
    key.addData(filter.toUtf8());
    key.addData(QFileInfo(m_input).suffix().toUtf8());
    key.addData(program().toUtf8());
    key.addData(QByteArray::number(QFileInfo(program()).lastModified().toMSecsSinceEpoch()));
    key.addData(QLocale::system().name().toUtf8());
    return key.result();
}

bool LibreOffice::render(const QString &filter, const QString &directory, const std::atomic_bool &stop)
{
    if (stop || !launch({QStringLiteral("--headless"), QStringLiteral("--convert-to"), filter, QStringLiteral("--outdir"), QDir::toNativeSeparators(directory)})) {
        return false;
    }
    QElapsedTimer elapsed;
    elapsed.start();
    const QString path = QDir(directory).filePath(QStringLiteral("document.pdf"));
    while (state() != NotRunning) {
        if (stop || elapsed.hasExpired(300000) || QFileInfo(path).size() > 1024LL * 1024 * 1024) {
            kill();
            return false;
        }
        waitForFinished(100);
    }
    return !stop && exitStatus() == NormalExit && exitCode() == 0 && QFileInfo(path).size() > 0 && QFileInfo(path).size() <= 1024LL * 1024 * 1024;
}

bool LibreOffice::view(int slide)
{
    return launch({slide > 0 ? QStringLiteral("--show=%1").arg(slide) : QStringLiteral("--view")});
}
