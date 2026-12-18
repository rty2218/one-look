// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <core/generator.h>
#include <poppler-qt6.h>

// The PDF is an in-memory layout, never a substitute for the source file.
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

private:
    Okular::DocumentViewport viewport(const Poppler::LinkDestination &destination) const;
    Okular::DocumentSynopsis::Element heading(const Poppler::OutlineItem &item) const;
    QByteArray m_layout;
    std::unique_ptr<Poppler::Document> m_pdf;
    Okular::DocumentSynopsis m_outline;
};
