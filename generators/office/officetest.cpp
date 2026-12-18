// SPDX-License-Identifier: GPL-2.0-or-later
#include "fontdownload.h"
#include "libreoffice.h"
#include "previewcache.h"
#include <KArchiveDirectory>
#include <KArchiveFile>
#include <KZip>
#include <QApplication>
#include <QElapsedTimer>
#include <QProgressDialog>
#include <QPushButton>
#include <QTimer>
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
        qputenv("ONE_LOOK_OFFLINE", "1");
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

    void substituteFonts()
    {
        const QMap<QString, QString> installed = {{QStringLiteral("arial"), QStringLiteral("Arial")},
                                                  {QStringLiteral("consolas"), QStringLiteral("Consolas")},
                                                  {QStringLiteral("timesnewroman"), QStringLiteral("Times New Roman")},
                                                  {QStringLiteral("fangsong"), QStringLiteral("FangSong")},
                                                  {QStringLiteral("kaiti"), QStringLiteral("KaiTi")},
                                                  {QStringLiteral("microsoftyahei"), QStringLiteral("Microsoft YaHei")},
                                                  {QStringLiteral("simsun"), QStringLiteral("SimSun")}};
        QCOMPARE(OfficeFonts::substitute(QStringLiteral("仿宋_GB2312"), {}, installed), QStringLiteral("FangSong"));
        QCOMPARE(OfficeFonts::substitute(QStringLiteral("未知手写楷体"), {}, installed), QStringLiteral("KaiTi"));
        QCOMPARE(OfficeFonts::substitute(QStringLiteral("未收录圆黑"), {}, installed), QStringLiteral("Microsoft YaHei"));
        QCOMPARE(OfficeFonts::substitute(QStringLiteral("未收录宋体"), {}, installed), QStringLiteral("SimSun"));
        QCOMPARE(OfficeFonts::substitute(QStringLiteral("Missing Mono"), {}, installed), QStringLiteral("Consolas"));
        QCOMPARE(OfficeFonts::substitute(QStringLiteral("Missing Serif"), {}, installed), QStringLiteral("Times New Roman"));
        QCOMPARE(OfficeFonts::substitute(QStringLiteral("Missing Sans Serif"), {}, installed), QStringLiteral("Arial"));
        FontHints hints;
        hints.panose = QByteArray::fromHex("020b0509020202020204");
        QCOMPARE(OfficeFonts::substitute(QStringLiteral("Unknown"), hints, installed), QStringLiteral("Consolas"));
        QVERIFY(OfficeFonts::substitute(QStringLiteral("Missing Math"), {}, installed).isEmpty());
        QVERIFY(OfficeFonts::substitute(QStringLiteral("Missing"), {}, {}).isEmpty());
    }

    void fontIntegrity()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile file(dir.filePath(QStringLiteral("asset")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("hello\n"), 6);
        file.close();
        const FontAsset asset {QString(), file.fileName(), "ce013625030ba8dba906f756967f9e9ca394464a", 6};
        QVERIFY(asset.verified());
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("other!"), 6);
        file.close();
        QVERIFY(!asset.verified());
    }

#ifdef HAVE_OFFICE_LIBZIP
    void fontNames()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath(QStringLiteral("fonts.docx"));
        KZip source(path);
        QVERIFY(source.open(QIODevice::WriteOnly));
        QVERIFY(source.writeFile(QStringLiteral("word/styles.xml"), R"(<w:style xmlns:w="urn:w"><w:name w:val="Strong"/><w:rFonts w:ascii="Inter" w:eastAsia="思源宋体"/></w:style>)"));
        QVERIFY(source.writeFile(QStringLiteral("word/document.xml"), R"(<w:rPr xmlns:w="urn:w"><w:rFonts w:ascii="Aptos"/><w:b/><w:i/></w:rPr>)"));
        QVERIFY(source.writeFile(QStringLiteral("word/fontTable.xml"), R"(<w:font xmlns:w="urn:w" w:name="Inter"><w:family w:val="modern"/><w:pitch w:val="fixed"/><w:panose1 w:val="020b0509020202020204"/><w:embedRegular/></w:font>)"));
        QVERIFY(source.close());
        const QSet<QString> expected {QStringLiteral("Inter"), QStringLiteral("思源宋体"), QStringLiteral("Aptos")};
        QMap<QString, FontHints> hints;
        QCOMPARE(OfficeFonts::requested(path, false, &hints), expected);
        const auto inter = hints.value(QStringLiteral("Inter"));
        QCOMPARE(inter.panose, QByteArray::fromHex("020b0509020202020204"));
        QVERIFY(inter.fixed && inter.embedded);
        const auto aptos = hints.value(QStringLiteral("Aptos"));
        QVERIFY(aptos.bold && aptos.italic);
        QVERIFY(OfficeFonts::requested(path, true).isEmpty());
    }
#endif

    void cache()
    {
        if (qEnvironmentVariableIntValue("ONE_LOOK_NO_CACHE")) {
            QSKIP("Preview cache disabled");
        }
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath(QStringLiteral("preview.pdf"));
        const auto target = dir.filePath(QStringLiteral("copy.pdf"));
        QFile pdf(path);
        const QByteArray layout = QByteArray("%PDF-") + QByteArray(1600000, 'x');
        QVERIFY(pdf.open(QIODevice::WriteOnly));
        QCOMPARE(pdf.write(layout), layout.size());
        pdf.close();
        {
            PreviewCache cache(dir.path());
            QVERIFY(!cache.restore("key", target, false));
            QVERIFY(cache.store("key", path, false));
            QVERIFY(!cache.restore("changed", target, false));
            QVERIFY(!cache.restore("key", target, true));
            QVERIFY(!QFile::exists(target));
            QVERIFY(cache.restore("key", target, false));
            QFile copy(target);
            QVERIFY(copy.open(QIODevice::ReadOnly));
            QCOMPARE(copy.readAll(), layout);
        }
        QFile corrupt(dir.filePath(QStringLiteral("previews.sqlite")));
        QVERIFY(corrupt.open(QIODevice::WriteOnly));
        corrupt.write("corrupt");
        corrupt.close();
        PreviewCache fallback(dir.path());
        QVERIFY(!fallback.restore("key", target, false));
    }

    void cancel()
    {
        if (LibreOffice::executable().isEmpty()) {
            QSKIP("Install LibreOffice for cancellation test");
        }
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile source(dir.filePath(QStringLiteral("cancel.docx")));
        QVERIFY(source.open(QIODevice::WriteOnly));
        QVERIFY(source.resize(100 * 1024 * 1024));
        source.close();
        bool clicked = false;
        QTimer cancel;
        connect(&cancel, &QTimer::timeout, &cancel, [&]() {
            for (auto *widget : QApplication::topLevelWidgets()) {
                auto *dialog = qobject_cast<QProgressDialog *>(widget);
                if (dialog && dialog->isVisible()) {
                    dialog->findChild<QPushButton *>()->click();
                    clicked = true;
                    cancel.stop();
                    break;
                }
            }
        });
        cancel.start(50);
        QElapsedTimer timer;
        timer.start();
        Okular::Document doc(nullptr);
        const auto path = source.fileName();
        QVERIFY(doc.openDocument(path, QUrl::fromLocalFile(path), QMimeDatabase().mimeTypeForFile(path)) != Okular::Document::OpenSuccess);
        QVERIFY(clicked);
        qInfo() << "Cancel elapsed (ms)" << timer.elapsed();
        QVERIFY(timer.elapsed() < 5000);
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
    if (!qEnvironmentVariableIntValue("ONE_LOOK_NO_CACHE")) {
        QCOMPARE(doc.openDocument(path, QUrl::fromLocalFile(path), mime), Okular::Document::OpenSuccess);
        QVERIFY(doc.metaData(QStringLiteral("OfficeCacheHit")).toBool());
        doc.closeDocument();
    }
    QVERIFY(source.open(QIODevice::ReadOnly));
    QCOMPARE(source.readAll(), original);
}

QTEST_MAIN(OfficeTest)
#include "officetest.moc"
