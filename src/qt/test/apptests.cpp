// Copyright (c) 2018-2022 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <bitcoin-build-config.h> // IWYU pragma: keep

#include <qt/test/apptests.h>

#include <chainparams.h>
#include <common/args.h>
#include <key.h>
#include <logging.h>
#include <qt/bitcoin.h>
#include <qt/bitcoingui.h>
#include <qt/networkstyle.h>
#include <qt/qrimagewidget.h>
#include <qt/qrscan.h>
#include <qt/rpcconsole.h>
#include <test/util/setup_common.h>
#include <validation.h>

#include <QAction>
#include <QActionGroup>
#include <QLabel>
#include <QLineEdit>
#include <QRegularExpression>
#include <QScopedPointer>
#include <QSignalSpy>
#include <QSplitter>
#include <QSslSocket>
#include <QString>
#include <QTabBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTextEdit>
#include <QToolBar>
#include <QtGlobal>
#include <QtTest/QtTestWidgets>
#include <QtTest/QtTestGui>

namespace {
//! Regex find a string group inside of the console output
QString FindInConsole(const QString& output, const QString& pattern)
{
    const QRegularExpression re(pattern);
    return re.match(output).captured(1);
}

//! Call getblockchaininfo RPC and check first field of JSON output.
void TestRpcCommand(RPCConsole* console)
{
    QTextEdit* messagesWidget = console->findChild<QTextEdit*>("messagesWidget");
    QLineEdit* lineEdit = console->findChild<QLineEdit*>("lineEdit");
    QSignalSpy mw_spy(messagesWidget, &QTextEdit::textChanged);
    QVERIFY(mw_spy.isValid());
    QTest::keyClicks(lineEdit, "getblockchaininfo");
    QTest::keyClick(lineEdit, Qt::Key_Return);
    QVERIFY(mw_spy.wait(1000));
    QCOMPARE(mw_spy.count(), 4);
    const QString output = messagesWidget->toPlainText();
    const QString pattern = QStringLiteral("\"chain\": \"(\\w+)\"");
    QCOMPARE(FindInConsole(output, pattern), QString("regtest"));
}
} // namespace

void AppTests::tlsBackend()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS) || (defined(Q_OS_LINUX) && (defined(Q_PROCESSOR_X86_64) || defined(Q_PROCESSOR_ARM_64)))
    const auto backends = QSslSocket::availableBackends();
    QVERIFY2(QSslSocket::supportsSsl(), qPrintable(backends.join(", ")));
    const auto active = QSslSocket::activeBackend();
    QVERIFY(!active.isEmpty());
    QVERIFY(backends.contains(active));
#if defined(Q_OS_WIN) && (defined(QT_STATIC) || defined(EXPECT_SCHANNEL_BACKEND))
    QCOMPARE(active, QStringLiteral("schannel"));
#elif defined(QT_STATIC) && defined(Q_OS_MACOS)
    QCOMPARE(active, QStringLiteral("securetransport"));
#elif defined(QT_STATIC) && defined(Q_OS_LINUX)
    QCOMPARE(active, QStringLiteral("openssl"));
#endif
#else
    QSKIP("This platform has no mandated TLS backend.");
#endif
#else
    QSKIP("TLS backend enumeration requires Qt 6.");
#endif
}

void AppTests::qrImageRoundTrip()
{
#if defined(ENABLE_WALLET) && defined(USE_QRCODE)
    const QString payload = QStringLiteral("bitcoin:qr-image-test");
    QRImageWidget widget;
    QVERIFY(widget.setQR(payload));
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto path = dir.filePath(QStringLiteral("qr.png"));
    QVERIFY(widget.exportImage().save(path));
    QCOMPARE(DecodeQRCode(QImage(path)), payload);
#else
    QSKIP("This build does not provide both QR encoding and wallet image scanning.");
#endif
}

//! Entry point for BitcoinApplication tests.
void AppTests::appTests()
{
#ifdef Q_OS_MACOS
    if (QApplication::platformName() == "minimal") {
        // Disable for mac on "minimal" platform to avoid crashes inside the Qt
        // framework when it tries to look up unimplemented cocoa functions,
        // and fails to handle returned nulls
        // (https://bugreports.qt.io/browse/QTBUG-49686).
        qWarning() << "Skipping AppTests on mac build with 'minimal' platform set due to Qt bugs. To run AppTests, invoke "
                      "with 'QT_QPA_PLATFORM=cocoa test_bitcoin-qt' on mac, or else use a linux or windows build.";
        return;
    }
#endif

    {
        // Need to ensure datadir is setup so resetting settings can delete the non-existent bitcoin_rw.conf
        std::string error;
        if (!gArgs.ReadConfigFiles(error, true)) {
            qWarning() << "Error in readConfigFiles";
        }
    }

    qRegisterMetaType<interfaces::BlockAndHeaderTipInfo>("interfaces::BlockAndHeaderTipInfo");
    m_app.parameterSetup();
    QVERIFY(m_app.createOptionsModel(/*resetSettings=*/true));
    QScopedPointer<const NetworkStyle> style(NetworkStyle::instantiate(Params().GetChainType()));
    m_app.setupPlatformStyle();
    m_app.createWindow(style.data());
    connect(&m_app, &BitcoinApplication::windowShown, this, &AppTests::guiTests);
    expectCallback("guiTests");
    m_app.baseInitialize();
    m_app.requestInitialize();
    m_app.exec();
    m_app.requestShutdown();
    m_app.exec();

    // Reset global state to avoid interfering with later tests.
    LogInstance().DisconnectTestLogger();
}

//! Entry point for BitcoinGUI tests.
void AppTests::guiTests(BitcoinGUI* window)
{
    HandleCallback callback{"guiTests", *this};

    // The navigation toolbar and its pages only exist with a wallet.
#ifdef ENABLE_WALLET
    QToolBar* navigation = window->findChild<QToolBar*>(QStringLiteral("mainNavigation"));
    QVERIFY(navigation);
    QCOMPARE(navigation->orientation(), Qt::Vertical);
    QVERIFY(!navigation->isMovable());
    QVERIFY(!navigation->isFloatable());
    const QList<QAction*> navigation_actions = navigation->actions();
#if defined(ENABLE_DATUM) || defined(ENABLE_SV2)
    const QStringList expected_navigation{QStringLiteral("Overview"), QStringLiteral("Send"), QStringLiteral("Receive"), QStringLiteral("Transactions"), QStringLiteral("Address Book"), QStringLiteral("Mining")};
#else
    const QStringList expected_navigation{QStringLiteral("Overview"), QStringLiteral("Send"), QStringLiteral("Receive"), QStringLiteral("Transactions"), QStringLiteral("Address Book")};
#endif
    QVERIFY(navigation_actions.size() >= expected_navigation.size());
    for (int i = 0; i < expected_navigation.size(); ++i) {
        QString text = navigation_actions.at(i)->text();
        text.remove(QLatin1Char('&'));
        QCOMPARE(text, expected_navigation.at(i));
        QCOMPARE(navigation_actions.at(i)->shortcut(), QKeySequence(QStringLiteral("Alt+%1").arg(i + 1)));
    }

    QAction* pairing_action = window->findChild<QAction*>(QStringLiteral("pairingAction"));
    QMenu* window_menu = window->findChild<QMenu*>(QStringLiteral("windowMenu"));
    QVERIFY(pairing_action);
    QVERIFY(window_menu);
    QVERIFY(window_menu->actions().contains(pairing_action));
    QVERIFY(!navigation_actions.contains(pairing_action));

    QAction* address_book_action = window->findChild<QAction*>(QStringLiteral("addressBookAction"));
    QVERIFY(address_book_action);
    QVERIFY(!address_book_action->isEnabled());
#if defined(ENABLE_DATUM) || defined(ENABLE_SV2)
    QAction* mining_action = window->findChild<QAction*>(QStringLiteral("miningAction"));
    QVERIFY(mining_action);
    QVERIFY(mining_action->actionGroup());
    QVERIFY(mining_action->actionGroup()->isExclusive());
    // Close the initial sync overlay before navigating from the toolbar.
    if (!mining_action->actionGroup()->isEnabled()) window->showModalOverlay();
    QVERIFY(mining_action->isEnabled());
    mining_action->activate(QAction::Trigger);
    QVERIFY(mining_action->isChecked());
    QVERIFY(!navigation_actions.constFirst()->isChecked());
    QWidget* mining_page = window->findChild<QWidget*>(QStringLiteral("miningPage"));
    QVERIFY(mining_page);
    QVERIFY(mining_page->isVisible());
    QSplitter* mining_workspace = window->findChild<QSplitter*>(QStringLiteral("miningWorkspace"));
    QTabWidget* mining_wallet_overview = window->findChild<QTabWidget*>(QStringLiteral("miningWalletOverview"));
    QVERIFY(mining_workspace);
    QVERIFY(mining_wallet_overview);
    QVERIFY(mining_workspace->isVisible());
    QVERIFY(mining_wallet_overview->tabBar()->isVisible());
    QCOMPARE(mining_wallet_overview->count(), 1);
    QCOMPARE(mining_wallet_overview->tabText(0), QStringLiteral("Overview"));
    QCOMPARE(mining_wallet_overview->maximumWidth(), 290);
    QVERIFY(mining_page->findChild<QWidget*>(QStringLiteral("miningHashrateGraph")));
    QVERIFY(mining_page->findChild<QWidget*>(QStringLiteral("miningShareSummary")));
    QCOMPARE(mining_page->findChild<QLabel*>(QStringLiteral("miningDashboardStatus"))->text(), QStringLiteral("Disabled"));
    QCOMPARE(mining_page->findChild<QLabel*>(QStringLiteral("miningDashboardHashrate"))->text(), QStringLiteral("—"));
    QCOMPARE(mining_page->findChild<QLabel*>(QStringLiteral("miningDashboardChance"))->text(), QStringLiteral("—"));
    QCOMPARE(mining_page->findChild<QLabel*>(QStringLiteral("miningDashboardHeight"))->text(), QStringLiteral("—"));
    QCOMPARE(mining_page->findChild<QLabel*>(QStringLiteral("miningJobHeight"))->text(), QStringLiteral("—"));
    QCOMPARE(mining_page->findChild<QLabel*>(QStringLiteral("miningJobId"))->text(), QStringLiteral("—"));
    QCOMPARE(mining_page->findChild<QLabel*>(QStringLiteral("miningJobNetworkDifficulty"))->text(), QStringLiteral("—"));
    QCOMPARE(mining_page->findChild<QLabel*>(QStringLiteral("miningJobTemplate"))->text(), QStringLiteral("—"));

    navigation_actions.constFirst()->activate(QAction::Trigger);
    QVERIFY(navigation_actions.constFirst()->isChecked());
    QVERIFY(!mining_action->isChecked());
    QVERIFY(mining_page->isHidden());
    QVERIFY(mining_wallet_overview->tabBar()->isHidden());

    QVERIFY(!window->findChild<QAction*>("showDatumAction"));
    QVERIFY(!window->findChild<QWidget*>("datumWindow"));
    for (const QAction* action : window_menu->actions()) {
        QVERIFY(action->text().remove(QLatin1Char('&')) != QStringLiteral("DATUM"));
    }
#endif // ENABLE_DATUM
#endif // ENABLE_WALLET
    connect(window, &BitcoinGUI::consoleShown, this, &AppTests::consoleTests);
    expectCallback("consoleTests");
    QAction* action = window->findChild<QAction*>("openRPCConsoleAction");
    action->activate(QAction::Trigger);
}

//! Entry point for RPCConsole tests.
void AppTests::consoleTests(RPCConsole* console)
{
    HandleCallback callback{"consoleTests", *this};
    TestRpcCommand(console);
}

//! Destructor to shut down after the last expected callback completes.
AppTests::HandleCallback::~HandleCallback()
{
    auto& callbacks = m_app_tests.m_callbacks;
    auto it = callbacks.find(m_callback);
    assert(it != callbacks.end());
    callbacks.erase(it);
    if (callbacks.empty()) {
        m_app_tests.m_app.exit(0);
    }
}
