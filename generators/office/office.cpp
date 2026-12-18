// SPDX-License-Identifier: GPL-2.0-or-later
#include "../common/pdflayoutgenerator.h"
#include "libreoffice.h"
#include "previewcache.h"
#include <core/page.h>

#include <KLocalizedString>
#include <KPluginFactory>
#include <QAction>
#include <QApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QProgressDialog>
#include <QStandardPaths>
#include <QTimer>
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
    struct Preview {
        QTemporaryDir directory;
        std::unique_ptr<PreparedLayout> layout;
        QStringList missing;
        QList<FontAsset> downloads;
        QByteArray key;
        QByteArray hash;
        QDateTime modified;
        bool cacheHit = false;
        bool prepare(const QString &fileName, const QString &filter, const QSizeF &dpi, const std::atomic_bool &stop, const QByteArray &expectedHash = {}, const QByteArray &previousKey = {});
    };

    void openInteractive();
    void updateFonts(const QString &filter, const QByteArray &sourceHash, const QByteArray &oldKey);
    void publishPreview(QAction *request, const QString &fileName, const std::shared_ptr<Preview> &preview);
    QString m_source;
    QAction *const m_view = new QAction(this);
    bool m_slides = false;
    bool m_cacheHit = false;
    std::shared_ptr<Preview> m_preview;
    std::shared_ptr<Preview> m_replacement;
    std::shared_ptr<std::atomic_bool> m_cancel;
    QAction *m_refresh = nullptr;
};

K_PLUGIN_CLASS_WITH_JSON(OfficeGenerator, "office.json")

bool OfficeGenerator::Preview::prepare(const QString &fileName, const QString &filter, const QSizeF &dpi, const std::atomic_bool &stop, const QByteArray &expectedHash, const QByteArray &previousKey)
{
    LibreOffice office;
    modified = QFileInfo(fileName).lastModified();
    if (!directory.isValid() || !office.prepare(fileName, stop)) {
        return false;
    }
    missing = office.fonts.missing;
    downloads = office.fonts.downloads;
    hash = office.sourceHash();
    key = office.cacheKey(filter);
    if (key == previousKey || (!expectedHash.isEmpty() && hash != expectedHash) || stop) {
        return false;
    }
    const auto pdf = directory.filePath(QStringLiteral("document.pdf"));
    PreviewCache cache(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/office"));
    if (cache.restore(key, pdf, stop)) {
        layout = std::make_unique<PreparedLayout>();
        if (layout->load(pdf, dpi, stop)) {
            cacheHit = true;
            return true;
        }
    }
    layout = std::make_unique<PreparedLayout>();
    QFile::remove(pdf);
    if (!office.render(filter, directory.path(), stop) || !layout->load(pdf, dpi, stop)) {
        return false;
    }
    cache.store(key, pdf, stop);
    return !stop;
}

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
    const bool replacing = m_replacement && m_source == fileName;
    if (replacing) {
        m_preview = std::move(m_replacement);
    } else {
        m_preview = std::make_shared<Preview>();
        if (!runWithProgress([&](const std::atomic_bool &stop) { return m_preview->prepare(fileName, filter, dpi(), stop); })) {
            doCloseDocument();
            Q_EMIT error(i18n("LibreOffice could not preview this file. It may be damaged or password-protected, or conversion was interrupted."), -1);
            return false;
        }
    }
    adoptLayout(*m_preview->layout, pages);
    m_preview->layout.reset();
    m_cacheHit = m_preview->cacheHit;
    m_source = fileName;
    if (!replacing && !m_preview->downloads.isEmpty()) {
        m_refresh = new QAction(this);
        downloadFonts(m_preview->downloads, m_refresh, [this, request = m_refresh, filter](bool changed) {
            if (m_refresh != request) {
                return;
            }
            if (changed) {
                updateFonts(filter, m_preview->hash, m_preview->key);
            } else {
                Q_EMIT notice(i18n("Fonts unavailable. Keeping the current preview."), 5000);
            }
        });
        Q_EMIT notice(i18n("Downloading fonts. The preview will update automatically."), 5000);
    } else if (!m_preview->missing.isEmpty()) {
        Q_EMIT notice(i18n("Using substitute fonts for %1.", m_preview->missing.mid(0, 5).join(QStringLiteral(", "))), 6000);
    }
    return true;
}

void OfficeGenerator::updateFonts(const QString &filter, const QByteArray &sourceHash, const QByteArray &oldKey)
{
    // The visible layout stays usable throughout the second conversion. This
    // worker owns its inputs and never calls the generator after a tab closes.
    const QString path = m_source;
    const auto preview = std::make_shared<Preview>();
    const auto cancel = std::make_shared<std::atomic_bool>(false);
    m_cancel = cancel;
    auto *watcher = new QFutureWatcher<bool>(m_refresh);
    connect(watcher, &QFutureWatcher<bool>::finished, m_refresh, [this, watcher, preview, path, request = m_refresh]() {
        watcher->deleteLater();
        if (request != m_refresh) {
            return;
        }
        if (watcher->result()) {
            publishPreview(request, path, preview);
        } else {
            Q_EMIT notice(i18n("Fonts unavailable. Keeping the current preview."), 5000);
        }
    });
    watcher->setFuture(QtConcurrent::run([path, filter, sourceHash, oldKey, preview, cancel, resolution = dpi()]() { return preview->prepare(path, filter, resolution, *cancel, sourceHash, oldKey); }));
}

void OfficeGenerator::publishPreview(QAction *request, const QString &path, const std::shared_ptr<Preview> &preview)
{
    if (m_refresh != request || m_source != path || !preview->modified.isValid() || QFileInfo(path).lastModified() != preview->modified) {
        return;
    }
    if (QApplication::activeModalWidget() || !document()->isHistoryClean()) {
        QTimer::singleShot(750, request, [this, request, path, preview]() { publishPreview(request, path, preview); });
        return;
    }
    m_replacement = preview;
    request->trigger();
    m_replacement.reset();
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
    if (key == QLatin1String("LayoutReadyAction")) {
        return QVariant::fromValue(m_refresh);
    }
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
    if (m_cancel) {
        *m_cancel = true;
        m_cancel.reset();
    }
    if (m_refresh) {
        m_refresh->deleteLater();
        m_refresh = nullptr;
    }
    if (!m_replacement) {
        m_source.clear();
    }
    PdfLayoutGenerator::doCloseDocument();
    m_preview.reset();
    return true;
}

#include "office.moc"
