// SPDX-License-Identifier: GPL-2.0-or-later
#include "../common/pdflayoutgenerator.h"
#include "libreoffice.h"
#include "previewcache.h"
#include <core/page.h>

#include <KLocalizedString>
#include <KPluginFactory>
#include <QAction>
#include <QApplication>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QProgressDialog>
#include <QStandardPaths>
#include <QtConcurrent/QtConcurrentRun>

// Generator::loadDocument is synchronous. Keep the GUI event loop alive
// for repainting and cancellation while a worker owns the entire conversion.
static bool runWithProgress(std::function<bool(const std::atomic_bool &)> work)
{
    std::atomic_bool stop = false;
    QProgressDialog progress(i18n("Opening Office document…"), i18n("Cancel"), 0, 0);
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setMinimumDuration(0);
    QEventLoop loop;
    QFutureWatcher<bool> watcher;
    QObject::connect(&watcher, &QFutureWatcher<bool>::finished, &loop, &QEventLoop::quit);
    QObject::connect(&progress, &QProgressDialog::canceled, &loop, [&]() { stop = true; });
    watcher.setFuture(QtConcurrent::run([&]() { return work(stop); }));
    progress.setValue(0);
    if (!watcher.isFinished()) {
        loop.exec();
    }
    if (!watcher.isFinished()) {
        stop = true;
    }
    watcher.waitForFinished();
    return !stop && watcher.result();
}

class OfficeGenerator : public PdfLayoutGenerator
{
    Q_OBJECT
    Q_INTERFACES(Okular::Generator)

public:
    OfficeGenerator(QObject *parent, const QVariantList &args)
        : PdfLayoutGenerator(parent, args)
    {
        connect(m_view, &QAction::triggered, this, &OfficeGenerator::openInteractive);
    }

    bool loadDocument(const QString &fileName, QList<Okular::Page *> &pages) override;
    bool doCloseDocument() override;
    QVariant metaData(const QString &key, const QVariant &option) const override;

private:
    void openInteractive();
    QString m_source;
    QAction *const m_view = new QAction(this);
    bool m_slides = false;
    bool m_cacheHit = false;
    std::unique_ptr<QTemporaryDir> m_preview;
};

K_PLUGIN_CLASS_WITH_JSON(OfficeGenerator, "office.json")

bool OfficeGenerator::loadDocument(const QString &fileName, QList<Okular::Page *> &pages)
{
    const auto ext = QFileInfo(fileName).suffix().toLower();
    QString filter;
    m_slides = ext == QLatin1String("ppt") || ext == QLatin1String("pptx");
    if (m_slides) {
        // Keep page numbers aligned with Impress when starting at a later slide.
        filter = QStringLiteral(R"(pdf:impress_pdf_Export:{"ExportHiddenSlides":{"type":"boolean","value":"true"}})");
        m_view->setText(i18n("Play from Current Slide"));
        m_view->setToolTip(i18n("Play animations and transitions in LibreOffice Impress"));
        m_view->setIcon(QIcon::fromTheme(QStringLiteral("media-playback-start")));
    } else if (ext == QLatin1String("xls") || ext == QLatin1String("xlsx")) {
        // SinglePageSheets also publishes hidden worksheets. Preserve print settings instead.
        filter = QStringLiteral("pdf:calc_pdf_Export");
        m_view->setText(i18n("View Cells and Formulas"));
        m_view->setToolTip(i18n("Browse the full workbook in LibreOffice Calc (read-only)"));
        m_view->setIcon(QIcon::fromTheme(QStringLiteral("x-office-spreadsheet")));
    } else if (ext == QLatin1String("doc") || ext == QLatin1String("docx")) {
        filter = QStringLiteral("pdf:writer_pdf_Export");
        m_view->setText(i18n("View in Writer"));
        m_view->setToolTip(i18n("Open a read-only copy in LibreOffice Writer"));
        m_view->setIcon(QIcon::fromTheme(QStringLiteral("x-office-document")));
    } else {
        return false;
    }

    if (LibreOffice::executable().isEmpty()) {
        Q_EMIT error(i18n("Install LibreOffice or set ONE_LOOK_SOFFICE to the full path of soffice."), -1);
        return false;
    }
    m_cacheHit = false;
    m_preview = std::make_unique<QTemporaryDir>();
    QList<Okular::Page *> prepared;
    QStringList missing;
    bool downloading = false;
    const bool ok = m_preview->isValid() && runWithProgress([&](const std::atomic_bool &stop) {
                        LibreOffice office;
                        if (!office.prepare(fileName, stop)) {
                            return false;
                        }
                        missing = office.fonts.missing;
                        downloading = office.fonts.downloading;
                        const auto key = office.cacheKey(filter);
                        const auto pdf = m_preview->filePath(QStringLiteral("document.pdf"));
                        PreviewCache cache(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/office"));
                        if (cache.restore(key, pdf, stop) && loadLayoutFile(pdf, prepared, stop)) {
                            m_cacheHit = true;
                            return true;
                        }
                        QFile::remove(pdf);
                        if (!office.render(filter, m_preview->path(), stop) || !loadLayoutFile(pdf, prepared, stop)) {
                            return false;
                        }
                        cache.store(key, pdf, stop);
                        return true;
                    });
    if (!ok) {
        qDeleteAll(prepared);
        doCloseDocument();
        Q_EMIT error(i18n("LibreOffice could not preview this file. It may be damaged or password-protected, or conversion was interrupted."), -1);
        return false;
    }
    pages = std::move(prepared);
    m_source = fileName;
    if (downloading) {
        Q_EMIT notice(i18n("Downloading missing fonts in the background. Reload to apply them."), 6000);
    } else if (!missing.isEmpty()) {
        Q_EMIT notice(i18n("Using substitute fonts for %1.", missing.mid(0, 5).join(QStringLiteral(", "))), 6000);
    }
    return true;
}

void OfficeGenerator::openInteractive()
{
    if (m_source.isEmpty()) {
        return;
    }
    LibreOffice *office = nullptr;
    const bool ready = runWithProgress([&](const std::atomic_bool &stop) {
        auto prepared = std::make_unique<LibreOffice>();
        if (!prepared->prepare(m_source, stop)) {
            return false;
        }
        prepared->moveToThread(qApp->thread());
        office = prepared.release();
        return true;
    });
    if (!ready) {
        delete office;
        return;
    }
    office->setParent(qApp);
    connect(office, &QProcess::finished, office, &QObject::deleteLater);
    connect(office, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        if (code != 0 || status != QProcess::NormalExit) {
            Q_EMIT warning(i18n("LibreOffice could not open the interactive view."), 5000);
        }
    });
    if (!office->view(m_slides ? document()->currentPage() + 1 : 0)) {
        office->deleteLater();
        Q_EMIT error(i18n("LibreOffice could not open the interactive view."), -1);
    }
}

QVariant OfficeGenerator::metaData(const QString &key, const QVariant &option) const
{
    if (key == QLatin1String("InteractiveViewAction")) {
        return QVariant::fromValue(m_view);
    }
    if (key == QLatin1String("OfficeCacheHit")) {
        return m_cacheHit;
    }
    return PdfLayoutGenerator::metaData(key, option);
}

bool OfficeGenerator::doCloseDocument()
{
    m_source.clear();
    PdfLayoutGenerator::doCloseDocument();
    m_preview.reset();
    return true;
}

#include "office.moc"
