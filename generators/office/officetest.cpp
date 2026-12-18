// SPDX-License-Identifier: GPL-2.0-or-later
#include "libreoffice.h"
#include <KArchiveDirectory>
#include <KArchiveFile>
#include <KZip>
#include <core/document.h>
#include <core/generator.h>
#include <settings_core.h>

#include <QAction>
#include <QMimeDatabase>
#include <QStandardPaths>
#include <QTest>

class OfficeTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        Okular::SettingsCore::instance(QStringLiteral("officetest"));
    }

    void missingRenderer()
    {
        const auto saved = qgetenv("ONE_LOOK_SOFFICE");
        qputenv("ONE_LOOK_SOFFICE", "not-an-absolute-path");
        const QString exe = LibreOffice::executable();
        if (saved.isNull()) {
            qunsetenv("ONE_LOOK_SOFFICE");
        } else {
            qputenv("ONE_LOOK_SOFFICE", saved);
        }
        QVERIFY(exe.isEmpty());
    }

    void preview_data();
    void preview();
#ifdef HAVE_OFFICE_LIBZIP
    void equationPicture();
#endif
};

#ifdef HAVE_OFFICE_LIBZIP
void OfficeTest::equationPicture()
{
    if (LibreOffice::executable().isEmpty()) {
        QSKIP("Install LibreOffice to test Office snapshots");
    }
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto path = dir.filePath(QStringLiteral("equation.docx"));
    const auto part = QStringLiteral("word/document.xml");
    const QByteArray xml = R"(<w:p xmlns:w="urn:w" xmlns:m="urn:m"><m:oMathPara><m:oMath><m:r><m:t>x</m:t><w:drawing/></m:r></m:oMath></m:oMathPara></w:p>)";
    KZip source(path);
    QVERIFY(source.open(QIODevice::WriteOnly));
    QVERIFY(source.writeFile(part, xml));
    QVERIFY(source.close());

    LibreOffice office;
    QVERIFY(office.prepare(path));
    KZip copy(QDir(office.workingDirectory()).filePath(QStringLiteral("document.docx")));
    QVERIFY(copy.open(QIODevice::ReadOnly));
    QVERIFY(copy.directory()->file(part));
    const auto updated = copy.directory()->file(part)->data();
    QVERIFY(updated.contains("<m:t>x</m:t>"));
    QVERIFY(updated.contains("</m:oMathPara><w:r><w:drawing/></w:r>"));
    QVERIFY(source.open(QIODevice::ReadOnly));
    QCOMPARE(source.directory()->file(part)->data(), xml);
}
#endif

void OfficeTest::preview_data()
{
    QTest::addColumn<QString>("ext");
    QTest::addColumn<QByteArray>("kind");
    QTest::addColumn<QByteArray>("body");
    for (const QString &suffix : {QString(), QStringLiteral("x")}) {
        QTest::newRow(qPrintable(QStringLiteral("doc") + suffix)) << QStringLiteral("doc") + suffix << QByteArray("text") << QByteArray("<office:text><text:p>WORD_MARKER</text:p></office:text>");
        QTest::newRow(qPrintable(QStringLiteral("ppt") + suffix))
            << QStringLiteral("ppt") + suffix << QByteArray("presentation")
            << QByteArray(
                   R"(<office:presentation><draw:page draw:name="One"><draw:frame svg:width="16cm" svg:height="3cm" svg:x="2cm" svg:y="2cm"><draw:text-box><text:p>SLIDE_MARKER</text:p></draw:text-box></draw:frame></draw:page><draw:page draw:name="Two"/></office:presentation>)");
        QTest::newRow(qPrintable(QStringLiteral("xls") + suffix))
            << QStringLiteral("xls") + suffix << QByteArray("spreadsheet")
            << QByteArray(
                   R"xml(<office:spreadsheet><table:table table:name="Test"><table:table-row><table:table-cell table:formula="of:=321+456" office:value-type="float" office:value="777"><text:p>777</text:p></table:table-cell></table:table-row></table:table></office:spreadsheet>)xml");
    }
}

void OfficeTest::preview()
{
    QFETCH(QString, ext);
    QFETCH(QByteArray, kind);
    QFETCH(QByteArray, body);
    if (LibreOffice::executable().isEmpty()) {
        QSKIP("Install LibreOffice to run Office integration tests");
    }
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    // Generate real binary and OOXML fixtures without checking in opaque documents.
    const auto name = dir.filePath(QStringLiteral("中文 sample."));
    const auto path = name + ext;
    QFile fixture(name + (kind == "text" ? QStringLiteral("fodt") : kind == "presentation" ? QStringLiteral("fodp") : QStringLiteral("fods")));
    QVERIFY(fixture.open(QIODevice::WriteOnly));
    fixture.write(R"(<?xml version="1.0" encoding="UTF-8"?>
<office:document xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"
 xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"
 xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0"
 xmlns:of="urn:oasis:names:tc:opendocument:xmlns:of:1.2"
 xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0"
 xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0"
 office:version="1.3" office:mimetype="application/vnd.oasis.opendocument.)" +
                  kind + "\"><office:body>" + body + "</office:body></office:document>");
    fixture.close();
    QProcess create;
    create.start(LibreOffice::executable(),
                 {QStringLiteral("-env:UserInstallation=") + QUrl::fromLocalFile(dir.filePath(QStringLiteral("profile"))).toString(QUrl::FullyEncoded),
                  QStringLiteral("--headless"),
                  QStringLiteral("--convert-to"),
                  ext,
                  QStringLiteral("--outdir"),
                  dir.path(),
                  fixture.fileName()});
    QVERIFY(create.waitForFinished(30000));
    QFile source(path);
    QVERIFY2(source.open(QIODevice::ReadOnly), create.readAllStandardError().constData());
    const auto original = source.readAll();
    source.close();
    QVERIFY(original.startsWith(ext.endsWith(QLatin1Char('x')) ? QByteArray("PK") : QByteArray::fromHex("d0cf11e0")));
    Okular::Document doc(nullptr);
    const auto mime = QMimeDatabase().mimeTypeForFile(path);
    QVERIFY2(doc.supportedMimeTypes().contains(mime.name()), qPrintable(mime.name()));
    QCOMPARE(doc.openDocument(path, QUrl::fromLocalFile(path), mime), Okular::Document::OpenSuccess);
    QVERIFY(doc.supportsSearching());
    QVERIFY(doc.metaData(QStringLiteral("InteractiveViewAction")).value<QAction *>());
    QVERIFY(doc.pages() >= (kind == "presentation" ? 2u : 1u));
    const auto pdf = Okular::ExportFormat::standardFormat(Okular::ExportFormat::PDF);
    QVERIFY(!doc.exportTo(path, pdf));
    QFile output(dir.filePath(QStringLiteral("export.pdf")));
    QVERIFY(doc.exportTo(output.fileName(), pdf));
    QVERIFY(output.open(QIODevice::ReadOnly));
    QCOMPARE(output.read(5), QByteArray("%PDF-"));
    QFile text(dir.filePath(QStringLiteral("export.txt")));
    QVERIFY(doc.exportTo(text.fileName(), Okular::ExportFormat::standardFormat(Okular::ExportFormat::PlainText)));
    QVERIFY(text.open(QIODevice::ReadOnly));
    const auto contents = text.readAll();
    QVERIFY2(contents.contains(kind == "text" ? "WORD_MARKER" : kind == "presentation" ? "SLIDE_MARKER" : "777"), contents.constData());
    doc.closeDocument();
    QVERIFY(source.open(QIODevice::ReadOnly));
    QCOMPARE(source.readAll(), original);
}

QTEST_MAIN(OfficeTest)
#include "officetest.moc"
