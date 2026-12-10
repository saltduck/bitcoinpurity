// Copyright (c) 2026 The Bitcoin Purity developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/test/introtests.h>

#include <common/args.h>
#include <crypto/sha256.h>
#include <qt/intro.h>
#include <qt/packagedownloader.h>
#include <test/util/setup_common.h>

#include <QAbstractButton>
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

namespace {
enum class Response { CANCEL, CONTINUE, ESCAPE, ENTER };

struct ValidationResult {
    bool accepted{false};
    bool prompted{false};
    bool default_cancel{false};
    bool escape_cancel{false};
    Qt::TextFormat format{Qt::AutoText};
    QMessageBox::Icon icon{QMessageBox::NoIcon};
    QString text;
};

ValidationResult ValidatePage(Intro& intro, Response response = Response::CANCEL)
{
    ValidationResult result;
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &intro, [&] {
        auto* box = intro.findChild<QMessageBox*>();
        if (!box) return;
        timer.stop();
        result.prompted = true;
        result.default_cancel = box->defaultButton() == box->button(QMessageBox::Cancel);
        result.escape_cancel = box->escapeButton() == box->button(QMessageBox::Cancel);
        result.format = box->textFormat();
        result.icon = box->icon();
        result.text = box->text() + box->informativeText();
        if (response == Response::ESCAPE || response == Response::ENTER) {
            QTest::keyClick(box, response == Response::ESCAPE ? Qt::Key_Escape : Qt::Key_Return);
            return;
        }
        for (auto* button : box->buttons()) {
            if ((response == Response::CONTINUE && box->buttonRole(button) == QMessageBox::AcceptRole) ||
                (response == Response::CANCEL && box->standardButton(button) == QMessageBox::Cancel)) {
                button->click();
                return;
            }
        }
        box->reject(); // Also dismiss unexpected error dialogs, so failures cannot hang.
    });
    timer.start(0);
    // The asynchronous free-space checker may have updated this during the last dialog.
    intro.setStatus(/*status=*/0, QString{}, 1ULL << 50); // 0 == Intro::ST_OK
    if (intro.currentId() == 0) {
        intro.button(QWizard::NextButton)->click();
        result.accepted = intro.currentId() == 1;
    } else {
        result.accepted = static_cast<QWizard&>(intro).validateCurrentPage();
    }
    return result;
}

void OpenStoragePage(Intro& intro)
{
    // Starting on page 2 avoids fetching a remote package manifest.
    intro.setStartId(2);
    intro.restart();
    intro.setStatus(/*status=*/0, QString{}, 1ULL << 50); // 0 == Intro::ST_OK
}
} // namespace

void IntroTests::initTestCase()
{
#ifdef Q_OS_MACOS
    if (QApplication::platformName() == "minimal") {
        // Modal message boxes crash inside Cocoa on the "minimal" platform
        // (https://bugreports.qt.io/browse/QTBUG-49686).
        QSKIP("Skipping IntroTests on mac build with 'minimal' platform set due to Qt bugs. To run IntroTests, invoke "
              "with 'QT_QPA_PLATFORM=cocoa test_bitcoin-qt' on mac, or else use a linux or windows build.");
    }
#endif
}

void IntroTests::unusedDirectories()
{
    BasicTestingSetup setup{ChainType::REGTEST};
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    Intro intro;
    for (const QString& path : {dir.filePath("new-directory"), dir.path()}) {
        intro.setDataDirectory(path);
        intro.setStartId(0);
        intro.restart();
        const auto next = ValidatePage(intro);
        QVERIFY(next.accepted);
        QVERIFY(!next.prompted);
        OpenStoragePage(intro);
        const auto result = ValidatePage(intro);
        QVERIFY(result.accepted);
        QVERIFY(!result.prompted);
    }
    QVERIFY(QDir(dir.path()).isEmpty());
}

void IntroTests::nonEmptyDirectory_data()
{
    QTest::addColumn<QString>("entry");
    QTest::addColumn<bool>("skip_directory_page");
    QTest::newRow("configuration") << QStringLiteral("bitcoin.conf") << false;
    QTest::newRow("hidden-file") << QStringLiteral(".DS_Store") << false;
    QTest::newRow("empty-subdirectory") << QStringLiteral("wallets/") << false;
    QTest::newRow("cli-directory") << QStringLiteral("bitcoin.conf") << true;
}

void IntroTests::nonEmptyDirectory()
{
    QFETCH(QString, entry);
    QFETCH(bool, skip_directory_page);
    BasicTestingSetup setup{ChainType::REGTEST};
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const bool directory = entry.endsWith('/');
    if (directory) {
        QVERIFY(QDir(dir.path()).mkdir(entry));
    } else {
        QFile file(dir.filePath(entry));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("keep me"), qint64{7});
    }
    Intro intro;
    intro.setDataDirectory(dir.path());
    intro.setSkipDataDirPage(skip_directory_page);
    if (!skip_directory_page) {
        intro.restart();
        const auto original_datadir = gArgs.GetArg("-datadir", "");
        for (const auto response : {Response::CANCEL, Response::ENTER, Response::ESCAPE, Response::CONTINUE}) {
            const auto next = ValidatePage(intro, response);
            QVERIFY(next.prompted);
            QVERIFY(next.default_cancel);
            QVERIFY(next.escape_cancel);
            QCOMPARE(intro.currentId(), response == Response::CONTINUE ? 1 : 0);
            if (response != Response::CONTINUE) QCOMPARE(gArgs.GetArg("-datadir", ""), original_datadir);
        }
    }
    OpenStoragePage(intro);

    for (const auto response : {Response::CANCEL, Response::ESCAPE, Response::ENTER, Response::CONTINUE, Response::CANCEL}) {
        // A previous Continue must not suppress confirmation on a subsequent Start.
        const auto result = ValidatePage(intro, response);
        QCOMPARE(result.accepted, response == Response::CONTINUE);
        QVERIFY(result.prompted);
        QVERIFY(result.default_cancel);
        QVERIFY(result.escape_cancel);
        QCOMPARE(result.format, Qt::PlainText);
        QCOMPARE(result.icon, QMessageBox::Warning);
        QVERIFY(result.text.contains(QDir::toNativeSeparators(dir.path())));
        QCOMPARE(intro.currentId(), 2);
    }
    if (!directory) {
        QFile file(dir.filePath(entry));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("keep me"));
    }
    QCOMPARE(QDir(dir.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).size(), 1);

    QTemporaryDir other;
    QVERIFY(other.isValid());
    QVERIFY(QDir(other.path()).mkdir("existing"));
    intro.setDataDirectory(other.path());
    const auto changed_path = ValidatePage(intro);
    QVERIFY(changed_path.prompted);
    QVERIFY(!changed_path.accepted);
    QVERIFY(changed_path.text.contains(QDir::toNativeSeparators(other.path())));
}

void IntroTests::invalidPath()
{
    BasicTestingSetup setup{ChainType::REGTEST};
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile file(dir.filePath("file"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();
    Intro intro;
    intro.setDataDirectory(file.fileName());
    OpenStoragePage(intro);
    const auto result = ValidatePage(intro);
    QVERIFY(!result.accepted);
    QVERIFY(result.prompted);
    QCOMPARE(result.icon, QMessageBox::Critical);
}

void IntroTests::officialPackageWarning()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile manifest(dir.filePath("packages.json"));
    QVERIFY(manifest.open(QIODevice::WriteOnly));
    const QByteArray json{R"({"packages":[{"id":"test","snapshot_height":961814,
        "base_blockhash":"00000000000000040440db37ab428b029ee5dda57d192088c13046d124eeb80b",
        "prune_mib":0,"download_uri":"file:///unused.zip",
        "archive_sha256":"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",
        "archive_size_bytes":1,"extracted_size_bytes":1}]})"};
    QCOMPARE(manifest.write(json), qint64{json.size()});
    manifest.close();
    const auto manifest_arg = "-officialpackages=" + manifest.fileName().toStdString();
    BasicTestingSetup setup{ChainType::MAIN, {.extra_args = {manifest_arg.c_str()}}};
    Intro intro;
    intro.setDataDirectory(dir.path());
    intro.setSkipDataDirPage(true);
    intro.restart(); // Page 1 reads only the local manifest above.
    QCOMPARE(intro.officialPackages().size(), size_t{1});
    const auto buttons = intro.page(1)->findChildren<QRadioButton*>();
    QCOMPARE(buttons.size(), 2);
    buttons.at(1)->setChecked(true);
    intro.next();
    QCOMPARE(intro.currentId(), 2);
    intro.setStatus(/*status=*/0, QString{}, 1ULL << 50); // 0 == Intro::ST_OK
    QVERIFY(intro.selectedPackage());
    for (const auto response : {Response::CANCEL, Response::CONTINUE}) {
        const auto result = ValidatePage(intro, response);
        QCOMPARE(result.accepted, response == Response::CONTINUE);
        QVERIFY(result.prompted);
        QVERIFY(result.text.contains("blocks/"));
        QVERIFY(result.text.contains("chainstate/"));
        QVERIFY(result.text.contains("bitcoin.conf"));
    }
    QVERIFY(!QDir(dir.filePath(".package-download")).exists());
}

void IntroTests::officialPackageHttps()
{
    if (!qEnvironmentVariableIsSet("PURITY_TEST_LIVE_PACKAGE_MANIFEST")) {
        QSKIP("Set PURITY_TEST_LIVE_PACKAGE_MANIFEST to test the live signed mainnet manifest.");
    }
    BasicTestingSetup setup{ChainType::MAIN};
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    Intro intro;
    intro.setDataDirectory(dir.path());
    intro.setSkipDataDirPage(true);
    intro.restart();
    const auto buttons = intro.page(1)->findChildren<QRadioButton*>();
    QCOMPARE(buttons.size(), 2);
    auto* official = buttons.at(1);
    official->click();
    QVERIFY2(!intro.officialPackages().empty(), qPrintable(official->toolTip()));
    QVERIFY(official->isEnabled());
    QVERIFY(official->isChecked());
}

void IntroTests::installLocalPackage()
{
    BasicTestingSetup setup{ChainType::REGTEST, {.extra_args = {"-chain=regtest", "-networkactive=0"}}};
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    gArgs.ForceSetArg("-datadir", dir.path().toStdString());
    gArgs.ClearPathCache();

    // The wrapped fixture includes extra files, a traversal path, and duplicate chain data.
    QFile source(dir.filePath("fixture.zip"));
    QVERIFY(QFile::copy(":/test/data/node-package.zip", source.fileName()));
    QVERIFY(source.open(QIODevice::ReadOnly));
    const QByteArray archive = source.readAll();
    OfficialDataPackage package{};
    package.trust_policy = OfficialPackageTrustPolicy::LOCAL;
    package.download_uri = QUrl::fromLocalFile(source.fileName()).toString().toStdString();
    package.id = "local-fixture";
    package.snapshot_height = 1;
    package.base_blockhash = uint256::ONE;
    package.archive_size_bytes = archive.size();
    CSHA256().Write(reinterpret_cast<const unsigned char*>(archive.constData()), archive.size()).Finalize(package.archive_sha256.begin());

    QVERIFY(QDir(dir.path()).mkdir("regtest"));
    QFile wallet(dir.filePath("regtest/wallet.dat"));
    QVERIFY(wallet.open(QIODevice::WriteOnly));
    QCOMPARE(wallet.write("fixture"), qint64{7});
    wallet.close();

    QTimer dismiss;
    QObject::connect(&dismiss, &QTimer::timeout, this, [] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            if (auto* keep = box->button(QMessageBox::No)) keep->click();
            else box->accept();
        }
    });
    dismiss.start(10);
    QByteArray unexpected = archive;
    unexpected.replace("blocks/blk00000.dat", "blocks/wallet00.dat");
    QFile extra(dir.filePath("unexpected.zip"));
    QVERIFY(extra.open(QIODevice::WriteOnly));
    QCOMPARE(extra.write(unexpected), qint64{unexpected.size()});
    extra.close();
    auto rejected = package;
    rejected.download_uri = QUrl::fromLocalFile(extra.fileName()).toString().toStdString();
    CSHA256().Write(reinterpret_cast<const unsigned char*>(unexpected.constData()), unexpected.size()).Finalize(rejected.archive_sha256.begin());
    QVERIFY(!PackageDownloader::runBlocking(rejected, dir.path()));
    QVERIFY(!QFile::exists(dir.filePath("regtest/blocks/wallet00.dat")));
    QVERIFY(!QFile::exists(dir.filePath("regtest/chainstate")));

    QVERIFY(PackageDownloader::runBlocking(package, dir.path()));
    QFile block(dir.filePath("regtest/blocks/blk00000.dat"));
    QVERIFY(block.open(QIODevice::ReadOnly));
    QCOMPARE(block.readAll(), QByteArray("block fixture"));
    block.close();
    QFile current(dir.filePath("regtest/chainstate/CURRENT"));
    QVERIFY(current.open(QIODevice::ReadOnly));
    QCOMPARE(current.readAll(), QByteArray("chainstate fixture"));
    current.close();
    QVERIFY(!QFile::exists(dir.filePath("regtest/blocks/blk00001.dat")));
    QVERIFY(!QFile::exists(dir.filePath("regtest/chainstate/LOCK")));
    QVERIFY(!QFile::exists(dir.filePath("regtest/bitcoin.conf")));
    QVERIFY(!QFile::exists(dir.filePath("regtest/indexes")));
    QVERIFY(!QFile::exists(dir.filePath("regtest/__MACOSX")));
    QVERIFY(!QFile::exists(dir.filePath("regtest/.package-install-pending")));
    QVERIFY(!PackageDownloader::runBlocking(package, dir.path()));
    QVERIFY(wallet.open(QIODevice::ReadOnly));
    QCOMPARE(wallet.readAll(), QByteArray("fixture"));
}

void IntroTests::resumeLocalPackage()
{
    BasicTestingSetup setup{ChainType::REGTEST, {.extra_args = {"-chain=regtest"}}};
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    gArgs.ForceSetArg("-datadir", dir.path().toStdString());
    gArgs.ClearPathCache();

    QFile source(":/test/data/node-package.zip");
    QVERIFY(source.open(QIODevice::ReadOnly));
    const QByteArray archive = source.readAll();
    const auto size = QByteArray::number(archive.size());
    const auto split = archive.size() / 2;
    const auto offset = QByteArray::number(split);
    const QByteArray range_header = "\r\nrange: bytes=" + offset + "-\r\n";
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    int downloads{0};
    bool resumed{false};
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto* socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            if (!socket->peek(4096).contains("\r\n\r\n")) return;
            const QByteArray request = socket->readAll();
            const QByteArray headers{"\r\nConnection: close\r\nContent-Length: "};
            if (request.startsWith("HEAD ")) {
                socket->write("HTTP/1.1 200 OK" + headers + size + "\r\n\r\n");
            } else if (++downloads == 1) {
                // End the first response before delivering its declared length.
                socket->write("HTTP/1.1 200 OK" + headers + size + "\r\n\r\n" + archive.left(split));
            } else if (request.toLower().contains(range_header)) {
                resumed = true;
                socket->write("HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " + offset + '-' +
                              QByteArray::number(archive.size() - 1) + '/' + size + headers +
                              QByteArray::number(archive.size() - split) + "\r\n\r\n" + archive.mid(split));
            } else {
                socket->write("HTTP/1.1 400 Bad Request" + headers + "0\r\n\r\n");
            }
            socket->disconnectFromHost();
        });
    });

    OfficialDataPackage package{};
    package.trust_policy = OfficialPackageTrustPolicy::LOCAL;
    package.download_uri = QStringLiteral("http://127.0.0.1:%1/fixture.zip").arg(server.serverPort()).toStdString();
    package.id = "resumable-local-fixture";
    package.snapshot_height = 1;
    package.base_blockhash = uint256::ONE;
    package.archive_size_bytes = archive.size();
    CSHA256().Write(reinterpret_cast<const unsigned char*>(archive.constData()), archive.size()).Finalize(package.archive_sha256.begin());

    QTimer dismiss;
    connect(&dismiss, &QTimer::timeout, this, [] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            if (auto* keep = box->button(QMessageBox::No)) keep->click();
            else box->accept();
        }
    });
    dismiss.start(10);
    QTimer watchdog;
    connect(&watchdog, &QTimer::timeout, this, [] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dialog->reject();
    });
    watchdog.start(10000);

    QVERIFY(!PackageDownloader::runBlocking(package, dir.path()));
    QVERIFY(!QFile::exists(dir.filePath("regtest/chainstate/CURRENT")));
    QVERIFY(PackageDownloader::runBlocking(package, dir.path()));
    QVERIFY(resumed);
    QCOMPARE(downloads, 2);
    QVERIFY(QFile::exists(dir.filePath("regtest/chainstate/CURRENT")));
    QVERIFY(!QFile::exists(dir.filePath("regtest/.package-install-pending")));
}
