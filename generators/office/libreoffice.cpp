// SPDX-License-Identifier: GPL-2.0-or-later
#include "libreoffice.h"

#include <KLocalizedString>
#include <QApplication>
#include <QDir>
#include <QDomDocument>
#include <QEventLoop>
#include <QProgressDialog>
#include <QStandardPaths>
#include <QTimer>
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
    for (const auto &dir : {QCoreApplication::applicationDirPath(), QStringLiteral(OFFICE_BINDIR)}) {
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
    locations << QStringLiteral("/Applications/LibreOffice.app/Contents/MacOS");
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
static bool preserveEquationPictures(const QString &copy)
{
    QByteArray updated; // Must outlive the libzip buffer, including on error.
    std::unique_ptr<zip_t, decltype(&zip_discard)> zip(zip_open(copy.toUtf8().constData(), 0, nullptr), zip_discard);
    if (!zip || zip_name_locate(zip.get(), "_xmlsignatures/origin.sigs", 0) >= 0) {
        return true;
    }
    zip_stat_t info;
    if (zip_stat(zip.get(), "word/document.xml", 0, &info) != 0 || info.size > 16 * 1024 * 1024) {
        return true;
    }
    QByteArray xml(info.size, Qt::Uninitialized);
    {
        std::unique_ptr<zip_file_t, decltype(&zip_fclose)> file(zip_fopen_index(zip.get(), info.index, 0), zip_fclose);
        if (!file || zip_fread(file.get(), xml.data(), info.size) != xml.size()) {
            return true;
        }
    }
    QDomDocument doc;
    if (xml.contains("<!DOCTYPE") || !xml.contains("<m:oMath") || !xml.contains("<w:drawing") || !doc.setContent(xml, QDomDocument::ParseOption::PreserveSpacingOnlyNodes)) {
        return true;
    }
    const auto drawings = doc.elementsByTagName(QStringLiteral("w:drawing"));
    bool changed = false;
    // Walk backwards to preserve order when several pictures share an equation.
    for (int i = drawings.count() - 1; i >= 0; --i) {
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
    if (!changed) {
        return true;
    }
    updated = doc.toByteArray(-1);
    auto *source = zip_source_buffer(zip.get(), updated.constData(), updated.size(), 0);
    if (!source) {
        return false;
    }
    if (zip_file_replace(zip.get(), info.index, source, 0) != 0) {
        zip_source_free(source);
        return false;
    }
    if (zip_close(zip.get()) != 0) {
        return false;
    }
    zip.release(); // zip_close freed the handle.
    return true;
}
#endif

bool LibreOffice::prepare(const QString &fileName)
{
    if (!m_dir.isValid() || program().isEmpty()) {
        return false;
    }
    setWorkingDirectory(m_dir.path());
    m_input = m_dir.filePath(QStringLiteral("document.") + QFileInfo(fileName).suffix().toLower());
    if (!QFile::copy(fileName, m_input) || !QDir(m_dir.path()).mkpath(QStringLiteral("profile/user"))) {
        return false;
    }
#ifdef HAVE_OFFICE_LIBZIP
    if (m_input.endsWith(QLatin1String(".docx"))) {
        // The original may have a read-only attribute. Only modify our private copy.
        QFile::setPermissions(m_input, QFile::permissions(m_input) | QFileDevice::WriteOwner);
        if (!preserveEquationPictures(m_input)) {
            return false;
        }
    }
#endif
    // Use the same restrictions for PDF export and interactive viewing.
    static const QByteArray settings = QByteArrayLiteral(R"xml(<?xml version="1.0" encoding="UTF-8"?>
<oor:items xmlns:oor="http://openoffice.org/2001/registry">
 <item oor:path="/org.openoffice.Office.Common/Security/Scripting">
  <prop oor:name="DisableMacrosExecution" oor:op="fuse"><value>true</value></prop>
  <prop oor:name="DisableOLEAutomation" oor:op="fuse"><value>true</value></prop>
  <prop oor:name="BlockUntrustedRefererLinks" oor:op="fuse"><value>true</value></prop>
 </item>
 <item oor:path="/org.openoffice.Office.Calc/Content/Update">
  <prop oor:name="Link" oor:op="fuse"><value>1</value></prop>
 </item>
</oor:items>)xml");
    QFile profile(m_dir.filePath(QStringLiteral("profile/user/registrymodifications.xcu")));
    return profile.open(QIODevice::WriteOnly) && profile.write(settings) == settings.size() && profile.flush();
}

bool LibreOffice::launch(QStringList options)
{
    const auto profile = QUrl::fromLocalFile(m_dir.filePath(QStringLiteral("profile"))).toString(QUrl::FullyEncoded);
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
        SetInformationJobObject(m_job, JobObjectExtendedLimitInformation, &info, sizeof(info));
        if (HANDLE child = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, processId())) {
            AssignProcessToJobObject(m_job, child);
            CloseHandle(child);
        }
    }
#endif
    return true;
}

QByteArray LibreOffice::render(const QString &filter)
{
    if (!launch({QStringLiteral("--headless"), QStringLiteral("--convert-to"), filter, QStringLiteral("--outdir"), QDir::toNativeSeparators(m_dir.path())})) {
        return {};
    }
    QProgressDialog progress(i18n("Opening Office document…"), i18n("Cancel"), 0, 0);
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setMinimumDuration(1000);
    QEventLoop loop;
    connect(this, &QProcess::finished, &loop, &QEventLoop::quit);
    connect(&progress, &QProgressDialog::canceled, this, &QProcess::kill);
    QTimer::singleShot(120000, this, &QProcess::kill);
    progress.setValue(0);
    if (state() != NotRunning) {
        loop.exec();
    }
    QFile pdf(m_dir.filePath(QStringLiteral("document.pdf")));
    if (exitStatus() != NormalExit || exitCode() != 0 || !pdf.open(QIODevice::ReadOnly)) {
        return {};
    }
    return pdf.readAll();
}

bool LibreOffice::view(int slide)
{
    return launch({slide > 0 ? QStringLiteral("--show=%1").arg(slide) : QStringLiteral("--view")});
}
