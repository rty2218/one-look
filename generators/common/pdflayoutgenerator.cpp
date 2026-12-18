// SPDX-License-Identifier: GPL-2.0-or-later
#include "pdflayoutgenerator.h"

#include <core/action.h>
#include <core/fileprinter.h>
#include <core/page.h>
#include <core/textpage.h>

#include <QFileInfo>
#include <QMutex>
#include <QPainter>
#include <QPrinter>
#include <QSaveFile>

Okular::DocumentViewport PdfLayoutGenerator::viewport(const Poppler::LinkDestination &destination) const
{
    auto named = destination.destinationName().isEmpty() ? nullptr : m_pdf->linkDestination(destination.destinationName());
    const auto &dest = named ? *named : destination;
    Okular::DocumentViewport vp(dest.pageNumber() - 1);
    vp.rePos.enabled = dest.isChangeTop();
    vp.rePos.normalizedX = dest.left();
    vp.rePos.normalizedY = dest.top();
    vp.rePos.pos = Okular::DocumentViewport::TopLeft;
    return vp;
}

Okular::DocumentSynopsis::Element PdfLayoutGenerator::heading(const Poppler::OutlineItem &item) const
{
    Okular::DocumentSynopsis::ElementBuilder node(item.name());
    if (const auto dest = item.destination()) {
        node.setViewPort(viewport(*dest));
    }
    const auto children = item.children();
    for (const auto &child : children) {
        node.addChild(heading(child));
    }
    return Okular::DocumentSynopsis::Element(node);
}

bool PdfLayoutGenerator::loadLayout(QByteArray layout, QList<Okular::Page *> &pages)
{
    m_layout = std::move(layout);
    if (m_layout.startsWith("%PDF-")) {
        m_pdf = Poppler::Document::loadFromData(m_layout);
    }
    return parsePages(pages, false);
}

bool PdfLayoutGenerator::loadLayoutFile(const QString &path, QList<Okular::Page *> &pages, const std::atomic_bool &stop)
{
    m_layoutPath = path;
    m_pdf = Poppler::Document::load(path);
    return parsePages(pages, stop);
}

bool PdfLayoutGenerator::parsePages(QList<Okular::Page *> &pages, const std::atomic_bool &stop)
{
    if (stop || !m_pdf || m_pdf->numPages() < 1 || (!m_layoutPath.isEmpty() && m_pdf->numPages() > 50000)) {
        PdfLayoutGenerator::doCloseDocument();
        return false;
    }
    m_pdf->setRenderHint(Poppler::Document::Antialiasing);
    m_pdf->setRenderHint(Poppler::Document::TextAntialiasing);
    m_pdf->setRenderHint(Poppler::Document::ThinLineSolid);
    const auto outline = m_pdf->outline();
    for (const auto &item : outline) {
        m_outline.addChild(heading(item));
    }
    for (int i = 0; i < m_pdf->numPages(); ++i) {
        const auto source = m_pdf->page(i);
        if (stop || !source) {
            qDeleteAll(pages);
            pages.clear();
            PdfLayoutGenerator::doCloseDocument();
            return false;
        }
        const auto size = source->pageSizeF();
        auto *page = new Okular::Page(i, size.width() * dpi().width() / 72, size.height() * dpi().height() / 72, Okular::Rotation0);
        QList<Okular::ObjectRect *> links;
        for (const auto &link : source->links()) {
            Okular::Action *action = nullptr;
            if (link->linkType() == Poppler::Link::Goto) {
                const auto *jump = static_cast<Poppler::LinkGoto *>(link.get());
                if (jump->fileName().isEmpty()) {
                    action = new Okular::GotoAction(QString(), viewport(jump->destination()));
                }
            } else if (link->linkType() == Poppler::Link::Browse) {
                const QUrl url(static_cast<Poppler::LinkBrowse *>(link.get())->url());
                if (url.scheme() == QLatin1String("https") || url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("mailto")) {
                    action = new Okular::BrowseAction(url);
                }
            }
            if (action) {
                const auto box = link->linkArea();
                links.append(new Okular::ObjectRect(box.left(), box.top(), box.right(), box.bottom(), false, Okular::ObjectRect::Action, action));
            }
        }
        page->setObjectRects(links);
        pages.append(page);
    }
    return true;
}

bool PdfLayoutGenerator::doCloseDocument()
{
    m_pdf.reset();
    m_layout.clear();
    m_layoutPath.clear();
    m_outline = Okular::DocumentSynopsis();
    return true;
}

const Okular::DocumentSynopsis *PdfLayoutGenerator::generateDocumentSynopsis()
{
    return m_outline.children().isEmpty() ? nullptr : &m_outline;
}

QImage PdfLayoutGenerator::image(Okular::PixmapRequest *request)
{
    QMutexLocker lock(userMutex());
    const auto page = m_pdf->page(request->page()->number());
    if (!page || request->shouldAbortRender()) {
        return {};
    }
    const auto size = page->pageSizeF();
    const double x = 72.0 * request->width() / size.width();
    const double y = 72.0 * request->height() / size.height();
    if (request->isTile()) {
        const auto rect = request->normalizedRect().geometry(request->width(), request->height());
        return page->renderToImage(x, y, rect.x(), rect.y(), rect.width(), rect.height());
    }
    return page->renderToImage(x, y);
}

Okular::TextPage *PdfLayoutGenerator::textPage(Okular::TextRequest *request)
{
    QMutexLocker lock(userMutex());
    const auto page = m_pdf->page(request->page()->number());
    if (!page || request->shouldAbortExtraction()) {
        return nullptr;
    }
    const auto size = page->pageSizeF();
    auto *result = new Okular::TextPage;
    for (const auto &word : page->textList()) {
        const auto text = word->text();
        for (int i = 0, glyph = 0; i < text.size(); ++glyph) {
            const auto rect = word->charBoundingBox(glyph);
            const int length = text.at(i).isHighSurrogate() && i + 1 < text.size() ? 2 : 1;
            result->append(text.mid(i, length), Okular::NormalizedRect(rect.left() / size.width(), rect.top() / size.height(), rect.right() / size.width(), rect.bottom() / size.height()));
            i += length;
        }
        if (word->hasSpaceAfter() && word->nextWord()) {
            const auto rect = word->boundingBox();
            result->append(QStringLiteral(" "), Okular::NormalizedRect(rect.right() / size.width(), rect.top() / size.height(), word->nextWord()->boundingBox().left() / size.width(), rect.bottom() / size.height()));
        }
    }
    return result;
}

Okular::ExportFormat::List PdfLayoutGenerator::exportFormats() const
{
    return {Okular::ExportFormat::standardFormat(Okular::ExportFormat::PDF), Okular::ExportFormat::standardFormat(Okular::ExportFormat::PlainText)};
}

bool PdfLayoutGenerator::exportTo(const QString &fileName, const Okular::ExportFormat &format)
{
    if (document()->currentDocument().isLocalFile() && QFileInfo(fileName) == QFileInfo(document()->currentDocument().toLocalFile())) {
        return false;
    }
    QSaveFile target(fileName);
    if (!target.open(QIODevice::WriteOnly)) {
        return false;
    }
    if (format.mimeType().name() == QLatin1String("application/pdf")) {
        if (m_layoutPath.isEmpty()) {
            return target.write(m_layout) == m_layout.size() && target.commit();
        }
        QFile pdf(m_layoutPath);
        if (!pdf.open(QIODevice::ReadOnly)) {
            return false;
        }
        while (!pdf.atEnd()) {
            const auto data = pdf.read(1024 * 1024);
            if (data.isEmpty() || target.write(data) != data.size()) {
                return false;
            }
        }
        return target.commit();
    }
    if (format.mimeType().name() != QLatin1String("text/plain")) {
        return false;
    }
    QMutexLocker lock(userMutex());
    for (int i = 0; i < m_pdf->numPages(); ++i) {
        const auto text = m_pdf->page(i)->text(QRectF()).toUtf8() + '\n';
        if (target.write(text) != text.size()) {
            return false;
        }
    }
    return target.commit();
}

Okular::Document::PrintError PdfLayoutGenerator::print(QPrinter &printer)
{
    const auto pages = Okular::FilePrinter::pageList(printer, m_pdf->numPages(), document()->currentPage() + 1, document()->bookmarkedPageList());
    QPainter painter;
    if (!painter.begin(&printer)) {
        return Okular::Document::InvalidPrinterStatePrintError;
    }
    bool first = true;
    for (int number : pages) {
        if (!first && !printer.newPage()) {
            return Okular::Document::PrintingProcessStartPrintError;
        }
        first = false;
        QMutexLocker lock(userMutex());
        const auto page = m_pdf->page(number - 1);
        if (!page) {
            return Okular::Document::InvalidPageSizePrintError;
        }
        const int resolution = qMin(printer.resolution(), 300);
        const auto bitmap = page->renderToImage(resolution, resolution);
        if (bitmap.isNull()) {
            return Okular::Document::FileConversionPrintError;
        }
        const QRect area = painter.viewport();
        QRect rect(QPoint(), bitmap.size().scaled(area.size(), Qt::KeepAspectRatio));
        rect.moveCenter(area.center());
        painter.drawImage(rect, bitmap);
    }
    return Okular::Document::NoPrintError;
}
