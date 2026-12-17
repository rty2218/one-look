// SPDX-License-Identifier: GPL-2.0-or-later
#include <core/document.h>
#include <core/generator.h>
#include <core/page.h>
#include <settings_core.h>

#include <QMimeDatabase>
#include <QPrinter>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

class RichMarkdownTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void renderAndExport()
    {
        QStandardPaths::setTestModeEnabled(true);
        Okular::SettingsCore::instance(QStringLiteral("richmarkdowntest"));
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("中文 sample.md"));
        QByteArray source = "# Intro\n\nSee [end](#end). $x^2$\n\n```mermaid\ngraph LR\nA-->B\n```\n\n";
        for (int i = 0; i < 100; ++i) {
            source += "Paragraph " + QByteArray::number(i) + "\n\n";
        }
        source += "## End\n\nEND_MARKER\n";
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(source), source.size());
        file.close();

        Okular::Document doc(nullptr);
        QCOMPARE(doc.openDocument(path, QUrl::fromLocalFile(path), QMimeDatabase().mimeTypeForFile(path)), Okular::Document::OpenSuccess);
        QVERIFY(doc.pages() >= 3);
        QVERIFY(doc.documentSynopsis());
        QCOMPARE(doc.documentSynopsis()->children().first().title(), QStringLiteral("Intro"));
        QVERIFY(!doc.page(0)->objectRects().isEmpty());
        const auto formats = doc.exportFormats();
        QVERIFY(!formats.isEmpty());
        const auto pdf = formats.first();
        QCOMPARE(pdf.mimeType().name(), QStringLiteral("application/pdf"));
        QVERIFY(!doc.exportTo(path, pdf));
        QFile exported(dir.filePath(QStringLiteral("export.pdf")));
        QVERIFY(doc.exportTo(exported.fileName(), pdf));
        QVERIFY(exported.open(QIODevice::ReadOnly));
        QCOMPARE(exported.read(5), QByteArray("%PDF-"));
        QFile text(dir.filePath(QStringLiteral("export.txt")));
        QVERIFY(doc.exportTo(text.fileName(), Okular::ExportFormat::standardFormat(Okular::ExportFormat::PlainText)));
        QVERIFY(text.open(QIODevice::ReadOnly));
        const auto contents = text.readAll();
        QVERIFY(contents.contains("END_MARKER"));
        QVERIFY(!contents.contains("graph LR"));

        QPrinter printer;
        printer.setOutputFormat(QPrinter::PdfFormat);
        printer.setOutputFileName(dir.filePath(QStringLiteral("print.pdf")));
        printer.setResolution(96);
        QCOMPARE(doc.print(printer), Okular::Document::NoPrintError);
        QVERIFY(QFileInfo(printer.outputFileName()).size() > 1000);
        doc.closeDocument();
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), source);
    }
};

QTEST_MAIN(RichMarkdownTest)
#include "richmarkdowntest.moc"
