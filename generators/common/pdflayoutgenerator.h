// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <atomic>
#include <core/generator.h>
#include <poppler-qt6.h>

// The PDF is a temporary layout, never a substitute for the source file.
// This generator intentionally does not implement SaveInterface.
class PdfLayoutGenerator : public Okular::Generator
{
public:
    PdfLayoutGenerator(QObject *parent, const QVariantList &args)
        : Generator(parent, args)
    {
        setFeature(Threaded);
        setFeature(TiledRendering);
        setFeature(TextExtraction);
        setFeature(PrintNative);
        setFeature(PrintToFile);
    }

    bool doCloseDocument() override;
    QImage image(Okular::PixmapRequest *request) override;
    Okular::TextPage *textPage(Okular::TextRequest *request) override;
    Okular::Document::PrintError print(QPrinter &printer) override;
    Okular::ExportFormat::List exportFormats() const override;
    bool exportTo(const QString &fileName, const Okular::ExportFormat &format) override;
    const Okular::DocumentSynopsis *generateDocumentSynopsis() override;

protected:
    bool loadLayout(QByteArray layout, QList<Okular::Page *> &pages);

    // A complete layout can be prepared on a worker without mutating the
    // currently visible document. Transfer ownership only after validation.
    struct PreparedLayout {
        ~PreparedLayout();
        bool load(const QString &file, const QSizeF &dpi, const std::atomic_bool &stop);
        bool parsePages(const QSizeF &dpi, const std::atomic_bool &stop);
        QString path;
        std::unique_ptr<Poppler::Document> pdf;
        Okular::DocumentSynopsis outline;
        QList<Okular::Page *> pages;

    private:
        Okular::DocumentViewport viewport(const Poppler::LinkDestination &destination) const;
        Okular::DocumentSynopsis::Element heading(const Poppler::OutlineItem &item) const;
    };
    void adoptLayout(PreparedLayout &layout, QList<Okular::Page *> &pages);

private:
    QString m_layoutPath;
    QByteArray m_layout;
    std::unique_ptr<Poppler::Document> m_pdf;
    Okular::DocumentSynopsis m_outline;
};
