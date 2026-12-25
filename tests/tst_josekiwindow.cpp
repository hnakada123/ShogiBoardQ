/// @file tst_josekiwindow.cpp
/// @brief 定跡ウィンドウの設定永続化テスト

#include <QTest>
#include <QSettings>
#include <QApplication>
#include <QHeaderView>
#include <QTableView>
#include <QTemporaryDir>
#include <QPushButton>
#include <QCheckBox>
#include <QtWidgets>
#include <QAction>
#include <QFutureWatcher>
#include <QMimeData>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QtEndian>
#include <QUrl>
#include <memory>

#include "aperybookcodec.h"
#include "settingscommon.h"
#include "josekisettings.h"
#include "plaintooltip.h"
// private メンバへは JosekiWindow・JosekiBookController の friend 宣言（SHOGIBOARDQ_TESTING 時のみ有効）経由でアクセスする
#include "josekiwindow.h"
#include "josekipositionbar.h"
#include "josekistatusbar.h"
#include "josekitableview.h"
#include "josekitoolbar.h"
#include "josekibookcontroller.h"
#include "josekibooksession.h"
#include "josekibookfile.h"
#include "josekitablemodel.h"
#include "josekimergedialog.h"
#include "josekiexpanddialog.h"
#include "boardcoordinates.h"
#include "boardviewerwidget.h"
#include "elidelabel.h"
#include "boardcoordinates.h"
#include "josekimoveboard.h"
#include "josekimovedialog.h"
#include "josekimoveinputwidget.h"
#include "kifubranchtree.h"
#include "kifubranchtreebuilder.h"
#include "kifparsetypes.h"
#include "kifunavigationstate.h"
#include "kifupresentation.h"
#include "notationstyle.h"
#include "recordline.h"
#include "shogiposition.h"
#include "sfenutils.h"
#include "shogiboard.h"
#include "shogiview.h"
#include "test_replay.h"
#include "header_drag_helper.h"
#include "checkable_action.h"

namespace {
/// メッセージボックスが題名を持つか（macOS の QMessageBox は、macOS の決まりに従って題名を付けない。Qt が
/// setWindowTitle を無視する）。題名はほかの OS でだけ確かめ、本文はどの OS でも確かめる
#ifdef Q_OS_MACOS
constexpr bool kMessageHasTitle = false;
#else
constexpr bool kMessageHasTitle = true;
#endif

/// 定跡ウィンドウに渡す切り替え（アプリでは JosekiWindowController が作る。定跡は表に出し、
/// 盤の手の登録と盤の矢印はオフ）。ウィンドウより先に作る
struct WindowActions {
    CheckableAction display{true};
    CheckableAction recordBoardMoves;
    CheckableAction boardArrows;
    JosekiWindow::Actions actions() { return {&display, &recordBoardMoves, &boardArrows}; }
};

/// 定跡ウィンドウと、ウィンドウの定跡の操作（ファイル・定跡手・マージ・ドロップ・閉じるときの確認）を受ける部品。
/// アプリでは JosekiWindowController が作る（「現在の棋譜から」の手順は空の棋譜）
struct JosekiPanel {
    explicit JosekiPanel(JosekiBookSession *session)
        : window(session, toggles.actions())
        , navState(&tree)
        , controller({session, &window, &navState})
    {
    }
    WindowActions toggles;
    KifuBranchTree tree;
    JosekiWindow window;
    KifuNavigationState navState;
    JosekiBookController controller;
};

/// 定跡手の入力欄に指し手と予想応手を入れる（値は既定値）
void setMoves(JosekiMoveDialog &dialog, const QString &move, const QString &next = QString())
{
    JosekiMove entry;
    entry.move = move;
    if (!next.isEmpty()) entry.nextMove = next;
    entry.depth = 32;
    entry.frequency = 1;
    dialog.setEntry(entry);
}

/// 定跡手ダイアログの盤
ShogiView *boardViewOf(const JosekiMoveDialog &dialog)
{
    return dialog.findChild<JosekiMoveBoard*>()->view();
}

/// 定跡手ダイアログの盤を2回クリックして手を指す（座標は筋・段）
void playOnBoard(const JosekiMoveDialog &dialog, const QPoint &from, const QPoint &to)
{
    ShogiView *view = boardViewOf(dialog);
    emit view->clicked(BoardCoordinates::locationFromSquare(from));
    emit view->clicked(BoardCoordinates::locationFromSquare(to));
}

/// 定跡手ダイアログの「指し直す」を押す（name は入力欄のオブジェクト名）
void clickRetry(const JosekiMoveDialog &dialog, const QString &name)
{
    dialog.findChild<QPushButton*>(name + QStringLiteral("Retry"))->click();
}

/// 平手の初期局面から moves を指した手順（棋譜欄と同じく表記を付ける。表示中の手は1手目）
RecordLine lineOf(const QStringList &moves)
{
    const QString start = SfenUtils::hirateSfen();
    const QStringList sfens = TestReplay::buildSfenRecord(start, moves, false);
    RecordLine line = TestReplay::recordLine(sfens, TestReplay::buildGameMoves(start, moves));
    for (qsizetype i = 0; i < line.entries.size(); ++i)
        line.entries[i].displayText = JosekiTableModel::moveText(moves.at(i), sfens.at(i));
    line.currentPly = 1;
    return line;
}
} // namespace

class TestJosekiWindow : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();

    // SettingsService 永続化テスト
    void testFontSizePersistence();
    void testAutoLoadPersistence();
    void testDisplayEnabledPersistence();
    void testLastFilePathClearOnHistoryClear();

    // JosekiWindow フォント適用テスト
    void testApplyFontSizeToWindow();
    void testApplyFontSizeToTableHeader();
    void testFontSizePreservedAfterHideShow();

    // setCurrentSfen テスト
    void testSetCurrentSfenWithInitialPosition();
    void testSetCurrentSfenWithEmpty();
    void testSetCurrentSfenWithMidgamePosition();
    void testSetCurrentSfenShowsPositionSummary();
    void testBusyBlocksEditsAndMerge();
    void testMergeFollowsOpenBook_data();
    void testMergeFollowsOpenBook();
    void testMergeRegistersWithoutSaving();
    void testMergeRegisterAllSkipsRegistered();
    void testMergeTableFitsMovesAndButtons();
    void testMergeFromCurrentKifuUsesShownLine();
    void testPositionSummaryNamesHandicapOrPly();
    void testHistoryKeepsOnlyLoadedFiles();
    void testClearHistoryStopsAutoLoad();
    void testAutoLoadAtStartup();
    void testDirtyStatusSurvivesRefresh();
    void testConfirmClose_data();
    void testConfirmClose();
    void testConfirmCloseSavesNewFile();
    void testDockCloseDiscardRevertsBook();
    void testDockCloseAfterQuitConfirmed();
    void testAutoLoadOffKeepsLastFile();
    void testConfirmCloseWhileSaving();
    void testMoveValidation_data();
    void testMoveValidation();
    void testReplyValidationAndPreview();
    void testEditReplyAndLargeFrequency();
    void testColumnWidthsSurviveRefresh();
    void testAutoColumnWidthsShrinkWithFont();
    void testEmptyAndStoppedDisplay();
    void testFontSizeAppliesToGuideAndToolButtons();
    void testDialogCancelPersistsSize();
    void testAddKeepsTargetPosition();
    void testEditAndDeleteKeepTargetPosition();
    void testSameSfenKeepsTableRows();
    void testDerivedReplyFollowsNextPosition();
    void testTogglesFollowActions();
    void testExternalChangesRefreshTable();
    void testMergeMenuAndDroppedBook();
    void testReorderRows();
    void testExpandAndDeviation();
    void testButtonColumnsActOnRow();
    void testStalePlayLeavesNoticeToController();
    void testMoveListPlaceholder();
    void testMoveListFollowsNotation();
    void testFontButtonsKeepWidth();
    void testSfenRowKeepsTablePosition();
    void testSfenElidesInNarrowWindow();
    void testBoardEntersMoveAndReply();
    void testBoardEntersDropAndForcedPromotion();
    void testEditBoardKeepsMove();
    void testMoveBoardKeepsSizeAndDirection();
    void testYbbDropMergeAndSaveLossWarning();
    void testSbkDropMergeAndSaveLossWarning();
    void testReadOnlyOnTheFlyBookUiAndDropSwitch();
    void testUndoButtonRestoresEditAndDelete();

private:
    static QString initialSfen();
    bool seedWindow(JosekiBookSession &session, JosekiWindow &window, const QString &path);
    void respondToMessageBox();
    void chooseSaveFile();
    void acceptMoveEdit();
    void acceptMoveAfterPositionChange();
    void editMoveAfterPositionChange();
    void confirmDeleteAfterPositionChange();
    void acceptExpandDialog();
    QMessageBox::ButtonRole m_responseRole = QMessageBox::AcceptRole;
    bool m_messageSeen = false;
    QString m_lastMessageTitle;        ///< 最後に答えたメッセージボックスの題名（macOS では空。下の kMessageHasTitle）
    QString m_lastMessageText;         ///< その本文
    QString m_lastMessageInformative;  ///< その補足の文
    QMessageBox::Icon m_lastMessageIcon = QMessageBox::NoIcon;
    /// 非同期の保存が終わってから出るメッセージボックスに答える（答えたら止まる）
    QTimer m_responder;
    QString m_newSavePath;
    QTemporaryDir m_tempDir;
    QString m_originalSettingsPath;
};

void TestJosekiWindow::initTestCase()
{
    // テスト用の一時設定ファイルを使用
    // SettingsServiceは settingsFilePath() でキャッシュするため、
    // テスト前に既存設定をバックアップし、テスト後に復元する
    m_originalSettingsPath = SettingsCommon::settingsFilePath();
    m_responder.setInterval(10);
    connect(&m_responder, &QTimer::timeout, this, &TestJosekiWindow::respondToMessageBox);
    // テスト用に初期値をクリア
    QSettings s(m_originalSettingsPath, QSettings::IniFormat);
    s.remove("JosekiWindow");
}

void TestJosekiWindow::cleanupTestCase()
{
    // テスト後にクリーンアップ
    QSettings s(m_originalSettingsPath, QSettings::IniFormat);
    s.remove("JosekiWindow");
}

void TestJosekiWindow::testFontSizePersistence()
{
    // デフォルト値
    QCOMPARE(JosekiSettings::josekiWindowFontSize(), 10);

    // 保存して読み出し
    JosekiSettings::josekiWindowFontSize.set(16);
    QCOMPARE(JosekiSettings::josekiWindowFontSize(), 16);

    // 別の値に変更
    JosekiSettings::josekiWindowFontSize.set(8);
    QCOMPARE(JosekiSettings::josekiWindowFontSize(), 8);

    // クリーンアップ
    JosekiSettings::josekiWindowFontSize.set(10);
}

void TestJosekiWindow::testAutoLoadPersistence()
{
    // デフォルト値
    QCOMPARE(JosekiSettings::josekiWindowAutoLoadEnabled(), true);

    // false に変更して読み出し
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    QCOMPARE(JosekiSettings::josekiWindowAutoLoadEnabled(), false);

    // true に戻す
    JosekiSettings::josekiWindowAutoLoadEnabled.set(true);
    QCOMPARE(JosekiSettings::josekiWindowAutoLoadEnabled(), true);
}

void TestJosekiWindow::testDisplayEnabledPersistence()
{
    // デフォルト値
    QCOMPARE(JosekiSettings::josekiWindowDisplayEnabled(), true);

    // false に変更して読み出し
    JosekiSettings::josekiWindowDisplayEnabled.set(false);
    QCOMPARE(JosekiSettings::josekiWindowDisplayEnabled(), false);

    // true に戻す
    JosekiSettings::josekiWindowDisplayEnabled.set(true);
}

void TestJosekiWindow::testLastFilePathClearOnHistoryClear()
{
    // パスを保存
    JosekiSettings::josekiWindowLastFilePath.set("/tmp/test.db");
    QCOMPARE(JosekiSettings::josekiWindowLastFilePath(), QString("/tmp/test.db"));

    // クリア
    JosekiSettings::josekiWindowLastFilePath.set(QString());
    QVERIFY(JosekiSettings::josekiWindowLastFilePath().isEmpty());
}

void TestJosekiWindow::testApplyFontSizeToWindow()
{
    // フォントサイズ 14 を設定しておく
    JosekiSettings::josekiWindowFontSize.set(14);

    JosekiBookSession session;

    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;

    // ウィンドウのフォントサイズが 14 に設定されているか
    QCOMPARE(window.font().pointSize(), 14);

    // クリーンアップ
    JosekiSettings::josekiWindowFontSize.set(10);
}

void TestJosekiWindow::testApplyFontSizeToTableHeader()
{
    // フォントサイズ 16 を設定しておく
    JosekiSettings::josekiWindowFontSize.set(16);

    JosekiBookSession session;

    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;

    // テーブルを探す
    QTableView *table = window.findChild<QTableView *>();
    QVERIFY(table != nullptr);

    // テーブルヘッダーのフォントサイズが 16 に設定されているか
    QHeaderView *header = table->horizontalHeader();
    QVERIFY(header != nullptr);
    QCOMPARE(header->font().pointSize(), 16);

    // クリーンアップ
    JosekiSettings::josekiWindowFontSize.set(10);
}

void TestJosekiWindow::testFontSizePreservedAfterHideShow()
{
    // フォントサイズ 10（デフォルト）を設定
    JosekiSettings::josekiWindowFontSize.set(10);

    JosekiBookSession session;

    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    // A+ を3回押してフォントサイズを 13 にする
    // A+ と同じ m_fontHelper.increase() を直接呼び出す
    window.m_fontHelper.increase();
    window.m_fontHelper.increase();
    window.m_fontHelper.increase();

    // フォントサイズが 13 に変わっているか
    QCOMPARE(window.font().pointSize(), 13);

    // SettingsService にも保存されているか
    QCOMPARE(JosekiSettings::josekiWindowFontSize(), 13);

    // テーブルヘッダーのフォントサイズも 13 か
    QTableView *table = window.findChild<QTableView *>();
    QVERIFY(table != nullptr);
    QCOMPARE(table->horizontalHeader()->font().pointSize(), 13);

    // ウィンドウを非表示にして再表示
    window.hide();
    QTest::qWait(100);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    // フォントサイズが保持されているか
    QCOMPARE(window.font().pointSize(), 13);
    QCOMPARE(table->horizontalHeader()->font().pointSize(), 13);

    // === 「再起動」をシミュレーション: 新しいJosekiWindowを作成 ===
    // SettingsServiceには 13 が保存済み
    {
        JosekiBookSession session2;
        WindowActions toggles2;
        JosekiWindow window2(&session2, toggles2.actions());
        window2.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window2));

        // 再起動後もフォントサイズが 13 か
        QCOMPARE(window2.font().pointSize(), 13);

        // テーブルヘッダーのフォントサイズも 13 か
        QTableView *table2 = window2.findChild<QTableView *>();
        QVERIFY(table2 != nullptr);
        QCOMPARE(table2->horizontalHeader()->font().pointSize(), 13);
    }

    // クリーンアップ
    JosekiSettings::josekiWindowFontSize.set(10);
}

// ============================================================
// setCurrentSfen テスト
// ============================================================

void TestJosekiWindow::testSetCurrentSfenWithInitialPosition()
{
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    const QString initialSfen = QStringLiteral(
        "lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1");

    window.setCurrentSfen(initialSfen);

    // 初期局面は「初期配置 (先手番)」と表示される
    QLabel *summaryLabel = nullptr;
    const auto labels = window.findChildren<QLabel *>();
    for (auto *label : labels) {
        if (label->text().contains(tr("先手")) || label->text().contains(tr("後手"))
            || label->text().contains(tr("(未設定)"))) {
            summaryLabel = label;
            break;
        }
    }
    qWarning() << "[TEST] testSetCurrentSfenWithInitialPosition: summaryLabel="
               << (summaryLabel ? summaryLabel->text() : QStringLiteral("(not found)"));
    QVERIFY(summaryLabel != nullptr);
    QVERIFY(!summaryLabel->text().contains(tr("(未設定)")));
    QVERIFY(summaryLabel->text().contains(tr("初期配置")));
}

void TestJosekiWindow::testSetCurrentSfenWithEmpty()
{
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    window.setCurrentSfen(QString());

    // 空SFENの場合は「(未設定)」が表示される
    QLabel *summaryLabel = nullptr;
    const auto labels = window.findChildren<QLabel *>();
    for (auto *label : labels) {
        if (label->text().contains(tr("(未設定)"))) {
            summaryLabel = label;
            break;
        }
    }
    qWarning() << "[TEST] testSetCurrentSfenWithEmpty: summaryLabel="
               << (summaryLabel ? summaryLabel->text() : QStringLiteral("(not found)"));
    QVERIFY(summaryLabel != nullptr);
    QCOMPARE(summaryLabel->text(), tr("(未設定)"));
}

void TestJosekiWindow::testSetCurrentSfenWithMidgamePosition()
{
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    // 3手目先手番の局面
    const QString sfen = QStringLiteral(
        "lnsgkgsnl/1r5b1/pppppp1pp/6p2/9/2P6/PP1PPPPPP/1B5R1/LNSGKGSNL b - 3");

    window.setCurrentSfen(sfen);

    QLabel *summaryLabel = nullptr;
    const auto labels = window.findChildren<QLabel *>();
    for (auto *label : labels) {
        if (label->text().contains(tr("手目"))) {
            summaryLabel = label;
            break;
        }
    }
    qWarning() << "[TEST] testSetCurrentSfenWithMidgamePosition: summaryLabel="
               << (summaryLabel ? summaryLabel->text() : QStringLiteral("(not found)"));
    QVERIFY(summaryLabel != nullptr);
    QVERIFY(summaryLabel->text().contains(QStringLiteral("3")));
    QVERIFY(summaryLabel->text().contains(tr("先手")));
}

void TestJosekiWindow::testSetCurrentSfenShowsPositionSummary()
{
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    // 初期状態は「(未設定)」
    QLabel *summaryLabel = nullptr;
    const auto labels = window.findChildren<QLabel *>();
    for (auto *label : labels) {
        if (label->text() == tr("(未設定)")) {
            summaryLabel = label;
            break;
        }
    }
    qWarning() << "[TEST] testSetCurrentSfenShowsPositionSummary: initial summaryLabel="
               << (summaryLabel ? summaryLabel->text() : QStringLiteral("(not found)"));
    QVERIFY2(summaryLabel != nullptr, "Expected (未設定) label on initial state");

    // 平手初期局面SFENを設定
    const QString initialSfen = QStringLiteral(
        "lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1");
    window.setCurrentSfen(initialSfen);

    // サマリーが更新されているか
    qWarning() << "[TEST] testSetCurrentSfenShowsPositionSummary: after setCurrentSfen, summaryLabel="
               << summaryLabel->text();
    QVERIFY(!summaryLabel->text().contains(tr("(未設定)")));
    // 初期局面は「初期配置 (先手番)」
    QVERIFY(summaryLabel->text().contains(tr("先手")));
}

QString TestJosekiWindow::initialSfen()
{
    return QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1");
}

bool TestJosekiWindow::seedWindow(JosekiBookSession &session, JosekiWindow &window, const QString &path)
{
    // 前回のファイルの読み込みを待っていれば（自動読込）、待つのをやめて新しい定跡にする
    session.newBook();
    session.addMove(initialSfen(), {QStringLiteral("7g7f"), QStringLiteral("none"), 10, 32, 1, {}});
    if (!session.save(path)) return false;
    window.setCurrentSfen(initialSfen());
    return true;
}

void TestJosekiWindow::respondToMessageBox()
{
    auto *box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
    if (!box) return;
    m_messageSeen = true;
    m_lastMessageTitle = box->windowTitle();
    m_lastMessageText = box->text();
    m_lastMessageInformative = box->informativeText();
    m_lastMessageIcon = box->icon();
    m_responder.stop();
    for (QAbstractButton *button : box->buttons()) {
        if (box->buttonRole(button) != m_responseRole) continue;
        if (!m_newSavePath.isEmpty()) QTimer::singleShot(0, this, &TestJosekiWindow::chooseSaveFile);
        button->click();
        return;
    }
}

void TestJosekiWindow::chooseSaveFile()
{
    auto *dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
    if (!dialog) return;
    dialog->selectFile(m_newSavePath);
    QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
}

void TestJosekiWindow::testBusyBlocksEditsAndMerge()
{
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    const QString path = m_tempDir.filePath(QStringLiteral("busy.db"));
    QVERIFY(seedWindow(session, window, path));
    panel.controller.openForLine(lineOf({QStringLiteral("2g2f")}));
    auto *merge = window.findChild<JosekiMergeDialog*>();
    QVERIFY(merge);
    session.setModified(true);
    panel.controller.saveTo(path);
    QVERIFY(window.m_session->isBusy());
    window.setCurrentSfen(initialSfen()); // 保存中に局面更新で行が作り直される場合も禁止
    QVERIFY(!window.m_tableView->isEnabled());
    // 右クリックのメニューの編集・削除も押せない
    window.m_tableView->updateMenuActions(0);
    QVERIFY(!window.m_tableView->action(JosekiTableView::RowAction::Edit)->isEnabled());
    QVERIFY(!window.m_tableView->action(JosekiTableView::RowAction::Delete)->isEnabled());
    QVERIFY(window.m_tableView->action(JosekiTableView::RowAction::CopyMove)->isEnabled());
    QVERIFY(!merge->isEnabled());
    session.setModified(true);
    QVERIFY(!window.m_toolBar->m_saveButton->isEnabled());
    window.onRowActionRequested(JosekiTableView::RowAction::Edit, 0);
    window.onRowActionRequested(JosekiTableView::RowAction::Delete, 0);
    window.onAddMoveRequested();
    QVERIFY(QMetaObject::invokeMethod(merge, "onRegisterButtonClicked", Qt::DirectConnection, Q_ARG(int, 0)));
    QVERIFY(!window.m_session->hasMove(initialSfen(), QStringLiteral("2g2f")));
    QTRY_VERIFY(!window.m_session->isBusy());
    QVERIFY(window.m_tableView->isEnabled());
    QVERIFY(merge->isEnabled());
    QVERIFY(!window.m_session->isModified());
    const auto saved = JosekiBookFile::load(path);
    QVERIFY(saved.success);
    const auto moves = saved.book.movesAt(initialSfen());
    QCOMPARE(moves.size(), 1);
    QCOMPARE(moves.first().value, 10);
}

void TestJosekiWindow::testMergeFollowsOpenBook_data()
{
    QTest::addColumn<QString>("operation");
    QTest::newRow("new") << QStringLiteral("new");
    QTest::newRow("load") << QStringLiteral("load");
    QTest::newRow("save-as") << QStringLiteral("save-as");
}

/// マージのダイアログの登録先はいつも開いている定跡。開くファイルが替わっても閉じず、登録先と登録済みの印を合わせる
void TestJosekiWindow::testMergeFollowsOpenBook()
{
    QFETCH(QString, operation);
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    const QString path = m_tempDir.filePath(QStringLiteral("source.db"));
    const QString target = m_tempDir.filePath(QStringLiteral("target.db"));
    QVERIFY(seedWindow(session, window, path));
    QFile::remove(target);
    QVERIFY(QFile::copy(path, target));
    panel.controller.openForLine(lineOf({QStringLiteral("7g7f")}));
    auto *merge = window.findChild<JosekiMergeDialog*>();
    QVERIFY(merge && merge->isVisible());
    auto *label = merge->findChild<QLabel*>(QStringLiteral("mergeTargetLabel"));
    QVERIFY(label);
    QCOMPARE(shownToolTipText(label->toolTip()), path);
    auto *table = merge->findChild<QTableView*>();
    QVERIFY(table);
    QVERIFY(!(table->model()->flags(table->model()->index(0, 2)) & Qt::ItemIsEnabled));

    if (operation == QStringLiteral("new")) panel.controller.newBook();
    else if (operation == QStringLiteral("load")) panel.controller.openFile(target);
    else panel.controller.saveTo(target);
    QTRY_VERIFY(!session.isBusy());
    QVERIFY(merge->isVisible());
    QVERIFY(merge->isEnabled());
    const bool fresh = operation == QStringLiteral("new");
    QCOMPARE(shownToolTipText(label->toolTip()), fresh ? QString() : target);
    // 新しい定跡には 7g7f が無いので登録できる
    QCOMPARE(bool(table->model()->flags(table->model()->index(0, 2)) & Qt::ItemIsEnabled), fresh);
}

/// マージの「登録」は定跡を変えるだけで保存しない（ほかの編集と同じく「保存」で保存する）
void TestJosekiWindow::testMergeRegistersWithoutSaving()
{
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    const QString path = m_tempDir.filePath(QStringLiteral("merge-unsaved.db"));
    QVERIFY(seedWindow(session, window, path));
    panel.controller.openForLine(lineOf({QStringLiteral("7g7f"), QStringLiteral("3c3d")}));
    auto *merge = window.findChild<JosekiMergeDialog*>();
    QVERIFY(merge);
    auto *table = merge->findChild<QTableView*>();
    QVERIFY(table);
    QCOMPARE(table->model()->rowCount(), 2);
    QVERIFY(!(table->model()->flags(table->model()->index(0, 2)) & Qt::ItemIsEnabled));  // 7g7f は登録済み
    QCOMPARE(table->model()->index(0, 3).data().toString(), QStringLiteral("✓登録済"));
    QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier,
                      table->visualRect(table->model()->index(1, 2)).center());
    QVERIFY(!session.isBusy());
    QVERIFY(!(table->model()->flags(table->model()->index(1, 2)) & Qt::ItemIsEnabled));
    QCOMPARE(table->model()->index(1, 3).data().toString(), QStringLiteral("✓登録済"));
    const QString after = Position::sfenAfter(initialSfen(), QStringLiteral("7g7f"));
    const JosekiMove added = session.movesAt(after).constFirst();
    QCOMPARE(added.move, QStringLiteral("3c3d"));
    QCOMPARE(added.frequency, 1);
    QVERIFY(session.isModified());
    QCOMPARE(window.m_statusBar->m_fileStatusLabel->text(), QStringLiteral("未保存"));
    const auto disk = JosekiBookFile::load(path);
    QVERIFY(disk.success);
    QVERIFY(!disk.book.contains(after));
}

/// 「全て登録」は登録済みの手を飛ばし、残りをまとめて登録する（保存はしない）
void TestJosekiWindow::testMergeRegisterAllSkipsRegistered()
{
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    QVERIFY(seedWindow(session, window, m_tempDir.filePath(QStringLiteral("all.db"))));
    panel.controller.openForLine(lineOf({QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("2g2f")}));
    auto *merge = window.findChild<JosekiMergeDialog*>();
    QVERIFY(merge);
    auto *table = merge->findChild<QTableView*>();
    auto *all = merge->findChild<QPushButton*>(QStringLiteral("registerAllMoves"));
    QVERIFY(all->isEnabled());
    m_messageSeen = false;
    m_responseRole = QMessageBox::AcceptRole;
    m_responder.start();
    QVERIFY(QMetaObject::invokeMethod(merge, "onRegisterAllButtonClicked", Qt::DirectConnection));
    QVERIFY(m_messageSeen);
    if (kMessageHasTitle) QCOMPARE(m_lastMessageTitle, QStringLiteral("一括登録完了"));
    QCOMPARE(m_lastMessageText, QStringLiteral("2件の指し手を定跡に登録しました。"));
    for (int row = 0; row < table->model()->rowCount(); ++row)
        QVERIFY(!(table->model()->flags(table->model()->index(row, 2)) & Qt::ItemIsEnabled));
    QVERIFY(!all->isEnabled());
    QCOMPARE(session.movesAt(initialSfen()).constFirst().frequency, 1);  // 登録済みの手は数えない
    const QString after1 = Position::sfenAfter(initialSfen(), QStringLiteral("7g7f"));
    QCOMPARE(session.movesAt(after1).constFirst().move, QStringLiteral("3c3d"));
    const QString after2 = Position::sfenAfter(after1, QStringLiteral("3c3d"));
    QCOMPARE(session.movesAt(after2).constFirst().move, QStringLiteral("2g2f"));
    QVERIFY(session.isModified());
}

/// マージの表は指し手と登録ボタンが収まる幅になる（指し手が縦に折り返さない）
void TestJosekiWindow::testMergeTableFitsMovesAndButtons()
{
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    QVERIFY(seedWindow(session, window, m_tempDir.filePath(QStringLiteral("fit.db"))));
    panel.controller.openForLine(lineOf({QStringLiteral("7g7f")}));
    auto *merge = window.findChild<JosekiMergeDialog*>();
    QVERIFY(merge);
    auto *table = merge->findChild<QTableView*>();
    QVERIFY(table);
    // 表記の一覧は [i] が i+1 手目（棋譜欄の「開始局面」行は含まない）
    const QString moveText = table->model()->index(0, 1).data().toString();
    QVERIFY2(moveText.contains(QStringLiteral("７六歩")), qPrintable(moveText));
    QVERIFY(table->columnWidth(1) >= table->fontMetrics().horizontalAdvance(moveText));
    const QString btnText = table->model()->index(0, 2).data().toString();
    QVERIFY(table->columnWidth(2) >= table->fontMetrics().horizontalAdvance(btnText) + 16);
    QVERIFY(table->rowHeight(0) < 2 * table->fontMetrics().height() + 20);
}

/// 「マージ ▼」→「現在の棋譜から」は、表示中の手順（表示中の手を通る分岐）の手を並べる
void TestJosekiWindow::testMergeFromCurrentKifuUsesShownLine()
{
    JosekiBookSession session;
    JosekiPanel panel(&session);
    KifParseResult record;
    record.mainline = lineOf({QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("2g2f")});
    QVERIFY(KifuBranchTreeBuilder::buildFromKifParseResult(&panel.tree, record));
    panel.navState.setCurrentNode(panel.tree.mainLine().at(2));  // 2手目を表示中
    emit panel.window.mergeRequested(JosekiWindow::MergeSource::CurrentKifu);
    auto *merge = panel.window.findChild<JosekiMergeDialog *>();
    QVERIFY(merge && merge->isVisible());
    auto *table = merge->findChild<QTableView *>();
    QCOMPARE(table->model()->rowCount(), 3);
    const QString moveText = table->model()->index(1, 1).data().toString();
    QVERIFY2(moveText.contains(QStringLiteral("３四歩")), qPrintable(moveText));
}

/// 1手目の局面は平手・駒落ちなら手合の名前、それ以外は「1手目」と表示する
void TestJosekiWindow::testPositionSummaryNamesHandicapOrPly()
{
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    window.setCurrentSfen(initialSfen());
    QVERIFY(window.m_positionBar->m_positionSummaryLabel->text().startsWith(QStringLiteral("初期配置")));
    window.setCurrentSfen(QStringLiteral("lnsgkgsn1/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL w - 1"));
    QVERIFY2(window.m_positionBar->m_positionSummaryLabel->text().startsWith(QStringLiteral("香落ち")),
             qPrintable(window.m_positionBar->m_positionSummaryLabel->text()));
    window.setCurrentSfen(QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b G 1"));
    QVERIFY2(window.m_positionBar->m_positionSummaryLabel->text().startsWith(QStringLiteral("1手目")),
             qPrintable(window.m_positionBar->m_positionSummaryLabel->text()));
}

/// 読み込めなかったファイルは履歴に入れない
void TestJosekiWindow::testHistoryKeepsOnlyLoadedFiles()
{
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    const QString book = m_tempDir.filePath(QStringLiteral("history.db"));
    QVERIFY(seedWindow(session, window, book));
    session.clearRecentFiles();
    const QString broken = m_tempDir.filePath(QStringLiteral("broken.db"));
    QFile file(broken);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("not a book\n");
    file.close();

    // 読み込み失敗の警告は非同期の完了後に出るので、出るまで繰り返し応答する
    m_responseRole = QMessageBox::AcceptRole;
    m_messageSeen = false;
    QTimer responder;
    connect(&responder, &QTimer::timeout, this, &TestJosekiWindow::respondToMessageBox);
    responder.start(20);
    panel.controller.openFile(broken);
    QTRY_VERIFY(!window.m_session->isBusy() && m_messageSeen);
    responder.stop();
    QVERIFY(!window.m_session->recentFiles().contains(broken));

    panel.controller.openFile(book);
    QTRY_VERIFY(!window.m_session->isBusy());
    QCOMPARE(window.m_session->recentFiles().value(0), book);
}

/// 「自動読込」: 起動時の設定の読み込みで前回のファイルを消さず、初めて表示したときに読み込む。
/// 表示しないまま閉じても前回のファイルを覚えている。履歴をクリアしたら読み込まない
void TestJosekiWindow::testAutoLoadAtStartup()
{
    const QString book = m_tempDir.filePath(QStringLiteral("auto.db"));
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    {
        JosekiBookSession session;
        session.restoreSaved();  // 起動時に合成ルートが戻す
        JosekiPanel panel(&session);
        JosekiWindow &window = panel.window;
        QVERIFY(seedWindow(session, window, book));
    }
    QCOMPARE(JosekiSettings::josekiWindowLastFilePath(), book);
    JosekiSettings::josekiWindowAutoLoadEnabled.set(true);
    {
        JosekiBookSession session;
        session.restoreSaved();  // 起動時に合成ルートが戻す
        JosekiPanel panel(&session);
        JosekiWindow &window = panel.window;
        QCOMPARE(window.m_session->deferredLoadPath(), book);
        // 表示しないまま閉じても、前回のファイルを覚えている
        QCOMPARE(JosekiSettings::josekiWindowLastFilePath(), book);
    }
    {
        JosekiBookSession session;
        session.restoreSaved();  // 起動時に合成ルートが戻す
        JosekiPanel panel(&session);
        JosekiWindow &window = panel.window;
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTRY_VERIFY(window.m_session->filePath() == book && !window.m_session->isBusy());
        QCOMPARE(window.m_session->movesAt(initialSfen()).size(), 1);
        QCOMPARE(JosekiSettings::josekiWindowLastFilePath(), book);
    }
    {
        JosekiBookSession session;
        session.restoreSaved();  // 起動時に合成ルートが戻す
        JosekiPanel panel(&session);
        JosekiWindow &window = panel.window;
        QCOMPARE(window.m_session->deferredLoadPath(), book);
        panel.controller.clearRecentFiles();
        QVERIFY(window.m_session->deferredLoadPath().isEmpty());
        QVERIFY(JosekiSettings::josekiWindowLastFilePath().isEmpty());
    }
    // 表示する前に別のファイルを作ったら、前回のファイルは読み込まない
    QVERIFY(JosekiBookFile::save(book, JosekiBookFile::load(book).book).success);
    JosekiSettings::josekiWindowLastFilePath.set(book);
    JosekiSettings::josekiWindowRecentFiles.set({book});
    JosekiBookSession session;
    session.restoreSaved();  // 起動時に合成ルートが戻す
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    QCOMPARE(window.m_session->deferredLoadPath(), book);
    panel.controller.newBook();
    QVERIFY(window.m_session->deferredLoadPath().isEmpty());
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(!window.m_session->isBusy());
    QVERIFY(window.m_session->filePath().isEmpty());
}

/// 「履歴をクリア」の後は、開き直すか保存するまで次回の自動読込の対象にしない
void TestJosekiWindow::testClearHistoryStopsAutoLoad()
{
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    const QString book = m_tempDir.filePath(QStringLiteral("clear.db"));
    QVERIFY(seedWindow(session, window, book));
    QCOMPARE(JosekiSettings::josekiWindowLastFilePath(), book);
    panel.controller.clearRecentFiles();
    QVERIFY(JosekiSettings::josekiWindowLastFilePath().isEmpty());
    QVERIFY(session.save(book));
    QCOMPARE(JosekiSettings::josekiWindowLastFilePath(), book);
}

void TestJosekiWindow::testDirtyStatusSurvivesRefresh()
{
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    QVERIFY(seedWindow(session, window, m_tempDir.filePath(QStringLiteral("dirty.db"))));
    session.setModified(true);
    window.updateJosekiDisplay();
    QCOMPARE(window.m_statusBar->m_fileStatusLabel->text(), QStringLiteral("未保存"));
    QVERIFY(session.removeMove(initialSfen(), QStringLiteral("7g7f")));
    window.updateJosekiDisplay();
    QCOMPARE(window.m_statusBar->m_fileStatusLabel->text(), QStringLiteral("未保存"));
    session.setModified(false);
    QVERIFY(window.m_statusBar->m_fileStatusLabel->text().isEmpty());
}

void TestJosekiWindow::testConfirmClose_data()
{
    QTest::addColumn<int>("role");
    QTest::addColumn<bool>("accepted");
    QTest::addColumn<bool>("saved");
    QTest::newRow("save") << int(QMessageBox::AcceptRole) << true << true;
    QTest::newRow("discard") << int(QMessageBox::DestructiveRole) << true << false;
    QTest::newRow("cancel") << int(QMessageBox::RejectRole) << false << false;
}

void TestJosekiWindow::testConfirmClose()
{
    QFETCH(int, role);
    QFETCH(bool, accepted);
    QFETCH(bool, saved);
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    const QString path = m_tempDir.filePath(QStringLiteral("close.db"));
    QVERIFY(seedWindow(session, window, path));
    const QString key = SfenUtils::normalizeSfenKey(initialSfen());
    QVERIFY(session.updateMove(initialSfen(), {QStringLiteral("7g7f"), QStringLiteral("none"), 99, 32, 1, {}}));
    m_responseRole = static_cast<QMessageBox::ButtonRole>(role);
    m_messageSeen = false;
    QTimer::singleShot(0, this, &TestJosekiWindow::respondToMessageBox);
    QCOMPARE(panel.controller.confirmClose(), accepted);
    QVERIFY(m_messageSeen);
    // 棋譜の未保存の警告と同じ見た目で、どの定跡ファイルかを添える
    if (kMessageHasTitle) QCOMPARE(m_lastMessageTitle, QStringLiteral("未保存の定跡"));
    QCOMPARE(m_lastMessageText, QStringLiteral("定跡に未保存の変更があります。保存しますか？"));
    QCOMPARE(m_lastMessageIcon, QMessageBox::Warning);
    QCOMPARE(m_lastMessageInformative, QStringLiteral("定跡ファイル: close.db"));
    const auto disk = JosekiBookFile::load(path);
    QVERIFY(disk.success);
    QCOMPARE(disk.book.movesAt(key).first().value, saved ? 99 : 10);
    QCOMPARE(window.m_session->isModified(), !saved);
}

/// 定跡ドックを閉じるときに「破棄」を選ぶと、定跡は保存した内容に戻る（閉じても矢印・対局に使い続けるため）
void TestJosekiWindow::testDockCloseDiscardRevertsBook()
{
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    QDockWidget dock(QStringLiteral("定跡"));
    panel.controller.attachDock(&dock);
    const QString path = m_tempDir.filePath(QStringLiteral("dock-close.db"));
    QVERIFY(seedWindow(session, window, path));
    const QString key = SfenUtils::normalizeSfenKey(initialSfen());
    QVERIFY(session.updateMove(initialSfen(), {QStringLiteral("7g7f"), QStringLiteral("none"), 99, 32, 1, {}}));
    QVERIFY(window.m_session->isModified());
    // 未保存の間はドックの題名に印を付ける
    QCOMPARE(dock.windowTitle(), QStringLiteral("定跡 *"));

    m_responseRole = QMessageBox::DestructiveRole;
    m_messageSeen = false;
    QTimer::singleShot(0, this, &TestJosekiWindow::respondToMessageBox);
    dock.show();
    QVERIFY(dock.close());
    QVERIFY(m_messageSeen);
    QTRY_VERIFY(!window.m_session->isBusy());
    QVERIFY(!window.m_session->isModified());
    QCOMPARE(window.m_session->movesAt(key).first().value, 10);
    QCOMPARE(dock.windowTitle(), QStringLiteral("定跡"));

    // 新しい定跡（ファイルなし）の変更を破棄すると空の定跡になる
    panel.controller.newBook();
    session.addMove(initialSfen(), {QStringLiteral("7g7f"), QStringLiteral("none"), 10, 32, 1, {}});
    m_messageSeen = false;
    QTimer::singleShot(0, this, &TestJosekiWindow::respondToMessageBox);
    dock.show();
    QVERIFY(dock.close());
    QVERIFY(m_messageSeen);
    QVERIFY(!window.m_session->isModified());
    QVERIFY(window.m_session->movesAt(key).isEmpty());
}

/// アプリの終了で未保存の定跡を確かめた後は、切り離したドックが閉じられても確かめ直さない。
/// Qt は終了のときにすべてのウィンドウを閉じ、断られると終了をやめるので、2度目の確認を出すと
/// 「破棄」を選んだ後にもう一度聞き、取りやめれば主画面だけ閉じたままアプリが残る
void TestJosekiWindow::testDockCloseAfterQuitConfirmed()
{
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    QDockWidget dock(QStringLiteral("定跡"));
    panel.controller.attachDock(&dock);
    const QString path = m_tempDir.filePath(QStringLiteral("quit.db"));
    QVERIFY(seedWindow(session, window, path));
    QVERIFY(session.updateMove(initialSfen(), {QStringLiteral("7g7f"), QStringLiteral("none"), 99, 32, 1, {}}));
    dock.setFloating(true);
    dock.show();

    // 主画面を閉じるときの確認で「破棄」を選び、アプリを終える
    m_responseRole = QMessageBox::DestructiveRole;
    m_messageSeen = false;
    QTimer::singleShot(0, this, &TestJosekiWindow::respondToMessageBox);
    QVERIFY(panel.controller.confirmClose());
    QVERIFY(m_messageSeen);
    panel.controller.releaseDock();

    // 終了でドックが閉じられても聞き直さない（出れば応えて、出たことを記録する）
    m_messageSeen = false;
    QTimer::singleShot(0, this, &TestJosekiWindow::respondToMessageBox);
    QVERIFY(dock.close());
    QVERIFY(!m_messageSeen);
    // 定跡はそのまま（保存も、保存した内容への巻き戻しもしない）
    QVERIFY(window.m_session->isModified());
    const auto disk = JosekiBookFile::load(path);
    QVERIFY(disk.success);
    QCOMPARE(disk.book.movesAt(SfenUtils::normalizeSfenKey(initialSfen())).first().value, 10);
}

/// 「自動読込」をオフにして起動しても、前回のファイルの記録は消えない（後でオンにすれば次の起動で読み込む）
void TestJosekiWindow::testAutoLoadOffKeepsLastFile()
{
    const QString book = m_tempDir.filePath(QStringLiteral("auto-off.db"));
    {
        JosekiBookSession session;
        session.restoreSaved();  // 起動時に合成ルートが戻す
        JosekiPanel panel(&session);
        JosekiWindow &window = panel.window;
        QVERIFY(seedWindow(session, window, book));
    }
    QCOMPARE(JosekiSettings::josekiWindowLastFilePath(), book);
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    {
        JosekiBookSession session;
        session.restoreSaved();  // 起動時に合成ルートが戻す
        JosekiPanel panel(&session);
        JosekiWindow &window = panel.window;
        QVERIFY(window.m_session->deferredLoadPath().isEmpty());
        QCOMPARE(JosekiSettings::josekiWindowLastFilePath(), book);
    }
    JosekiSettings::josekiWindowAutoLoadEnabled.set(true);
    JosekiBookSession session;
    session.restoreSaved();  // 起動時に合成ルートが戻す
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    QCOMPARE(window.m_session->deferredLoadPath(), book);
}

void TestJosekiWindow::testConfirmCloseSavesNewFile()
{
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    // 前回のファイルの読み込みを待っている間は定跡を変えられないので、自動読込を切る
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    QVERIFY(session.addMove(initialSfen(), {QStringLiteral("7g7f"), QStringLiteral("none"), 10, 32, 1, {}}));
    QVERIFY(window.m_toolBar->m_saveButton->isEnabled());
    m_newSavePath = m_tempDir.filePath(QStringLiteral("close-new.db"));
    m_responseRole = QMessageBox::AcceptRole;
    QTimer::singleShot(0, this, &TestJosekiWindow::respondToMessageBox);
    QVERIFY(panel.controller.confirmClose());
    QCOMPARE(m_lastMessageInformative, QStringLiteral("新しい定跡（まだファイルに保存していません）"));
    QVERIFY(!window.m_session->isBusy());
    QVERIFY(!window.m_session->isModified());
    QVERIFY(JosekiBookFile::load(m_newSavePath).success);
    m_newSavePath.clear();
}

void TestJosekiWindow::testConfirmCloseWhileSaving()
{
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    const QString path = m_tempDir.filePath(QStringLiteral("close-busy.db"));
    QVERIFY(seedWindow(session, window, path));
    panel.controller.saveTo(path);
    m_messageSeen = false;
    m_responseRole = QMessageBox::AcceptRole;
    QTimer::singleShot(0, this, &TestJosekiWindow::respondToMessageBox);
    QVERIFY(!panel.controller.confirmClose());
    QVERIFY(m_messageSeen);
    QTRY_VERIFY(!window.m_session->isBusy());
    QVERIFY(panel.controller.confirmClose());
}

void TestJosekiWindow::testMoveValidation_data()
{
    QTest::addColumn<QString>("sfen");
    QTest::addColumn<QString>("usi");
    QTest::addColumn<bool>("valid");
    QTest::newRow("pawn") << initialSfen() << QStringLiteral("7g7f") << true;
    QTest::newRow("same-square") << initialSfen() << QStringLiteral("7g7g") << false;
    QTest::newRow("opponent-piece") << initialSfen() << QStringLiteral("3c3d") << false;
    QTest::newRow("empty-square") << initialSfen() << QStringLiteral("7f7e") << false;
    QTest::newRow("pawn-jump") << initialSfen() << QStringLiteral("7g7e") << false;
    QTest::newRow("promotion-outside-zone") << initialSfen() << QStringLiteral("7g7f+") << false;
    QTest::newRow("drop-without-hand") << initialSfen() << QStringLiteral("P*5e") << false;
    const QString drop = QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b P 1");
    QTest::newRow("drop") << drop << QStringLiteral("P*5e") << true;
    QTest::newRow("dead-drop") << drop << QStringLiteral("P*4a") << false;
    QTest::newRow("double-pawn") << QStringLiteral("4k4/9/9/9/9/9/4P4/9/4K4 b P 1")
                                     << QStringLiteral("P*5e") << false;
    QTest::newRow("promote") << QStringLiteral("4k4/9/P8/9/9/9/9/9/4K4 b - 1")
                              << QStringLiteral("9c9b+") << true;
    QTest::newRow("must-promote") << QStringLiteral("4k4/P8/9/9/9/9/9/9/4K4 b - 1")
                                   << QStringLiteral("9b9a") << false;
    QTest::newRow("self-check") << QStringLiteral("4r3k/9/9/9/9/9/9/4G4/4K4 b - 1")
                                 << QStringLiteral("5h4h") << false;
    QTest::newRow("white") << QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL w - 1")
                            << QStringLiteral("3c3d") << true;
}

void TestJosekiWindow::testMoveValidation()
{
    QFETCH(QString, sfen);
    QFETCH(QString, usi);
    QFETCH(bool, valid);
    JosekiMoveDialog dialog;
    dialog.setCurrentSfen(sfen);
    setMoves(dialog, usi);
    auto *buttons = dialog.findChild<QDialogButtonBox*>();
    QVERIFY(buttons);
    QCOMPARE(buttons->button(QDialogButtonBox::Ok)->isEnabled(), valid);
    dialog.accept(); // Enter や直接 accept() でも不正な手を登録できない
    QCOMPARE(dialog.result(), valid ? int(QDialog::Accepted) : int(QDialog::Rejected));
}

void TestJosekiWindow::testReplyValidationAndPreview()
{
    JosekiMoveDialog dialog;
    dialog.setCurrentSfen(initialSfen());
    setMoves(dialog, QStringLiteral("7g7f"));
    auto *buttons = dialog.findChild<QDialogButtonBox*>();
    auto *input = dialog.findChild<JosekiMoveInputWidget*>(QStringLiteral("moveInput"));
    auto *reply = dialog.findChild<JosekiMoveInputWidget*>(QStringLiteral("nextMoveInput"));
    QVERIFY(input && reply && buttons);
    // 指し手は局面の合法手の一覧から選ぶ（30手）。予想応手は着手後の局面の合法手と「なし」
    auto *moves = input->findChild<QComboBox*>(QStringLiteral("moveInputCombo"));
    auto *replies = reply->findChild<QComboBox*>(QStringLiteral("nextMoveInputCombo"));
    QVERIFY(moves && replies);
    QCOMPARE(moves->currentText(), QStringLiteral("▲７六歩(77)"));
    QCOMPARE(moves->count(), 30);
    QCOMPARE(replies->count(), 31);
    QCOMPARE(replies->itemData(0).toString(), QStringLiteral("none"));
    setMoves(dialog, QStringLiteral("7g7f"), QStringLiteral("8c8d"));
    QVERIFY(buttons->button(QDialogButtonBox::Ok)->isEnabled());
    QCOMPARE(replies->currentText(), QStringLiteral("△８四歩(83)"));
    // 着手後の局面の合法手でない予想応手は選べない
    setMoves(dialog, QStringLiteral("7g7f"), QStringLiteral("7f7e"));
    QVERIFY(!buttons->button(QDialogButtonBox::Ok)->isEnabled());
    setMoves(dialog, QStringLiteral("7g7f"), QStringLiteral("8c8c"));
    QVERIFY(!buttons->button(QDialogButtonBox::Ok)->isEnabled());
    setMoves(dialog, QStringLiteral("7g7f"), QStringLiteral("none"));
    QVERIFY(buttons->button(QDialogButtonBox::Ok)->isEnabled());
    setMoves(dialog, QStringLiteral("7g7e"));
    QVERIFY(!buttons->button(QDialogButtonBox::Ok)->isEnabled());
    QVERIFY(!reply->isEnabled());
    setMoves(dialog, QStringLiteral("7g7f"), QStringLiteral("8c8d"));
    QVERIFY(buttons->button(QDialogButtonBox::Ok)->isEnabled());
    QVERIFY(reply->isEnabled());
    // 一覧で選び直すと、予想応手の一覧も着手後の局面に替わる
    moves->setCurrentIndex(moves->findData(QStringLiteral("2g2f")));
    QCOMPARE(dialog.entry().move, QStringLiteral("2g2f"));
    QCOMPARE(dialog.entry().nextMove.value_or(QString()), QStringLiteral("8c8d"));
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const QString shots = qEnvironmentVariable("JOSEKI_SCREENSHOT_DIR");
    if (!shots.isEmpty()) QVERIFY(dialog.grab().save(shots + QStringLiteral("/joseki-add.png")));
}

void TestJosekiWindow::acceptMoveEdit()
{
    auto *dialog = qobject_cast<JosekiMoveDialog*>(QApplication::activeModalWidget());
    QVERIFY(dialog);
    QCOMPARE(dialog->entry().move, QStringLiteral("7g7f"));
    QCOMPARE(dialog->entry().frequency, 2000000);
    auto *reply = dialog->findChild<JosekiMoveInputWidget*>(QStringLiteral("nextMoveInput"));
    QVERIFY(reply && reply->isVisible());
    JosekiMove edited = dialog->entry();
    QCOMPARE(edited.nextMove.value_or(QString()), QStringLiteral("8c8d"));
    edited.nextMove = QStringLiteral("3c3d");
    dialog->setEntry(edited);
    dialog->accept();
}

void TestJosekiWindow::testEditReplyAndLargeFrequency()
{
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    const QString path = m_tempDir.filePath(QStringLiteral("edit-reply.db"));
    QVERIFY(seedWindow(session, window, path));
    const QString key = SfenUtils::normalizeSfenKey(initialSfen());
    QVERIFY(session.updateMove(initialSfen(), {QStringLiteral("7g7f"), QStringLiteral("8c8d"), 10, 32, 2000000, {}}));
    window.updateJosekiDisplay();
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QTimer::singleShot(0, this, &TestJosekiWindow::acceptMoveEdit);
    window.onRowActionRequested(JosekiTableView::RowAction::Edit, 0);
    QCOMPARE(window.m_model->moves().first().nextMove.value_or(QString()), QStringLiteral("3c3d"));
    QCOMPARE(window.m_model->moves().first().frequency, 2000000);
    QVERIFY(session.save(path));
    const auto saved = JosekiBookFile::load(path);
    QVERIFY(saved.success);
    QCOMPARE(saved.book.movesAt(key).first().nextMove.value_or(QString()), QStringLiteral("3c3d"));
    QCOMPARE(saved.book.movesAt(key).first().frequency, 2000000);
}

void TestJosekiWindow::testColumnWidthsSurviveRefresh()
{
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    {
        JosekiBookSession session;
        JosekiPanel panel(&session);
        JosekiWindow &window = panel.window;
        QVERIFY(seedWindow(session, window, m_tempDir.filePath(QStringLiteral("widths.db"))));
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        // 利用者が見出しの境目をドラッグした列だけを保存する（プログラムで変えた幅は保存しない）
        window.m_tableView->setColumnWidth(4, 90);
        HeaderDrag::resizeSection(window.m_tableView->horizontalHeader(), 2, 280);
        HeaderDrag::resizeSection(window.m_tableView->horizontalHeader(), 3, 270);
        const QList<int> saved = JosekiSettings::josekiWindowColumnWidths()();
        QCOMPARE(saved.value(2), 280);
        QCOMPARE(saved.value(3), 270);
        QCOMPARE(saved.value(4), 0);
        // 文字の大きさを変えても、利用者が決めた幅は変えない
        const int fontSize = window.m_fontHelper.fontSize();
        window.m_fontHelper.setFontSize(fontSize + 2);
        window.setCurrentSfen(initialSfen());
        QCOMPARE(window.m_tableView->columnWidth(2), 280);
        window.m_fontHelper.setFontSize(fontSize);
        window.hide();
        window.show();
        QCOMPARE(window.m_tableView->columnWidth(3), 270);
        const QString shots = qEnvironmentVariable("JOSEKI_SCREENSHOT_DIR");
        if (!shots.isEmpty()) {
            window.resize(1150, 600);
            QTest::qWait(30);
            QVERIFY(window.grab().save(shots + QStringLiteral("/joseki-window.png")));
        }
    }
    JosekiBookSession restoredBook;
    WindowActions restoredToggles;
    JosekiWindow restored(&restoredBook, restoredToggles.actions());
    restored.show();
    QVERIFY(QTest::qWaitForWindowExposed(&restored));
    QCOMPARE(restored.m_tableView->columnWidth(2), 280);
    QCOMPARE(restored.m_tableView->columnWidth(3), 270);
}

/// 自動の列幅は文字の大きさに合わせて広がり、A- で元の幅に戻る（A+ で広げた幅を下限にしない）
void TestJosekiWindow::testAutoColumnWidthsShrinkWithFont()
{
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    JosekiSettings::josekiWindowColumnWidths().set({});
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    QVERIFY(seedWindow(session, window, m_tempDir.filePath(QStringLiteral("autowidths.db"))));
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    // テストではアプリの書体を決めないので、表示したときに書体（ファミリー）が決まり直す。その書体で測り直してから比べる
    window.applyFontSize();
    const auto widths = [&window]() {
        QList<int> result;
        for (int col = 0; col < JosekiTableModel::ColumnCount - 1; ++col)
            result.append(window.m_tableView->columnWidth(col));
        return result;
    };
    const QList<int> initial = widths();
    for (int col = 0; col < JosekiTableModel::ColumnCount - 1; ++col)
        QVERIFY(initial.at(col) >= JosekiTableView::minimumColumnWidth(col));
    auto *increase = window.findChild<QPushButton *>(QStringLiteral("josekiFontIncrease"));
    auto *decrease = window.findChild<QPushButton *>(QStringLiteral("josekiFontDecrease"));
    QVERIFY(increase && decrease);
    const int size = window.m_fontHelper.fontSize();
    for (int i = 0; i < 4; ++i) increase->click();
    QVERIFY(window.m_fontHelper.fontSize() > size);
    QVERIFY(widths().at(JosekiTableModel::Move) > initial.at(JosekiTableModel::Move));
    // 上限で止まった分は数えず、同じ大きさまで戻す
    for (int i = 0; i < 4 && window.m_fontHelper.fontSize() > size; ++i) decrease->click();
    QCOMPARE(window.m_fontHelper.fontSize(), size);
    QCOMPARE(widths(), initial);
    JosekiSettings::josekiWindowFontSize.set(10);
}

/// 空の表の案内も A-/A+ に合わせて変わり、操作列のボタンは高さがそろう
void TestJosekiWindow::testFontSizeAppliesToGuideAndToolButtons()
{
    JosekiSettings::josekiWindowFontSize.set(10);
    const auto restore = qScopeGuard([] { JosekiSettings::josekiWindowFontSize.set(10); });
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    window.resize(1200, 500);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    const auto *guide = window.m_tableView->findChild<QLabel *>(QStringLiteral("josekiEmptyGuide"));
    QVERIFY(guide && guide->isVisible());

    const auto check = [&window, guide](int size) {
        QCoreApplication::processEvents();
        QCOMPARE(window.m_fontHelper.fontSize(), size);
        QCOMPARE(guide->font().pointSize(), size);
        const int height = window.m_toolBar->m_newButton->height();
        for (const auto *button : window.m_toolBar->findChildren<QPushButton *>())
            QVERIFY2(button->height() == height, qPrintable(button->text()));
    };
    check(10);
    window.m_toolBar->m_fontIncreaseButton->click();
    window.m_toolBar->m_fontIncreaseButton->click();
    check(12);
    // 案内が替わっても、隠れて出直しても同じ大きさ
    window.setCurrentSfen(initialSfen());
    window.hide();
    window.show();
    check(12);
    window.m_toolBar->m_fontDecreaseButton->click();
    check(11);
}

void TestJosekiWindow::testEmptyAndStoppedDisplay()
{
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    window.setCurrentSfen(initialSfen());
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(window.m_tableView->findChild<QLabel *>(QStringLiteral("josekiEmptyGuide"))->isVisible());
    window.resize(1100, 700);
    QCoreApplication::processEvents();
    QVERIFY(window.m_tableView->viewport()->rect().contains(window.m_tableView->findChild<QLabel *>(QStringLiteral("josekiEmptyGuide"))->geometry()));
    window.m_toolBar->m_stopButton->click();
    QVERIFY(!window.isDisplayEnabled());
    QVERIFY(window.m_toolBar->m_stopButton->isVisible()); // 空の定跡でも再開できる
    QVERIFY(window.m_tableView->findChild<QLabel *>(QStringLiteral("josekiEmptyGuide"))->text().contains(QStringLiteral("停止")));
    window.setCurrentSfen(QString());
    QCOMPARE(window.m_positionBar->m_positionSummaryLabel->text(), QStringLiteral("(未設定)"));
    QVERIFY(window.m_positionBar->m_sfenLabel->fullText().isEmpty());
    QVERIFY(!window.m_positionBar->m_copySfenButton->isEnabled());
    QVERIFY(!window.m_toolBar->m_addMoveButton->isEnabled());
    window.m_toolBar->m_stopButton->click();
    QVERIFY(window.isDisplayEnabled());
}

void TestJosekiWindow::testDialogCancelPersistsSize()
{
    JosekiMoveDialog dialog;
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const QSize size = dialog.size() + QSize(30, 40);
    dialog.resize(size);
    dialog.reject();
    QCOMPARE(JosekiSettings::josekiMoveDialogSize(), size);
    JosekiMoveDialog restored;
    QCOMPARE(restored.size(), size);
}

void TestJosekiWindow::acceptMoveAfterPositionChange()
{
    auto *dialog = qobject_cast<JosekiMoveDialog*>(QApplication::activeModalWidget());
    QVERIFY(dialog);
    auto *window = qobject_cast<JosekiWindow*>(dialog->parentWidget());
    QVERIFY(window);
    const QString afterMove = Position::sfenAfter(SfenUtils::hirateSfen(), QStringLiteral("2g2f"));
    QVERIFY(!afterMove.isEmpty());
    window->setCurrentSfen(afterMove);
    setMoves(*dialog, QStringLiteral("7g7f"));
    dialog->accept();
}

void TestJosekiWindow::testAddKeepsTargetPosition()
{
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    window.setCurrentSfen(initialSfen());
    QTimer::singleShot(0, this, &TestJosekiWindow::acceptMoveAfterPositionChange);
    window.onAddMoveRequested();
    const auto moves = window.m_session->movesAt(initialSfen());
    QCOMPARE(moves.size(), 1);
    QCOMPARE(moves.first().move, QStringLiteral("7g7f"));
    QVERIFY(!window.m_session->hasPosition(window.m_currentSfen));
}

void TestJosekiWindow::editMoveAfterPositionChange()
{
    auto *dialog = qobject_cast<JosekiMoveDialog*>(QApplication::activeModalWidget());
    QVERIFY(dialog);
    auto *window = qobject_cast<JosekiWindow*>(dialog->parentWidget());
    QVERIFY(window);
    window->setCurrentSfen(Position::sfenAfter(SfenUtils::hirateSfen(), QStringLiteral("2g2f")));
    JosekiMove edited = dialog->entry();
    edited.value = 99;
    dialog->setEntry(edited);
    dialog->accept();
}

void TestJosekiWindow::confirmDeleteAfterPositionChange()
{
    auto *box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
    QVERIFY(box);
    auto *window = qobject_cast<JosekiWindow*>(box->parentWidget());
    QVERIFY(window);
    window->setCurrentSfen(Position::sfenAfter(SfenUtils::hirateSfen(), QStringLiteral("2g2f")));
    box->button(QMessageBox::Yes)->click();
}

/// 編集・削除も、ダイアログを開いている間に局面が進んだら（対局中にエンジンが指すなど）、開いたときの局面の手に行う
void TestJosekiWindow::testEditAndDeleteKeepTargetPosition()
{
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    QVERIFY(seedWindow(session, window, m_tempDir.filePath(QStringLiteral("keep-target.db"))));
    QTimer::singleShot(0, this, &TestJosekiWindow::editMoveAfterPositionChange);
    window.onRowActionRequested(JosekiTableView::RowAction::Edit, 0);
    QCOMPARE(window.m_session->movesAt(initialSfen()).first().value, 99);
    QVERIFY(!window.m_session->hasPosition(window.m_currentSfen));

    window.setCurrentSfen(initialSfen());
    QTimer::singleShot(0, this, &TestJosekiWindow::confirmDeleteAfterPositionChange);
    window.onRowActionRequested(JosekiTableView::RowAction::Delete, 0);
    QVERIFY(!window.m_session->hasPosition(initialSfen()));
}

/// 同じ局面が続けて設定されたときは表を更新しない。人間が指せるかが変わったとき・定跡データを
/// 変えたとき・局面が変わったときは中身を入れ替える（行の増減は挿入・削除で知らせ、列幅を保つ）
void TestJosekiWindow::testSameSfenKeepsTableRows()
{
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    QVERIFY(seedWindow(session, window, m_tempDir.filePath(QStringLiteral("same.db"))));
    JosekiTableModel *model = window.m_model;
    QCOMPARE(model->rowCount(), 1);
    const auto cell = [model](int row, int column) { return model->index(row, column).data().toString(); };
    QCOMPARE(cell(0, JosekiTableModel::Play), QStringLiteral("着手"));
    QCOMPARE(cell(0, JosekiTableModel::Edit), QStringLiteral("編集"));

    // 同じ局面: 表は変えない
    QSignalSpy changed(model, &QAbstractItemModel::dataChanged);
    QSignalSpy reset(model, &QAbstractItemModel::modelReset);
    window.setCurrentSfen(initialSfen());
    QCOMPARE(changed.count(), 0);

    // 人間が指せなくなると「着手」の列だけ空になる
    window.setHumanCanPlayProvider([] { return false; });
    window.setCurrentSfen(initialSfen());
    QVERIFY(cell(0, JosekiTableModel::Play).isEmpty());
    QCOMPARE(cell(0, JosekiTableModel::Edit), QStringLiteral("編集"));
    window.setHumanCanPlayProvider([] { return true; });
    window.setCurrentSfen(initialSfen());
    QCOMPARE(cell(0, JosekiTableModel::Play), QStringLiteral("着手"));

    // 定跡手を足すと行が増える
    QSignalSpy inserted(model, &QAbstractItemModel::rowsInserted);
    session.addMove(initialSfen(), {QStringLiteral("2g2f"), QStringLiteral("none"), 5, 20, 1, {}});
    window.updateJosekiDisplay();
    QCOMPARE(model->rowCount(), 2);
    QCOMPARE(inserted.count(), 1);
    QCOMPARE(window.m_model->moves().size(), 2);

    // 定跡に無い局面では行が消え、戻すと戻る
    window.setCurrentSfen(QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL w - 1"));
    QCOMPARE(model->rowCount(), 0);
    window.setCurrentSfen(initialSfen());
    QCOMPARE(model->rowCount(), 2);
    QCOMPARE(reset.count(), 0);
}

/// 「着手」「編集」「削除」の列を押すと、その行の定跡手を指す・編集する・消す
/// 予想応手が「なし」の手には、次の局面の定跡手からやねうら王が先読みに使う手を灰色で出し、
/// 次の局面の定跡が変わればそれに合わせる
void TestJosekiWindow::testDerivedReplyFollowsNextPosition()
{
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    QVERIFY(seedWindow(session, window, m_tempDir.filePath(QStringLiteral("derived.db"))));
    const auto next = [&window](int role) { return window.m_model->index(0, JosekiTableModel::NextMove).data(role); };
    QCOMPARE(next(Qt::DisplayRole).toString(), QStringLiteral("なし"));

    // ▲７六歩の後の局面に △８四歩（出現頻度1）と △３四歩（出現頻度5）を登録する
    const QString after = Position::sfenAfter(initialSfen(), QStringLiteral("7g7f"));
    session.addMove(after, {QStringLiteral("8c8d"), QStringLiteral("none"), 0, 0, 1, {}});
    session.addMove(after, {QStringLiteral("3c3d"), QStringLiteral("none"), 0, 0, 5, {}});
    window.updateJosekiDisplay();
    QCOMPARE(next(Qt::DisplayRole).toString(), QStringLiteral("（△３四歩(33)）"));
    QCOMPARE(next(Qt::ForegroundRole).value<QColor>(), QColor(Qt::darkGray));

    // 予想応手を書けば、その手を普通の色で出す
    QVERIFY(session.updateMove(initialSfen(), {QStringLiteral("7g7f"), QStringLiteral("8c8d"), 10, 32, 1, {}}));
    window.updateJosekiDisplay();
    QCOMPARE(next(Qt::DisplayRole).toString(), QStringLiteral("△８四歩(83)"));
    QVERIFY(!next(Qt::ForegroundRole).isValid());
}

/// 「■ 停止」・「盤の手を登録」・「盤に矢印」は渡された QAction に結ぶ（どちらを変えても合う）。
/// 「盤の手を登録」がオンの間は状態欄に出す（登録するのは JosekiRegistrationController）
void TestJosekiWindow::testTogglesFollowActions()
{
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    JosekiBookSession session;
    CheckableAction display(true);
    CheckableAction record;
    CheckableAction arrows;
    JosekiWindow window(&session, {&display, &record, &arrows});
    QVERIFY(seedWindow(session, window, m_tempDir.filePath(QStringLiteral("toggles.db"))));

    QVERIFY(!window.m_toolBar->m_recordBoardMovesCheckBox->isChecked());
    window.m_toolBar->m_recordBoardMovesCheckBox->setChecked(true);
    QVERIFY(record.isChecked());
    QVERIFY2(window.m_statusBar->m_statusLabel->text().contains(QStringLiteral("盤の手を登録中")), qPrintable(window.m_statusBar->m_statusLabel->text()));
    record.setChecked(false);
    QVERIFY(!window.m_toolBar->m_recordBoardMovesCheckBox->isChecked());
    QVERIFY(!window.m_statusBar->m_statusLabel->text().contains(QStringLiteral("盤の手を登録中")));

    arrows.setChecked(true);
    QVERIFY(window.m_toolBar->m_boardArrowsCheckBox->isChecked());
    window.m_toolBar->m_boardArrowsCheckBox->setChecked(false);
    QVERIFY(!arrows.isChecked());

    QCOMPARE(window.m_model->rowCount(), 1);
    window.m_toolBar->m_stopButton->click();
    QVERIFY(!display.isChecked());
    QCOMPARE(window.m_toolBar->m_stopButton->text(), QStringLiteral("▶ 再開"));
    QCOMPARE(window.m_model->rowCount(), 0);
    display.setChecked(true);
    QVERIFY(!window.m_toolBar->m_stopButton->isChecked());
    QCOMPARE(window.m_toolBar->m_stopButton->text(), QStringLiteral("■ 停止"));
    QCOMPARE(window.m_model->rowCount(), 1);
}

/// ほかの部品が定跡を変えても表を作り直す（表示中ならすぐ、隠れていれば次に局面が届いたとき）
void TestJosekiWindow::testExternalChangesRefreshTable()
{
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    QVERIFY(seedWindow(session, window, m_tempDir.filePath(QStringLiteral("external.db"))));
    QCOMPARE(window.m_model->rowCount(), 1);

    session.addMove(initialSfen(), {QStringLiteral("2g2f"), QStringLiteral("none"), 0, 0, 1, {}});
    QCOMPARE(window.m_model->rowCount(), 1);
    window.setCurrentSfen(initialSfen());
    QCOMPARE(window.m_model->rowCount(), 2);

    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    session.addMove(initialSfen(), {QStringLiteral("5g5f"), QStringLiteral("none"), 0, 0, 1, {}});
    QCOMPARE(window.m_model->rowCount(), 3);
}

/// 「マージ ▼」の項目。定跡ファイル1つのドロップは開き、定跡ファイルを足している間は状態に出す
void TestJosekiWindow::testMergeMenuAndDroppedBook()
{
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    auto *menu = window.findChild<QMenu *>(QStringLiteral("josekiMergeMenu"));
    QVERIFY(menu);
    QStringList texts;
    const QList<QAction *> actions = menu->actions();
    for (QAction *action : actions) {
        if (!action->isSeparator()) texts << action->text();
    }
    QCOMPARE(texts, (QStringList{QStringLiteral("現在の棋譜から"), QStringLiteral("棋譜ファイルから"),
                                 QStringLiteral("複数の棋譜から..."), QStringLiteral("定跡ファイルから...")}));
    QVERIFY(window.acceptDrops());

    const QString path = m_tempDir.filePath(QStringLiteral("dropped.db"));
    {
        JosekiBookSession other;
        other.addMove(initialSfen(), {QStringLiteral("7g7f"), QStringLiteral("none"), 0, 0, 3, {}});
        QVERIFY(other.save(path));
    }
    panel.controller.openDroppedPaths({path});
    QTRY_VERIFY_WITH_TIMEOUT(!session.isBusy(), 5000);
    QCOMPARE(session.filePath(), path);

    // 足し終えたら結果のメッセージを出す（ここでは閉じる）
    QSignalSpy merged(&session, &JosekiBookSession::bookMerged);
    QVERIFY(session.startMergeBook(path, {}));
    QVERIFY2(window.m_statusBar->m_statusLabel->text().contains(QStringLiteral("定跡ファイルを足しています")),
             qPrintable(window.m_statusBar->m_statusLabel->text()));
    m_messageSeen = false;
    m_responseRole = QMessageBox::AcceptRole;
    m_responder.start();
    QVERIFY(merged.wait(5000));
    QTRY_VERIFY(m_messageSeen);
    QCOMPARE(session.movesAt(initialSfen()).constFirst().frequency, 6);
    QVERIFY(session.isModified());
}

/// 右クリックの並べ替え: 先頭へ・上へ・下へ移し、出現頻度・評価値の順に並べる。動かした手は選んだまま
void TestJosekiWindow::testReorderRows()
{
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    QVERIFY(seedWindow(session, window, m_tempDir.filePath(QStringLiteral("reorder.db"))));  // 7g7f（値10・頻度1）
    session.addMove(initialSfen(), {QStringLiteral("2g2f"), QStringLiteral("none"), 50, 0, 7, {}});
    session.addMove(initialSfen(), {QStringLiteral("5g5f"), QStringLiteral("none"), -20, 0, 3, {}});
    session.setModified(false);
    // 定跡が変わったときに表を作り直すのは、表示しているときだけ
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    window.updateJosekiDisplay();
    const auto order = [&window] {
        QStringList moves;
        for (const JosekiMove &move : window.m_model->moves()) moves << move.move;
        return moves;
    };
    using Action = JosekiTableView::RowAction;
    JosekiTableView *table = window.m_tableView;

    // 先頭の行は上へ動かせず、末尾の行は下へ動かせない
    table->updateMenuActions(0);
    QVERIFY(!table->action(Action::MoveToTop)->isEnabled());
    QVERIFY(!table->action(Action::MoveUp)->isEnabled());
    QVERIFY(table->action(Action::MoveDown)->isEnabled());
    table->updateMenuActions(2);
    QVERIFY(table->action(Action::MoveUp)->isEnabled());
    QVERIFY(!table->action(Action::MoveDown)->isEnabled());

    emit table->rowActionRequested(Action::MoveToTop, 2);
    QCOMPARE(order(), (QStringList{"5g5f", "7g7f", "2g2f"}));
    QCOMPARE(table->currentIndex().row(), 0);
    QVERIFY(session.isModified());
    emit table->rowActionRequested(Action::MoveDown, 0);
    QCOMPARE(order(), (QStringList{"7g7f", "5g5f", "2g2f"}));
    QCOMPARE(table->currentIndex().row(), 1);
    emit table->rowActionRequested(Action::MoveUp, 2);
    QCOMPARE(order(), (QStringList{"7g7f", "2g2f", "5g5f"}));
    emit table->rowActionRequested(Action::SortByFrequency, 0);
    QCOMPARE(order(), (QStringList{"2g2f", "5g5f", "7g7f"}));
    QCOMPARE(table->currentIndex().row(), 2);
    emit table->rowActionRequested(Action::SortByValue, 0);
    QCOMPARE(order(), (QStringList{"2g2f", "7g7f", "5g5f"}));

    // 並びはファイルに書く順なので、保存して読み直しても同じ
    QVERIFY(session.save(m_tempDir.filePath(QStringLiteral("reorder.db"))));
    JosekiBookSession reloaded;
    QVERIFY(reloaded.startLoad(m_tempDir.filePath(QStringLiteral("reorder.db"))));
    QTRY_VERIFY_WITH_TIMEOUT(!reloaded.isBusy(), 5000);
    QCOMPARE(reloaded.movesAt(initialSfen()).constFirst().move, QStringLiteral("2g2f"));
    QCOMPARE(reloaded.movesAt(initialSfen()).constLast().move, QStringLiteral("5g5f"));
}

/// 「棋譜に展開...」は定跡手がある局面で押せ、ダイアログの条件を知らせる。定跡を外れた手の表示は押すとその手数を知らせる
void TestJosekiWindow::testExpandAndDeviation()
{
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    QVERIFY(seedWindow(session, window, m_tempDir.filePath(QStringLiteral("expand.db"))));
    QVERIFY(window.m_toolBar->m_expandButton->isEnabled());
    window.setCurrentSfen(Position::sfenAfter(initialSfen(), QStringLiteral("2g2f")));
    QVERIFY(!window.m_toolBar->m_expandButton->isEnabled());
    window.setCurrentSfen(initialSfen());

    // ウィンドウは押したことを知らせるだけ（条件のダイアログは JosekiWindowController が出す）
    QSignalSpy expand(&window, &JosekiWindow::expandRequested);
    window.m_toolBar->m_expandButton->click();
    QCOMPARE(expand.count(), 1);
    QSignalSpy tree(&window, &JosekiWindow::treeRequested);
    window.m_toolBar->m_treeButton->click();
    QCOMPARE(tree.count(), 1);
    // 条件のダイアログで選んだ値は、次に開いたときも使う
    {
        JosekiExpandDialog dialog(&window);
        QTimer::singleShot(0, this, &TestJosekiWindow::acceptExpandDialog);
        QCOMPARE(dialog.exec(), int(QDialog::Accepted));
        QCOMPARE(dialog.options().maxPlies, 5);
    }
    QCOMPARE(JosekiSettings::josekiExpandMaxPlies(), 5);

    QSignalSpy deviation(&window, &JosekiWindow::deviationPlyRequested);
    window.setBookDeviation(-1, QString());
    QVERIFY(window.m_positionBar->m_deviationButton->isHidden());
    window.setBookDeviation(0, QString());
    QVERIFY(!window.m_positionBar->m_deviationButton->isHidden());
    QVERIFY(!window.m_positionBar->m_deviationButton->isEnabled());
    window.setBookDeviation(14, QStringLiteral("▲２五歩(26)"));
    QVERIFY(window.m_positionBar->m_deviationButton->text().contains(QStringLiteral("14手目の▲２五歩(26)")));
    window.m_positionBar->m_deviationButton->click();
    QCOMPARE(deviation.count(), 1);
    QCOMPARE(deviation.constFirst().constFirst().toInt(), 14);

    // 対局中・棋譜解析中・局面編集中は、棋譜を移る・変える操作を押せない（監査 2026-11-01 F9・F10）
    window.setDeviationEnabled(false);
    window.setExpandEnabled(false);
    QVERIFY(!window.m_positionBar->m_deviationButton->isEnabled());
    QVERIFY(!window.m_toolBar->m_expandButton->isEnabled());
    window.m_positionBar->onDeviationClicked();
    window.onExpandRequested();
    QCOMPARE(deviation.count(), 1);
    QCOMPARE(expand.count(), 1);
    // 外れた手が変わっても押せないまま。戻せば押せる
    window.setBookDeviation(12, QStringLiteral("△８四歩(83)"));
    QVERIFY(!window.m_positionBar->m_deviationButton->isEnabled());
    window.setDeviationEnabled(true);
    window.setExpandEnabled(true);
    QVERIFY(window.m_positionBar->m_deviationButton->isEnabled());
    QVERIFY(window.m_toolBar->m_expandButton->isEnabled());
}

void TestJosekiWindow::acceptExpandDialog()
{
    auto *dialog = qobject_cast<JosekiExpandDialog *>(QApplication::activeModalWidget());
    QVERIFY(dialog);
    dialog->findChild<QSpinBox *>(QStringLiteral("josekiExpandMaxPlies"))->setValue(5);
    dialog->accept();
}

void TestJosekiWindow::testButtonColumnsActOnRow()
{
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    QVERIFY(seedWindow(session, window, m_tempDir.filePath(QStringLiteral("buttons.db"))));
    // 定跡が変わったときに表を作り直すのは、表示しているときだけ
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QSignalSpy selected(&window, &JosekiWindow::josekiMoveSelected);
    emit window.m_tableView->clicked(window.m_model->index(0, JosekiTableModel::Play));
    QCOMPARE(selected.count(), 1);
    QCOMPARE(selected.first().first().toString(), QStringLiteral("7g7f"));
    // 人間が指せないときは「着手」を押しても指さない
    window.setHumanCanPlayProvider([] { return false; });
    window.updateJosekiDisplay();
    emit window.m_tableView->clicked(window.m_model->index(0, JosekiTableModel::Play));
    QCOMPARE(selected.count(), 1);

    m_responseRole = QMessageBox::YesRole;
    QTimer::singleShot(0, this, &TestJosekiWindow::respondToMessageBox);
    emit window.m_tableView->clicked(window.m_model->index(0, JosekiTableModel::Delete));
    m_responseRole = QMessageBox::AcceptRole;
    QCOMPARE(window.m_model->rowCount(), 0);
    QVERIFY(window.m_session->isModified());
}

/// 表を作った後で指せなくなってから「着手」を押すと、着手ボタンを消して押したことを知らせるだけ。
/// 指せるかの確かめと知らせは受け手（JosekiWindowController）が行い、ウィンドウはメッセージボックスを
/// 出さない（監査 2026-11-01 M16）
void TestJosekiWindow::testStalePlayLeavesNoticeToController()
{
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    QVERIFY(seedWindow(session, window, m_tempDir.filePath(QStringLiteral("stale.db"))));
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    bool canPlay = true;
    window.setHumanCanPlayProvider([&canPlay] { return canPlay; });
    window.updateJosekiDisplay();
    QVERIFY(window.m_model->humanCanPlay());

    canPlay = false;   // 表を作った後で終局・手番交代した
    QSignalSpy selected(&window, &JosekiWindow::josekiMoveSelected);
    m_messageSeen = false;
    QTimer::singleShot(0, this, &TestJosekiWindow::respondToMessageBox);
    emit window.m_tableView->clicked(window.m_model->index(0, JosekiTableModel::Play));
    QCoreApplication::processEvents();
    QVERIFY(!m_messageSeen);
    QCOMPARE(selected.count(), 1);
    QCOMPARE(selected.first().first().toString(), QStringLiteral("7g7f"));
    QVERIFY(!window.m_model->humanCanPlay());   // 着手ボタンは消えた
}

void TestJosekiWindow::testSfenRowKeepsTablePosition()
{
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    // 同じ局面を1手目と3手目に別々に登録した定跡
    const QString path = m_tempDir.filePath(QStringLiteral("registered-plies.db"));
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        const QByteArray position = initialSfen().section(QLatin1Char(' '), 0, 2).toUtf8();
        file.write("#YANEURAOU-DB2016 1.00\n"
                   "sfen " + position + " 1\n7g7f none 0 32 1\n"
                   "sfen " + position + " 3\n2g2f none 0 32 1\n");
    }
    QVERIFY(session.startLoad(path));
    QTRY_VERIFY_WITH_TIMEOUT(!session.isBusy(), 5000);

    window.setCurrentSfen(QString());
    window.resize(1100, 500);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QCoreApplication::processEvents();
    const int tableTop = window.m_tableView->y();
    // ツールバー＋局面行をコンパクトに保ち、定跡テーブルの表示領域を広く確保する
    QVERIFY2(tableTop < 120, qPrintable(QStringLiteral("tableTop too large: %1").arg(tableTop)));

    // 登録のある局面: SFEN を局面の行に出し、定跡の登録はツールチップと手数違いの印で示す
    window.setCurrentSfen(initialSfen());
    QCoreApplication::processEvents();
    QCOMPARE(window.m_positionBar->m_sfenLabel->fullText(), initialSfen());
    QVERIFY(window.m_positionBar->m_sfenLabel->toolTip().contains(QStringLiteral("定跡SFEN")));
    QVERIFY(window.m_positionBar->m_registeredPliesLabel->isVisible());
    QVERIFY(window.m_positionBar->m_registeredPliesLabel->text().contains(QStringLiteral("1, 3")));
    QCOMPARE(window.m_tableView->y(), tableTop);
    // コピーのボタンは SFEN のすぐ後ろに置く
    QVERIFY(window.m_positionBar->m_copySfenButton->x() - window.m_positionBar->m_sfenLabel->geometry().right() < 20);
    QVERIFY(window.m_positionBar->m_sfenLabel->width() >= window.m_positionBar->m_sfenLabel->fontMetrics().horizontalAdvance(initialSfen()));

    // 登録のない局面
    const QString after = Position::sfenAfter(initialSfen(), QStringLiteral("7g7f"));
    window.setCurrentSfen(after);
    QCoreApplication::processEvents();
    QVERIFY(window.m_positionBar->m_sfenLabel->toolTip().contains(QStringLiteral("該当なし")));
    QVERIFY(!window.m_positionBar->m_registeredPliesLabel->isVisible());
    QCOMPARE(window.m_tableView->y(), tableTop);

    window.m_positionBar->m_copySfenButton->click();
    QCOMPARE(QApplication::clipboard()->text(), after);

    // 表示を止めても行は同じ
    window.m_toolBar->m_stopButton->click();
    QCoreApplication::processEvents();
    QCOMPARE(window.m_positionBar->m_sfenLabel->fullText(), after);
    QVERIFY(!window.m_positionBar->m_sfenLabel->toolTip().contains(QStringLiteral("該当なし")));
    QCOMPARE(window.m_tableView->y(), tableTop);
    window.m_toolBar->m_stopButton->click();
}

void TestJosekiWindow::testSfenElidesInNarrowWindow()
{
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    window.setCurrentSfen(initialSfen());
    window.resize(window.minimumSizeHint().width(), 500);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QCoreApplication::processEvents();
    // SFEN が行を押し広げず、コピーのボタンはウィンドウの中に残る
    QVERIFY(window.m_positionBar->m_sfenLabel->width() < window.m_positionBar->m_sfenLabel->fontMetrics().horizontalAdvance(initialSfen()));
    QVERIFY(window.m_positionBar->rect().contains(window.m_positionBar->m_copySfenButton->geometry()));
}

void TestJosekiWindow::testBoardEntersMoveAndReply()
{
    JosekiMoveDialog dialog;
    dialog.setCurrentSfen(initialSfen());
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QCoreApplication::processEvents();
    auto *ok = dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
    auto *replies = dialog.findChild<QComboBox*>(QStringLiteral("nextMoveInputCombo"));
    auto *moves = dialog.findChild<QComboBox*>(QStringLiteral("moveInputCombo"));
    auto *guide = dialog.findChild<ElideLabel*>(QStringLiteral("moveGuide"));
    ShogiView *view = boardViewOf(dialog);
    QVERIFY(ok && replies && moves && guide);
    QCOMPARE(QApplication::focusWidget(), moves);  // 開いたらキーボードで一覧を選べる
    const QPoint boardPosition = view->mapTo(&dialog, QPoint());
    const QString moveGuide = guide->fullText();
    QVERIFY(!moveGuide.isEmpty());
    QVERIFY(!ok->isEnabled());
    QVERIFY(!dialog.findChild<QLabel*>(QStringLiteral("moveError"))->isVisible());  // 開いた直後は誤りではない
    QCOMPARE(view->board()->toSfen(), initialSfen());

    // 盤で指した手が指し手になり、盤は指した後の局面になる
    playOnBoard(dialog, QPoint(7, 7), QPoint(7, 6));
    QCOMPARE(moves->currentData().toString(), QStringLiteral("7g7f"));
    QCOMPARE(dialog.entry().nextMove, std::nullopt);
    QVERIFY(ok->isEnabled());
    QVERIFY(guide->fullText() != moveGuide);
    const QString after = Position::sfenAfter(initialSfen(), QStringLiteral("7g7f"));
    QCOMPARE(view->board()->toSfen(), after);
    QCOMPARE(view->board()->currentPlayer(), Turn::White);

    // 手番でない側の駒はつまめない
    playOnBoard(dialog, QPoint(2, 7), QPoint(2, 6));
    QCOMPARE(dialog.entry().nextMove, std::nullopt);

    // 次に盤で指した手が予想応手になる
    playOnBoard(dialog, QPoint(3, 3), QPoint(3, 4));
    QCOMPARE(dialog.entry().move, QStringLiteral("7g7f"));
    QCOMPARE(dialog.entry().nextMove.value_or(QString()), QStringLiteral("3c3d"));
    QCOMPARE(view->board()->toSfen(), Position::sfenAfter(after, QStringLiteral("3c3d")));

    // 両方決まったら盤では指せない
    playOnBoard(dialog, QPoint(2, 7), QPoint(2, 6));
    QCOMPARE(dialog.entry().nextMove.value_or(QString()), QStringLiteral("3c3d"));

    // 予想応手を指し直す
    clickRetry(dialog, QStringLiteral("nextMoveInput"));
    QCOMPARE(dialog.entry().nextMove, std::nullopt);
    QCOMPARE(view->board()->toSfen(), after);
    playOnBoard(dialog, QPoint(8, 3), QPoint(8, 4));
    QCOMPARE(dialog.entry().nextMove.value_or(QString()), QStringLiteral("8c8d"));

    // 一覧で選んだ手も盤に出る
    replies->setCurrentIndex(replies->findData(QStringLiteral("3c3d")));
    QCOMPARE(view->board()->toSfen(), Position::sfenAfter(after, QStringLiteral("3c3d")));

    // 指し手を指し直すと予想応手も取り消して、登録する局面に戻る
    clickRetry(dialog, QStringLiteral("moveInput"));
    QVERIFY(dialog.entry().move.isEmpty());
    QCOMPARE(dialog.entry().nextMove, std::nullopt);
    QCOMPARE(view->board()->toSfen(), initialSfen());
    QVERIFY(!ok->isEnabled());
    QCOMPARE(guide->fullText(), moveGuide);
    playOnBoard(dialog, QPoint(2, 7), QPoint(2, 6));
    QCOMPARE(dialog.entry().move, QStringLiteral("2g2f"));
    QCOMPARE(dialog.entry().nextMove, std::nullopt);

    // 案内の文や選んだ手が変わっても盤は動かない
    QCoreApplication::processEvents();
    QCOMPARE(view->mapTo(&dialog, QPoint()), boardPosition);
}

void TestJosekiWindow::testBoardEntersDropAndForcedPromotion()
{
    // 持ち駒を打つ手
    JosekiMoveDialog drop;
    drop.setCurrentSfen(QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b P 1"));
    playOnBoard(drop, BoardCoordinates::standSquareOf(Piece::BlackPawn), QPoint(5, 5));
    QCOMPARE(drop.entry().move, QStringLiteral("P*5e"));

    // 成るしかない手は尋ねない
    JosekiMoveDialog promote;
    promote.setCurrentSfen(QStringLiteral("4k4/P8/9/9/9/9/9/9/4K4 b - 1"));
    playOnBoard(promote, QPoint(9, 2), QPoint(9, 1));
    QCOMPARE(promote.entry().move, QStringLiteral("9b9a+"));
}

void TestJosekiWindow::testEditBoardKeepsMove()
{
    JosekiMoveDialog dialog(nullptr, true);
    dialog.setCurrentSfen(initialSfen());
    setMoves(dialog, QStringLiteral("7g7f"), QStringLiteral("8c8d"));
    ShogiView *view = boardViewOf(dialog);
    const QString after = Position::sfenAfter(initialSfen(), QStringLiteral("7g7f"));
    QCOMPARE(view->board()->toSfen(), Position::sfenAfter(after, QStringLiteral("8c8d")));

    // 編集で変えられるのは予想応手だけ
    clickRetry(dialog, QStringLiteral("nextMoveInput"));
    QCOMPARE(view->board()->toSfen(), after);
    playOnBoard(dialog, QPoint(3, 3), QPoint(3, 4));
    QCOMPARE(dialog.entry().move, QStringLiteral("7g7f"));
    QCOMPARE(dialog.entry().nextMove.value_or(QString()), QStringLiteral("3c3d"));

    // 局面に合わない指し手（定跡ファイルの手）は誤りを出し、盤では指せない
    JosekiMoveDialog broken(nullptr, true);
    broken.setCurrentSfen(initialSfen());
    setMoves(broken, QStringLiteral("7g7e"));
    QCOMPARE(boardViewOf(broken)->board()->toSfen(), initialSfen());
    playOnBoard(broken, QPoint(7, 7), QPoint(7, 6));
    QCOMPARE(broken.entry().move, QStringLiteral("7g7e"));
    QVERIFY(!broken.findChild<QLabel*>(QStringLiteral("moveError"))->text().isEmpty());
}

void TestJosekiWindow::testMoveBoardKeepsSizeAndDirection()
{
    const int defaultSize = JosekiSettings::josekiMoveBoardSquareSize.defaultValue();
    int enlarged = 0;
    {
        JosekiMoveDialog dialog;
        auto *viewer = dialog.findChild<BoardViewerWidget*>();
        QVERIFY(viewer);
        QCOMPARE(viewer->view()->squareSize(), defaultSize);
        QVERIFY(!viewer->isFlipped());
        viewer->flipButton()->click();
        viewer->enlargeButton()->click();
        enlarged = viewer->view()->squareSize();
        QVERIFY(enlarged > defaultSize);
    }
    JosekiMoveDialog restored;
    auto *viewer = restored.findChild<BoardViewerWidget*>();
    QVERIFY(viewer->isFlipped());
    QCOMPARE(viewer->view()->squareSize(), enlarged);
    JosekiSettings::josekiMoveBoardFlipped.set(false);
    JosekiSettings::josekiMoveBoardSquareSize.set(defaultSize);
}

void TestJosekiWindow::testYbbDropMergeAndSaveLossWarning()
{
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    JosekiBookSession session;
    JosekiPanel panel(&session);

    const QString ybbPath = m_tempDir.filePath(QStringLiteral("sample.ybb"));
    {
        JosekiBook seed;
        seed.putMove(initialSfen(), {QStringLiteral("7g7f"), std::nullopt, 25, 20, 0, {}});
        QVERIFY(JosekiBookFile::save(ybbPath, seed).success);
    }

    // .ybb 単体ドロップでそのまま開ける
    panel.controller.openDroppedPaths({ybbPath});
    QTRY_VERIFY_WITH_TIMEOUT(!session.isBusy(), 5000);
    QCOMPARE(session.filePath(), ybbPath);
    QCOMPARE(session.movesAt(initialSfen()).constFirst().value, 25);
    QCOMPARE(session.movesAt(initialSfen()).constFirst().depth, 20);

    // 欠落する情報（予想応手・頻度・コメント）が無ければ確認ダイアログを出さずに上書き保存できる
    QVERIFY(session.updateMove(initialSfen(), {QStringLiteral("7g7f"), std::nullopt, 40, 28, 0, {}}));
    m_messageSeen = false;
    panel.controller.save();
    QTRY_VERIFY_WITH_TIMEOUT(!session.isBusy(), 5000);
    QVERIFY(!m_messageSeen);
    QCOMPARE(JosekiBookFile::load(ybbPath).book.movesAt(initialSfen()).constFirst().value, 40);

    // 予想応手・出現頻度・コメントを付けて .ybb 保存すると警告ダイアログが出る（キャンセルなら保存しない）
    QVERIFY(session.updateMove(
        initialSfen(),
        {QStringLiteral("7g7f"), QStringLiteral("3c3d"), 80, 32, 5, QStringLiteral("角道を開ける")}));
    m_messageSeen = false;
    m_responseRole = QMessageBox::RejectRole;
    QTimer::singleShot(0, this, &TestJosekiWindow::respondToMessageBox);
    panel.controller.save();
    QVERIFY(m_messageSeen);
    QVERIFY(m_lastMessageText.contains(QStringLiteral(".ybb")));
    QVERIFY(m_lastMessageText.contains(QStringLiteral("予想応手")));
    QVERIFY(m_lastMessageText.contains(QStringLiteral("出現頻度")));
    QVERIFY(m_lastMessageText.contains(QStringLiteral("コメント")));
    QVERIFY(session.isModified());
    QCOMPARE(JosekiBookFile::load(ybbPath).book.movesAt(initialSfen()).constFirst().value, 40);

    // 確認ダイアログで「保存する」を選ぶと保存される（confirmAction の Yes ボタンは YesRole）
    m_messageSeen = false;
    m_responseRole = QMessageBox::YesRole;
    QTimer::singleShot(0, this, &TestJosekiWindow::respondToMessageBox);
    panel.controller.save();
    QVERIFY(m_messageSeen);
    QTRY_VERIFY_WITH_TIMEOUT(!session.isBusy(), 5000);
    QVERIFY(!session.isModified());
    const auto reloaded = JosekiBookFile::load(ybbPath);
    QVERIFY(reloaded.success);
    QCOMPARE(reloaded.book.movesAt(initialSfen()).constFirst().value, 80);
    QCOMPARE(reloaded.book.movesAt(initialSfen()).constFirst().depth, 32);

    // 別の .ybb ファイルをマージできる
    const QString incomingYbb = m_tempDir.filePath(QStringLiteral("incoming.ybb"));
    {
        JosekiBook extra;
        extra.putMove(initialSfen(), {QStringLiteral("2g2f"), std::nullopt, 15, 18, 0, {}});
        QVERIFY(JosekiBookFile::save(incomingYbb, extra).success);
    }
    QSignalSpy merged(&session, &JosekiBookSession::bookMerged);
    QVERIFY(session.startMergeBook(incomingYbb, {}));
    m_messageSeen = false;
    m_responseRole = QMessageBox::AcceptRole;
    m_responder.start();
    QVERIFY(merged.wait(5000));
    QTRY_VERIFY(m_messageSeen);
    QCOMPARE(session.movesAt(initialSfen()).size(), 2);
    QVERIFY(session.hasMove(initialSfen(), QStringLiteral("2g2f")));
}

void TestJosekiWindow::testSbkDropMergeAndSaveLossWarning()
{
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    JosekiBookSession session;
    JosekiPanel panel(&session);

    const QString sbkPath = m_tempDir.filePath(QStringLiteral("sample.sbk"));
    {
        JosekiBook seed;
        seed.putMove(initialSfen(), {QStringLiteral("7g7f"), std::nullopt, 0, 0, 12, {}});
        QVERIFY(JosekiBookFile::save(sbkPath, seed).success);
    }

    // .sbk 単体ドロップでそのまま開ける
    panel.controller.openDroppedPaths({sbkPath});
    QTRY_VERIFY_WITH_TIMEOUT(!session.isBusy(), 5000);
    QCOMPARE(session.filePath(), sbkPath);
    QCOMPARE(session.movesAt(initialSfen()).constFirst().frequency, 12);

    // 欠落する情報（予想応手・評価値・深さ・コメント）が無ければ確認ダイアログを出さずに上書き保存できる
    QVERIFY(session.updateMove(initialSfen(), {QStringLiteral("7g7f"), std::nullopt, 0, 0, 25, {}}));
    m_messageSeen = false;
    panel.controller.save();
    QTRY_VERIFY_WITH_TIMEOUT(!session.isBusy(), 5000);
    QVERIFY(!m_messageSeen);
    QCOMPARE(JosekiBookFile::load(sbkPath).book.movesAt(initialSfen()).constFirst().frequency, 25);

    // 予想応手・評価値・深さ・コメントを付けて .sbk 保存すると警告ダイアログが出る（キャンセルなら保存しない）
    QVERIFY(session.updateMove(
        initialSfen(),
        {QStringLiteral("7g7f"), QStringLiteral("3c3d"), 80, 32, 40, QStringLiteral("角道を開ける")}));
    m_messageSeen = false;
    m_responseRole = QMessageBox::RejectRole;
    QTimer::singleShot(0, this, &TestJosekiWindow::respondToMessageBox);
    panel.controller.save();
    QVERIFY(m_messageSeen);
    QVERIFY(m_lastMessageText.contains(QStringLiteral(".sbk")));
    QVERIFY(m_lastMessageText.contains(QStringLiteral("予想応手")));
    QVERIFY(m_lastMessageText.contains(QStringLiteral("評価値")));
    QVERIFY(m_lastMessageText.contains(QStringLiteral("探索深さ")));
    QVERIFY(m_lastMessageText.contains(QStringLiteral("コメント")));
    QVERIFY(session.isModified());
    QCOMPARE(JosekiBookFile::load(sbkPath).book.movesAt(initialSfen()).constFirst().frequency, 25);

    // 確認ダイアログで「保存する」を選ぶと保存され、出現頻度のみが保たれる
    m_messageSeen = false;
    m_responseRole = QMessageBox::YesRole;
    QTimer::singleShot(0, this, &TestJosekiWindow::respondToMessageBox);
    panel.controller.save();
    QVERIFY(m_messageSeen);
    QTRY_VERIFY_WITH_TIMEOUT(!session.isBusy(), 5000);
    QVERIFY(!session.isModified());
    const auto reloaded = JosekiBookFile::load(sbkPath);
    QVERIFY(reloaded.success);
    QCOMPARE(reloaded.book.movesAt(initialSfen()).constFirst().frequency, 40);
    QCOMPARE(reloaded.book.movesAt(initialSfen()).constFirst().value, 0);
    QCOMPARE(reloaded.book.movesAt(initialSfen()).constFirst().depth, 0);
    QCOMPARE(reloaded.book.movesAt(initialSfen()).constFirst().nextMove, std::nullopt);
    QVERIFY(reloaded.book.movesAt(initialSfen()).constFirst().comment.isEmpty());

    // 別の .sbk ファイルをマージできる
    const QString incomingSbk = m_tempDir.filePath(QStringLiteral("incoming.sbk"));
    {
        JosekiBook extra;
        extra.putMove(initialSfen(), {QStringLiteral("2g2f"), std::nullopt, 0, 0, 18, {}});
        QVERIFY(JosekiBookFile::save(incomingSbk, extra).success);
    }
    QSignalSpy merged(&session, &JosekiBookSession::bookMerged);
    QVERIFY(session.startMergeBook(incomingSbk, {}));
    m_messageSeen = false;
    m_responseRole = QMessageBox::AcceptRole;
    m_responder.start();
    QVERIFY(merged.wait(5000));
    QTRY_VERIFY(m_messageSeen);
    QCOMPARE(session.movesAt(initialSfen()).size(), 2);
    QVERIFY(session.hasMove(initialSfen(), QStringLiteral("2g2f")));
}

void TestJosekiWindow::testReadOnlyOnTheFlyBookUiAndDropSwitch()
{
    JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
    const auto restoreThreshold = qScopeGuard([] {
        JosekiBookFile::setOnTheFlyThresholdBytesForTesting(0);
    });

    const QString s0 = initialSfen();
    const QString s7g = Position::sfenAfter(s0, QStringLiteral("7g7f"));
    const auto k0 = AperyBookCodec::hashFromSfen(s0);
    const auto k7g = AperyBookCodec::hashFromSfen(s7g);
    QVERIFY(k0 && k7g);

    // 1. Apery .bin ファイルを用意（初期局面 2 手＋7g7f 後 1 手 → 導いた応手表示も検証）
    const QString binPath = m_tempDir.filePath(QStringLiteral("apery_ui.bin"));
    {
        struct Rec {
            quint64 key;
            quint16 move;
            quint16 count;
            qint32 score;
        };
        QList<Rec> recs = {
            {*k0, *AperyBookCodec::encodeMove16(QStringLiteral("7g7f")), 100, 40},
            {*k0, *AperyBookCodec::encodeMove16(QStringLiteral("2g2f")), 50, 20},
            {*k7g, *AperyBookCodec::encodeMove16(QStringLiteral("3c3d")), 80, -10},
        };
        std::stable_sort(recs.begin(), recs.end(), [](const Rec &a, const Rec &b) { return a.key < b.key; });
        QByteArray raw(recs.size() * 16, Qt::Uninitialized);
        for (qsizetype i = 0; i < recs.size(); ++i) {
            uchar *p = reinterpret_cast<uchar *>(raw.data()) + i * 16;
            qToLittleEndian<quint64>(recs[i].key, p + 0);
            qToLittleEndian<quint16>(recs[i].move, p + 8);
            qToLittleEndian<quint16>(recs[i].count, p + 10);
            qToLittleEndian<qint32>(recs[i].score, p + 12);
        }
        QFile f(binPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        QCOMPARE(f.write(raw), raw.size());
    }

    // 2. .ybb と .db ファイルも用意
    const QString ybbPath = m_tempDir.filePath(QStringLiteral("otf_ui.ybb"));
    const QString dbPath = m_tempDir.filePath(QStringLiteral("editable_ui.db"));
    {
        JosekiBook seed;
        seed.putMove(s0, {QStringLiteral("7g7f"), std::nullopt, 30, 20, 10, {}});
        seed.putMove(s7g, {QStringLiteral("3c3d"), std::nullopt, -15, 18, 5, {}});
        QVERIFY(JosekiBookFile::save(ybbPath, seed).success);
        QVERIFY(JosekiBookFile::save(dbPath, seed).success);
    }

    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    window.setCurrentSfen(s0);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    // .bin 単体ドロップで開ける
    panel.controller.openDroppedPaths({binPath});
    QTRY_VERIFY_WITH_TIMEOUT(!session.isBusy(), 5000);
    QVERIFY(session.isReadOnly());
    QVERIFY(!session.canEdit());
    QVERIFY(!session.isModified());
    QCOMPARE(window.m_statusBar->m_fileStatusLabel->text(), QStringLiteral("読取専用"));
    QVERIFY(window.m_statusBar->m_statusLabel->text().contains(QStringLiteral("読取専用（オンザフライ）")));
    QVERIFY(!window.m_statusBar->m_statusLabel->text().contains(QStringLiteral("局面数:")));

    // 編集・保存・マージ系ボタンは無効、開く・新規・履歴・展開は有効
    QVERIFY(!window.m_toolBar->m_addMoveButton->isEnabled());
    QVERIFY(!window.m_toolBar->m_mergeButton->isEnabled());
    QVERIFY(!window.m_toolBar->m_saveButton->isEnabled());
    QVERIFY(!window.m_toolBar->m_saveAsButton->isEnabled());
    QVERIFY(window.m_toolBar->m_openButton->isEnabled());
    QVERIFY(window.m_toolBar->m_newButton->isEnabled());
    QVERIFY(window.m_toolBar->m_recentButton->isEnabled());
    QVERIFY(window.m_toolBar->m_expandButton->isEnabled());

    // 表には 2 手表示され、編集/削除列のボタンは非表示、着手・コピーは可、導いた応手も表示される
    QCOMPARE(window.m_model->rowCount(), 2);
    QVERIFY(!window.m_model->isEditable());
    QVERIFY(window.m_model->data(window.m_model->index(0, JosekiTableModel::Edit)).toString().isEmpty());
    QVERIFY(window.m_model->data(window.m_model->index(0, JosekiTableModel::Delete)).toString().isEmpty());
    QVERIFY(window.m_model->data(window.m_model->index(0, JosekiTableModel::NextMove)).toString().contains(QStringLiteral("３四歩")));
    QVERIFY(window.isRowActionAvailable(JosekiTableView::RowAction::Play, 0));
    QVERIFY(window.isRowActionAvailable(JosekiTableView::RowAction::CopyMove, 0));
    QVERIFY(!window.isRowActionAvailable(JosekiTableView::RowAction::Edit, 0));
    QVERIFY(!window.isRowActionAvailable(JosekiTableView::RowAction::Delete, 0));
    QVERIFY(!window.isRowActionAvailable(JosekiTableView::RowAction::MoveDown, 0));
    QVERIFY(!window.isRowActionAvailable(JosekiTableView::RowAction::SortByFrequency, 0));

    // セッション直接変更・保存もすべて拒否される
    QVERIFY(!session.addMove(s0, {QStringLiteral("5g5f"), std::nullopt, 0, 0, 1, {}}));
    QVERIFY(!session.removeMove(s0, QStringLiteral("7g7f")));
    QVERIFY(!session.save(dbPath));
    QVERIFY(!session.startSave(dbPath));
    QVERIFY(!session.startMergeBook(dbPath, {}));

    // 読み取り専用中のドラッグ&ドロップ: 棋譜は拒否、単一の定跡ファイル切替は受理
    {
        QMimeData kifuMime;
        kifuMime.setUrls({QUrl::fromLocalFile(m_tempDir.filePath(QStringLiteral("sample.kif")))});
        QDragEnterEvent dragKifu(QPointF(10, 10), Qt::CopyAction, &kifuMime, Qt::LeftButton, Qt::NoModifier);
        window.dragEnterEvent(&dragKifu);
        QVERIFY(!dragKifu.isAccepted());

        QMimeData bookMime;
        bookMime.setUrls({QUrl::fromLocalFile(ybbPath)});
        QDragEnterEvent dragBook(QPointF(10, 10), Qt::CopyAction, &bookMime, Qt::LeftButton, Qt::NoModifier);
        window.dragEnterEvent(&dragBook);
        QVERIFY(dragBook.isAccepted());
    }

    // 未登録局面では読み取り専用案内が出る
    window.setCurrentSfen(Position::sfenAfter(s0, QStringLiteral("5g5f")));
    auto *emptyGuide = window.m_tableView->findChild<QLabel *>(QStringLiteral("josekiEmptyGuide"));
    QVERIFY(emptyGuide);
    QVERIFY(emptyGuide->text().contains(QStringLiteral("読み取り専用")));
    window.setCurrentSfen(s0);

    // 閾値=1 で .ybb を開くとオンザフライ読み取り専用＋正確な局面数表示
    JosekiBookFile::setOnTheFlyThresholdBytesForTesting(1);
    panel.controller.openDroppedPaths({ybbPath});
    QTRY_VERIFY_WITH_TIMEOUT(!session.isBusy(), 5000);
    QVERIFY(session.isReadOnly());
    QCOMPARE(session.knownPositionCount(), std::optional<int>(2));
    QVERIFY(window.m_statusBar->m_statusLabel->text().contains(QStringLiteral("読取専用（オンザフライ）")));
    QVERIFY(window.m_statusBar->m_statusLabel->text().contains(QStringLiteral("局面数: 2")));

    // 閾値を既定に戻して .db をドロップすると編集可能モードへ復帰する
    JosekiBookFile::setOnTheFlyThresholdBytesForTesting(0);
    panel.controller.openDroppedPaths({dbPath});
    QTRY_VERIFY_WITH_TIMEOUT(!session.isBusy(), 5000);
    QVERIFY(!session.isReadOnly());
    QVERIFY(session.canEdit());
    QVERIFY(window.m_model->isEditable());
    QVERIFY(window.m_toolBar->m_addMoveButton->isEnabled());
    QVERIFY(window.m_toolBar->m_mergeButton->isEnabled());
    QVERIFY(window.m_toolBar->m_saveAsButton->isEnabled());
    QCOMPARE(window.m_statusBar->m_fileStatusLabel->text(), QStringLiteral("✓読込済"));
}

QTEST_MAIN(TestJosekiWindow)
void TestJosekiWindow::testMoveListPlaceholder()
{
    // 合法手が並んでいるのに、選んでいないだけで「局面がありません」と出さない
    JosekiMoveInputWidget input(QStringLiteral("moveInput"), QStringLiteral("指し手"), false);
    auto *combo = input.findChild<QComboBox*>(QStringLiteral("moveInputCombo"));
    QVERIFY(combo);
    QCOMPARE(combo->count(), 0);
    QCOMPARE(combo->placeholderText(), QStringLiteral("局面がありません"));
    input.setCurrentSfen(initialSfen());
    QCOMPARE(combo->count(), 30);
    QCOMPARE(combo->currentIndex(), -1);
    QCOMPARE(combo->placeholderText(), QStringLiteral("合法手から選んでください"));
    input.setCurrentSfen(QString());
    QCOMPARE(combo->count(), 0);
    QCOMPARE(combo->placeholderText(), QStringLiteral("局面がありません"));
}

void TestJosekiWindow::testMoveListFollowsNotation()
{
    // 指し手の一覧は、定跡ウィンドウの表・「定跡手: …」と同じ画面の表記（英語表記なら英語の手）。
    // 成と不成の両方を指せる手は、表記の設定どおり見分けられる（英語表記は + と =）
    const QString sfen = QStringLiteral("4k4/9/9/6S2/9/9/9/9/4K4 b - 1");
    const struct {
        const char *language;
        const char *notation;
        const char *promote;
        const char *decline;
    } cases[] = {
        {"en", "western", "▲S-3c+", "▲S-3c="},
        {"ja_JP", "japanese", "▲３三銀成(34)", "▲３三銀(34)"},
    };
    for (const auto &style : cases) {
        NotationStyle::configure(QString::fromLatin1(style.language), QString::fromLatin1(style.notation), false);
        JosekiMoveInputWidget input(QStringLiteral("moveInput"), QStringLiteral("指し手"), false);
        input.setCurrentSfen(sfen);
        auto *combo = input.findChild<QComboBox*>(QStringLiteral("moveInputCombo"));
        QVERIFY(combo && combo->count() > 0);
        for (int i = 0; i < combo->count(); ++i) {
            QCOMPARE(combo->itemText(i),
                     KifuPresentation::move(sfen, combo->itemData(i).toString(), KifuPresentation::options()));
        }
        QCOMPARE(combo->itemText(combo->findData(QStringLiteral("3d3c+"))), QString::fromUtf8(style.promote));
        QCOMPARE(combo->itemText(combo->findData(QStringLiteral("3d3c"))), QString::fromUtf8(style.decline));
        input.setUsiMove(QStringLiteral("3d3c+"));
        QCOMPARE(combo->currentText(), QString::fromUtf8(style.promote));
    }
    NotationStyle::configure(QStringLiteral("ja_JP"), QStringLiteral("japanese"), false);
}

void TestJosekiWindow::testFontButtonsKeepWidth()
{
    // A-/A+ は「表示」の枠の中で文字が収まる幅を保つ（スタイルだけだと 20px ほどに縮む）。
    // 大きさはダイアログと同じく FontSizeControl が決める
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    for (const char *name : {"josekiFontDecrease", "josekiFontIncrease"}) {
        auto *button = window.findChild<QPushButton*>(QString::fromLatin1(name));
        QVERIFY2(button, name);
        QCOMPARE(button->minimumWidth(), button->maximumWidth());
        QVERIFY(button->minimumWidth() >= qMax(36, button->fontMetrics().horizontalAdvance(button->text()) + 16));
    }
}

void TestJosekiWindow::testUndoButtonRestoresEditAndDelete()
{
    const QString path = m_tempDir.filePath(QStringLiteral("undo_window.db"));
    JosekiBookSession session;
    JosekiPanel panel(&session);
    JosekiWindow &window = panel.window;
    QVERIFY(seedWindow(session, window, path));
    // ファイルを読み込み直して初期状態（Undo 履歴空）から検証する
    QVERIFY(session.startLoad(path));
    QTRY_VERIFY_WITH_TIMEOUT(!session.isBusy(), 5000);
    window.setCurrentSfen(initialSfen());
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    auto *undoBtn = window.findChild<QPushButton *>(QStringLiteral("josekiUndo"));
    QVERIFY(undoBtn != nullptr);
    QVERIFY(!undoBtn->isEnabled());
    QCOMPARE(window.m_model->rowCount(), 1);
    const int originalValue = session.movesAt(initialSfen()).constFirst().value;

    // 編集 → 削除後に「元に戻す」ボタンが有効になり、押すと順番に表と変更状態が復元される
    JosekiMove edited = session.movesAt(initialSfen()).constFirst();
    edited.value = 123;
    QVERIFY(session.updateMove(initialSfen(), edited));
    QVERIFY(undoBtn->isEnabled());
    QVERIFY(undoBtn->toolTip().contains(QStringLiteral("定跡手の編集")));

    QVERIFY(session.removeMove(initialSfen(), QStringLiteral("7g7f")));
    QCOMPARE(window.m_model->rowCount(), 0);
    QVERIFY(undoBtn->toolTip().contains(QStringLiteral("定跡手の削除")));

    undoBtn->click();
    QCOMPARE(window.m_model->rowCount(), 1);
    QCOMPARE(session.movesAt(initialSfen()).constFirst().value, 123);
    QVERIFY(session.isModified());

    undoBtn->click();
    QCOMPARE(session.movesAt(initialSfen()).constFirst().value, originalValue);
    QVERIFY(!session.isModified());
    QVERIFY(!undoBtn->isEnabled());
}

#include "tst_josekiwindow.moc"
