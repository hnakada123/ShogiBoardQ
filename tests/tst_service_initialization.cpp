/// @file tst_service_initialization.cpp
/// @brief サービスの再利用・依存差し替え・配線の冪等性を実行時に検証
#include <QtTest>
#include <QTemporaryDir>
#include <QPointer>
#include <QSignalSpy>
#include <QTextEdit>
#include "appactivitystate.h"
#include "mainwindow.h"
#include "mainwindowactions.h"
#include "mainwindowcomposer.h"
#include "tsumesearchuicontroller.h"
#include "csagamecoordinator.h"
#include "csagameuicontroller.h"
#include "analysissession.h"
#include "engineslots.h"
#include "localgameuicontroller.h"
#include "matchcommandcontroller.h"
#include "matchrecordsession.h"
#include "commentcontroller.h"
#include "commenteditorpanel.h"
#include "kifudocument.h"
#include "kifuexport.h"
#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "branchtree_test_util.h"
#include "kifunavigationstate.h"
#include "positioneditsession.h"
#include "kifuanalysiscontroller.h"
#include "boardmovecontroller.h"
#include "pvboardcontroller.h"
#include "considerationuicontroller.h"
#include "appsettings.h"
#include "soundsettings.h"
#include "matchcoordinator.h"
#include "gameboard.h"
#include "boardcoordinates.h"
#include "kifuloader.h"
#include "kifufilecontroller.h"
#include "dialoglauncher.h"
#include "menuwindowcontroller.h"
#include "kifuanalysislistmodel.h"
#include "dockregistry.h"
#include "boardviewerwidget.h"
#include "pvboarddialog.h"
#include "pvtext.h"
#include "fontsizecontrol.h"
#include "panelbutton.h"
#include "docklayoutmanager.h"
#include "docksettings.h"
#include "boardinteractioncontroller.h"
#include "shogiboard.h"
#include "boardconstants.h"
#include "kifudisplaypresenter.h"
#include "kifunavigationcontroller.h"
#include "livegamesession.h"
#include "recordpane.h"
#include "stepbuttons.h"
#include "sfencollectiondialog.h"
#include "shogiview.h"
#include "boardchromewidget.h"
#include "elidelabel.h"
#include "gameinfokeys.h"
#include "josekiwindow.h"
#include "josekiwindowcontroller.h"
#include "notificationpresenter.h"
#include "pvvariationcontroller.h"
#include "playercard.h"
#include "timecontrol.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDockWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QToolButton>

class TestServiceInitialization : public QObject
{
    Q_OBJECT
    QTemporaryDir m_config;

private slots:
    void initTestCase()
    {
        QVERIFY(m_config.isValid());
        qputenv("XDG_CONFIG_HOME", m_config.path().toUtf8());
        qputenv("SHOGIBOARDQ_CONFIG_HOME", m_config.path().toUtf8());
        SoundSettings::pieceSoundEnabled.set(false);
    }

    void commentCoordinatorUsesRefreshedModel()
    {
        MainWindow window;
        auto& parts = window.composer();
        // コメントを書く手は表示中の手数（分岐ツリーのカーソル）
        KifuBranchTree* tree = parts.record().branchTree();
        QVERIFY(tree);
        tree->setRootSfen(QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1"));
        KifuBranchNode* ply1 = TestTree::addMove(*tree, tree->root(), ShogiMove(), QStringLiteral("▲７六歩(77)"), QStringLiteral("s1"));
        KifuBranchNode* ply2 = TestTree::addMove(*tree, ply1, ShogiMove(), QStringLiteral("△３四歩(33)"), QStringLiteral("s2"));
        parts.record().navState()->setCurrentNode(ply1);
        CommentController* coordinator = parts.record().commentController();
        QVERIFY(coordinator);
        coordinator->onCommentUpdated(QStringLiteral("最初"));
        QCOMPARE(ply1->comment(), QStringLiteral("最初"));
        parts.record().navState()->setCurrentNode(ply2);
        coordinator->onCommentUpdated(QStringLiteral("更新後"));
        QCOMPARE(ply2->comment(), QStringLiteral("更新後"));
        QCOMPARE(ply1->comment(), QStringLiteral("最初"));
    }

    /// 別の手へ移る前の未更新のコメントは、棋譜・定跡と同じ確認（保存・破棄・キャンセル）で尋ねる。
    /// 保存は書いていた手に確定して移り、破棄は捨てて移り、キャンセルは移らない
    void leavingWithPendingCommentAsksToSaveOrDiscard()
    {
        MainWindow window;
        auto& parts = window.composer();
        KifuBranchTree* tree = parts.record().branchTree();
        tree->setRootSfen(QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1"));
        KifuBranchNode* ply1 = TestTree::addMove(*tree, tree->root(), ShogiMove(), QStringLiteral("▲７六歩(77)"), QStringLiteral("s1"));
        KifuBranchNode* ply2 = TestTree::addMove(*tree, ply1, ShogiMove(), QStringLiteral("△３四歩(33)"), QStringLiteral("s2"));
        parts.record().navState()->setCurrentNode(ply1);
        auto* edit = parts.record().commentEditor()->findChild<QTextEdit*>();
        QVERIFY(edit);
        QAction* next = parts.record().kifuNavController()->action(KifuNavigationController::Next);
        QAction* prev = parts.record().kifuNavController()->action(KifuNavigationController::Prev);

        edit->setPlainText(QStringLiteral("残す"));
        answerMessageBox(QMessageBox::RejectRole);   // キャンセル
        next->trigger();
        QVERIFY(m_answered);
        QCOMPARE(parts.record().navState()->currentNode(), ply1);
        QVERIFY(parts.record().commentEditor()->hasUnsavedComment());

        answerMessageBox(QMessageBox::AcceptRole);   // 保存
        next->trigger();
        QVERIFY(m_answered);
        QCOMPARE(parts.record().navState()->currentNode(), ply2);
        QCOMPARE(ply1->comment(), QStringLiteral("残す"));
        QVERIFY(!parts.record().commentEditor()->hasUnsavedComment());

        edit->setPlainText(QStringLiteral("捨てる"));
        answerMessageBox(QMessageBox::DestructiveRole);   // 破棄
        prev->trigger();
        QVERIFY(m_answered);
        QCOMPARE(parts.record().navState()->currentNode(), ply1);
        QVERIFY(ply2->comment().isEmpty());
        QCOMPARE(edit->toPlainText(), QStringLiteral("残す"));
        QVERIFY(!parts.record().commentEditor()->hasUnsavedComment());
        parts.record().document()->markSaved(QString());
    }

    /// 「コメント更新」を押していないコメントは、棋譜の未保存に数え、書き出すときにその手に確定する。
    /// 対局の進行などで表示中の手が変わったときは、書いていた手に確定してから切り替える
    void pendingCommentIsCountedAndCommittedToItsMove()
    {
        MainWindow window;
        auto& parts = window.composer();
        KifuBranchTree* tree = parts.record().branchTree();
        tree->setRootSfen(QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1"));
        KifuBranchNode* ply1 = TestTree::addMove(*tree, tree->root(), ShogiMove(), QStringLiteral("▲７六歩(77)"), QStringLiteral("s1"));
        KifuBranchNode* ply2 = TestTree::addMove(*tree, ply1, ShogiMove(), QStringLiteral("△３四歩(33)"), QStringLiteral("s2"));
        parts.record().navState()->setCurrentNode(ply1);
        parts.record().document()->markSaved(QString());
        QVERIFY(!parts.record().kifuFileController()->hasUnsavedChanges());

        auto* edit = parts.record().commentEditor()->findChild<QTextEdit*>();
        QVERIFY(edit);
        edit->setPlainText(QStringLiteral("書きかけ"));
        QVERIFY(parts.record().commentEditor()->hasUnsavedComment());
        QVERIFY(parts.record().kifuFileController()->hasUnsavedChanges());
        QVERIFY(ply1->comment().isEmpty());

        // 書き出すときに、書いていた手に確定する
        const QStringList kif = parts.record().kifuFileController()->exportLines(KifuFormat::Kif);
        QVERIFY2(kif.contains(QStringLiteral("*書きかけ")), qPrintable(kif.join(QLatin1Char('\n'))));
        QCOMPARE(ply1->comment(), QStringLiteral("書きかけ"));
        QVERIFY(!parts.record().commentEditor()->hasUnsavedComment());

        // 確認を通さずに表示中の手が変わる（対局の進行など）と、書きかけの本文は書いていた手に入る
        edit->setPlainText(QStringLiteral("書き直し"));
        parts.record().navState()->setCurrentNode(ply2);
        QCOMPARE(ply1->comment(), QStringLiteral("書き直し"));
        QVERIFY(ply2->comment().isEmpty());
        QVERIFY(edit->toPlainText().isEmpty());
        QVERIFY(!parts.record().commentEditor()->hasUnsavedComment());
    }

    /// 表示中の手が同じまま棋譜に手を足しても（読み筋・定跡の手の追加）、書きかけのコメントは消えない
    void pendingCommentSurvivesAddingMovesElsewhere()
    {
        MainWindow window;
        auto& parts = window.composer();
        KifuBranchTree* tree = parts.record().branchTree();
        tree->setRootSfen(QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1"));
        parts.record().navState()->setCurrentNode(tree->root());
        auto* edit = parts.record().commentEditor()->findChild<QTextEdit*>();
        QVERIFY(edit);
        edit->setPlainText(QStringLiteral("書きかけ"));

        const PvText pv = PvText::play(tree->root()->sfen(), QStringLiteral("7g7f 3c3d"));
        QCOMPARE(parts.analysis().pvVariation()->addToRecord(pv), 2);
        QCOMPARE(parts.record().navState()->currentNode(), tree->root());
        QCOMPARE(edit->toPlainText(), QStringLiteral("書きかけ"));
        QVERIFY(parts.record().commentEditor()->hasUnsavedComment());
        parts.record().commentController()->commitPendingComment();
        QCOMPARE(tree->root()->comment(), QStringLiteral("書きかけ"));
        parts.record().document()->markSaved(QString());
    }

    /// 6 つのモジュールと主要部品が起動時に1回だけ作られ、局面編集の開始・終了の通知も1回ずつ届く
    void componentsAreCreatedOnceWithoutDuplicateConnections()
    {
        MainWindow window;
        auto& composer = window.composer();
        QVERIFY(composer.match().recordSession());
        QVERIFY(composer.match().commands());
        QVERIFY(composer.match().localGameUi());
        QVERIFY(composer.match().coordinator());
        QVERIFY(composer.match().engines());
        QVERIFY(composer.match().csaGame());
        QVERIFY(composer.match().csaUi());
        QVERIFY(composer.analysis().analysisSession());
        QVERIFY(composer.analysis().pvBoardController());
        QVERIFY(composer.analysis().kifuAnalysis());
        QVERIFY(composer.analysis().usiCommand());
        QVERIFY(composer.analysis().tsumeSearch());
        QVERIFY(composer.analysis().tsumeSearch()->positionForMate().has_value());
        QVERIFY(composer.shell().actions());
        QVERIFY(composer.record().kifuDisplay());
        QVERIFY(composer.record().commentController());
        QVERIFY(composer.board().boardMoves());
        QVERIFY(composer.board().positionEdit());
        QVERIFY(composer.joseki().book());
        auto* editing = composer.board().positionEdit();
        QSignalSpy started(editing, &PositionEditSession::editingStarted);
        QSignalSpy finished(editing, &PositionEditSession::editingFinished);
        composer.shell().actions()->beginPositionEditing();
        composer.board().positionEdit()->finish();
        QCOMPARE(started.count(), 1);
        QCOMPARE(finished.count(), 1);
    }

    /// 局面編集中にほかの部品が別の動作を始めて動作状態を取り上げたら、盤を編集の表示のまま残さず解除し、
    /// 取り上げた新しい動作の棋譜・盤面を遅延 editingFinished で上書きしない
    void positionEditEndsWhenActivityIsTaken()
    {
        MainWindow window;
        auto& parts = window.composer();
        AppActivityState& activity = window.composer().activity();
        QSignalSpy finished(parts.board().positionEdit(), &PositionEditSession::editingFinished);
        parts.shell().actions()->beginPositionEditing();
        QVERIFY(parts.board().positionEdit()->isEditing());
        QVERIFY(parts.board().shogiView()->positionEditMode());

        QObject other;
        ActivityLease consideration = activity.begin(AppActivityState::Activity::DuringConsideration, &other);
        QVERIFY(!parts.board().positionEdit()->isEditing());
        QTRY_VERIFY(!parts.board().shogiView()->positionEditMode());
        QCOMPARE(finished.count(), 0);
        // 取り上げた部品の動作状態は変わらない。編集は待機中でなければ始めない
        QCOMPARE(activity.activity(), AppActivityState::Activity::DuringConsideration);
        parts.record().document()->markSaved(QString());
        parts.shell().actions()->beginPositionEditing();
        QVERIFY(!parts.board().positionEdit()->isEditing());
        consideration.reset();
        QCOMPARE(activity.activity(), AppActivityState::Activity::Idle);
        parts.record().document()->markSaved(QString());
    }

    /// 司令塔（MatchCoordinator）・エンジンの枠・検討のセッションは起動時に一度だけ作り、作り直さない。
    /// 「新規」で初期化をやり直しても同じものを使う
    void matchCoordinatorIsCreatedOnce()
    {
        MainWindow window;
        auto& parts = window.composer();
        const QPointer<MatchCoordinator> first = parts.match().coordinator();
        const QPointer<EngineSlots> engines = parts.match().engines();
        const QPointer<AnalysisSession> analysis = parts.analysis().analysisSession();
        QVERIFY(first && engines && analysis);

        parts.shell().actions()->startNewRecord();
        parts.shell().actions()->startNewRecord();

        QVERIFY(first && engines && analysis);
        QCOMPARE(parts.match().coordinator(), first.data());
        QCOMPARE(parts.match().engines(), engines.data());
        QCOMPARE(parts.analysis().analysisSession(), analysis.data());
    }

    /// 棋譜の読み込み担当は初回に1つだけ作り、以後の読み込み（ファイル・文字列・局面・非同期）で使い回す。
    /// 作り直すと、古い担当を持ったままの部品が解放済みのオブジェクトを使ってしまう
    void kifuLoadsReuseOneLoadCoordinator()
    {
        MainWindow window;
        auto& parts = window.composer();
        KifuFileController* files = parts.record().kifuFileController();
        QVERIFY(files);
        const QString fixture = QCoreApplication::applicationDirPath() + QStringLiteral("/fixtures/test_basic.kif");

        QVERIFY(files->loadKifuFile(fixture));
        const QPointer<KifuLoader> first = parts.record().kifuLoader();
        QVERIFY(first);
        QVERIFY(files->loadKifuText(QStringLiteral("position startpos moves 7g7f 3c3d")));
        QVERIFY(files->applySfenPosition(QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b G 1")));
        QVERIFY(files->loadKifuFile(fixture));
        first->loadFileAsync(fixture);
        first->loadTextAsync(QStringLiteral("position startpos moves 2g2f"));
        QSignalSpy finished(first.data(), &KifuLoader::loadFinished);
        QTRY_COMPARE(finished.count(), 1);

        QVERIFY(first);
        QCOMPARE(parts.record().kifuLoader(), first.data());
        // 後から始めた読み込みが残る（先の非同期読み込みは打ち切られる）
        QCOMPARE(parts.record().branchTree()->mainRecordLine().usiMoves(), QStringList{QStringLiteral("2g2f")});
    }

    /// 局面編集を始めると棋譜は開始局面だけになるため、未保存の棋譜があれば先に確認する。
    /// 「キャンセル」なら編集を始めず棋譜も残し、「破棄」なら編集を始める
    void beginPositionEditingAsksAboutUnsavedRecord()
    {
        MainWindow window;
        auto& parts = window.composer();
        QVERIFY(parts.record().document());
        parts.record().document()->markUnsavedContent();

        auto* editing = parts.board().positionEdit();
        QSignalSpy started(editing, &PositionEditSession::editingStarted);

        answerMessageBox(QMessageBox::RejectRole);
        parts.shell().actions()->beginPositionEditing();
        QVERIFY(m_answered);
        QCOMPARE(started.count(), 0);
        QVERIFY(parts.record().document()->isModified());

        answerMessageBox(QMessageBox::DestructiveRole);
        parts.shell().actions()->beginPositionEditing();
        QVERIFY(m_answered);
        QCOMPARE(started.count(), 1);
        parts.board().positionEdit()->finish();
    }

    /// 盤・分岐ナビゲーション・棋譜解析の結果は、起動時に合成ルートが1回だけ作って MainWindow が持つ。
    /// 部品どうしは同じものを指し、配線も重ならない
    void startupPartsAreCreatedOnceAndShared()
    {
        MainWindow window;
        auto& composer = window.composer();
        auto& nav = composer;
        QVERIFY(nav.board().gameBoard());
        QVERIFY(window.findChildren<ShogiView*>().contains(nav.board().shogiView()));
        QCOMPARE(nav.board().shogiView()->board(), nav.board().gameBoard()->board());
        QVERIFY(nav.record().branchTree());
        QVERIFY(nav.record().navState());
        QVERIFY(nav.record().kifuNavController());
        QVERIFY(nav.record().kifuDisplay());
        QVERIFY(nav.record().liveGameSession());
        QCOMPARE(nav.record().navState()->tree(), nav.record().branchTree());
        QCOMPARE(nav.record().kifuNavController()->state(), nav.record().navState());
        QVERIFY(nav.analysis().model());
        // CSA 通信対局の司令塔も起動時に1つだけ作る
        QVERIFY(nav.match().csaGame());

        QVERIFY(nav.record().kifuFileController()->loadKifuText(QStringLiteral("position startpos moves 7g7f 3c3d 2g2f")));
        nav.record().kifuNavController()->goToFirst();
        QCOMPARE(nav.record().navState()->currentPly(), 0);
        QPushButton* next = nav.record().recordPane()->stepButtons()->nextButton();
        QVERIFY(next->isEnabled());
        next->click();
        QCOMPARE(nav.record().navState()->currentPly(), 1);
    }

    /// 局面集ビューアは開いている間は1つだけで、もう一度開こうとすると前面に出す。閉じれば次は作り直す
    void sfenCollectionViewerIsReusedWhileOpen()
    {
        MainWindow window;
        KifuFileController* files = window.composer().record().kifuFileController();
        QVERIFY(files);

        files->openSfenCollection();
        files->openSfenCollection();
        QCOMPARE(window.findChildren<SfenCollectionDialog*>().size(), 1);
        const QPointer<SfenCollectionDialog> first = window.findChild<SfenCollectionDialog*>();
        first->close();
        QTRY_VERIFY(first.isNull());

        files->openSfenCollection();
        const QList<SfenCollectionDialog*> reopened = window.findChildren<SfenCollectionDialog*>();
        QCOMPARE(reopened.size(), 1);
        reopened.first()->close();
    }

    /// メニューウィンドウの操作は、起動時に作ったドックの表示と非表示を切り替える
    void menuWindowActionTogglesTheDock()
    {
        MainWindow window;
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto& parts = window.composer();
        QDockWidget* dock = parts.shell().dockRegistry()->dock(DockRegistry::DockId::Menu);
        QVERIFY(dock);
        const bool wasVisible = dock->isVisible();

        parts.shell().menuWindowController()->toggleWindow();
        QCOMPARE(dock->isVisible(), !wasVisible);
        // 表示の切り替えはドックの toggleViewAction（「表示」メニューの項目）と同じ
        QCOMPARE(dock->toggleViewAction()->isChecked(), dock->isVisible());
        parts.shell().menuWindowController()->toggleWindow();
        QCOMPARE(dock->isVisible(), wasVisible);
        QCOMPARE(parts.shell().dockRegistry()->dock(DockRegistry::DockId::Menu), dock);
    }

    /// チェックできるメニューの項目は、設定を持つ部品の今の値から始め、変えるとその部品が保存する
    void checkableMenuItemsStartFromTheirOwners()
    {
        AppSettings::legalMovesVisible.set(false);
        AppSettings::toolbarVisible.set(false);
        AppSettings::notationOrigin.set(true);
        DockSettings::docksLocked.set(true);
        {
            MainWindow window;
            auto& parts = window.composer();
            QAction* legalMoves = window.findChild<QAction*>(QStringLiteral("actionLegalMoves"));
            QAction* toolBar = window.findChild<QAction*>(QStringLiteral("actionToolBar"));
            QAction* origin = window.findChild<QAction*>(QStringLiteral("actionNotationOrigin"));
            QAction* lockDocks = window.findChild<QAction*>(QStringLiteral("actionLockDocks"));
            QVERIFY(legalMoves && toolBar && origin && lockDocks);
            QVERIFY(!legalMoves->isChecked());
            QVERIFY(!parts.board().boardController()->legalMovesVisible());
            QVERIFY(!toolBar->isChecked());
            QVERIFY(origin->isChecked());
            QVERIFY(lockDocks->isChecked());
            QVERIFY(parts.shell().dockLayoutManager()->docksLocked());

            legalMoves->trigger();
            QVERIFY(parts.board().boardController()->legalMovesVisible());
            QVERIFY(AppSettings::legalMovesVisible());
            lockDocks->trigger();
            QVERIFY(!DockSettings::docksLocked());
            toolBar->trigger();
            QVERIFY(AppSettings::toolbarVisible());
        }
        AppSettings::notationOrigin.set(false);
    }

    /// ドックのパネルの A-/A+ は、パネルによらず同じ規則（PanelButton）の大きさになる。
    /// 定跡ウィンドウだけは操作の列が大きめなので、ダイアログと同じ大きさ
    void dockPanelFontButtonsShareOneSize()
    {
        MainWindow window;
        int checked = 0;
        const QList<QDockWidget*> docks = window.findChildren<QDockWidget*>();
        for (QDockWidget* dock : docks) {
            const QList<QAbstractButton*> buttons = dock->findChildren<QAbstractButton*>();
            for (QAbstractButton* button : buttons) {
                if (button->property(FontSizeControl::kRoleProperty).toString().isEmpty()) continue;
                if (button->objectName().startsWith(QStringLiteral("joseki"))) continue;
                QVERIFY2(button->minimumSize() == button->maximumSize(), qPrintable(button->objectName()));
                QCOMPARE(button->minimumSize(), PanelButton::sizeFor(button));
                QVERIFY(button->minimumWidth() >= PanelButton::kSize.width());
                ++checked;
            }
        }
        QVERIFY2(checked >= 16, qPrintable(QString::number(checked)));   // 8つ以上のパネルの組
        // アイコンだけのボタンは、QAction から付いた文字（「元に戻す」など）では広げない
        auto* undo = window.findChild<QToolButton*>(QStringLiteral("gameInfoUndo"));
        QVERIFY(undo && !undo->text().isEmpty());
        QCOMPARE(undo->size(), PanelButton::kSize);
    }

    /// 盤は設定を読まずに既定の大きさで始まり、本体の盤の大きさは保存した値から始めて変わるたびに保存する。
    /// 読み筋盤は本体の盤の今の大きさで開く（前回の終了時の大きさではない）
    void squareSizeFollowsTheMainBoard()
    {
        AppSettings::squareSize.set(60);
        {
            ShogiView standalone;
            QCOMPARE(standalone.squareSize(), BoardSquareSize::kDefault);
        }
        MainWindow window;
        auto& parts = window.composer();
        QCOMPARE(parts.board().shogiView()->squareSize(), 60);
        parts.board().shogiView()->enlargeBoard();
        parts.board().shogiView()->enlargeBoard();
        QCOMPARE(parts.board().shogiView()->squareSize(), 62);
        QCOMPARE(AppSettings::squareSize(), 62);

        PvBoardDialog* dialog = parts.analysis().pvBoardController()->showPvBoard(
            PvText::play(QStringLiteral("startpos"), QStringLiteral("7g7f 3c3d")), QString());
        QVERIFY(dialog);
        QCOMPARE(dialog->findChild<BoardViewerWidget*>()->view()->squareSize(), 62);
        dialog->close();
        AppSettings::squareSize.remove();
    }

    /// 駒箱の先後は局面編集（PositionEditSession）が持ち、盤は表示するだけ。置く駒は編集の持ち主が決める
    void pieceBoxSideBelongsToPositionEdit()
    {
        MainWindow window;
        auto& parts = window.composer();
        parts.shell().actions()->beginPositionEditing();
        QVERIFY(parts.board().positionEdit()->isEditing());
        auto* white = parts.board().shogiView()->findChild<QToolButton*>(QStringLiteral("pieceBoxWhiteButton"));
        QVERIFY(white);
        white->click();
        QCOMPARE(parts.board().positionEdit()->pieceBoxSide(), Turn::White);
        QCOMPARE(parts.board().shogiView()->pieceBoxSide(), Turn::White);

        parts.board().shogiView()->setPieceBoxSide(Turn::Black);   // 表示だけを変えても、置く駒は変わらない
        parts.board().positionEdit()->returnAllPiecesToBox();
        ShogiBoard* board = parts.board().gameBoard()->board();
        int rank = 1;
        while (rank <= 8 && board->pieceAt(BoardCoordinates::locationFromSquare(BoardConstants::kPieceBoxFile, rank)) != Piece::BlackGold) ++rank;
        QVERIFY(rank <= 8);
        QVERIFY(parts.board().positionEdit()->applyEditMove(
            BoardCoordinates::locationFromSquare(BoardConstants::kPieceBoxFile, rank), BoardLocation::board(5, 5)));
        QCOMPARE(board->pieceAt({5, 5}), Piece::WhiteGold);

        parts.board().positionEdit()->finish();
        parts.board().positionEdit()->setPieceBoxSide(Turn::Black);
        parts.record().document()->markSaved(QString());
    }

    /// 読み筋盤の対局者名は本体の盤と同じ規則で決める（対局中は対局者、対局していなければ対局情報の名前、
    /// どちらも空なら「先手」「後手」。監査 2026-11-01 M15）
    void pvBoardPlayerNamesFollowMainBoard()
    {
        MainWindow window;
        auto& parts = window.composer();
        AppActivityState& activity = window.composer().activity();
        const auto shownName = [](const ShogiView* view, Turn side) {
            return view->chrome()->card(side)->nameLabel()->fullText();
        };
        const auto namesMatch = [&](const QString& black, const QString& white) {
            PvBoardDialog* dialog = parts.analysis().pvBoardController()->showPvBoard(
                PvText::play(QStringLiteral("startpos"), QStringLiteral("7g7f")), QString());
            const ShogiView* pvView = dialog->findChild<BoardViewerWidget*>()->view();
            const bool same = shownName(pvView, Turn::Black) == shownName(parts.board().shogiView(), Turn::Black)
                && shownName(pvView, Turn::White) == shownName(parts.board().shogiView(), Turn::White)
                && shownName(parts.board().shogiView(), Turn::Black).endsWith(black)
                && shownName(parts.board().shogiView(), Turn::White).endsWith(white);
            if (!same) {
                qWarning().noquote() << "main:" << shownName(parts.board().shogiView(), Turn::Black)
                                     << shownName(parts.board().shogiView(), Turn::White)
                                     << "pv:" << shownName(pvView, Turn::Black) << shownName(pvView, Turn::White);
            }
            dialog->close();
            return same;
        };

        // 対局情報に先手・後手の行が無く省略名だけの棋譜（途中から続けても対局情報の名前は書き換わらない）
        parts.record().document()->editHeader({{GameInfoKeys::kBlackShortName, QStringLiteral("棋譜の先手")},
                                    {GameInfoKeys::kWhiteShortName, QStringLiteral("棋譜の後手")}});
        QVERIFY(namesMatch(QStringLiteral("棋譜の先手"), QStringLiteral("棋譜の後手")));

        MatchPlayers players;
        players.seat(Turn::Black).humanName = QStringLiteral("対局の先手");
        players.seat(Turn::White).engine = true;
        players.seat(Turn::White).engineName = QStringLiteral("対局のエンジン");
        parts.record().document()->beginMatch(players, TimeControl{}, /*continuesRecord=*/true);
        QCOMPARE(parts.record().document()->headerPlayerName(Turn::Black), QStringLiteral("棋譜の先手"));
        QObject owner;
        ActivityLease game = activity.begin(AppActivityState::Activity::DuringGame, &owner);
        QVERIFY(namesMatch(QStringLiteral("対局の先手"), QStringLiteral("対局のエンジン")));

        game.reset();
        QVERIFY(namesMatch(QStringLiteral("棋譜の先手"), QStringLiteral("棋譜の後手")));
        parts.record().document()->editHeader({});
        QVERIFY(namesMatch(QStringLiteral("先手"), QStringLiteral("後手")));
        parts.record().document()->markSaved(QString());
    }

    /// 定跡ウィンドウの「着手」で指せなかったときの知らせは、JosekiWindowController が NotificationPresenter で
    /// 出す（ウィンドウはメッセージボックスを出さない。監査 2026-11-01 M16）
    void josekiMoveNoticesComeFromController()
    {
        MainWindow window;
        auto& parts = window.composer();
        AppActivityState& activity = window.composer().activity();
        JosekiWindow* joseki = parts.joseki().windowController()->josekiWindow();
        ShogiBoard* board = parts.board().gameBoard()->board();
        NotificationPresenter::ScopedCapture capture;

        emit joseki->josekiMoveSelected(QStringLiteral("bad"));    // 読めない手
        emit joseki->josekiMoveSelected(QStringLiteral("5e5d"));   // 平手の局面では指せない手
        QCOMPARE(capture.notices().size(), 2);
        QVERIFY(capture.notices().at(0).contains(QStringLiteral("「bad」")));
        QVERIFY(capture.notices().at(1).contains(QStringLiteral("「5e5d」")));

        // 人間が指せない動作状態（表を作った後で解析を始めたなど）は指さずに知らせる
        QObject other;
        ActivityLease analysis = activity.begin(AppActivityState::Activity::DuringAnalysis, &other);
        emit joseki->josekiMoveSelected(QStringLiteral("7g7f"));
        QCOMPARE(capture.notices().size(), 3);
        QVERIFY(capture.notices().last().contains(QStringLiteral("指せます")));
        QCOMPARE(board->pieceAt({7, 7}), Piece::BlackPawn);
        QVERIFY(capture.errors().isEmpty());
    }

    /// 盤の右クリックは、局面編集中だけ局面編集（PositionEditSession）が駒を巡らせる（監査 2026-11-01 M14）
    void positionEditRightClickReachesTheSession()
    {
        MainWindow window;
        auto& parts = window.composer();
        ShogiBoard* board = parts.board().gameBoard()->board();
        // 編集中でなければ盤を変えない
        emit parts.board().shogiView()->rightClicked(BoardLocation::board(8, 8));
        QCOMPARE(board->pieceAt({8, 8}), Piece::BlackBishop);

        parts.shell().actions()->beginPositionEditing();
        QVERIFY(parts.board().positionEdit()->isEditing());
        emit parts.board().shogiView()->rightClicked(BoardLocation::board(8, 8));
        QCOMPARE(board->pieceAt({8, 8}), Piece::BlackHorse);
        emit parts.board().shogiView()->rightClicked(BoardLocation::board(8, 8));
        QCOMPARE(board->pieceAt({8, 8}), Piece::WhiteBishop);
        // 盤外（駒台）と空きマスは何もしない
        QVERIFY(!parts.board().positionEdit()->cycleEditPiece(BoardSquare{BoardConstants::kBlackStandFile, 1}));
        QVERIFY(!parts.board().positionEdit()->cycleEditPiece(BoardSquare{5, 5}));

        parts.board().positionEdit()->finish();
        QVERIFY(!parts.board().positionEdit()->cycleEditPiece(BoardSquare{5, 7}));
        parts.record().document()->markSaved(QString());
    }

    /// 局面編集の盤の項目は、編集中の盤を変える
    void positionEditMenuItemsReachTheSession()
    {
        MainWindow window;
        auto& parts = window.composer();
        QAction* changeTurn = window.findChild<QAction*>(QStringLiteral("actionChangeTurn"));
        QVERIFY(changeTurn);
        parts.shell().actions()->beginPositionEditing();
        QVERIFY(parts.board().positionEdit()->isEditing());
        const Turn before = parts.board().gameBoard()->board()->currentPlayer();
        changeTurn->trigger();
        QCOMPARE(parts.board().gameBoard()->board()->currentPlayer(), opponent(before));
        parts.board().positionEdit()->finish();
        parts.record().document()->markSaved(QString());
    }

private:
    QMessageBox::ButtonRole m_answerRole = QMessageBox::RejectRole;
    bool m_answered = false;

    void answerMessageBox(QMessageBox::ButtonRole role)
    {
        m_answerRole = role;
        m_answered = false;
        QTimer::singleShot(0, this, &TestServiceInitialization::respondToMessageBox);
    }

    void respondToMessageBox()
    {
        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (!box) {
            QTimer::singleShot(20, this, &TestServiceInitialization::respondToMessageBox);
            return;
        }
        for (QAbstractButton* button : box->buttons()) {
            if (box->buttonRole(button) == m_answerRole) {
                m_answered = true;
                button->click();
                return;
            }
        }
    }
};

QTEST_MAIN(TestServiceInitialization)
#include "tst_service_initialization.moc"
