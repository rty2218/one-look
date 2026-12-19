// SPDX-License-Identifier: GPL-2.0-or-later
#include "../common/pdflayoutgenerator.h"

#include <KLocalizedString>
#include <KPluginFactory>
#include <QApplication>
#include <QEventLoop>
#include <QFileInfo>
#include <QProcess>
#include <QProgressDialog>
#include <QTimer>

class RichMarkdown : public PdfLayoutGenerator
{
    Q_OBJECT
    Q_INTERFACES(Okular::Generator)

public:
    using PdfLayoutGenerator::PdfLayoutGenerator;

    bool loadDocument(const QString &fileName, QList<Okular::Page *> &pages) override;
};

K_PLUGIN_CLASS_WITH_JSON(RichMarkdown, "richmarkdown.json")

static QByteArray renderMarkdown(const QString &fileName)
{
#ifdef Q_OS_MACOS
    QString renderer = QCoreApplication::applicationDirPath() + QStringLiteral("/../Resources/okular-markdown/render.mjs");
    QString node = QCoreApplication::applicationDirPath() + QStringLiteral("/../Helpers/node");
#else
    QString renderer = QCoreApplication::applicationDirPath() + QStringLiteral("/okular-markdown/render.mjs");
    QString node = QCoreApplication::applicationDirPath() + QStringLiteral("/okular-markdown/node.exe");
#endif
#ifdef MARKDOWN_BINDIR
    if (!QFileInfo::exists(renderer)) {
        renderer = QStringLiteral(MARKDOWN_BINDIR "/okular-markdown/render.mjs");
    }
    if (!QFileInfo::exists(node)) {
        node = QStringLiteral(MARKDOWN_NODE);
    }
#endif
    if (!QFileInfo::exists(renderer) || !QFileInfo::exists(node)) {
        return {};
    }
    QProcess child;
    child.setWorkingDirectory(QFileInfo(renderer).absolutePath());
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("NODE_OPTIONS"));
    env.remove(QStringLiteral("NODE_PATH"));
    child.setProcessEnvironment(env);
    child.start(node, {renderer, QFileInfo(fileName).absoluteFilePath()}, QIODevice::ReadOnly);
    if (!child.waitForStarted(5000)) {
        return {};
    }
    QProgressDialog progress(i18n("Rendering Markdown…"), i18n("Use basic rendering"), 0, 0);
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setMinimumDuration(1200);
    QEventLoop loop;
    QObject::connect(&child, &QProcess::finished, &loop, &QEventLoop::quit);
    QObject::connect(&progress, &QProgressDialog::canceled, &child, &QProcess::kill);
    QTimer::singleShot(120000, &child, &QProcess::kill);
    progress.setValue(0);
    if (child.state() != QProcess::NotRunning) {
        loop.exec();
    }
    if (child.exitStatus() != QProcess::NormalExit || child.exitCode() != 0) {
        qWarning() << "Markdown layout failed:" << child.readAllStandardError().left(1000);
        return {};
    }
    return child.readAllStandardOutput();
}

bool RichMarkdown::loadDocument(const QString &fileName, QList<Okular::Page *> &pages)
{
    if (loadLayout(renderMarkdown(fileName), pages)) {
        return true;
    }
    Q_EMIT warning(i18n("Using basic Markdown rendering."), 4000);
    return false; // Okular will retry with the Discount generator.
}

#include "richmarkdown.moc"
