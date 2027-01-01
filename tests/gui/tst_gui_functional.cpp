#include <QtTest>
#include <QApplication>
#include <QClipboard>
#include <QGraphicsView>
#include <QGraphicsItem>
#include <QGraphicsSimpleTextItem>
#include <QFontComboBox>
#include <QFontDatabase>
#include <QComboBox>
#include <QCheckBox>
#include <QColorDialog>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QFileDialog>
#include <QFrame>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QListWidget>
#include <QLayout>
#include <QMenuBar>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QProcess>
#include <QThreadPool>
#include <QRadioButton>
#include <QTextEdit>
#include <QTextBlock>
#include <QSpinBox>
#include <QSettings>
#include <QScrollBar>
#include <QStatusBar>
#include <QTableView>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTableWidget>
#include "positioneditrules.h"
#include "piecestylecatalog.h"
#include "plaintooltip.h"
#include "../game_info_table_helper.h"
#include "../header_drag_helper.h"
#include <QTranslator>
#include <QTemporaryDir>
#include <QTabWidget>
#include <QVBoxLayout>
#include "mainwindow.h"
#include "mainwindowcomposer.h"
#include "boardchromewidget.h"
#include "shogiview.h"
#include "shogiviewhighlighting.h"
#include "boardinteractioncontroller.h"
#include "elidelabel.h"
#include "shogiboard.h"
#include "boardcoordinates.h"
#include "recordpane.h"
#include "stepbuttons.h"
#include "tablestyles.h"
#include "kifurecordlistmodel.h"
#include "kifubranchtree.h"
#include "kifudocument.h"
#include "evaluationchartwidget.h"
#include "evaluationchartview.h"
#include "evaluationgraphpresenter.h"
#include "evaluationseries.h"
#include "branchtreeitemroles.h"
#include "branchtreeview.h"
#include "settingscommon.h"
#include "appsettings.h"
#include "appearancesettings.h"
#include "applicationfonts.h"
#include "applicationrendering.h"
#include "applicationstyle.h"
#include "fontsettingsdialog.h"
#include "boardappearance.h"
#include "boardcolorpresets.h"
#include "boardappearancedialog.h"
#include "boardappearancecatalog.h"
#include "boardappearancepreview.h"
#include "thinkingpanel.h"
#include "engineinfowidget.h"
#include "enginestatusmodel.h"
#include "usilogpanel.h"
#include "gamesettings.h"
#include "sfencollectiondialog.h"
#include "sfenutils.h"
#include "kifupastedialog.h"
#include "josekiwindow.h"
#include "pvtext.h"
#include "josekimovedialog.h"
#include "josekimoveinputwidget.h"
#include "menuwindow.h"
#include "menubuttonwidget.h"
#include "engineselectionsettings.h"
#include "commenteditorpanel.h"
#include "considerationpanel.h"
#include "thinkingtableview.h"
#include "gameinfopane.h"
#include "analysissettings.h"
#include "kifuanalysisdialog.h"
#include "analysisresultspanel.h"
#include "kifuanalysisfilterproxymodel.h"
#include "kifuanalysislistmodel.h"
#include "shogienginethinkingmodel.h"
#include "shogiinforecord.h"
#include "tsumeshogigeneratordialog.h"
#include "usi.h"
#include "kifupresentation.h"
#include "../test_replay.h"

constexpr int kLargestSquare = 0; ///< boardEditingPieceBoxLayout: 拡大できる最大の大きさ（画面で決まる）

class GuiAudit : public QObject
{
    Q_OBJECT
    std::unique_ptr<MainWindow> window;
    QTimer dialogTimer;
    QString dialogMode, dialogPath, dialogClass, dialogTitle;
    bool dialogHandled = false;
    QList<QUrl> urls;
    QStringList clicked;
    QString selectedCollection;
    QStringList dialogMessages;
    const QString initial = QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL");

    // 最後に元の位置へ戻る揺れも、途中の Move / Resize を記録して検出する。
    class GeometryProbe : public QObject {
    public:
        QStringList events;
        bool eventFilter(QObject* watched, QEvent* event) override
        {
            if ((event->type() == QEvent::Resize || event->type() == QEvent::Move) && events.size() < 100) {
                auto* widget = qobject_cast<QWidget*>(watched);
                events.append(QStringLiteral("%1 %2: %3,%4 %5x%6")
                    .arg(watched->metaObject()->className()).arg(int(event->type()))
                    .arg(widget->x()).arg(widget->y()).arg(widget->width()).arg(widget->height()));
            }
            return false;
        }
    };

    ShogiView* board() const { return window->findChild<ShogiView*>(); }
    RecordPane* record() const { return window->findChild<RecordPane*>(); }
    /// 棋譜欄の列の表示を、列のボタンのチェックで切り替える（利用者の操作と同じ経路）
    void setRecordColumn(const char* button, bool visible)
    {
        auto* toggle = record()->findChild<QPushButton*>(QString::fromLatin1(button));
        QVERIFY(toggle);
        toggle->setChecked(visible);
    }
    QString boardSfen() const { return board()->board()->position().boardSfen(); }
    BranchTreeView* branchTreeView() const { return window->findChild<BranchTreeView*>(); }
    /// 分岐ツリーで目立たせている手（手数と段）
    int treePly() const
    {
        const KifuBranchNode* node = window->composer().record().branchTree()->nodeAt(branchTreeView()->currentNodeId());
        return node ? node->ply() : -1;
    }
    int treeLane() const { return branchTreeView()->laneOf(branchTreeView()->currentNodeId()); }
    /// ライン line の ply 手目の ID
    int lineNodeId(int line, int ply) const
    {
        return window->composer().record().branchTree()->allLines().at(line).nodes().at(ply)->nodeId();
    }
    bool hasKifuPasteDialog() const
    {
        for (auto* widget : QApplication::topLevelWidgets()) {
            if (qobject_cast<KifuPasteDialog*>(widget)) return true;
        }
        return false;
    }
    QPoint squarePoint(int file, int rank) const
    {
        const BoardLocation wanted = BoardCoordinates::locationFromSquare(file, rank);
        for (int y = 0; y < board()->height(); y += 8)
            for (int x = 0; x < board()->width(); x += 8)
                if (board()->locationAt(QPoint(x, y)) == wanted)
                    return QPoint(x, y) + QPoint(board()->fieldSize().width()/3, board()->fieldSize().height()/3);
        return {};
    }
    QAction* action(const QString& name) const { return window->findChild<QAction*>(name); }
    BoardGeometry editLayout() const { return board()->boardGeometry(); }
    QPoint editPoint(int file, int rank) const
    {
        const auto layout = editLayout();
        if (file == 12) return board()->pieceBoxCellRect(rank).center();
        if (file <= 9) return layout.square(file, rank).center();
        const QRect stand = layout.stand(file == 10 ? Turn::Black : Turn::White);
        const int type = file == 10 ? rank - 1 : 9 - rank;
        const bool top = (file == 10) == board()->flipMode();
        const int col = top ? 1 - type % 2 : type % 2;
        const int row = top ? type / 2 : 3 - type / 2;
        return stand.topLeft() + QPoint((2 * col + 1) * board()->fieldSize().width() / 2,
                                         (2 * row + 1) * board()->fieldSize().height() / 2);
    }
    void editMove(const QPoint& from, const QPoint& to)
    {
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(from.x(), from.y()));
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(to.x(), to.y()));
    }
    void click(const QString& name)
    {
        auto* a = action(name);
        QVERIFY2(a, qPrintable(name));
        clickAction(a);
    }
    /// 局面編集を始める。棋譜に未保存の変更があるときの確認（局面編集で棋譜を破棄する）には「破棄」で答える
    void startPositionEdit()
    {
        armDialog("discard");
        click("actionStartEditPosition");
        dialogTimer.stop();
    }
    void clickAction(QAction* a)
    {
        const QString name = a->objectName().isEmpty() ? a->text() : a->objectName();
        QVERIFY2(a->isEnabled(), qPrintable(name + " is disabled"));
        QMenu* owner = nullptr;
        for (auto* m : window->findChildren<QMenu*>()) {
            if (m->actions().contains(a)) { owner = m; break; }
        }
        QVERIFY2(owner, qPrintable(name + " has no visible menu"));
        clicked.append(name);
        owner->popup(window->mapToGlobal(QPoint(40, 40)));
        QTest::qWait(20);
        QTest::mouseClick(owner, Qt::LeftButton, Qt::NoModifier, owner->actionGeometry(a).center());
        QCoreApplication::processEvents();
    }
    void selectPieceStyle(const QString& style)
    {
        click("actionBoardAppearance");
        auto* dialog = window->findChild<BoardAppearanceDialog*>();
        QVERIFY(dialog);
        dialog->findChild<QTabWidget*>("appearanceSections")->setCurrentIndex(0);
        dialog->findChild<QComboBox*>("appearancePieceFilter")->setCurrentIndex(0);
        auto* list = dialog->findChild<QListWidget*>("appearancePieces");
        QVERIFY(list);
        QCOMPARE(list->count(), PieceStyleCatalog::ids().size());
        const int row = static_cast<int>(PieceStyleCatalog::ids().indexOf(style));
        QVERIFY(row >= 0);
        auto* item = list->item(row);
        list->scrollToItem(item);
        QTest::qWait(20);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, list->visualItemRect(item).center());
        QCOMPARE(AppearanceSettings::pieceStyle(), style);
        QPointer<BoardAppearanceDialog> guard(dialog);
        dialog->close();
        QTRY_VERIFY(guard.isNull());
    }
    void openAppearanceDetails()
    {
        click("actionBoardAppearance");
        auto* dialog = window->findChild<BoardAppearanceDialog*>();
        QVERIFY(dialog);
        dialog->findChild<QTabWidget*>("appearanceSections")->setCurrentIndex(5);
    }
    void armDialog(const QString& mode = "close", const QString& path = {})
    {
        dialogMode = mode; dialogPath = path;
        dialogHandled = false; dialogClass.clear(); dialogTitle.clear();
        dialogTimer.start(30);
    }
    void paste(const QString& text, bool waitForLoad = true)
    {
        click("actionPasteKifu");
        QDialog* dialog = nullptr;
        for (auto* w : QApplication::topLevelWidgets())
            if (w->isVisible() && QString(w->metaObject()->className()) == "KifuPasteDialog")
                dialog = qobject_cast<QDialog*>(w);
        QVERIFY(dialog);
        auto* editor = dialog->findChild<QPlainTextEdit*>();
        QVERIFY(editor);
        QApplication::clipboard()->setText(text);
        editor->setFocus();
        QTest::keyClick(editor, Qt::Key_V, Qt::ControlModifier);
        QCOMPARE(editor->toPlainText(), text);
        QPushButton* import = nullptr;
        for (auto* b : dialog->findChildren<QPushButton*>())
            if (b->text() == QCoreApplication::translate("KifuPasteDialog", "取り込む")) import = b;
        QVERIFY(import);
        QTest::mouseClick(import, Qt::LeftButton);
        if (waitForLoad) QTRY_VERIFY(!hasKifuPasteDialog());
    }
    void sampleGame()
    {
        paste("position startpos moves 7g7f 3c3d 2g2f 8c8d");
        QVERIFY(record()->kifuView()->model()->rowCount() >= 5);
    }
    QString copy(const QString& name)
    {
        QApplication::clipboard()->clear();
        click(name);
        return QApplication::clipboard()->text();
    }
    void snapshot(const QString& name)
    {
        window->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/") + name + ".png");
    }

public slots:
    void chooseApplicationFont()
    {
        auto* dialog = qobject_cast<FontSettingsDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        dialogTimer.stop();
        auto* defaults = dialog->findChild<QCheckBox*>(QStringLiteral("useDefaultFont"));
        auto* combo = dialog->findChild<QFontComboBox*>();
        QVERIFY(defaults && combo);
        defaults->setChecked(false);
        combo->setCurrentFont(QFont(QStringLiteral("Noto Serif CJK JP")));
        QVERIFY(dialog->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/application-font-dialog.png")));
        dialog->accept();
    }

    void handleDialog()
    {
        for (auto* w : QApplication::topLevelWidgets()) {
            auto* d = qobject_cast<QDialog*>(w);
            if (!d || !d->isVisible()) continue;
            if ((dialogMode == "file" || dialogMode == "file-lossy") && !qobject_cast<QFileDialog*>(d)) continue;
            if (dialogMode == "save-warning" && !qobject_cast<QMessageBox*>(d)) continue;
            if (dialogMode == "messages" && !qobject_cast<QMessageBox*>(d)) continue;
            if (dialogMode == "discard" && !qobject_cast<QMessageBox*>(d)) continue;
            if (dialogMode != "auto") dialogTimer.stop();
            dialogHandled = true;
            dialogClass = d->metaObject()->className();
            dialogTitle = d->windowTitle();
            qInfo() << "dialog" << dialogMode << dialogClass << dialogTitle;
            if (auto* mb = qobject_cast<QMessageBox*>(d)) {
                dialogMessages.append(mb->text());
                qInfo() << "message" << mb->text();
            }
            d->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/") + dialogClass + ".png");
            if (dialogMode == "file" || dialogMode == "file-lossy") {
                auto* fd = qobject_cast<QFileDialog*>(d);
                if (!fd) { d->reject(); return; }
                fd->selectFile(dialogPath);
                if (auto* name = fd->findChild<QLineEdit*>("fileNameEdit")) name->setText(dialogPath);
                if (dialogMode == "file-lossy") armDialog("save-warning");
                QMetaObject::invokeMethod(fd, "accept", Qt::DirectConnection);
            } else if (dialogMode == "save-warning") {
                auto* mb = qobject_cast<QMessageBox*>(d);
                QVERIFY(mb && mb->button(QMessageBox::Ok));
                mb->button(QMessageBox::Ok)->click();
            } else if (dialogMode == "joseki-add" || dialogMode == "joseki-edit") {
                auto* moveDialog = qobject_cast<JosekiMoveDialog*>(d);
                QVERIFY(moveDialog);
                auto* buttons = d->findChild<QDialogButtonBox*>();
                QVERIFY(buttons);
                JosekiMove entry = moveDialog->entry();
                if (dialogMode == "joseki-add") {
                    QVERIFY(!buttons->button(QDialogButtonBox::Ok)->isEnabled());
                    entry.move = QStringLiteral("2g2f");
                } else {
                    QCOMPARE(entry.move, QStringLiteral("7g7f"));
                    auto* reply = d->findChild<JosekiMoveInputWidget*>("nextMoveInput");
                    QVERIFY(reply && reply->isVisible());
                }
                entry.nextMove = QStringLiteral("8c8d");
                moveDialog->setEntry(entry);
                QVERIFY(buttons->button(QDialogButtonBox::Ok)->isEnabled());
                QCoreApplication::processEvents();
                QVERIFY(d->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/") + dialogMode + ".png"));
                QTest::mouseClick(buttons->button(QDialogButtonBox::Ok), Qt::LeftButton);
            } else if (dialogMode == "bookmark") {
                auto* input = qobject_cast<QInputDialog*>(d);
                QVERIFY(input);
                input->setTextValue(dialogPath);
                auto* buttons = input->findChild<QDialogButtonBox*>();
                QVERIFY(buttons); QVERIFY(buttons->button(QDialogButtonBox::Ok));
                QTest::mouseClick(buttons->button(QDialogButtonBox::Ok), Qt::LeftButton);
            } else if (dialogMode.startsWith("game")) {
                auto* p1 = d->findChild<QComboBox*>("comboBoxPlayer1");
                auto* p2 = d->findChild<QComboBox*>("comboBoxPlayer2");
                if (!p1 || !p2) { d->reject(); return; }
                p1->setCurrentIndex(0); p2->setCurrentIndex(0);
                if (dialogMode == "gameEngineBlack") p1->setCurrentIndex(1);
                if (dialogMode == "gameEngineWhite") p2->setCurrentIndex(1);
                if (dialogMode == "gameEngines") { p1->setCurrentIndex(1); p2->setCurrentIndex(1); }
                // エンジンが参加する対局は時間無制限では開始できないため、十分な持ち時間を入れる。
                if (dialogMode != "game") {
                    if (auto* minutes = d->findChild<QSpinBox*>("basicTimeMinutes1")) minutes->setValue(10);
                }
                d->findChild<QLineEdit*>("lineEditHumanName1")->setText("Audit Black");
                d->findChild<QLineEdit*>("lineEditHumanName2")->setText("Audit White");
                if (auto* bb = d->findChild<QDialogButtonBox*>()) {
                    if (auto* ok = bb->button(QDialogButtonBox::Ok)) {
                        QTest::mouseClick(ok, Qt::LeftButton); return;
                    }
                }
                d->reject();
            } else if (dialogMode == "yes") {
                auto* mb = qobject_cast<QMessageBox*>(d);
                if (mb && mb->button(QMessageBox::Yes)) mb->button(QMessageBox::Yes)->click();
                else d->accept();
            } else if (dialogMode == "discard") {
                auto* mb = qobject_cast<QMessageBox*>(d);
                if (mb && mb->button(QMessageBox::Discard)) mb->button(QMessageBox::Discard)->click();
                else d->accept();
            } else if (dialogMode == "collection") {
                operateCollection(d);
            } else if (dialogMode == "startAnalysis") {
                auto* bb = d->findChild<QDialogButtonBox*>();
                if (!bb || !bb->button(QDialogButtonBox::Ok)) { d->reject(); return; }
                // 棋譜解析は1局面の思考時間、詰み探索は探索の制限時間を1秒にする
                for (const char* name : {"byoyomiSec", "timeLimitSec"})
                    if (auto* time = d->findChild<QSpinBox*>(name)) time->setValue(1);
                QTest::mouseClick(bb->button(QDialogButtonBox::Ok), Qt::LeftButton);
            } else if (dialogMode == "register") {
                auto* add = d->findChild<QPushButton*>("addEngineButton");
                if (!add) { d->reject(); return; }
                armDialog("file", QStringLiteral(AUDIT_DIR "/mock_usi.py"));
                QTimer nested;
                connect(&nested, &QTimer::timeout, this, &GuiAudit::handleDialog);
                nested.start(30);
                QTest::mouseClick(add, Qt::LeftButton);
                nested.stop();
                QTest::qWait(100);
                d->close();
            } else if (dialogMode == "generator") {
                QPushButton *start = nullptr, *stop = nullptr;
                for (auto* b : d->findChildren<QPushButton*>()) {
                    if (b->text() == QStringLiteral("開始")) start = b;
                    if (b->text() == QStringLiteral("停止")) stop = b;
                }
                QVERIFY(start); QVERIFY(stop); QVERIFY(start->isEnabled());
                QTest::mouseClick(start, Qt::LeftButton); QTest::qWait(300);
                QVERIFY(stop->isEnabled()); QVERIFY(!start->isEnabled());
                QTest::mouseClick(stop, Qt::LeftButton);
                QTRY_VERIFY_WITH_TIMEOUT(start->isEnabled(), 2000);
                d->close();
            } else {
                d->reject();
            }
            return;
        }
    }
    void captureUrl(const QUrl& url) { urls.append(url); }
    void quitFromMenu() { click("actionQuit"); }
    void operateCollection(QDialog* d)
    {
        auto* sv = d->findChild<ShogiView*>(); QVERIFY(sv);
        QPushButton *open = nullptr, *next = nullptr, *select = nullptr;
        for (auto* b : d->findChildren<QPushButton*>()) {
            if (b->text() == QStringLiteral("ファイルを開く")) open = b;
            if (b->text().contains(QStringLiteral("次へ"))) next = b;
            if (b->text() == QStringLiteral("選択")) select = b;
        }
        QVERIFY(open); QVERIFY(next); QVERIFY(select);
        armDialog("file", QStringLiteral(REPO "/tests/fixtures/test_collection.sfen"));
        QTimer nested;
        connect(&nested, &QTimer::timeout, this, &GuiAudit::handleDialog);
        nested.start(30);
        QTest::mouseClick(open, Qt::LeftButton); QVERIFY(dialogHandled);
        nested.stop();
        QCOMPARE(sv->board()->position().boardSfen(), initial);
        // 局面集はワーカーで読むので、読み終えて「次へ」が押せるようになるまで待つ
        QTRY_VERIFY_WITH_TIMEOUT(next->isEnabled(), 2000); QTest::mouseClick(next, Qt::LeftButton);
        selectedCollection = sv->board()->position().boardSfen(); QVERIFY(selectedCollection != initial);
        QTest::mouseClick(select, Qt::LeftButton);
        d->close();
    }
private slots:
    void initTestCase()
    {
        PieceStyleCatalog::setBundledPiecesDirectoryOverride(QStringLiteral(APP_BUILD "/pieces"));
        connect(&dialogTimer, &QTimer::timeout, this, &GuiAudit::handleDialog);
        QDesktopServices::setUrlHandler("https", this, "captureUrl");
        QDesktopServices::setUrlHandler("http", this, "captureUrl");
    }
    void init()
    {
        SettingsCommon::openSettings().clear();
        const QString test = QTest::currentTestFunction();
        if (test.startsWith("engine") || test == "consideration") {
            auto& settings = SettingsCommon::openSettings();
            settings.beginWriteArray("Engines"); settings.setArrayIndex(0);
            settings.setValue("name", "Audit USI");
            settings.setValue("path", QStringLiteral(AUDIT_DIR "/mock_usi.py"));
            settings.setValue("author", "GUI audit fixture");
            settings.endArray(); settings.sync();
        }
        window = std::make_unique<MainWindow>();
        window->resize(1400, 1000);
        window->show();
        QTest::qWait(50);
        QVERIFY(board()); QVERIFY(record());
        urls.clear();
        dialogMessages.clear();
    }
    void cleanup()
    {
        dialogTimer.stop();
        if (window && QTest::currentTestFailed()) snapshot(QString("failure-") + QTest::currentTestFunction());
        for (auto* w : QApplication::topLevelWidgets())
            if (auto* d = qobject_cast<QDialog*>(w)) d->reject();
        if (window) {
            // 終局した棋譜も未保存になるため、終了確認に応答する。
            armDialog("discard");
            window->close();
            dialogTimer.stop();
        }
        QCoreApplication::processEvents();
        window.reset();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }
    void cleanupTestCase()
    {
        QDesktopServices::unsetUrlHandler("http");
        QDesktopServices::unsetUrlHandler("https");
        clicked.removeDuplicates();
        QFile f(QStringLiteral(AUDIT_DIR "/clicked-actions.json"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QJsonDocument(QJsonArray::fromStringList(clicked)).toJson());
    }
    void applicationFont()
    {
        const QString chosen = QStringLiteral("Noto Serif CJK JP");
        if (!QFontDatabase::families().contains(chosen)) QSKIP("Noto Serif CJK JP is required.");
        sampleGame();
        const int recordSize = record()->kifuView()->font().pointSize();
        const QLabel* clock = board()->chrome()->card(Turn::Black)->clockLabel();
        const QSize clockArea = clock->size();
        const auto* tree = branchTreeView();
        QVERIFY(tree);
        const int current = tree->currentNodeId();
        QVERIFY(current >= 0);
        disconnect(&dialogTimer, &QTimer::timeout, this, &GuiAudit::handleDialog);
        connect(&dialogTimer, &QTimer::timeout, this, &GuiAudit::chooseApplicationFont);
        dialogTimer.start(20);
        click("actionFontSettings");
        disconnect(&dialogTimer, &QTimer::timeout, this, &GuiAudit::chooseApplicationFont);
        connect(&dialogTimer, &QTimer::timeout, this, &GuiAudit::handleDialog);
        QTRY_COMPARE(QApplication::font().family(), chosen);
        QCOMPARE(AppSettings::uiFontFamily(), chosen);
        QCOMPARE(window->menuBar()->font().family(), chosen);
        QCOMPARE(record()->kifuView()->font().family(), chosen);
        QCOMPARE(record()->kifuView()->font().pointSize(), recordSize);
        QCOMPARE(board()->chrome()->card(Turn::Black)->clockLabel()->font().family(), chosen);
        // 時計の枠は盤の大きさで決まり、文字は新しい書体で枠に合わせ直す（枠に収まり、1割大きくすると収まらない）
        QCOMPARE(clock->size(), clockArea);
        const QSize clockInner = clockArea - QSize(4, 4);
        const QFontMetrics clockMetrics(clock->font());
        QVERIFY(clockMetrics.horizontalAdvance(clock->text()) <= clockInner.width());
        QVERIFY(clockMetrics.height() <= clockInner.height());
        QFont largerClock = clock->font();
        largerClock.setPointSizeF(clock->font().pointSizeF() * 1.1);
        const QFontMetrics largerMetrics(largerClock);
        QVERIFY(largerMetrics.horizontalAdvance(clock->text()) > clockInner.width()
                || largerMetrics.height() > clockInner.height());
        QCOMPARE(tree->currentNodeId(), current);
        auto* log = window->findChild<QPlainTextEdit*>(QStringLiteral("usiLogView"));
        QVERIFY(log);
        QCOMPARE(log->font().family(), chosen);
        auto* graph = window->findChild<EvaluationChartWidget*>();
        QVERIFY(graph);
        auto* chartView = qobject_cast<EvaluationChartView*>(graph->chartViewWidget());
        QVERIFY(chartView);
        QCOMPARE(chartView->font().family(), chosen);
        bool foundTreeText = false;
        for (auto* view : window->findChildren<QGraphicsView*>()) {
            if (!view->scene()) continue;
            for (auto* item : view->scene()->items()) {
                if (auto* text = qgraphicsitem_cast<QGraphicsSimpleTextItem*>(item)) {
                    foundTreeText = true;
                    QCOMPARE(text->font().family(), chosen);
                }
            }
        }
        QVERIFY(foundTreeText);
        KifuPasteDialog pasteDialog(window.get());
        QCOMPARE(pasteDialog.font().family(), chosen);
        QCOMPARE(pasteDialog.findChild<QPlainTextEdit*>()->font().family(), chosen);
        snapshot("application-font-main");
        ApplicationFonts::applyFamily({});
        AppSettings::uiFontFamily.set({});
    }
    void startupMenuInventory()
    {
        QCOMPARE(boardSfen(), initial);
        QCOMPARE(window->menuBar()->actions().size(), 6);
        QJsonArray menus;
        for (auto* menu : window->findChildren<QMenu*>()) {
            QJsonArray items;
            for (auto* a : menu->actions()) {
                if (a->isSeparator()) continue;
                items.append(QJsonObject{{"name", a->objectName()}, {"text", a->text()},
                    {"enabled", a->isEnabled()}, {"visible", a->isVisible()},
                    {"submenu", a->menu() != nullptr}});
            }
            menus.append(QJsonObject{{"menu", menu->title()}, {"name", menu->objectName()}, {"actions", items}});
        }
        QFile f(QStringLiteral(AUDIT_DIR "/menus.json"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QJsonDocument(menus).toJson());
        snapshot("startup");
    }
    void usiLogPresentation()
    {
        sampleGame();
        auto* dock = window->findChild<QDockWidget*>("UsiLogDock");
        auto* panel = window->findChild<UsiLogPanel*>();
        QVERIFY(dock);
        QVERIFY(panel);
        dock->show();
        dock->raise();
        EngineStatusModel first;
        EngineStatusModel second;
        first.setEngineName(QStringLiteral("Hayanagi 1.5.0"));
        second.setEngineName(QStringLiteral("Engine 2"));
        panel->setModels(&first, &second);
        first.enqueueLogLine(QStringLiteral("▶ E1: position startpos moves 7g7f 3c3d 2g2f 8c8d"));
        first.enqueueLogLine(QStringLiteral("▶ E1: go btime 278000 wtime 280000 byoyomi 3000"));
        for (int i = 1; i <= 9; ++i) {
            first.enqueueLogLine(QStringLiteral("◀ E1: info depth %1 seldepth %2 score cp -16 nodes %3 time %4 nps 313918 hashfull 45 pv 2h5h 3a4b 2g2f 8c8d 7g7f")
                .arg(i).arg(i + 3).arg(i * 35801).arg(i * 100));
        }
        first.enqueueLogLine(QStringLiteral("◀ E1: bestmove 2h5h"));
        first.flushPending();
        second.enqueueLogLine(QStringLiteral("◀ E2: readyok"));
        second.flushPending();
        QTest::qWait(50);
        auto* view = dock->findChild<QPlainTextEdit*>("usiLogView");
        auto* input = dock->findChild<QLineEdit*>("usiCommandInput");
        QVERIFY(view && input);
        QVERIFY(input->mapTo(dock, QPoint()).y() > view->mapTo(dock, QPoint()).y() + view->height());
        snapshot("usi-log-main");
        first.setEngineName(QStringLiteral("Hayanagi 1.5.0 / Custom configuration with a long name"));
        dock->setFloating(true);
        dock->resize(560, 350);
        QTest::qWait(50);
        QVERIFY(dock->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/usi-log-narrow.png")));
        dock->findChild<QAction*>("usiLogWrap")->trigger();
        QCOMPARE(view->lineWrapMode(), QPlainTextEdit::WidgetWidth);
        QTest::qWait(50);
        QVERIFY(dock->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/usi-log-wrapped.png")));
        panel->setModels(nullptr, nullptr);
    }
    /// 主画面は自由に大きさを変えられ、最小の幅だけが中身（盤と棋譜欄の列）に従う。
    /// 盤の領域は盤の大きさより小さくならず、棋譜欄は指し手と消費時間を欠かさずに出す
    void windowMinimumFollowsContent()
    {
        armDialog("file", QStringLiteral(REPO "/tests/fixtures/test_basic.kif"));
        click("actionOpenKifuFile");
        QVERIFY(dialogHandled);
        QTRY_VERIFY(record()->kifuView()->model()->rowCount() > 1);
        setRecordColumn("kifuToggleBookmark", false);
        setRecordColumn("kifuToggleComment", false);
        setRecordColumn("kifuToggleTime", true);
        auto* table = record()->kifuView();
        const auto timeFits = [table] {
            const QModelIndex cell = table->model()->index(1, 1);
            const QString time = cell.data().toString();
            return !time.isEmpty() && table->horizontalScrollBar()->maximum() == 0
                && table->columnWidth(1) >= table->fontMetrics().horizontalAdvance(time) + 6
                && table->visualRect(cell).right() < table->viewport()->width();
        };
        const auto boardFits = [this] {
            return window->centralWidget()->width() >= board()->sizeHint().width()
                && window->centralWidget()->height() >= board()->sizeHint().height()
                && window->centralWidget()->minimumSizeHint() == board()->sizeHint();
        };

        // 棋譜欄の最小の幅は、列の表示を変えた後の見出しの知らせで計算し直す。済むまで待ってから読む
        const auto minimumFitsColumns = [table] {
            return table->minimumWidth() == table->columnWidth(0) + table->columnWidth(1)
                + table->verticalScrollBar()->sizeHint().width() + 2 * table->frameWidth();
        };
        QCOMPARE(window->maximumWidth(), QWIDGETSIZE_MAX);
        QTRY_VERIFY(minimumFitsColumns());
        QTRY_VERIFY(timeFits());
        QTRY_VERIFY(boardFits());
        const int initialWidth = window->width();
        const int initialHeight = window->height();
        auto* thinkingDock = window->findChild<QDockWidget*>("ThinkingDock");
        auto* recordDock = window->findChild<QDockWidget*>("RecordPaneDock");
        QVERIFY(thinkingDock && recordDock);
        const int thinkingHeightBefore = thinkingDock->height();
        window->resize(initialWidth + 200, initialHeight + 100);
        QTRY_COMPARE(window->size(), QSize(initialWidth + 200, initialHeight + 100));
        QTRY_COMPARE(thinkingDock->height(), thinkingHeightBefore + 100);
        QCOMPARE(window->centralWidget()->height(), board()->sizeHint().height());
        QCOMPARE(recordDock->height(), board()->sizeHint().height());
        QVERIFY(boardFits());
        QVERIFY(timeFits());
        snapshot("window-resized-wider");

        // 棋譜欄の文字を大きくすると、最小の幅が広がり、消費時間の列は欠けない
        const int smallFontMinimum = window->minimumSizeHint().width();
        for (int i = 0; i < 6; ++i) QTest::mouseClick(record()->fontIncreaseButton(), Qt::LeftButton);
        QTRY_VERIFY(window->minimumSizeHint().width() > smallFontMinimum);
        QTRY_VERIFY(minimumFitsColumns());
        QTRY_VERIFY(timeFits());
        QVERIFY(window->width() >= window->minimumSizeHint().width());
        snapshot("window-large-kifu-font");

        // 盤を拡大すると盤の領域の最小の大きさが追う
        board()->enlargeBoard();
        QTRY_VERIFY(boardFits());
        board()->reduceBoard();
        QTRY_VERIFY(boardFits());
        for (int i = 0; i < 6; ++i) QTest::mouseClick(record()->fontDecreaseButton(), Qt::LeftButton);
        QTRY_COMPARE(window->minimumSizeHint().width(), smallFontMinimum);

        // しおり・コメントを併用しても指し手と消費時間は全体を表示する。
        setRecordColumn("kifuToggleBookmark", true);
        setRecordColumn("kifuToggleComment", true);
        QTRY_VERIFY(timeFits());
        QVERIFY(boardFits());
    }
    /// 切り離した棋譜のドックを、タイトルバーのドラッグで盤の横へ戻せる。
    /// 引き出しても戻しても、主画面の大きさと盤の大きさは変わらない
    void floatingDockReturnsBesideBoard()
    {
        auto* dock = window->findChild<QDockWidget*>("RecordPaneDock");
        auto* thinking = window->findChild<QDockWidget*>("ThinkingDock");
        QVERIFY(dock && thinking);
        const QSize windowSize = window->size();
        const QSize boardSize = board()->size();
        const int boardRow = board()->mapTo(window.get(), board()->rect().center()).y();
        const auto titlePos = [dock] { return QPoint(dock->width() / 3, dock->widget()->geometry().top() / 2); };

        // 引き出して主画面の外で離す
        QPoint press = titlePos();
        QTest::mousePress(dock, Qt::LeftButton, Qt::NoModifier, press);
        QTest::mouseMove(dock, press + QPoint(40, 40));
        QVERIFY(dock->isFloating());
        const QPoint outside = window->mapToGlobal(QPoint(window->width() / 2, window->height() + 200));
        QTest::mouseMove(dock, dock->mapFromGlobal(outside));
        QTest::qWait(50);
        QTest::mouseRelease(dock, Qt::LeftButton, Qt::NoModifier, dock->mapFromGlobal(outside));
        QVERIFY(dock->isFloating());
        QTest::qWait(50);
        QCOMPARE(window->size(), windowSize);
        QCOMPARE(board()->size(), boardSize);
        snapshot("dock-floated-board-only");

        // 浮動のドックをつかんで盤の右へ運ぶ。運ぶ間も主画面の大きさは変わらない
        press = titlePos();
        QTest::mousePress(dock, Qt::LeftButton, Qt::NoModifier, press);
        QTest::mouseMove(dock, press + QPoint(-30, -30));
        const QPoint beside = window->mapToGlobal(QPoint(window->width() - 20, boardRow));
        QTest::mouseMove(dock, dock->mapFromGlobal(beside));
        QTest::qWait(50);
        QCOMPARE(window->size(), windowSize);
        snapshot("dock-drop-target-beside-board");

        // 離すと盤の右に戻り、盤は元の大きさのまま
        QTest::mouseRelease(dock, Qt::LeftButton, Qt::NoModifier, dock->mapFromGlobal(beside));
        QTRY_VERIFY(!dock->isFloating());
        QCOMPARE(window->dockWidgetArea(dock), Qt::RightDockWidgetArea);
        QCOMPARE(window->size(), windowSize);
        QCOMPARE(board()->size(), boardSize);
        QVERIFY(window->centralWidget()->width() >= boardSize.width());
        QVERIFY(window->isAnimated());
        snapshot("dock-returned-beside-board");
    }
    /// 切り離した棋譜のドックを、下段のドックへドラッグで重ねられる。
    /// どこにも入れずに離したときは、主画面も盤も変わらない。
    /// Qt は入れた配置が今の主画面に収まる所だけをドロップ先にする（以前はドラッグの間だけ盤の領域を
    /// 縮めて受け入れていたが、Qt 標準の配置に戻した）ので、重ねた配置が収まる高さで確かめる
    void floatingDockDocksIntoBottom()
    {
        auto* dock = window->findChild<QDockWidget*>("RecordPaneDock");
        auto* thinking = window->findChild<QDockWidget*>("ThinkingDock");
        QVERIFY(dock && thinking);
        const auto titlePos = [dock] { return QPoint(dock->width() / 3, dock->widget()->geometry().top() / 2); };
        const auto outside = [this] { return window->mapToGlobal(QPoint(window->width() / 2, window->height() + 200)); };
        const QSize boardSize = board()->size();
        dock->setFloating(true);
        QTest::qWait(50);
        // 棋譜のドックは下段のドックより高い。重ねた配置が収まる高さにしておく
        const int extra = qMax(0, dock->minimumSizeHint().height() - thinking->height());
        window->resize(window->width(), window->height() + extra + 20);
        QTest::qWait(50);
        const QSize before = window->size();

        // どこにも入れずに離すと、主画面は元のまま
        QPoint press = titlePos();
        QTest::mousePress(dock, Qt::LeftButton, Qt::NoModifier, press);
        QTest::mouseMove(dock, press + QPoint(-30, -30));
        QCOMPARE(window->size(), before);
        QPoint away = outside();
        QTest::mouseMove(dock, dock->mapFromGlobal(away));
        QTest::mouseRelease(dock, Qt::LeftButton, Qt::NoModifier, dock->mapFromGlobal(away));
        QVERIFY(dock->isFloating());
        QTest::qWait(50);
        QCOMPARE(window->size(), before);
        QCOMPARE(board()->size(), boardSize);

        // 下段のドックの中央で離すと、タブとして重なる。盤の領域は盤より小さくならない
        press = titlePos();
        QTest::mousePress(dock, Qt::LeftButton, Qt::NoModifier, press);
        QTest::mouseMove(dock, press + QPoint(-30, -30));
        const QPoint onBottom = window->mapToGlobal(thinking->geometry().center());
        QTest::mouseMove(dock, dock->mapFromGlobal(onBottom));
        QTest::qWait(50);
        QCOMPARE(window->size(), before);
        QTest::mouseRelease(dock, Qt::LeftButton, Qt::NoModifier, dock->mapFromGlobal(onBottom));
        QTRY_VERIFY(!dock->isFloating());
        QCOMPARE(window->dockWidgetArea(dock), Qt::BottomDockWidgetArea);
        QVERIFY(window->tabifiedDockWidgets(dock).contains(thinking));
        QTRY_VERIFY(window->height() >= window->minimumHeight());
        QCOMPARE(window->width(), before.width());
        QCOMPARE(board()->size(), boardSize);
        QVERIFY(window->centralWidget()->height() >= boardSize.height());
        snapshot("dock-record-tabbed-into-bottom");
    }
    void captureKeepsWindowGeometry_data()
    {
        QTest::addColumn<int>("fontIncrease");
        QTest::addColumn<int>("squareSize");
        QTest::addColumn<bool>("scrollsBefore");
        QTest::addColumn<bool>("scrollsAfter");
        QTest::newRow("no-scroll") << 0 << 50 << false << false;
        QTest::newRow("scrollbar-threshold") << 1 << 49 << false << true;
        QTest::newRow("already-scrolling") << 4 << 50 << true << true;
    }
    void captureKeepsWindowGeometry()
    {
        QFETCH(int, fontIncrease);
        QFETCH(int, squareSize);
        QFETCH(bool, scrollsBefore);
        QFETCH(bool, scrollsAfter);
        while (board()->squareSize() > squareSize) board()->reduceBoard();
        while (board()->squareSize() < squareSize) board()->enlargeBoard();
        setRecordColumn("kifuToggleBookmark", false);
        setRecordColumn("kifuToggleComment", false);
        setRecordColumn("kifuToggleTime", true);
        armDialog("game"); click("actionStartGame"); QVERIFY(dialogHandled);
        for (int i = 0; i < fontIncrease; ++i)
            QTest::mouseClick(record()->fontIncreaseButton(), Qt::LeftButton);
        // 報告の18手目までを再現し、▲２四銀で初めて縦スクロールが必要になる条件も確認する。
        const QStringList moves = QStringLiteral(
            "7g7f 3a3b 2g2f 5a4b 2f2e 4b3a 3i3h 8c8d 3h2g "
            "3c3d 2g2f 8d8e 1g1f 3b3c 2f1e 4a3b 2e2d 2c2d").split(' ');
        for (const QString& move : moves) {
            QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier,
                              squarePoint(move.at(0).digitValue(), move.at(1).unicode() - u'a' + 1));
            QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier,
                              squarePoint(move.at(2).digitValue(), move.at(3).unicode() - u'a' + 1));
            QTest::qWait(20);
        }
        QCOMPARE(record()->kifuView()->model()->rowCount(), 19);
        QTest::qWait(100);
        auto* table = record()->kifuView();
        QCOMPARE(table->verticalScrollBar()->maximum() > 0, scrollsBefore);
        const QRect originalWindow = window->geometry();
        const QPoint originalBoard = board()->mapToGlobal(QPoint());
        const int moveWidth = table->columnWidth(0);
        const int timeWidth = table->columnWidth(1);
        snapshot(QStringLiteral("capture-before-") + QTest::currentDataTag());

        GeometryProbe probe;
        window->installEventFilter(&probe);
        window->centralWidget()->installEventFilter(&probe);
        board()->installEventFilter(&probe);
        record()->installEventFilter(&probe);
        table->installEventFilter(&probe);
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(1, 5));
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(2, 4));
        QTRY_COMPARE(table->model()->rowCount(), 20);
        QTest::qWait(500);
        QCOMPARE(table->verticalScrollBar()->maximum() > 0, scrollsAfter);
        QCOMPARE(table->columnWidth(0), moveWidth);
        QCOMPARE(table->columnWidth(1), timeWidth);
        QCOMPARE(table->horizontalScrollBar()->maximum(), 0);
        QCOMPARE(window->geometry(), originalWindow);
        QCOMPARE(board()->mapToGlobal(QPoint()), originalBoard);
        QVERIFY2(probe.events.isEmpty(), qPrintable(probe.events.join('\n')));
        snapshot(QStringLiteral("capture-after-") + QTest::currentDataTag());

        // 待ったでスクロール不要に戻る際にも横幅を縮めない。
        click("actionUndoMove");
        QTRY_COMPARE(table->model()->rowCount(), 18);
        QTest::qWait(100);
        QCOMPARE(table->verticalScrollBar()->maximum() > 0, scrollsBefore);
        QCOMPARE(window->geometry(), originalWindow);
        QVERIFY2(probe.events.isEmpty(), qPrintable(probe.events.join('\n')));
        armDialog("yes"); click("actionBreakOffGame");
    }
    void promotionKeepsWindowGeometry_data()
    {
        QTest::addColumn<bool>("extraColumns");
        QTest::newRow("move-and-time") << false;
        QTest::newRow("bookmark-and-comment") << true;
    }
    void promotionKeepsWindowGeometry()
    {
        QFETCH(bool, extraColumns);
        setRecordColumn("kifuToggleBookmark", extraColumns);
        setRecordColumn("kifuToggleComment", extraColumns);
        setRecordColumn("kifuToggleTime", true);
        QTest::mouseClick(record()->fontIncreaseButton(), Qt::LeftButton);
        armDialog("game"); click("actionStartGame"); QVERIFY(dialogHandled);
        const QStringList moves = QStringLiteral(
            "7g7f 7a6b 2g2f 8c8d 2f2e 3c3d 2e2d 2c2d 2h2d 4a3b 2d2h 6c6d 7i7h").split(' ');
        for (const QString& move : moves) {
            QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier,
                              squarePoint(move.at(0).digitValue(), move.at(1).unicode() - u'a' + 1));
            QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier,
                              squarePoint(move.at(2).digitValue(), move.at(3).unicode() - u'a' + 1));
            QTest::qWait(20);
        }
        auto* table = record()->kifuView();
        QCOMPARE(table->model()->rowCount(), 14);
        QTest::qWait(100);
        const QRect originalWindow = window->geometry();
        const int moveWidth = table->columnWidth(0);
        const int timeWidth = table->columnWidth(1);
        GeometryProbe probe;
        window->installEventFilter(&probe);
        window->centralWidget()->installEventFilter(&probe);
        board()->installEventFilter(&probe);
        record()->installEventFilter(&probe);
        table->installEventFilter(&probe);
        snapshot(QStringLiteral("promotion-before-") + QTest::currentDataTag());
        armDialog("yes");
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(2, 2));
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(8, 8));
        QVERIFY(dialogHandled);
        QTRY_COMPARE(table->model()->rowCount(), 15);
        QVERIFY(table->model()->index(14, 0).data().toString().contains(QStringLiteral("角成")));
        QTest::qWait(500);
        snapshot(QStringLiteral("promotion-after-") + QTest::currentDataTag());
        QCOMPARE(window->geometry(), originalWindow);
        QCOMPARE(table->columnWidth(0), moveWidth);
        QCOMPARE(table->columnWidth(1), timeWidth);
        QCOMPARE(table->horizontalScrollBar()->maximum(), 0);
        QVERIFY2(probe.events.isEmpty(), qPrintable(probe.events.join('\n')));
        click("actionUndoMove");
        QTRY_COMPARE(table->model()->rowCount(), 13);
        QTest::qWait(100);
        QCOMPARE(window->geometry(), originalWindow);
        QVERIFY2(probe.events.isEmpty(), qPrintable(probe.events.join('\n')));
        armDialog("yes"); click("actionBreakOffGame");
    }
    void boardZoomPreservesWindowState_data()
    {
        QTest::addColumn<bool>("fullScreen");
        QTest::addColumn<bool>("enlargeFirst");
        QTest::newRow("maximized-enlarge") << false << true;
        QTest::newRow("maximized-shrink") << false << false;
        QTest::newRow("fullscreen-enlarge") << true << true;
        QTest::newRow("fullscreen-shrink") << true << false;
    }
    void boardZoomPreservesWindowState()
    {
        QFETCH(bool, fullScreen);
        QFETCH(bool, enlargeFirst);
        const QSize normalSize = window->size();
        const QSize normalBoard = board()->sizeHint();
        const Qt::WindowState state = fullScreen ? Qt::WindowFullScreen : Qt::WindowMaximized;
        if (fullScreen) window->showFullScreen();
        else window->showMaximized();
        QTest::qWait(100);
        QVERIFY(window->windowState().testFlag(state));
        const QRect geometry = window->geometry();

        // 拡大・縮小を交互に行い、盤だけが変化することを確認する。
        for (int i = 0; i < 3; ++i) {
            const bool enlarge = (i % 2 == 0) == enlargeFirst;
            const int fieldWidth = board()->fieldSize().width();
            if (enlarge) board()->enlargeBoard();
            else board()->reduceBoard();
            QTRY_COMPARE(board()->fieldSize().width(), fieldWidth + (enlarge ? 1 : -1));
            QTest::qWait(100);
            QVERIFY(window->windowState().testFlag(state));
            QCOMPARE(window->geometry(), geometry);
        }
        snapshot(QStringLiteral("board-zoom-") + QTest::currentDataTag());

        // 通常表示に戻すと、主画面は自由に大きさを変えられ、盤の領域は変更後の盤より小さくならない
        window->showNormal();
        QTRY_VERIFY(!window->isMaximized() && !window->isFullScreen());
        QCOMPARE(window->maximumWidth(), QWIDGETSIZE_MAX);
        const QSize changedBoard = board()->sizeHint();
        QVERIFY(enlargeFirst ? changedBoard.width() > normalBoard.width() : changedBoard.width() < normalBoard.width());
        QTRY_COMPARE(window->centralWidget()->minimumSizeHint(), changedBoard);
        QTRY_VERIFY(window->centralWidget()->width() >= changedBoard.width());
        QVERIFY(window->centralWidget()->height() >= changedBoard.height());
        if (enlargeFirst) board()->reduceBoard();
        else board()->enlargeBoard();
        QTRY_COMPARE(board()->sizeHint(), normalBoard);
        QTRY_COMPARE(window->centralWidget()->minimumSizeHint(), normalBoard);
        window->resize(normalSize);
    }
    void pieceStyles()
    {
        QVERIFY(!window->findChild<QMenu*>("menuPieceStyle"));
        QVERIFY(!action("actionPieceStyleStandard"));
        selectPieceStyle(QStringLiteral("standard"));
        QVERIFY(!hasKifuPasteDialog());
        QCOMPARE(AppearanceSettings::pieceStyle(), QStringLiteral("standard"));
        const auto pawn = QIcon(":/pieces/Sente_fu45.svg").pixmap(90).toImage();
        QCOMPARE(board()->piece(Piece::BlackPawn).pixmap(90).toImage(), pawn);
        ShogiView secondary;
        QCOMPARE(secondary.piece(Piece::BlackPawn).pixmap(90).toImage(), pawn);
        QCOMPARE(boardSfen(), initial);
        snapshot("pieces-standard");

        click("actionFlipBoard");
        QCOMPARE(board()->piece(Piece::BlackKing).pixmap(90).toImage(),
                 QIcon(":/pieces/Gote_ou45.svg").pixmap(90).toImage());
        QCOMPARE(board()->piece(Piece::WhiteKing).pixmap(90).toImage(),
                 QIcon(":/pieces/Sente_gyoku45.svg").pixmap(90).toImage());
        selectPieceStyle(QStringLiteral("standard"));
        QVERIFY(board()->flipMode());
        snapshot("pieces-standard-flipped");
        click("actionFlipBoard");

        window->close();
        window.reset();
        window = std::make_unique<MainWindow>();
        window->show();
        QCOMPARE(board()->piece(Piece::BlackPawn).pixmap(90).toImage(), pawn);

        // 成駒・持ち駒・駒打ち矢印も標準の駒で描画する。
        board()->board()->setSfen(QStringLiteral(
            "4k4/9/3+r+b+s+n+l+p/9/9/9/+P+L+N+S+B+R3/9/4K4 b 2GSNL8P2gsnl8p 1"));
        // 局面変更に伴う候補手矢印の遅延更新を完了してから、描画確認用の矢印を置く。
        QCoreApplication::processEvents();
        ShogiViewHighlighting::Arrow drop;
        drop.toFile = 5;
        drop.toRank = 5;
        drop.dropPiece = Piece::BlackPawn;
        board()->highlighting()->setArrows({drop});
        const auto position = board()->toImage();
        QVERIFY(!position.isNull());
        // 反転して戻す（駒の画像を読み直す）と同じ絵になる
        board()->setFlipMode(!board()->flipMode());
        board()->setFlipMode(!board()->flipMode());
        QCOMPARE(board()->toImage(), position);
        snapshot("pieces-standard-promoted-and-hand");
    }
    void pieceVariants_data()
    {
        QTest::addColumn<QString>("style");
        for (const auto& style : PieceStyleCatalog::ids())
            if (style != QStringLiteral("standard")) QTest::newRow(qPrintable(style)) << style;
    }
    void pieceVariants()
    {
        QFETCH(QString, style);
        ShogiView secondary;
        const auto standardPawn = board()->piece(Piece::BlackPawn).pixmap(90).toImage();
        selectPieceStyle(style);
        QCOMPARE(AppearanceSettings::pieceStyle(), style);
        QVERIFY(!hasKifuPasteDialog());
        // 絵の駒（picture_*）は駒パックの形の PNG なので、画像の場所は表から引く
        const auto pieceFile = [&style](const char* piece, bool gote) {
            return PieceStyleCatalog::resolvePiece(style, QLatin1String(piece), gote).filePath;
        };
        const auto pawn = QIcon(pieceFile("fu", false)).pixmap(90).toImage();
        QVERIFY(pawn != standardPawn);
        QCOMPARE(board()->piece(Piece::BlackPawn).pixmap(90).toImage(), pawn);
        QCOMPARE(secondary.piece(Piece::BlackPawn).pixmap(90).toImage(), pawn);
        QVERIFY(board()->boardColors() == BoardColors{});
        QCOMPARE(boardSfen(), initial);
        QVERIFY(board()->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/pieces-%1.png").arg(style)));

        click("actionFlipBoard");
        QCOMPARE(board()->piece(Piece::BlackKing).pixmap(90).toImage(), QIcon(pieceFile("ou", true)).pixmap(90).toImage());
        QCOMPARE(board()->piece(Piece::WhiteKing).pixmap(90).toImage(), QIcon(pieceFile("gyoku", false)).pixmap(90).toImage());
        QVERIFY(board()->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/pieces-%1-flipped.png").arg(style)));
        selectPieceStyle(QStringLiteral("standard"));
        selectPieceStyle(style);
        click("actionFlipBoard");

        window->close();
        window.reset();
        window = std::make_unique<MainWindow>();
        window->show();
        QCOMPARE(board()->piece(Piece::BlackPawn).pixmap(90).toImage(), pawn);

        // 開いている配色ダイアログの表示名・見本も選択した駒に追従する。
        openAppearanceDetails();
        auto* dialog = window->findChild<BoardAppearanceDialog*>();
        QVERIFY(dialog);
        auto* label = dialog->findChild<QLabel*>("boardColorPresetLabel");
        QVERIFY(label && label->text().contains(PieceStyleCatalog::displayName(style)));
        dialog->findChild<QTabWidget*>("appearanceSections")->setCurrentIndex(0);
        // 絞り込みの項目のデータは分類（PieceStyleCatalog::Family）の値
        auto* pieceFilter = dialog->findChild<QComboBox*>("appearancePieceFilter");
        QVERIFY(pieceFilter);
        const int styleFamily = static_cast<int>(PieceStyleCatalog::family(style));
        if (styleFamily >= static_cast<int>(PieceStyleCatalog::Family::Design))
            pieceFilter->setCurrentIndex(pieceFilter->findData(styleFamily));
        QVERIFY(dialog->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/appearance-pieces-%1.png").arg(style)));
        dialog->close();

        // キャッシュを作った後でも成駒・持駒・駒打ち矢印が切り替わる。
        board()->board()->setSfen(QStringLiteral(
            "4k4/9/3+r+b+s+n+l+p/9/9/9/+P+L+N+S+B+R3/9/4K4 b 2GSNL8P2gsnl8p 1"));
        // 局面変更に伴う候補手矢印の遅延更新を完了してから、描画確認用の矢印を置く。
        QCoreApplication::processEvents();
        ShogiViewHighlighting::Arrow drop;
        drop.toFile = 5;
        drop.toRank = 5;
        drop.dropPiece = Piece::BlackPawn;
        board()->highlighting()->setArrows({drop});
        const auto variantImage = board()->toImage();
        QVERIFY(!variantImage.isNull());
        selectPieceStyle(QStringLiteral("standard"));
        QVERIFY(board()->toImage() != variantImage);
        selectPieceStyle(style);
        QCOMPARE(board()->toImage(), variantImage);
        QVERIFY(board()->toImage().save(QStringLiteral(AUDIT_DIR "/screenshots/pieces-%1-promoted-and-hand.png").arg(style)));
    }
    void appearanceComponents_data()
    {
        QTest::addColumn<int>("componentIndex");
        QTest::addColumn<QString>("listName");
        QTest::addColumn<int>("tabIndex");
        QTest::newRow("boards") << 0 << QStringLiteral("appearanceBoards") << 1;
        QTest::newRow("stands") << 1 << QStringLiteral("appearanceStands") << 3;
        QTest::newRow("information") << 2 << QStringLiteral("appearanceInformation") << 4;
        QTest::newRow("backgrounds") << 3 << QStringLiteral("appearanceBackgrounds") << 2;
    }
    void appearanceComponents()
    {
        QFETCH(int, componentIndex);
        QFETCH(QString, listName);
        QFETCH(int, tabIndex);
        click("actionBoardAppearance");
        auto* dialog = window->findChild<BoardAppearanceDialog*>();
        QVERIFY(dialog);
        auto* sections = dialog->findChild<QTabWidget*>("appearanceSections");
        sections->setCurrentIndex(tabIndex);
        auto* list = dialog->findChild<QListWidget*>(listName);
        auto* preview = dialog->findChild<BoardAppearancePreview*>();
        QVERIFY(list && preview);
        QCOMPARE(list->count(), BoardAppearanceCatalog::samples(
            static_cast<BoardAppearanceCatalog::Component>(componentIndex)).size());
        const auto component = static_cast<BoardAppearanceCatalog::Component>(componentIndex);
        const auto samples = BoardAppearanceCatalog::samples(component);
        ShogiView secondary;
        for (int row = 0; row < list->count(); ++row) {
            auto colors = board()->boardColors();
            auto visuals = board()->boardVisuals();
            const auto previousImage = preview->image();
            BoardAppearanceCatalog::apply(component, samples.at(row), colors, visuals);
            auto* item = list->item(row);
            list->scrollToItem(item);
            QTest::qWait(20);
            QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, list->visualItemRect(item).center());
            QCOMPARE(list->currentRow(), row);
            QVERIFY(board()->boardColors() == colors);
            QVERIFY(board()->boardVisuals() == visuals);
            QVERIFY(secondary.boardColors() == colors);
            QVERIFY(secondary.boardVisuals() == visuals);
            if (row > 0) QVERIFY(preview->image() != previousImage);
            QCOMPARE(boardSfen(), initial);
        }
        QVERIFY(dialog->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/appearance-%1.png").arg(listName)));
        const auto expectedColors = board()->boardColors();
        const auto expectedVisuals = board()->boardVisuals();
        dialog->resize(1120, 760);
        const auto expectedSize = dialog->size();
        QPointer<BoardAppearanceDialog> guard(dialog);
        dialog->close();
        QTRY_VERIFY(guard.isNull());
        window->close();
        window.reset();
        window = std::make_unique<MainWindow>();
        window->show();
        click("actionBoardAppearance");
        dialog = window->findChild<BoardAppearanceDialog*>();
        QCOMPARE(dialog->size(), expectedSize);
        QCOMPARE(dialog->findChild<QTabWidget*>("appearanceSections")->currentIndex(), tabIndex);
        QCOMPARE(dialog->findChild<QListWidget*>(listName)->currentRow(), samples.size() - 1);
        QVERIFY(board()->boardColors() == expectedColors);
        QVERIFY(board()->boardVisuals() == expectedVisuals);
    }
    void appearanceBoardBackground()
    {
        click("actionBoardAppearance");
        auto* dialog = window->findChild<BoardAppearanceDialog*>();
        QVERIFY(dialog);
        auto* sections = dialog->findChild<QTabWidget*>("appearanceSections");
        auto* boards = dialog->findChild<QListWidget*>("appearanceBoards");
        auto* backgrounds = dialog->findChild<QListWidget*>("appearanceBackgrounds");
        auto* combination = dialog->findChild<QComboBox*>("appearanceCombination");
        QVERIFY(sections && boards && backgrounds && combination);
        QVERIFY(QMetaObject::invokeMethod(combination, "activated", Q_ARG(int, 4)));  // 黒檀・月白
        auto custom = board()->boardColors();
        custom.background = QColor("#123456");
        BoardAppearance::instance().setColors(custom);
        QCOMPARE(backgrounds->currentRow(), -1);
        QCOMPARE(boards->currentRow(), 8);
        QCOMPARE(combination->currentIndex(), -1);
        sections->setCurrentIndex(1);
        auto* boardItem = boards->item(1);
        boards->scrollToItem(boardItem);
        QTest::qWait(30);
        QTest::mouseClick(boards->viewport(), Qt::LeftButton, Qt::NoModifier, boards->visualItemRect(boardItem).center());
        QCOMPARE(boards->currentRow(), 1);
        QCOMPARE(board()->boardColors().background, custom.background);
        QCOMPARE(backgrounds->currentRow(), -1);
        // 見本は一覧に描くときに作るので、項目のアイコンではなく描かれた画素で比べる
        const auto boardIcon = boards->viewport()->grab(boards->visualItemRect(boardItem)).toImage();
        auto expected = board()->boardColors();
        const auto expectedVisuals = board()->boardVisuals();
        const auto previousImage = board()->toImage();
        sections->setCurrentIndex(2);
        auto* backgroundItem = backgrounds->item(15);
        backgrounds->scrollToItem(backgroundItem);
        QTest::qWait(30);
        QTest::mouseClick(backgrounds->viewport(), Qt::LeftButton, Qt::NoModifier,
                         backgrounds->visualItemRect(backgroundItem).center());
        QCOMPARE(backgrounds->currentRow(), 15);
        QCOMPARE(boards->currentRow(), 1);
        expected.background = QColor("#354957");
        QVERIFY(board()->boardColors() == expected);
        QVERIFY(board()->boardVisuals() == expectedVisuals);
        QVERIFY(board()->toImage() != previousImage);
        QCOMPARE(boardSfen(), initial);
        QVERIFY(dialog->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/appearance-background.png")));
        // 背景を選んでも盤の見本は変わらない（選択中の項目をもう一度押しても配色は変わらない）
        sections->setCurrentIndex(1);
        QTest::qWait(30);
        QTest::mouseClick(boards->viewport(), Qt::LeftButton, Qt::NoModifier, boards->visualItemRect(boardItem).center());
        QVERIFY(board()->boardColors() == expected);
        QCOMPARE(boards->viewport()->grab(boards->visualItemRect(boardItem)).toImage(), boardIcon);
        sections->setCurrentIndex(2);

        QPointer<BoardAppearanceDialog> guard(dialog);
        dialog->close();
        QTRY_VERIFY(guard.isNull());
        window->close();
        window.reset();
        window = std::make_unique<MainWindow>();
        window->show();
        click("actionBoardAppearance");
        dialog = window->findChild<BoardAppearanceDialog*>();
        QVERIFY(board()->boardColors() == expected);
        QVERIFY(board()->boardVisuals() == expectedVisuals);
        QCOMPARE(dialog->findChild<QListWidget*>("appearanceBoards")->currentRow(), 1);
        QCOMPARE(dialog->findChild<QListWidget*>("appearanceBackgrounds")->currentRow(), 15);
        QCOMPARE(dialog->findChild<QTabWidget*>("appearanceSections")->currentIndex(), 2);
        QCOMPARE(dialog->findChild<QComboBox*>("appearanceCombination")->currentIndex(), -1);
    }
    void appearanceWindow()
    {
        click("actionBoardAppearance");
        auto* dialog = window->findChild<BoardAppearanceDialog*>();
        QVERIFY(dialog);
        auto* preview = dialog->findChild<BoardAppearancePreview*>();
        auto* pieces = dialog->findChild<QListWidget*>("appearancePieces");
        auto* combinations = dialog->findChild<QComboBox*>("appearanceCombination");
        auto* filter = dialog->findChild<QComboBox*>("appearancePieceFilter");
        QVERIFY(preview && pieces && combinations && filter);
        // 絞り込みは「すべて」と、標準を除くすべての分類。項目のデータが分類の値で、並びは値の順とは限らない
        using Family = PieceStyleCatalog::Family;
        QCOMPARE(filter->count(), static_cast<int>(Family::Count));
        for (int row = 0; row < filter->count(); ++row) {
            filter->setCurrentIndex(row);
            const auto family = static_cast<Family>(filter->itemData(row).toInt());
            QCOMPARE(family == Family::Standard, row == 0);
            int visible = 0;
            for (int i = 0; i < pieces->count(); ++i) {
                if (pieces->item(i)->isHidden()) continue;
                ++visible;
                const QString id = pieces->item(i)->data(Qt::UserRole).toString();
                if (family == Family::Design)
                    QVERIFY(id == QLatin1String("sengoku") || id.startsWith(QLatin1String("picture_")));
                if (family == Family::Chess) QVERIFY(id.startsWith(QLatin1String("chess_")));
                if (family == Family::Alphabet) QVERIFY(id.startsWith(QLatin1String("alphabet_")));
                if (family == Family::TwoChar) QVERIFY(id.startsWith(QLatin1String("twochar_")));
                if (family == Family::Simplified) QVERIFY(id.startsWith(QLatin1String("simplified_")));
                if (family == Family::Traditional) QVERIFY(id.startsWith(QLatin1String("traditional_")));
            }
            const int expected = row == 0 ? static_cast<int>(PieceStyleCatalog::ids().size())
                : family == Family::Custom ? 0
                : family == Family::Design ? 4
                : family == Family::Chess || family == Family::Alphabet ? 9
                : family == Family::TwoChar ? 20
                : family == Family::Simplified ? 40
                : family == Family::Traditional ? 20 : 5;
            QCOMPARE(visible, expected);
        }
        filter->setCurrentIndex(0);
        combinations->showPopup();
        QTest::qWait(30);
        auto* list = combinations->view();
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier,
                         list->visualRect(list->model()->index(4, 0)).center());  // 黒檀・月白
        QCOMPARE(AppearanceSettings::pieceStyle(), QStringLiteral("deep_ebony"));
        QCOMPARE(dialog->findChild<QListWidget*>("appearanceBoards")->currentRow(), 8);
        QCOMPARE(dialog->findChild<QListWidget*>("appearanceStands")->currentRow(), 8);
        QCOMPARE(dialog->findChild<QListWidget*>("appearanceInformation")->currentRow(), 16);
        QCOMPARE(dialog->findChild<QListWidget*>("appearanceBackgrounds")->currentRow(), 8);
        filter->setCurrentIndex(4);
        QTest::qWait(30);
        QVERIFY(dialog->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/appearance-window-ebony.png")));
        auto* position = dialog->findChild<QComboBox*>("appearancePreviewPosition");
        auto* flip = dialog->findChild<QPushButton*>("appearancePreviewFlip");
        const auto initialImage = preview->image();
        position->setCurrentIndex(1);
        QVERIFY(preview->image() != initialImage);
        const auto middle = preview->image();
        QTest::mouseClick(flip, Qt::LeftButton);
        QVERIFY(preview->image() != middle);
        QCOMPARE(boardSfen(), initial);
        QVERIFY(!board()->flipMode());
        QTest::mouseClick(dialog->findChild<QPushButton*>("restoreOpeningAppearanceButton"), Qt::LeftButton);
        QCOMPARE(AppearanceSettings::pieceStyle(), QStringLiteral("standard"));
        QVERIFY(board()->boardColors() == BoardColors{});
        QVERIFY(board()->boardVisuals() == BoardVisuals{});
        // 標準外の色にすると見本の選択表示が外れる。
        auto custom = board()->boardColors();
        custom.stand = QColor("#123456");
        BoardAppearance::instance().setColors(custom);
        QCOMPARE(dialog->findChild<QListWidget*>("appearanceStands")->currentRow(), -1);
        QCOMPARE(combinations->currentIndex(), -1);
    }
    void pieceCombinations_data()
    {
        QTest::addColumn<QString>("family");
        QTest::addColumn<QStringList>("designs");
        QTest::addColumn<QStringList>("boardColors");
        QTest::addColumn<QStringList>("gridColors");
        QTest::addColumn<QStringList>("backgrounds");
        QTest::addColumn<int>("filterFamily");
        QTest::addColumn<int>("firstCombination");
        QTest::newRow("chess") << QStringLiteral("chess")
            << QStringList{"facet", "atelier", "ribbon"}
            << QStringList{"#e4ca98", "#e9ede7", "#3c5055"}
            << QStringList{"#9e865c", "#a2afa4", "#809294"}
            << QStringList{"#e9dcc1", "#f0f2ed", "#44555b"}
            << static_cast<int>(PieceStyleCatalog::Family::Chess) << 8;
        QTest::newRow("alphabet") << QStringLiteral("alphabet")
            << QStringList{"sei", "rin", "sumi"}
            << QStringList{"#dfc69a", "#dfe5dc", "#384841"}
            << QStringList{"#a28a60", "#a5afa0", "#809186"}
            << QStringList{"#e9dec4", "#e9ede7", "#43504b"}
            << static_cast<int>(PieceStyleCatalog::Family::Alphabet) << 17;
    }
    void pieceCombinations()
    {
        QFETCH(QString, family);
        QFETCH(QStringList, designs);
        QFETCH(QStringList, boardColors);
        QFETCH(QStringList, gridColors);
        QFETCH(QStringList, backgrounds);
        QFETCH(int, filterFamily);
        QFETCH(int, firstCombination);
        click("actionBoardAppearance");
        auto* dialog = window->findChild<BoardAppearanceDialog*>();
        QVERIFY(dialog);
        auto* combinations = dialog->findChild<QComboBox*>("appearanceCombination");
        auto* filter = dialog->findChild<QComboBox*>("appearancePieceFilter");
        QVERIFY(combinations && filter);
        const int filterIndex = filter->findData(filterFamily);
        QVERIFY(filterIndex > 0);
        filter->setCurrentIndex(filterIndex);
        const QStringList surfaces{"wood", "paper", "slate"};
        int index = firstCombination;
        for (const auto& design : designs) {
            for (int surface = 0; surface < surfaces.size(); ++surface) {
                const auto style = QStringLiteral("%1_%2_%3").arg(family, design, surfaces.at(surface));
                combinations->showPopup();
                auto* choices = combinations->view();
                const auto choice = choices->model()->index(index, 0);
                choices->scrollTo(choice);
                QTest::qWait(30);
                QTest::mouseClick(choices->viewport(), Qt::LeftButton, Qt::NoModifier,
                                  choices->visualRect(choice).center());
                QCOMPARE(combinations->currentIndex(), index++);
                QCOMPARE(AppearanceSettings::pieceStyle(), style);
                const auto colors = board()->boardColors();
                QCOMPARE(colors.board, QColor(boardColors.at(surface)));
                QCOMPARE(colors.stand, colors.board);
                QCOMPARE(colors.grid, QColor(gridColors.at(surface)));
                QCOMPARE(colors.background, QColor(backgrounds.at(surface)));
                QVERIFY(!board()->boardVisuals().woodGrain);
                QVERIFY(!board()->boardVisuals().standWoodGrain);
                QCOMPARE(boardSfen(), initial);
                QVERIFY(dialog->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/appearance-%1.png").arg(style)));
                QVERIFY(board()->toImage().save(QStringLiteral(AUDIT_DIR "/screenshots/combination-%1.png").arg(style)));
            }
        }
        const auto colors = board()->boardColors();
        dialog->close();
        window->close();
        window.reset();
        window = std::make_unique<MainWindow>();
        window->show();
        QCOMPARE(AppearanceSettings::pieceStyle(), QStringLiteral("%1_%2_slate").arg(family, designs.last()));
        QVERIFY(board()->boardColors() == colors);
        click("actionBoardAppearance");
        dialog = window->findChild<BoardAppearanceDialog*>();
        QCOMPARE(dialog->findChild<QComboBox*>("appearanceCombination")->currentIndex(), firstCombination + 8);
        QCOMPARE(dialog->findChild<QComboBox*>("appearancePieceFilter")->currentIndex(), filterIndex);
    }

    void boardFlipKeepsLayout()
    {
        const QStringList blackInfo = {"blackPlayerCard", "blackNameLabel", "blackClockLabel", "turnLabelBlack"};
        const QStringList whiteInfo = {"whitePlayerCard", "whiteNameLabel", "whiteClockLabel", "turnLabelWhite"};
        for (const int size : {30, 53, 100}) {
            board()->setSquareSize(size - 1);
            board()->enlargeBoard();
            // 棋譜欄のボタンの並びが変わると、少し遅れて配置し直される。落ち着くまで待つ
            QRect settled;
            do {
                settled = QRect(board()->mapToGlobal(QPoint()), board()->size());
                QTest::qWait(50);
                QCoreApplication::processEvents();
            } while (QRect(board()->mapToGlobal(QPoint()), board()->size()) != settled);
            QVERIFY(!board()->flipMode());
            const QRect windowRect = window->geometry();
            const QRect viewRect(board()->mapToGlobal(QPoint()), board()->size());
            const auto normalLayout = editLayout();
            QList<QRect> leftInfoRects, rightInfoRects;
            for (qsizetype i = 0; i < blackInfo.size(); ++i) {
                auto* black = board()->findChild<QWidget*>(blackInfo.at(i));
                auto* white = board()->findChild<QWidget*>(whiteInfo.at(i));
                QVERIFY(black && white);
                rightInfoRects.append(black->geometry());
                leftInfoRects.append(white->geometry());
            }
            for (int iteration = 0; iteration < 12; ++iteration) {
                click("actionFlipBoard");
                const bool flipped = iteration % 2 == 0;
                QCOMPARE(board()->flipMode(), flipped);
                QCOMPARE(window->geometry(), windowRect);
                QCOMPARE(QRect(board()->mapToGlobal(QPoint()), board()->size()), viewRect);
                const auto layout = editLayout();
                QCOMPARE(layout.surface(), normalLayout.surface());
                QCOMPARE(flipped ? layout.stand(Turn::Black) : layout.stand(Turn::White),
                         normalLayout.stand(Turn::White));
                QCOMPARE(flipped ? layout.stand(Turn::White) : layout.stand(Turn::Black),
                         normalLayout.stand(Turn::Black));
                for (qsizetype i = 0; i < blackInfo.size(); ++i) {
                    QCOMPARE(board()->findChild<QWidget*>(flipped ? blackInfo.at(i) : whiteInfo.at(i))->geometry(),
                             leftInfoRects.at(i));
                    QCOMPARE(board()->findChild<QWidget*>(flipped ? whiteInfo.at(i) : blackInfo.at(i))->geometry(),
                             rightInfoRects.at(i));
                }
                // 同じ画面座標が、反転後の対応するマスを指すことも確認する。
                for (int file = 1; file <= 9; ++file) {
                    for (int rank = 1; rank <= 9; ++rank) {
                        const QPoint point = normalLayout.square(file, rank).center();
                        QCOMPARE(board()->locationAt(point),
                                 flipped ? BoardLocation::board(10 - file, 10 - rank) : BoardLocation::board(file, rank));
                    }
                }
                QCOMPARE(boardSfen(), initial);
                if (size == 53 && iteration < 2) {
                    QVERIFY(board()->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/board-flip-%1.png")
                                                    .arg(flipped ? "flipped" : "normal")));
                }
            }
        }
    }

    /// 標準の駒のおすすめの組み合わせ（以前の外観のテーマ「榧と畳」「墨と榧」「琥珀」を含む）と、木目・影・駒の大きさ
    void standardCombinations()
    {
        ShogiView secondary;
        openAppearanceDetails();
        auto* dialog = window->findChild<BoardAppearanceDialog*>();
        QVERIFY(dialog);
        auto* tabs = dialog->findChild<QTabWidget*>("boardColorTabs");
        tabs->setCurrentIndex(5);
        QVERIFY(!dialog->findChild<QComboBox*>("boardThemeCombo"));
        auto* combo = dialog->findChild<QComboBox*>("appearanceCombination");
        QVERIFY(combo);
        const auto& combinations = BoardAppearanceCatalog::combinations();
        for (int i = 0; i < 3; ++i) {
            QCOMPARE(QString::fromLatin1(combinations.at(i).pieceStyle), QStringLiteral("standard"));
            combo->showPopup();
            QTest::qWait(20);
            auto* list = combo->view();
            const auto index = list->model()->index(i, 0);
            list->scrollTo(index);
            QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, list->visualRect(index).center());
            QTRY_COMPARE(combo->currentIndex(), i);
            const AppearanceState expected = BoardAppearanceCatalog::applied(combinations.at(i), AppearanceState{});
            QVERIFY(board()->boardColors() == expected.colors);
            QVERIFY(secondary.boardColors() == board()->boardColors());
            QVERIFY(board()->boardVisuals() == BoardVisuals{});
            QCOMPARE(AppearanceSettings::pieceStyle(), QStringLiteral("standard"));
            QVERIFY(board()->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/board-theme-%1.png").arg(i)));
            QCOMPARE(boardSfen(), initial);
        }
        auto* grain = dialog->findChild<QCheckBox*>("boardWoodGrain");
        auto* shadow = dialog->findChild<QCheckBox*>("boardPieceShadow");
        auto* scale = dialog->findChild<QSpinBox*>("boardPieceScale");
        QVERIFY(grain && shadow && scale);
        const auto textured = board()->grab().toImage();
        QTest::mouseClick(grain, Qt::LeftButton, Qt::NoModifier, QPoint(8, grain->height() / 2));
        QTest::mouseClick(shadow, Qt::LeftButton, Qt::NoModifier, QPoint(8, shadow->height() / 2));
        scale->setValue(94);
        QVERIFY(board()->boardVisuals() == (BoardVisuals{false, false, 94}));
        QVERIFY(board()->grab().toImage() != textured);
        QCOMPARE(combo->currentIndex(), -1);  // 木目を外したので組み合わせの見本と合わなくなる
        QPointer<BoardAppearanceDialog> guard(dialog);
        dialog->close();
        QTRY_VERIFY(guard.isNull());
        window->close();
        window.reset();
        window = std::make_unique<MainWindow>();
        window->show();
        QVERIFY(board()->boardVisuals() == (BoardVisuals{false, false, 94}));
        openAppearanceDetails();
        dialog = window->findChild<BoardAppearanceDialog*>();
        QVERIFY(dialog);
        combo = dialog->findChild<QComboBox*>("appearanceCombination");
        QVERIFY(QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, 0)));
        // 組み合わせは部品の見本（木目を含む）と駒のセットだけを変え、駒の影と大きさは残す
        QVERIFY(board()->boardVisuals() == (BoardVisuals{true, false, 94, true}));
        QVERIFY(board()->boardColors() == BoardColors{});
        dialog->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/board-appearance-dialog.png"));
        guard = dialog;
        dialog->close();
        QTRY_VERIFY(guard.isNull());
        snapshot("board-appearance-main");
        click("actionFlipBoard");
        QVERIFY(board()->flipMode());
        snapshot("board-appearance-flipped");
        QCOMPARE(boardSfen(), initial);
    }

    void boardColors()
    {
        BoardAppearance::instance().setVisuals({false, true, 108, false});
        AppearanceSettings::boardColorDialogTab.set(0);
        const BoardColors defaults;
        const BoardColors custom{QColor("#182838"), QColor("#c0d8d0"),
                                 QColor("#6a8494"), QColor("#193b45")};
        ShogiView secondary;
        QSignalSpy changed(&BoardAppearance::instance(), &BoardAppearance::colorsChanged);
        selectPieceStyle(QStringLiteral("standard"));
        openAppearanceDetails();
        auto* dialog = window->findChild<BoardAppearanceDialog*>();
        QVERIFY(dialog && dialog->isVisible());
        auto* picker = dialog->findChild<QColorDialog*>("boardColorPicker");
        QVERIFY(picker);
        const QStringList names = {"backgroundColorButton", "boardColorButton", "standColorButton", "gridColorButton"};
        const QList<QColor> values = {custom.background, custom.board, custom.stand, custom.grid};
        board()->chrome()->setUrgency(ShogiView::Urgency::Warn5);
        const QString activeStyle = board()->chrome()->card(Turn::Black)->clockLabel()->styleSheet();
        for (qsizetype i = 0; i < names.size(); ++i) {
            auto* button = dialog->findChild<QPushButton*>(names.at(i));
            QVERIFY(button);
            QTest::mouseClick(button, Qt::LeftButton);
            QTRY_VERIFY(picker->isVisible());
            picker->setCurrentColor(values.at(i));
            auto* pickerButtons = picker->findChild<QDialogButtonBox*>();
            QVERIFY(pickerButtons);
            QTest::mouseClick(pickerButtons->button(QDialogButtonBox::Ok), Qt::LeftButton);
            QTRY_VERIFY(!picker->isVisible());
            QCOMPARE(button->text(), values.at(i).name().toUpper());
        }
        QCOMPARE(changed.count(), 4);
        QVERIFY(board()->boardColors() == custom);
        QVERIFY(secondary.boardColors() == custom);
        QVERIFY(AppearanceSettings::boardColors() == custom);
        QCOMPARE(board()->chrome()->card(Turn::Black)->clockLabel()->styleSheet(), activeStyle);
        QCOMPARE(board()->chrome()->card(Turn::White)->clockLabel()->palette().color(QPalette::WindowText), BoardColors{}.clockText);
        QCOMPARE(boardSfen(), initial);
        dialog->resize(580, 360);
        dialog->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/board-colors-dialog.png"));

        // 色選択のキャンセルは設定・表示を変更しない。
        QTest::mouseClick(dialog->findChild<QPushButton*>(names.first()), Qt::LeftButton);
        QTRY_VERIFY(picker->isVisible());
        picker->setCurrentColor(Qt::magenta);
        picker->resize(700, 460);
        const QSize pickerSize = picker->size();
        picker->reject();
        QCOMPARE(changed.count(), 4);
        QVERIFY(board()->boardColors() == custom);
        QCOMPARE(AppearanceSettings::boardColorPickerSize(), pickerSize);
        const QSize dialogSize = dialog->size();
        QPointer<BoardAppearanceDialog> guard(dialog);
        dialog->close();
        QTRY_VERIFY(guard.isNull());
        QCOMPARE(AppearanceSettings::boardColorDialogSize(), dialogSize);
        const auto image = board()->grab().toImage();
        for (const auto& color : values) {
            int count = 0;
            for (int y = 0; y < image.height(); ++y)
                for (int x = 0; x < image.width(); ++x)
                    if (image.pixelColor(x, y) == color) ++count;
            QVERIFY2(count > 100, qPrintable(color.name()));
        }
        QCOMPARE(image.pixelColor(squarePoint(5, 5)), custom.board);
        click("actionCopyBoardToClipboard");
        // 大きさを変えるつまみは画面にだけ出て、画像には写らない
        auto* grip = board()->findChild<QWidget*>("boardResizeGrip");
        QVERIFY(grip && grip->isVisible());
        grip->hide();
        QCOMPARE(QApplication::clipboard()->image(), board()->grab().toImage());
        grip->show();
        snapshot("board-colors-custom");
        click("actionFlipBoard");
        QVERIFY(board()->boardColors() == custom);
        QCOMPARE(board()->grab().toImage().pixelColor(squarePoint(5, 5)), custom.board);

        // 再作成した盤面・ダイアログにも設定が復元される。
        window->close();
        window.reset();
        window = std::make_unique<MainWindow>();
        window->show();
        QVERIFY(board()->boardColors() == custom);
        openAppearanceDetails();
        dialog = window->findChild<BoardAppearanceDialog*>();
        QVERIFY(dialog);
        QCOMPARE(dialog->size(), dialogSize);
        QCOMPARE(dialog->findChild<QPushButton*>(names.first())->text(), custom.background.name().toUpper());
        auto* reset = dialog->findChild<QPushButton*>("resetBoardColorsButton");
        QVERIFY(reset);
        QTest::mouseClick(reset, Qt::LeftButton);
        QVERIFY(AppearanceSettings::boardColors() == defaults);
        QVERIFY(board()->boardColors() == defaults);
        QVERIFY(secondary.boardColors() == defaults);
        QCOMPARE(changed.count(), 5);
        QTest::mouseClick(reset, Qt::LeftButton);
        QCOMPARE(changed.count(), 5);
        QCOMPARE(boardSfen(), initial);
    }
    void boardInformationColors()
    {
        ShogiView secondary;
        openAppearanceDetails();
        auto* dialog = window->findChild<BoardAppearanceDialog*>();
        QVERIFY(dialog);
        auto* tabs = dialog->findChild<QTabWidget*>("boardColorTabs");
        auto* picker = dialog->findChild<QColorDialog*>("boardColorPicker");
        QVERIFY(tabs && picker);
        QCOMPARE(tabs->count(), 6);
        struct Choice {
            const char* button;
            BoardColors::Member member;
            QColor color;
            int tab;
        };
        const QList<Choice> choices = {
            {"cardBackgroundColorButton", &BoardColors::cardBackground, QColor("#dde6f0"), 1},
            {"cardBorderColorButton", &BoardColors::cardBorder, QColor("#647589"), 1},
            {"activeCardBorderColorButton", &BoardColors::activeCardBorder, QColor("#235da1"), 1},
            {"turnBackgroundColorButton", &BoardColors::turnBackground, QColor("#315e97"), 2},
            {"turnBorderColorButton", &BoardColors::turnBorder, QColor("#112f58"), 2},
            {"turnTextColorButton", &BoardColors::turnText, QColor("#fff4ba"), 2},
            {"nameBackgroundColorButton", &BoardColors::nameBackground, QColor("#fae8ce"), 3},
            {"nameBorderColorButton", &BoardColors::nameBorder, QColor("#af7e48"), 3},
            {"nameTextColorButton", &BoardColors::nameText, QColor("#593f2b"), 3},
            {"clockBackgroundColorButton", &BoardColors::clockBackground, QColor("#e4efd3"), 4},
            {"clockBorderColorButton", &BoardColors::clockBorder, QColor("#788f54"), 4},
            {"clockTextColorButton", &BoardColors::clockText, QColor("#345b3d"), 4},
            {"clockWarningTextColorButton", &BoardColors::clockWarningText, QColor("#996722"), 4},
            {"clockCriticalTextColorButton", &BoardColors::clockCriticalText, QColor("#aa2961"), 4}
        };
        auto expected = board()->boardColors();
        board()->chrome()->setActiveSide(Turn::Black);
        for (const auto& choice : choices) {
            tabs->setCurrentIndex(choice.tab);
            auto* button = dialog->findChild<QPushButton*>(QLatin1String(choice.button));
            QVERIFY(button && button->isVisible());
            QTest::mouseClick(button, Qt::LeftButton);
            QTRY_VERIFY(picker->isVisible());
            QCOMPARE(picker->testOption(QColorDialog::ShowAlphaChannel), BoardColors::supportsTransparency(choice.member));
            picker->setCurrentColor(choice.color);
            auto* buttons = picker->findChild<QDialogButtonBox*>();
            QVERIFY(buttons);
            QTest::mouseClick(buttons->button(QDialogButtonBox::Ok), Qt::LeftButton);
            QTRY_VERIFY(!picker->isVisible());
            expected.*choice.member = choice.color;
            QVERIFY(AppearanceSettings::boardColors() == expected);
            QVERIFY(board()->boardColors() == expected);
            QVERIFY(secondary.boardColors() == expected);
            QCOMPARE(button->text(), choice.color.name().toUpper());
        }
        QCOMPARE(board()->chrome()->card(Turn::Black)->nameLabel()->palette().color(QPalette::WindowText), expected.nameText);
        QCOMPARE(board()->chrome()->card(Turn::Black)->clockLabel()->palette().color(QPalette::WindowText), expected.clockText);
        QCOMPARE(board()->findChild<QLabel*>("turnLabelBlack")->palette().color(QPalette::WindowText), expected.turnText);
        board()->chrome()->setUrgency(ShogiView::Urgency::Warn5);
        QCOMPARE(board()->chrome()->card(Turn::Black)->clockLabel()->palette().color(QPalette::WindowText), expected.clockCriticalText);
        snapshot("board-information-colors");
        dialog->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/board-information-colors-dialog.png"));

        // おすすめ配色は盤面の4色だけを変更し、表示色は保持する。
        tabs->setCurrentIndex(0);
        auto* combo = dialog->findChild<QComboBox*>("boardColorPresetCombo");
        QVERIFY(combo);
        combo->showPopup();
        QTest::qWait(20);
        auto* list = combo->view();
        const auto index = list->model()->index(0, 0);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, list->visualRect(index).center());
        const auto preset = BoardColorPresets::palettes().first().colors;
        expected.background = preset.background;
        expected.board = preset.board;
        expected.stand = preset.stand;
        expected.grid = preset.grid;
        QVERIFY(board()->boardColors() == expected);
        QCOMPARE(combo->currentIndex(), 0);
        QCOMPARE(board()->chrome()->card(Turn::Black)->clockLabel()->palette().color(QPalette::WindowText), expected.clockCriticalText);

        // 半透明の保存、キャンセル、プリセットの選択表示を確認する。
        tabs->setCurrentIndex(3);
        auto* nameBackground = dialog->findChild<QPushButton*>("nameBackgroundColorButton");
        QTest::mouseClick(nameBackground, Qt::LeftButton);
        QTRY_VERIFY(picker->isVisible());
        picker->setCurrentColor(QColor(255, 255, 255, 128));
        picker->reject();
        QVERIFY(board()->boardColors() == expected);
        QTest::mouseClick(nameBackground, Qt::LeftButton);
        QTRY_VERIFY(picker->isVisible());
        expected.nameBackground = QColor(255, 255, 255, 128);
        picker->setCurrentColor(expected.nameBackground);
        picker->accept();
        QVERIFY(board()->boardColors() == expected);
        QCOMPARE(nameBackground->text(), expected.nameBackground.name(QColor::HexArgb).toUpper());
        QCOMPARE(combo->currentIndex(), 0);

        // ダイアログの選択タブと配色を、再作成したウィンドウでも復元する。
        tabs->setCurrentIndex(4);
        QPointer<BoardAppearanceDialog> guard(dialog);
        dialog->close();
        QTRY_VERIFY(guard.isNull());
        QCOMPARE(AppearanceSettings::boardColorDialogTab(), 4);
        window->close();
        window.reset();
        window = std::make_unique<MainWindow>();
        window->show();
        QVERIFY(board()->boardColors() == expected);
        QCOMPARE(board()->chrome()->card(Turn::White)->nameLabel()->palette().color(QPalette::WindowText), expected.nameText);
        openAppearanceDetails();
        dialog = window->findChild<BoardAppearanceDialog*>();
        QVERIFY(dialog);
        tabs = dialog->findChild<QTabWidget*>("boardColorTabs");
        QCOMPARE(tabs->currentIndex(), 4);
        QCOMPARE(dialog->findChild<QPushButton*>("clockTextColorButton")->text(), expected.clockText.name().toUpper());
        QTest::mouseClick(dialog->findChild<QPushButton*>("resetBoardColorsButton"), Qt::LeftButton);
        QVERIFY(board()->boardColors() == BoardColors{});
        QVERIFY(secondary.boardColors() == BoardColors{});
        QVERIFY(AppearanceSettings::boardColors() == BoardColors{});
    }
    void boardColorPresets_data()
    {
        QTest::addColumn<QString>("style");
        QTest::newRow("standard") << QStringLiteral("standard");
    }
    void boardColorPresets()
    {
        BoardAppearance::instance().setVisuals({false, true, 108, false});
        AppearanceSettings::boardColorDialogTab.set(0);
        QFETCH(QString, style);
        selectPieceStyle(style);
        openAppearanceDetails();
        auto* dialog = window->findChild<BoardAppearanceDialog*>();
        QVERIFY(dialog);
        auto* combo = dialog->findChild<QComboBox*>("boardColorPresetCombo");
        QVERIFY(combo);
        auto* label = dialog->findChild<QLabel*>("boardColorPresetLabel");
        QVERIFY(label);
        QVERIFY(label->text().contains(PieceStyleCatalog::displayName(style)));
        const auto presets = BoardColorPresets::palettes();
        QCOMPARE(presets.size(), 5);
        QCOMPARE(combo->count(), 5);
        QCOMPARE(combo->currentIndex(), -1);
        ShogiView secondary;
        QSignalSpy changed(&BoardAppearance::instance(), &BoardAppearance::colorsChanged);
        for (int i = 0; i < 5; ++i) {
            QCOMPARE(combo->itemText(i), presets.at(i).name);
            QVERIFY(!combo->itemIcon(i).pixmap(120, 72).isNull());
            combo->showPopup();
            QTest::qWait(20);
            auto* view = combo->view();
            if (i == 0) view->window()->grab().save(
                QStringLiteral(AUDIT_DIR "/screenshots/presets-options-%1.png").arg(style));
            const auto index = view->model()->index(i, 0);
            view->scrollTo(index);
            QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, view->visualRect(index).center());
            QTRY_COMPARE(combo->currentIndex(), i);
            QVERIFY(board()->boardColors() == presets.at(i).colors);
            QVERIFY(secondary.boardColors() == presets.at(i).colors);
            QVERIFY(AppearanceSettings::boardColors() == presets.at(i).colors);
            QCOMPARE(changed.count(), i + 1);
            QCOMPARE(boardSfen(), initial);
            QCOMPARE(board()->grab().toImage().pixelColor(squarePoint(5, 5)), presets.at(i).colors.board);
            const QString imagePath = QStringLiteral(AUDIT_DIR "/screenshots/preset-%1-%2.png").arg(style).arg(i);
            QVERIFY(board()->grab().save(imagePath));
        }
        dialog->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/presets-dialog-%1.png").arg(style));
        const auto selectedColors = presets.last().colors;
        QPointer<BoardAppearanceDialog> guard(dialog);
        dialog->close();
        QTRY_VERIFY(guard.isNull());
        window->close();
        window.reset();
        window = std::make_unique<MainWindow>();
        window->show();
        openAppearanceDetails();
        dialog = window->findChild<BoardAppearanceDialog*>();
        QVERIFY(dialog);
        combo = dialog->findChild<QComboBox*>("boardColorPresetCombo");
        QVERIFY(combo);
        QCOMPARE(combo->currentIndex(), 4);
        QVERIFY(board()->boardColors() == selectedColors);

        // 個別調整でカスタム表示に変わり、候補の配色に戻すと選択も同期する。
        auto* colorButton = dialog->findChild<QPushButton*>("gridColorButton");
        QVERIFY(colorButton);
        QTest::mouseClick(colorButton, Qt::LeftButton);
        auto* picker = dialog->findChild<QColorDialog*>("boardColorPicker");
        QVERIFY(picker && picker->isVisible());
        picker->setCurrentColor(Qt::magenta);
        picker->accept();
        QCOMPARE(combo->currentIndex(), -1);
        QCOMPARE(AppearanceSettings::boardColors().grid, QColor(Qt::magenta));
        BoardAppearance::instance().setColors(selectedColors);
        QCOMPARE(combo->currentIndex(), 4);
        QTest::mouseClick(dialog->findChild<QPushButton*>("resetBoardColorsButton"), Qt::LeftButton);
        QCOMPARE(combo->currentIndex(), -1);
        QVERIFY(AppearanceSettings::boardColors() == BoardColors{});
    }
    void dialogs_data()
    {
        QTest::addColumn<QString>("name"); QTest::addColumn<QString>("expected");
        for (const auto& pair : QList<QPair<QString,QString>>{
            {"actionOpenKifuFile", "QFileDialog"}, {"actionSaveAs", "QFileDialog"},
            {"actionStartGame", "StartGameDialog"}, {"actionCSA", "CsaGameDialog"},
            {"actionEngineSettings", "EngineRegistrationDialog"},
            {"actionAnalyzeKifu", "KifuAnalysisDialog"},
            {"actionTsumeShogiSearch", "TsumeShogiSearchDialog"},
            {"actionTsumeshogiGenerator", "TsumeshogiGeneratorDialog"},
            {"actionJishogiScore", "JishogiScoreDialog"},
            {"actionSfenCollectionViewer", "SfenCollectionDialog"},
            {"actionVersionInfo", "VersionDialog"}, {"actionAboutQt", "QMessageBox"},
            {"actionSaveDockLayout", "QInputDialog"}})
            QTest::newRow(qPrintable(pair.first)) << pair.first << pair.second;
    }
    void dialogs()
    {
        QFETCH(QString, name); QFETCH(QString, expected);
        if (name == "actionAnalyzeKifu") sampleGame();
        armDialog(); click(name);
        QTRY_VERIFY_WITH_TIMEOUT(dialogHandled, 1500);
        QCOMPARE(dialogClass, expected);
        QVERIFY(window->isVisible());
    }
    void boardAppearance()
    {
        const bool flipped = board()->flipMode();
        const int size = board()->squareSize();
        click("actionFlipBoard"); QCOMPARE(board()->flipMode(), !flipped);
        QCOMPARE(boardSfen(), initial);
        click("actionFlipBoard"); QCOMPARE(board()->flipMode(), flipped);
        // 拡大・縮小は盤の右下の角のドラッグと Ctrl+ホイールだけ（メニューとツールバーには置かない）
        QVERIFY(!action("actionEnlargeBoard") && !action("actionShrinkBoard"));
        QVERIFY(board()->findChild<QWidget*>("boardResizeGrip"));
        board()->enlargeBoard(); QVERIFY(board()->squareSize() > size);
        board()->reduceBoard(); QCOMPARE(board()->squareSize(), size);
        auto* tb = window->findChild<QToolBar*>(); QVERIFY(tb);
        const bool shown = tb->isVisible();
        click("actionToolBar"); QCOMPARE(tb->isVisible(), !shown);
        click("actionToolBar"); QCOMPARE(tb->isVisible(), shown);
    }
    void boardEditing()
    {
        QVERIFY(!board()->positionEditMode());
        startPositionEdit(); QVERIFY(board()->positionEditMode());
        click("actionReturnAllPiecesToStand"); QCOMPARE(boardSfen(), QString("9/9/9/9/9/9/9/9/9"));
        QCOMPARE(board()->board()->position().handsSfen(), QStringLiteral("-"));
        QCOMPARE(board()->board()->pieceBox().value(Piece::BlackKing, 0), 2);
        click("actionSetTsumePosition"); QVERIFY(boardSfen().contains('k'));
        click("actionSetHiratePosition"); QCOMPARE(boardSfen(), initial);
        ShogiBoard* const shogiBoard = board()->board(); QVERIFY(shogiBoard);
        const auto before = shogiBoard->currentPlayer();
        click("actionChangeTurn");
        QVERIFY(shogiBoard->currentPlayer() != before);
        click("actionChangeTurn"); QCOMPARE(shogiBoard->currentPlayer(), before);
        click("actionEndEditPosition"); QVERIFY(!board()->positionEditMode());
    }
    /// 読み込めない棋譜のエラーを閉じた後も、盤面を描き続ける（エラー表示で盤の描画を止めない）
    void failedKifuLoadKeepsBoardVisible()
    {
        const QPoint center = squarePoint(5, 5);
        const QRgb boardColor = board()->grab().toImage().pixel(center);
        dialogMessages.clear();
        armDialog("messages");
        // 開始局面も指し手も書かれていない棋譜は読み込めない（手合割を書いた0手の棋譜は開ける）
        paste(QStringLiteral("先手：先手\n後手：後手\n手数----指手---------消費時間--\n"), false);
        QTRY_VERIFY(dialogHandled);
        QVERIFY(dialogMessages.join('\n').contains(QStringLiteral("指し手を取得できませんでした")));
        for (auto* widget : QApplication::topLevelWidgets()) {
            if (auto* dialog = qobject_cast<KifuPasteDialog*>(widget)) dialog->reject();
        }
        QTRY_VERIFY(!hasKifuPasteDialog());
        QCOMPARE(board()->grab().toImage().pixel(center), boardColor);
    }
    void boardEditingClearsRecord_data()
    {
        QTest::addColumn<int>("selectedRow");
        QTest::addColumn<bool>("finishedGame");
        QTest::addColumn<bool>("useExitButton");
        QTest::newRow("loaded-start") << 0 << false << false;
        QTest::newRow("loaded-middle") << 2 << false << true;
        QTest::newRow("loaded-last") << 4 << false << false;
        QTest::newRow("finished-game") << 3 << true << true;
        QTest::newRow("finished-start") << 0 << true << false;
        QTest::newRow("finished-middle") << 1 << true << true;
    }
    void boardEditingClearsRecord()
    {
        QFETCH(int, selectedRow);
        QFETCH(bool, finishedGame);
        QFETCH(bool, useExitButton);
        auto* view = record()->kifuView();
        auto* model = qobject_cast<KifuRecordListModel*>(view->model());
        QVERIFY(model);
        QStringList initialCells;
        for (int column = 0; column < model->columnCount(); ++column) {
            initialCells.append(model->index(0, column).data().toString());
        }

        if (finishedGame) {
            armDialog("game"); click("actionStartGame"); QVERIFY(dialogHandled);
            QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(7, 7));
            QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(7, 6));
            QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(3, 3));
            QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(3, 4));
            QTRY_COMPARE(model->rowCount(), 3);
            armDialog("auto"); click("actionResign");
            QTRY_VERIFY(!record()->isNavigationDisabled());
            QTRY_COMPARE(model->rowCount(), 4);
        } else {
            sampleGame();
        }
        const QModelIndex selected = model->index(selectedRow, 0);
        QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier,
                          view->visualRect(selected).center());
        QTRY_COMPARE(view->currentIndex().row(), selectedRow);

        KifuDocument* document = window->composer().record().document(); QVERIFY(document);
        document->setComment(document->tree()->root(), QStringLiteral("Previous opening comment"));
        document->setBookmark(document->tree()->root(), QStringLiteral("Previous opening bookmark"));
        const QString beforeBoard = boardSfen();
        const QString beforeHand = board()->board()->position().handsSfen();
        const Turn beforeTurn = board()->board()->currentPlayer();

        auto* evalChart = window->composer().analysis().evalChart(); QVERIFY(evalChart);
        const int xAxisLimit = evalChart->axes().xLimit;
        const int yAxisLimit = evalChart->axes().yLimit;
        // 対局のエンジンの手の点と、描画待ちの点（棋譜解析と同じく少し待ってから描く点）を足す
        EvaluationGraphPresenter* evalGraph = window->composer().analysis().evalGraph(); QVERIFY(evalGraph);
        evalGraph->plotEngineScore(Turn::Black, 1, UsiScore::cp(150));
        evalGraph->plotEngineScore(Turn::White, 2, UsiScore::cp(200));
        evalGraph->plotAnalysisScore(3, UsiScore::cp(250));
        QVERIFY(evalChart->series()->count(0) > 0);
        QVERIFY(evalChart->series()->count(1) > 0);

        startPositionEdit();
        QVERIFY(board()->positionEditMode());
        // 描画待ちの評価値も破棄し、編集開始後にグラフが復活しないことを確認する。
        evalChart->flushPendingScores();
        QCOMPARE(evalChart->series()->count(0), 0);
        QCOMPARE(evalChart->series()->count(1), 0);
        QCOMPARE(evalChart->currentPly(), 0);
        QCOMPARE(evalChart->axes().xLimit, xAxisLimit);
        QCOMPARE(evalChart->axes().yLimit, yAxisLimit);
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(view->currentIndex().row(), 0);
        QCOMPARE(model->currentHighlightRow(), 0);
        for (int column = 0; column < model->columnCount(); ++column) {
            QCOMPARE(model->index(0, column).data().toString(), initialCells.at(column));
        }
        QCOMPARE(boardSfen(), beforeBoard);
        QCOMPARE(board()->board()->position().handsSfen(), beforeHand);
        QCOMPARE(board()->board()->currentPlayer(), beforeTurn);

        click("actionSetTsumePosition");
        click("actionChangeTurn");
        const QString editedBoard = boardSfen();
        const QString editedHand = board()->board()->position().handsSfen();
        const Turn editedTurn = board()->board()->currentPlayer();
        const QString editedSfen = board()->board()->position().positionKey() + QStringLiteral(" 1");
        if (useExitButton) {
            auto* exitButton = board()->findChild<QPushButton*>("editExitButton");
            QVERIFY(exitButton);
            QTest::mouseClick(exitButton, Qt::LeftButton);
        } else {
            click("actionEndEditPosition");
        }
        QVERIFY(!board()->positionEditMode());
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(model->currentHighlightRow(), 0);
        auto* tree = document->tree(); QVERIFY(tree); QVERIFY(tree->root());
        QVERIFY(tree->root()->comment().isEmpty());
        QCOMPARE(tree->root()->sfen(), editedSfen);
        QCOMPARE(tree->root()->childCount(), 0);
        const QString exported = copy("actionCopyUSIAll");
        QVERIFY(exported.contains(editedSfen));
        QVERIFY(!exported.contains(QStringLiteral("7g7f")));

        QTest::mouseClick(record()->stepButtons()->firstButton(), Qt::LeftButton);
        QTest::mouseClick(record()->stepButtons()->nextButton(), Qt::LeftButton);
        QCOMPARE(boardSfen(), editedBoard);
        QCOMPARE(board()->board()->position().handsSfen(), editedHand);
        QCOMPARE(board()->board()->currentPlayer(), editedTurn);
        QCOMPARE(view->currentIndex().row(), 0);
        snapshot(QStringLiteral("board-edit-reset-") + QString::fromLatin1(QTest::currentDataTag()));

        startPositionEdit();
        QCOMPARE(boardSfen(), editedBoard);
        QCOMPARE(model->rowCount(), 1);
        click("actionEndEditPosition");
    }
    void boardEditingTurn_data()
    {
        QTest::addColumn<QString>("operation");
        for (const char* op : {"move", "rejected-move", "hirate", "tsume", "stands"})
            QTest::newRow(op) << QString::fromLatin1(op);
    }
    void boardEditingTurn()
    {
        QFETCH(QString, operation);
        startPositionEdit();
        ShogiBoard* const shogiBoard = board()->board(); QVERIFY(shogiBoard);
        if (operation == "move" || operation == "rejected-move") {
            QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(3, 3));
            QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier,
                              squarePoint(operation == "move" ? 3 : 4, 4));
            QCOMPARE(board()->board()->pieceAt({3, operation == "move" ? 4 : 3}), Piece::WhitePawn);
            QCOMPARE(shogiBoard->currentPlayer(), Turn::Black);
        } else if (operation == "stands") {
            click("actionReturnAllPiecesToStand");
            const auto hand = board()->board()->position().handsSfen();
            const auto box = board()->board()->pieceBox();
            click("actionChangeTurn");
            QCOMPARE(board()->board()->position().handsSfen(), hand);
            QCOMPARE(board()->board()->pieceBox(), box);
            QCOMPARE(shogiBoard->currentPlayer(), Turn::White);
        } else {
            click("actionChangeTurn");
            click(operation == "hirate" ? "actionSetHiratePosition" : "actionSetTsumePosition");
            QCOMPARE(shogiBoard->currentPlayer(), Turn::Black);
        }
        const Turn turn = shogiBoard->currentPlayer();
        QCOMPARE(board()->board()->currentPlayer(), turn);
        const QString expected = board()->board()->position().positionKey() + QStringLiteral(" 1");
        QCOMPARE(copy("actionCopySFEN").trimmed(), expected);
        click("actionEndEditPosition");
        QCOMPARE(copy("actionCopySFEN").trimmed(), expected);
    }
    void boardEditingSelectionReset_data()
    {
        QTest::addColumn<QString>("operation");
        for (const char* op : {"actionSetHiratePosition", "actionSetTsumePosition",
                               "actionReturnAllPiecesToStand", "finish", "begin"})
            QTest::newRow(op) << QString::fromLatin1(op);
    }
    void boardEditingSelectionReset()
    {
        QFETCH(QString, operation);
        if (operation != "begin") startPositionEdit();
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(2, 8));
        if (operation == "begin") {
            startPositionEdit();
        } else if (operation == "finish") {
            click("actionEndEditPosition");
            startPositionEdit();
        } else {
            click(operation);
        }
        const QString before = boardSfen();
        const auto hand = board()->board()->position().handsSfen();
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(5, 5));
        // 空のマスはつまめない（選択のハイライトも出ない）
        QVERIFY(board()->highlighting()->highlights(BoardHighlightLayer::Selection).isEmpty());
        QCOMPARE(boardSfen(), before);
        QCOMPARE(board()->board()->position().handsSfen(), hand);
        // 次の選択・移動が通常どおり成立することも確認する。
        click("actionSetHiratePosition");
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(7, 7));
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(7, 5));
        QCOMPARE(board()->board()->pieceAt({7, 5}), Piece::BlackPawn);
        click("actionEndEditPosition");
    }
    void boardEditingPieceTransfers_data()
    {
        QTest::addColumn<bool>("flipped");
        QTest::newRow("normal") << false;
        QTest::newRow("flipped") << true;
    }
    void boardEditingPieceTransfers()
    {
        QFETCH(bool, flipped);
        startPositionEdit();
        if (flipped) click("actionFlipBoard");
        click("actionReturnAllPiecesToStand");
        auto* model = board()->board();
        const auto originalBox = model->pieceBox();
        const auto originalHand = model->position().handsSfen();
        // 両側7種類を駒箱→駒台→盤→相手駒台→元の駒台→駒箱へ移す。
        for (int side : {10, 11}) {
            for (int type = 1; type <= 7; ++type) {
                const int rank = side == 10 ? type : 10 - type;
                const int otherSide = side == 10 ? 11 : 10;
                const Piece piece = model->pieceAt(BoardCoordinates::locationFromSquare(side, rank));
                const Piece otherPiece = model->pieceAt(BoardCoordinates::locationFromSquare(otherSide, 10 - rank));
                QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(12, type));
                QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(side, rank));
                QCOMPARE(model->pieceStandCount(piece), 1);
                QCOMPARE(model->pieceBox().value(toBlack(demote(piece)), 0), originalBox.value(toBlack(piece)) - 1);
                QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(side, rank));
                QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(5, 5));
                QCOMPARE(model->pieceAt({5, 5}), piece);
                QCOMPARE(model->pieceStandCount(piece), 0);
                QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(5, 5));
                QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(otherSide, 10 - rank));
                QCOMPARE(model->pieceAt({5, 5}), Piece::None);
                QCOMPARE(model->pieceStandCount(otherPiece), 1);
                QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(otherSide, 10 - rank));
                QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(side, rank));
                QCOMPARE(model->pieceStandCount(piece), 1);
                QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(side, rank));
                QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(12, type));
                QCOMPARE(model->position().handsSfen(), originalHand);
                QCOMPARE(model->pieceBox(), originalBox);
            }
        }
        snapshot(flipped ? "board-edit-box-full-flipped" : "board-edit-box-full");
        click("actionEndEditPosition");
        QVERIFY(board()->pieceBoxRect().isEmpty());
        QCOMPARE(model->pieceBox(), originalBox);
        startPositionEdit();
        QVERIFY(!board()->pieceBoxRect().isEmpty());
        QCOMPARE(model->pieceBox(), originalBox);
        QCOMPARE(model->position().handsSfen(), originalHand);
        click("actionEndEditPosition");
    }
    void boardEditingPieceBox_data() { boardEditingPieceTransfers_data(); }
    void boardEditingPieceBox()
    {
        QFETCH(bool, flipped);
        QVERIFY(board()->pieceBoxRect().isEmpty());
        startPositionEdit();
        if (flipped) click("actionFlipBoard");
        auto* model = board()->board();
        QVERIFY(!board()->pieceBoxRect().isEmpty());
        for (int count : model->pieceBox()) QCOMPARE(count, 0);
        // 空の駒箱からは取り出せない。
        editMove({12, 8}, {5, 5});
        QCOMPARE(boardSfen(), initial);
        click("actionReturnAllPiecesToStand");
        QCOMPARE(model->pieceBox().value(Piece::BlackKing, 0), 2);
        QCOMPARE(model->position().handsSfen(), QStringLiteral("-"));
        // 王を2枚とも先手向きで取り出し、右クリックで片方を後手の玉にする。
        editMove({12, 8}, {5, 1});
        QCOMPARE(model->pieceAt({5, 1}), Piece::BlackKing);
        QTest::mouseClick(board(), Qt::RightButton, Qt::NoModifier, editPoint(5, 1));
        QCOMPARE(model->pieceAt({5, 1}), Piece::WhiteKing);
        editMove({12, 8}, {5, 9});
        QCOMPARE(model->pieceAt({5, 9}), Piece::BlackKing);
        editMove({12, 8}, {5, 5});
        QCOMPARE(model->pieceAt({5, 5}), Piece::None);
        editMove({5, 9}, {12, 8});
        QCOMPARE(model->pieceBox().value(Piece::BlackKing, 0), 1);
        // 詰将棋用の片玉局面。成りと金の先後変更、通常の持ち駒も保持する。
        editMove({12, 7}, {5, 5});
        QTest::mouseClick(board(), Qt::RightButton, Qt::NoModifier, editPoint(5, 5));
        QCOMPARE(model->pieceAt({5, 5}), Piece::BlackDragon);
        editMove({12, 5}, {4, 5});
        QTest::mouseClick(board(), Qt::RightButton, Qt::NoModifier, editPoint(4, 5));
        QCOMPARE(model->pieceAt({4, 5}), Piece::WhiteGold);
        editMove({12, 6}, {10, 6});
        QCOMPARE(model->pieceStandCount(Piece::BlackBishop), 1);
        const auto box = model->pieceBox();
        const auto hand = model->position().handsSfen();
        const QString expected = copy("actionCopySFEN").trimmed();
        snapshot(flipped ? "board-edit-box-tsume-flipped" : "board-edit-box-tsume");
        // 編集終了では駒箱だけを隠し、再開時は未使用駒をそのまま表示する。
        const QPoint oldBoxCenter = board()->pieceBoxCellRect(8).center();
        auto* finish = board()->findChild<QPushButton*>("editExitButton"); QVERIFY(finish);
        QTest::mouseClick(finish, Qt::LeftButton);
        QVERIFY(board()->pieceBoxRect().isEmpty());
        QCOMPARE(board()->locationAt(oldBoxCenter), BoardLocation::none());
        QCOMPARE(model->pieceBox(), box);
        startPositionEdit();
        QVERIFY(!board()->pieceBoxRect().isEmpty());
        QCOMPARE(model->pieceBox(), box);
        QCOMPARE(model->position().handsSfen(), hand);
        QCOMPARE(copy("actionCopySFEN").trimmed(), expected);
        click("actionEndEditPosition");
        const QString savedKif = copy("actionCopyKIF");
        armDialog("discard"); click("actionNewGame");
        dialogMessages.clear(); armDialog("messages"); paste(savedKif);
        QVERIFY2(dialogMessages.isEmpty(), qPrintable(dialogMessages.join('\n')));
        QCOMPARE(copy("actionCopySFEN").trimmed(), expected);
        startPositionEdit();
        QCOMPARE(board()->board()->pieceBox(), box);
        QCOMPARE(board()->board()->position().handsSfen(), hand);
        // 保存・再読込後も、駒箱に残していた玉を取り出せる。
        editMove({12, 8}, {5, 9});
        QCOMPARE(board()->board()->pieceAt({5, 9}), Piece::BlackKing);
        QCOMPARE(board()->board()->pieceBox().value(Piece::BlackKing, 0), 0);
        click("actionEndEditPosition");
    }
    void boardEditingPieceBoxSide_data() { boardEditingPieceTransfers_data(); }
    void boardEditingPieceBoxSide()
    {
        QFETCH(bool, flipped);
        if (flipped) click("actionFlipBoard");
        startPositionEdit();
        auto* model = board()->board();
        auto* black = board()->findChild<QToolButton*>("pieceBoxBlackButton");
        auto* white = board()->findChild<QToolButton*>("pieceBoxWhiteButton");
        QVERIFY(black && white);
        QVERIFY(black->isVisible() && white->isVisible());
        QVERIFY(black->isChecked() && !white->isChecked());
        const auto turn = model->currentPlayer();
        editMove({5, 7}, {12, 1});
        editMove({5, 3}, {12, 1});
        QCOMPARE(model->pieceBox().value(Piece::BlackPawn, 0), 2);

        editMove({12, 1}, {5, 7});
        QCOMPARE(model->pieceAt({5, 7}), Piece::BlackPawn);
        editMove({12, 1}, {5, 3}); // 先手のままなら二歩として拒否。
        QCOMPARE(model->pieceAt({5, 3}), Piece::None);
        QCOMPARE(model->pieceBox().value(Piece::BlackPawn, 0), 1);

        // 持ち上げてからの切替でも表示と配置が同じ先後になる。
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(12, 1));
        QTest::mouseClick(white, Qt::LeftButton);
        QVERIFY(!black->isChecked() && white->isChecked());
        QCOMPARE(board()->pieceBoxSide(), Turn::White);
        QTest::mouseMove(board(), editPoint(5, 3));
        snapshot(flipped ? "board-edit-box-white-drag-flipped" : "board-edit-box-white-drag");
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(5, 3));
        QCOMPARE(model->pieceAt({5, 3}), Piece::WhitePawn);
        QCOMPARE(model->pieceBox().value(Piece::BlackPawn, 0), 0);
        QCOMPARE(model->currentPlayer(), turn);
        QCOMPARE(boardSfen(), initial);

        // 反転・編集の終了と再開でも、選択中の先後と局面を維持する。
        editMove({5, 3}, {12, 1});
        const QString beforeFlip = boardSfen();
        click("actionFlipBoard");
        QCOMPARE(board()->pieceBoxSide(), Turn::White);
        QVERIFY(white->isChecked());
        QCOMPARE(boardSfen(), beforeFlip);
        editMove({12, 1}, {5, 3});
        QCOMPARE(boardSfen(), initial);
        click("actionFlipBoard");
        editMove({5, 3}, {12, 1});
        snapshot(flipped ? "board-edit-box-white-flipped" : "board-edit-box-white");
        click("actionEndEditPosition");
        QVERIFY(!black->isVisible() && !white->isVisible());
        startPositionEdit();
        QVERIFY(white->isVisible() && white->isChecked());
        QCOMPARE(board()->pieceBoxSide(), Turn::White);
        // 選択を戻したあとも、既存の盤上の駒の所属は変わらない。
        QTest::mouseClick(black, Qt::LeftButton);
        QCOMPARE(board()->pieceBoxSide(), Turn::Black);
        QCOMPARE(model->pieceAt({5, 7}), Piece::BlackPawn);
        QCOMPARE(model->currentPlayer(), turn);
        click("actionEndEditPosition");
    }
    void boardEditingPieceBoxLayout_data()
    {
        QTest::addColumn<bool>("flipped");
        QTest::addColumn<int>("size");
        for (bool flipped : {false, true}) {
            for (int size : {30, 50, kLargestSquare}) {
                const QString name = QStringLiteral("%1-%2").arg(flipped ? "flipped" : "normal",
                                                                 size == kLargestSquare ? QStringLiteral("largest") : QString::number(size));
                QTest::newRow(qPrintable(name)) << flipped << size;
            }
        }
    }
    void boardEditingPieceBoxLayout()
    {
        QFETCH(bool, flipped); QFETCH(int, size);
        startPositionEdit();
        if (flipped) click("actionFlipBoard");
        if (size == kLargestSquare) {
            // 拡大は、ウィンドウが画面に収まる大きさで止まる。そこまで大きくする
            for (int before = 0; before != board()->squareSize();) {
                before = board()->squareSize();
                board()->enlargeBoard();
            }
            QVERIFY(board()->squareSize() > 50);
        } else {
            board()->setSquareSize(size - 1);
            board()->enlargeBoard();
            QCOMPARE(board()->squareSize(), size);
        }
        click("actionReturnAllPiecesToStand");
        const QRect box = board()->pieceBoxRect();
        QVERIFY(!box.isEmpty());
        QVERIFY(board()->rect().contains(box));
        auto* card = board()->findChild<QWidget*>(flipped ? "blackPlayerCard" : "whitePlayerCard");
        QVERIFY(card);
        QVERIFY(!box.intersects(card->geometry()));
        QVERIFY(!box.intersects(editLayout().stand(Turn::Black)));
        QVERIFY(!box.intersects(editLayout().stand(Turn::White)));
        auto* black = board()->findChild<QToolButton*>("pieceBoxBlackButton");
        auto* white = board()->findChild<QToolButton*>("pieceBoxWhiteButton");
        QVERIFY(black && white);
        QVERIFY(box.contains(black->geometry()) && box.contains(white->geometry()));
        QVERIFY(!black->geometry().intersects(white->geometry()));
        QCOMPARE(board()->locationAt(black->geometry().center()), BoardLocation::none());
        QCOMPARE(board()->locationAt(white->geometry().center()), BoardLocation::none());
        for (int rank = 1; rank <= 8; ++rank) {
            const QRect cell = board()->pieceBoxCellRect(rank);
            QVERIFY(box.contains(cell));
            QVERIFY(!cell.intersects(black->geometry()) && !cell.intersects(white->geometry()));
            QCOMPARE(board()->locationAt(cell.center()), BoardCoordinates::locationFromSquare(12, rank));
        }
        editMove({12, 8}, {5, 5});
        QCOMPARE(board()->board()->pieceAt({5, 5}), Piece::BlackKing);
        editMove({5, 5}, {12, 8});
        QCOMPARE(board()->board()->pieceBox().value(Piece::BlackKing, 0), 2);
        click("actionEndEditPosition");
    }
    void boardEditingKingsStayOnBoard_data()
    {
        QTest::addColumn<bool>("flipped");
        QTest::addColumn<bool>("blackKing");
        QTest::addColumn<int>("standFile");
        for (bool flipped : {false, true}) {
            for (bool blackKing : {false, true}) {
                for (int standFile : {10, 11}) {
                    const QString name = QStringLiteral("%1-%2-to-%3")
                        .arg(flipped ? "flipped" : "normal", blackKing ? "black" : "white")
                        .arg(standFile);
                    QTest::newRow(qPrintable(name)) << flipped << blackKing << standFile;
                }
            }
        }
    }
    void boardEditingKingsStayOnBoard()
    {
        QFETCH(bool, flipped); QFETCH(bool, blackKing); QFETCH(int, standFile);
        startPositionEdit();
        if (flipped) click("actionFlipBoard");
        auto* model = board()->board();
        // 持ち駒がある状態でも王・玉の駒台への移動だけを拒否する。
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(6, 7));
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(10, 1));
        QCOMPARE(model->pieceStandCount(Piece::BlackPawn), 1);
        const auto before = model->position().squares();
        const auto hand = model->position().handsSfen();
        const int rank = blackKing ? 9 : 1;
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(5, rank));
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier,
                          editPoint(standFile, standFile == 10 ? 8 : 2));
        QCOMPARE(model->position().squares(), before);
        QCOMPARE(model->position().handsSfen(), hand);
        QCOMPARE(model->pieceStandCount(Piece::BlackKing), 0);
        QCOMPARE(model->pieceStandCount(Piece::WhiteKing), 0);
        // 拒否後も盤上の王・玉は通常どおり移せる。
        const int destinationRank = blackKing ? 8 : 2;
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(5, rank));
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(5, destinationRank));
        QCOMPARE(model->pieceAt({5, rank}), Piece::None);
        QCOMPARE(model->pieceAt({5, destinationRank}), blackKing ? Piece::BlackKing : Piece::WhiteKing);
        const auto expected = model->position().squares();
        auto* finish = board()->findChild<QPushButton*>("editExitButton"); QVERIFY(finish);
        QTest::mouseClick(finish, Qt::LeftButton);
        QCOMPARE(model->position().squares(), expected);
        QCOMPARE(model->position().handsSfen(), hand);
        startPositionEdit();
        QCOMPARE(model->position().squares(), expected);
        QCOMPARE(model->position().handsSfen(), hand);
        QCOMPARE(model->position().countOnBoard(Piece::BlackKing), 1);
        QCOMPARE(model->position().countOnBoard(Piece::WhiteKing), 1);
        click("actionEndEditPosition");
    }
    void boardEditingPromotionAndCapture()
    {
        startPositionEdit();
        click("actionReturnAllPiecesToStand");
        auto* model = board()->board();
        for (int type : {1, 2, 3, 4, 6, 7}) {
            const Piece piece = model->pieceAt(BoardCoordinates::locationFromSquare(12, type));
            const int count = model->pieceBox().value(toBlack(demote(piece)), 0);
            const QPoint stand = editPoint(12, type);
            const QPoint center = squarePoint(5, 5);
            QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, stand);
            QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, center);
            for (Piece expected : {promote(piece), toWhite(piece), promote(toWhite(piece)), piece}) {
                QTest::mouseClick(board(), Qt::RightButton, Qt::NoModifier, center);
                QCOMPARE(model->pieceAt({5, 5}), expected);
            }
            QTest::mouseClick(board(), Qt::RightButton, Qt::NoModifier, center);
            QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, center);
            QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, stand);
            QCOMPARE(model->pieceAt({5, 5}), Piece::None);
            QCOMPARE(model->pieceBox().value(toBlack(demote(piece)), 0), count);
        }
        click("actionSetHiratePosition");
        // 相手の成駒を取ると、生駒として持ち駒に加わる。
        QTest::mouseClick(board(), Qt::RightButton, Qt::NoModifier, squarePoint(3, 3));
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(2, 8));
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(3, 3));
        QCOMPARE(model->pieceAt({3, 3}), Piece::BlackRook);
        QCOMPARE(model->pieceStandCount(Piece::BlackPawn), 1);
        // 同じマス、右クリック、空きマス・空の駒台で状態を壊さない。
        const QString before = boardSfen();
        for (Qt::MouseButton cancel : {Qt::LeftButton, Qt::RightButton}) {
            QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(3, 3));
            QTest::mouseClick(board(), cancel, Qt::NoModifier, squarePoint(3, 3));
            QCOMPARE(boardSfen(), before);
        }
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(5, 5));
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(10, 7));
        QCOMPARE(boardSfen(), before);
        click("actionEndEditPosition");
    }
    void boardEditingStandMargins_data() { boardEditingPieceTransfers_data(); }
    void boardEditingStandMargins()
    {
        QFETCH(bool, flipped);
        startPositionEdit();
        if (flipped) click("actionFlipBoard");
        click("actionReturnAllPiecesToStand");
        for (int side : {10, 11}) {
            const auto layout = editLayout();
            const QRect stand = side == 10 ? layout.stand(Turn::Black)
                                           : layout.stand(Turn::White);
            const QList<QPoint> outside = {
                QPoint(stand.left() - 1, stand.center().y()),
                QPoint(stand.right() + 1, stand.center().y()),
                QPoint(stand.center().x(), stand.top() - 1),
                QPoint(stand.center().x(), stand.bottom() + 1)};
            for (const QPoint& point : outside) QCOMPARE(board()->locationAt(point), BoardLocation::none());
        }
        click("actionEndEditPosition");
    }
    void boardEditingForcedPromotion_data()
    {
        QTest::addColumn<int>("side");
        QTest::addColumn<int>("type");
        QTest::addColumn<int>("destinationRank");
        for (int side : {10, 11}) {
            for (int type : {1, 2, 3}) {
                for (int rank = 1; rank <= (type == 3 ? 2 : 1); ++rank) {
                    const QString name = QStringLiteral("%1-%2-%3").arg(side).arg(type).arg(rank);
                    QTest::newRow(qPrintable(name)) << side << type << (side == 10 ? rank : 10 - rank);
                }
            }
        }
    }
    void boardEditingForcedPromotion()
    {
        QFETCH(int, side); QFETCH(int, type); QFETCH(int, destinationRank);
        startPositionEdit();
        click("actionReturnAllPiecesToStand");
        auto* model = board()->board();
        const int standRank = side == 10 ? type : 10 - type;
        const Piece piece = model->pieceAt(BoardCoordinates::locationFromSquare(side, standRank));
        ShogiBoard* const shogiBoard = board()->board(); QVERIFY(shogiBoard);
        QVERIFY(PositionEditRules::apply(*shogiBoard, BoardCoordinates::locationFromSquare(12, type),
                                         BoardCoordinates::locationFromSquare(side, standRank)));
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(side, standRank));
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(4, destinationRank));
        QCOMPARE(model->pieceAt({4, destinationRank}), promote(piece));
        // 右クリックの巡回でも、行き所のない不成駒には戻らない。
        for (int i = 0; i < 4; ++i) {
            QTest::mouseClick(board(), Qt::RightButton, Qt::NoModifier, editPoint(4, destinationRank));
            QVERIFY(model->pieceAt({4, destinationRank}) != piece);
        }
        click("actionEndEditPosition");
    }
    void boardEditingRejectedMoves()
    {
        startPositionEdit();
        auto* model = board()->board();
        ShogiBoard* const shogiBoard = board()->board(); QVERIFY(shogiBoard);
        const QString before = boardSfen();
        const auto hand = model->position().handsSfen();
        // 二歩、味方駒、玉取り、空の駒台をGUIから操作する。
        const QList<QPair<QPoint, QPoint>> moves = {
            {{7, 7}, {6, 5}}, {{2, 8}, {5, 9}}, {{2, 8}, {5, 1}}, {{10, 7}, {5, 5}}};
        for (const auto& move : moves) {
            QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(move.first.x(), move.first.y()));
            QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(move.second.x(), move.second.y()));
            QCOMPARE(boardSfen(), before);
            QCOMPARE(model->position().handsSfen(), hand);
            QCOMPARE(shogiBoard->currentPlayer(), Turn::Black);
        }
        // 不正な座標や駒台セルを渡されても、駒が消えたり別の種類に変わったりしない。
        const QList<QPair<QPoint, QPoint>> invalid = {
            {{0, 0}, {5, 1}}, {{5, 5}, {3, 3}}, {{7, 7}, {5, 0}},
            {{7, 7}, {13, 1}}, {{7, 7}, {10, 9}}, {{7, 7}, {11, 1}},
            {{7, 7}, {10, 7}}, {{7, 7}, {7, 7}}};
        for (const auto& move : invalid) {
            QVERIFY(!PositionEditRules::apply(*shogiBoard, BoardCoordinates::locationFromSquare(move.first),
                                              BoardCoordinates::locationFromSquare(move.second)));
            QCOMPARE(boardSfen(), before);
            QCOMPARE(model->position().handsSfen(), hand);
        }
        // 二歩になる先後変更は右クリックでもスキップする。
        QTest::mouseClick(board(), Qt::RightButton, Qt::NoModifier, editPoint(7, 7));
        QCOMPARE(model->pieceAt({7, 7}), Piece::BlackPromotedPawn);
        QTest::mouseClick(board(), Qt::RightButton, Qt::NoModifier, editPoint(7, 7));
        QCOMPARE(model->pieceAt({7, 7}), Piece::WhitePromotedPawn);
        click("actionEndEditPosition");
    }
    void boardEditingFromBranch()
    {
        QFile fixture(QStringLiteral(REPO "/tests/fixtures/test_branch.kif"));
        QVERIFY(fixture.open(QIODevice::ReadOnly));
        paste(QString::fromUtf8(fixture.readAll()));
        QTest::mouseClick(record()->stepButtons()->firstButton(), Qt::LeftButton);
        for (int i = 0; i < 3; ++i) QTest::mouseClick(record()->stepButtons()->nextButton(), Qt::LeftButton);
        auto* branches = record()->branchView(); QVERIFY(branches->model());
        QTRY_VERIFY(branches->model()->rowCount() >= 2);
        const auto index = branches->model()->index(1, 0);
        QTest::mouseClick(branches->viewport(), Qt::LeftButton, Qt::NoModifier, branches->visualRect(index).center());
        const QString expected = QStringLiteral("lnsgkgsnl/1r5b1/pppppp1pp/6p2/9/2PP5/PP2PPPPP/1B5R1/LNSGKGSNL w - 1");
        QTRY_COMPARE(boardSfen(), expected.section(' ', 0, 0));
        startPositionEdit();
        QCOMPARE(copy("actionCopySFEN").trimmed(), expected);
        click("actionEndEditPosition");
        QCOMPARE(copy("actionCopySFEN").trimmed(), expected);
        QCOMPARE(record()->kifuView()->model()->rowCount(), 1);
        QVERIFY(copy("actionCopyUSIAll").contains(expected));
    }
    void boardEditingGameAndExport()
    {
        startPositionEdit();
        QVERIFY(!action("actionStartGame")->isEnabled());
        QVERIFY(!action("actionPasteKifu")->isEnabled());
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(7, 7));
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(10, 1));
        click("actionChangeTurn");
        const QString edited = copy("actionCopySFEN").trimmed();
        snapshot("board-edit-custom");
        auto* exitButton = board()->findChild<QPushButton*>("editExitButton"); QVERIFY(exitButton);
        QTest::mouseClick(exitButton, Qt::LeftButton);
        QVERIFY(!board()->positionEditMode());
        QVERIFY(action("actionStartGame")->isEnabled());
        const QString savedKif = copy("actionCopyKIF");
        QVERIFY(copy("actionCopyUSIAll").contains(edited));
        armDialog("game"); click("actionStartGame"); QVERIFY(dialogHandled);
        QCOMPARE(copy("actionCopySFEN").trimmed(), edited);
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(3, 3));
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(3, 4));
        QTRY_COMPARE(record()->kifuView()->model()->rowCount(), 2);
        QCOMPARE(board()->board()->pieceAt({3, 4}), Piece::WhitePawn);
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(10, 1));
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, editPoint(7, 6));
        QTRY_COMPARE(record()->kifuView()->model()->rowCount(), 3);
        QCOMPARE(board()->board()->pieceAt({7, 6}), Piece::BlackPawn);
        armDialog("auto"); click("actionResign");
        QTRY_VERIFY(!record()->isNavigationDisabled());
        QTest::mouseClick(record()->stepButtons()->firstButton(), Qt::LeftButton);
        QCOMPARE(copy("actionCopySFEN").trimmed(), edited);
        armDialog("discard"); click("actionNewGame");
        dialogMessages.clear();
        armDialog("messages");
        paste(savedKif);
        QVERIFY2(dialogMessages.isEmpty(), qPrintable(dialogMessages.join('\n')));
        QCOMPARE(window->composer().record().branchTree()->root()->sfen(), edited);
        QVERIFY(copy("actionCopyUSIAll").contains(edited));
        QCOMPARE(copy("actionCopySFEN").trimmed(), edited);
        ShogiBoard* const shogiBoard = board()->board(); QVERIFY(shogiBoard);
        QCOMPARE(shogiBoard->currentPlayer(), Turn::White);
        startPositionEdit();
        QCOMPARE(copy("actionCopySFEN").trimmed(), edited);
        click("actionEndEditPosition");
    }
    void closeWhileLoading()
    {
        paste("position startpos moves 7g7f 3c3d 2g2f 8c8d", false);
        window.reset();
        QTest::qWait(100);
    }
    void pasteDialogControls()
    {
        QApplication::clipboard()->clear();
        click("actionPasteKifu");
        auto* dialog = window->findChild<KifuPasteDialog*>();
        QVERIFY(dialog);
        dialog->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(dialog));
        auto* editor = dialog->findChild<QPlainTextEdit*>("kifuPasteText");
        auto* pasteButton = dialog->findChild<QPushButton*>("pasteFromClipboard");
        auto* clearButton = dialog->findChild<QPushButton*>("clearText");
        auto* importButton = dialog->findChild<QPushButton*>("importKifu");
        QVERIFY(editor && pasteButton && clearButton && importButton);
        QVERIFY(!pasteButton->isEnabled());
        QVERIFY(!clearButton->isEnabled());
        QVERIFY(!importButton->isEnabled());
        editor->setPlainText(" \n\t ");
        QVERIFY(clearButton->isEnabled());
        QVERIFY(!importButton->isEnabled());
        QSignalSpy imported(dialog, &KifuPasteDialog::importRequested);
        editor->setFocus();
        QTest::keyClick(editor, Qt::Key_Return, Qt::ControlModifier);
        QCOMPARE(imported.count(), 0);
        QTest::mouseClick(clearButton, Qt::LeftButton);
        QTRY_VERIFY(editor->hasFocus());
        QVERIFY(dialog->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/paste-dialog-empty.png")));
        QApplication::clipboard()->setText("position startpos moves 7g7f 3c3d");
        QTRY_VERIFY(pasteButton->isEnabled());
        QTest::mouseClick(pasteButton, Qt::LeftButton);
        QCOMPARE(editor->toPlainText(), QApplication::clipboard()->text());
        QVERIFY(importButton->isEnabled());
        QTRY_VERIFY(editor->hasFocus());
        QTest::keyClick(editor, Qt::Key_Return);
        QCOMPARE(imported.count(), 0);
        QVERIFY(editor->toPlainText().contains('\n'));
        QVERIFY(dialog->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/paste-dialog-filled.png")));
        QTest::keyClick(editor, Qt::Key_Return, Qt::ControlModifier);
        QTRY_VERIFY(!hasKifuPasteDialog());
        QCOMPARE(record()->kifuView()->model()->rowCount(), 3);
        QTest::mouseClick(record()->stepButtons()->lastButton(), Qt::LeftButton);
        const QString before = copy("actionCopyUSIAll");
        click("actionPasteKifu");
        dialog = window->findChild<KifuPasteDialog*>();
        QVERIFY(dialog);
        dialog->findChild<QPlainTextEdit*>("kifuPasteText")->setPlainText("position startpos moves 2g2f");
        QTest::keyClick(dialog, Qt::Key_Escape);
        QTRY_VERIFY(!hasKifuPasteDialog());
        QCOMPARE(copy("actionCopyUSIAll"), before);
    }
    void pasteDialogLayout_data()
    {
        QTest::addColumn<bool>("english");
        QTest::newRow("japanese") << false;
        QTest::newRow("english") << true;
    }
    void pasteDialogLayout()
    {
        QFETCH(bool, english);
        QTranslator translator;
        if (english) {
            QVERIFY(translator.load(QStringLiteral(APP_BUILD "/ShogiBoardQ_en.qm")));
            qApp->installTranslator(&translator);
        }
        KifuPasteDialog dialog;
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* editor = dialog.findChild<QPlainTextEdit*>("kifuPasteText");
        auto* decrease = dialog.findChild<QPushButton*>("fontDecrease");
        auto* increase = dialog.findChild<QPushButton*>("fontIncrease");
        QVERIFY(editor && decrease && increase);
        const int original = editor->font().pointSize();
        QTest::mouseClick(increase, Qt::LeftButton);
        QCOMPARE(editor->font().pointSize(), original + 1);
        QTest::mouseClick(decrease, Qt::LeftButton);
        QCOMPARE(editor->font().pointSize(), original);
        if (english) QCOMPARE(dialog.windowTitle(), QStringLiteral("Paste Game Record"));
        for (const int size : {7, 20, 10}) {
            while (editor->font().pointSize() > size) QTest::mouseClick(decrease, Qt::LeftButton);
            while (editor->font().pointSize() < size) QTest::mouseClick(increase, Qt::LeftButton);
            dialog.resize(500, 400);
            QTest::qWait(30);
            qInfo() << "paste dialog layout" << english << size << dialog.size() << dialog.minimumSize();
            QCOMPARE(decrease->isEnabled(), size > 7);
            QCOMPARE(increase->isEnabled(), size < 20);
            QVERIFY(editor->height() >= 80);
            for (auto* button : dialog.findChildren<QPushButton*>()) {
                QVERIFY(button->height() >= 32);
                QVERIFY(button->width() >= button->fontMetrics().horizontalAdvance(button->text()) + 16);
                QVERIFY(dialog.rect().contains(button->geometry()));
            }
            const auto controls = dialog.findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly);
            for (qsizetype i = 0; i < controls.size(); ++i) {
                if (!controls.at(i)->isVisible()) continue;
                for (qsizetype j = i + 1; j < controls.size(); ++j) {
                    if (!controls.at(j)->isVisible()) continue;
                    QVERIFY2(!controls.at(i)->geometry().intersects(controls.at(j)->geometry()),
                             qPrintable(controls.at(i)->objectName() + " overlaps " + controls.at(j)->objectName()));
                }
            }
            if (size != 7) {
                const QString name = QStringLiteral(AUDIT_DIR "/screenshots/paste-dialog-%1-%2pt.png")
                    .arg(english ? QStringLiteral("en") : QStringLiteral("ja")).arg(size);
                QVERIFY(dialog.grab().save(name));
            }
        }
        dialog.resize(720, 540);
        const QSize savedSize = dialog.size();
        dialog.close();
        KifuPasteDialog reopened;
        QCOMPARE(reopened.size(), savedSize);
        QCOMPARE(reopened.findChild<QPlainTextEdit*>("kifuPasteText")->font().pointSize(), 10);
        if (english) qApp->removeTranslator(&translator);
    }
    void evaluationGraphNavigation()
    {
        auto* graph = window->composer().analysis().evalChart();
        QVERIFY(graph);
        for (auto* dock : window->findChildren<QDockWidget*>()) {
            if (dock->widget() == graph) { dock->show(); dock->raise(); }
        }
        QTest::qWait(50);
        const QList<QPushButton*> buttons = graph->stepButtons()->buttons();
        for (auto* button : buttons) QVERIFY(button->isVisible());

        // 対局中は棋譜欄の矢印ボタンと同じく押せない。
        armDialog("game"); click("actionStartGame"); QVERIFY(dialogHandled);
        QVERIFY(record()->isNavigationDisabled());
        for (auto* button : buttons) QVERIFY(!button->isEnabled());
        armDialog("yes"); click("actionBreakOffGame");
        QTRY_VERIFY(!record()->isNavigationDisabled());
        for (auto* button : buttons) QVERIFY(button->isEnabled());
        armDialog("discard"); click("actionNewGame");

        // 棋譜欄のボタンと同じく、盤面・棋譜欄・グラフの現在手を移動する。
        sampleGame();
        auto* recordView = record()->kifuView();
        const auto expect = [&](int row) {
            QCOMPARE(recordView->currentIndex().row(), row);
            QCOMPARE(graph->currentPly(), row);
        };
        QTest::mouseClick(graph->stepButtons()->lastButton(), Qt::LeftButton);
        expect(4);
        const QString last = boardSfen(); QVERIFY(last != initial);
        QTest::mouseClick(graph->stepButtons()->firstButton(), Qt::LeftButton);
        expect(0); QCOMPARE(boardSfen(), initial);
        QTest::mouseClick(graph->stepButtons()->nextButton(), Qt::LeftButton);
        expect(1);
        QCOMPARE(boardSfen(), QString("lnsgkgsnl/1r5b1/ppppppppp/9/9/2P6/PP1PPPPPP/1B5R1/LNSGKGSNL"));
        QTest::mouseClick(graph->stepButtons()->fwd10Button(), Qt::LeftButton);
        expect(4); QCOMPARE(boardSfen(), last);
        QTest::mouseClick(graph->stepButtons()->prevButton(), Qt::LeftButton);
        expect(3);
        QTest::mouseClick(graph->stepButtons()->back10Button(), Qt::LeftButton);
        expect(0); QCOMPARE(boardSfen(), initial);
        QTest::mouseClick(graph->stepButtons()->nextButton(), Qt::LeftButton);
        QTest::mouseClick(graph->stepButtons()->nextButton(), Qt::LeftButton);
        expect(2);
        snapshot("evaluation-graph-navigation");

        // 未更新のコメントがあれば、棋譜欄のボタンと同じく移動前に確認する。
        auto* panel = window->findChild<CommentEditorPanel*>();
        auto* edit = window->findChild<QTextEdit*>("kifuCommentEdit");
        QVERIFY(panel && edit);
        edit->setPlainText(QStringLiteral("未更新のコメント"));
        QVERIFY(panel->hasUnsavedComment());
        armDialog("close");
        QTest::mouseClick(graph->stepButtons()->nextButton(), Qt::LeftButton);
        QVERIFY(dialogHandled);
        QCOMPARE(dialogTitle, QStringLiteral("未保存のコメント"));
        expect(2);
        QVERIFY(panel->hasUnsavedComment());
        armDialog("discard");
        QTest::mouseClick(graph->stepButtons()->nextButton(), Qt::LeftButton);
        QVERIFY(dialogHandled);
        expect(3);
        QVERIFY(!panel->hasUnsavedComment());
    }
    void pasteNavigation()
    {
        sampleGame();
        QTest::mouseClick(record()->stepButtons()->lastButton(), Qt::LeftButton);
        const QString last = boardSfen(); QVERIFY(last != initial);
        QCOMPARE(record()->kifuView()->currentIndex().row(), 4);
        QTest::mouseClick(record()->stepButtons()->firstButton(), Qt::LeftButton);
        QCOMPARE(boardSfen(), initial);
        QTest::mouseClick(record()->stepButtons()->nextButton(), Qt::LeftButton);
        QCOMPARE(boardSfen(), QString("lnsgkgsnl/1r5b1/ppppppppp/9/9/2P6/PP1PPPPPP/1B5R1/LNSGKGSNL"));
        QTest::mouseClick(record()->stepButtons()->lastButton(), Qt::LeftButton); QCOMPARE(boardSfen(), last);
        snapshot("kifu-navigation");
        armDialog("discard");
        click("actionNewGame"); QCOMPARE(boardSfen(), initial);
    }
    void formatRoundTrip_data()
    {
        QTest::addColumn<QString>("name");
        for (const char* n : {"actionCopyKIF", "actionCopyKI2", "actionCopyCSA", "actionCopyUSIAll", "actionCopyJKF", "actionCopyUSEN"})
            QTest::newRow(n) << QString(n);
    }
    void formatRoundTrip()
    {
        QFETCH(QString, name); sampleGame();
        QTest::mouseClick(record()->stepButtons()->lastButton(), Qt::LeftButton);
        const auto last = boardSfen(); const auto text = copy(name);
        QVERIFY2(!text.isEmpty(), qPrintable(name));
        armDialog("discard");
        click("actionNewGame"); paste(text);
        const auto roundTripUsi = copy("actionCopyUSIAll");
        qInfo() << "round trip" << name << text << roundTripUsi;
        QVERIFY(roundTripUsi.contains("7g7f 3c3d 2g2f 8c8d"));
        QTest::mouseClick(record()->stepButtons()->lastButton(), Qt::LeftButton);
        QCOMPARE(boardSfen(), last);
    }
    void formatCompliance_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("start");
        QTest::addColumn<QString>("last");
        QTest::addColumn<QString>("moves");
        QTest::newRow("csa-handicap") << QString("V2.2\nPI82HI22KA,-,-3334FU,T2\n")
            << QString("lnsgkgsnl/9/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL w - 1")
            << QString("lnsgkgsnl/9/pppppp1pp/6p2/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 2")
            << QString("3c3d");
        QTest::newRow("csa-piece-position") << QString("V3.0\nP-51OU\nP+59OU00HI\n+\n+0055HI\n")
            << QString("4k4/9/9/9/9/9/9/9/4K4 b R 1")
            << QString("4k4/9/9/9/4R4/9/9/9/4K4 w - 2") << QString("R*5e");
        QTest::newRow("usen-without-result") << QString("~0.7ku36e8uc.")
            << initial + " b - 1"
            << QString("lnsgkgsnl/1r5b1/p1ppppppp/1p7/9/2P6/PPBPPPPPP/7R1/LNSGKGSNL w - 4")
            << QString("7g7f 8c8d 8h7g");
        QTest::newRow("jkf-white-first") << QString(R"({"initial":{"preset":"6"},"moves":[{},
            {"move":{"color":1,"piece":"OU","from":{"x":5,"y":1},"to":{"x":4,"y":2},"promote":null}}]})")
            << QString("2sgkgs2/9/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL w - 1")
            << QString("2sg1gs2/5k3/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 2")
            << QString("5a4b");
    }
    void formatCompliance()
    {
        QFETCH(QString, text); QFETCH(QString, start); QFETCH(QString, last); QFETCH(QString, moves);
        paste(text);
        QCOMPARE(record()->kifuView()->model()->rowCount(), moves.split(' ').size() + 1);
        QTest::mouseClick(record()->stepButtons()->firstButton(), Qt::LeftButton);
        QCOMPARE(copy("actionCopySFEN"), start);
        QTest::mouseClick(record()->stepButtons()->lastButton(), Qt::LeftButton);
        QCOMPARE(copy("actionCopySFEN"), last);
        QVERIFY(copy("actionCopyUSIAll").endsWith("moves " + moves));
        const QString saved = copy("actionCopyKIF");
        armDialog("discard"); click("actionNewGame"); paste(saved);
        QTest::mouseClick(record()->stepButtons()->lastButton(), Qt::LeftButton);
        QCOMPARE(copy("actionCopySFEN"), last);
    }
    void currentPositionCopy_data()
    {
        QTest::addColumn<int>("ply");
        QTest::addColumn<QString>("expected");
        QTest::newRow("initial") << 0 << initial + " b - 1";
        QTest::newRow("one-ply") << 1 << QString("lnsgkgsnl/1r5b1/ppppppppp/9/9/2P6/PP1PPPPPP/1B5R1/LNSGKGSNL w - 2");
        QTest::newRow("four-plies") << 4 << QString("lnsgkgsnl/1r5b1/p1pppp1pp/1p4p2/9/2P4P1/PP1PPPP1P/1B5R1/LNSGKGSNL b - 5");
    }
    void currentPositionCopy()
    {
        QFETCH(int, ply); QFETCH(QString, expected);
        sampleGame(); QTest::mouseClick(record()->stepButtons()->firstButton(), Qt::LeftButton);
        for (int i = 0; i < ply; ++i) QTest::mouseClick(record()->stepButtons()->nextButton(), Qt::LeftButton);
        const auto current = copy("actionCopyUSICurrent");
        QCOMPARE(current.contains("7g7f"), ply > 0);
        QCOMPARE(current.contains("8c8d"), ply == 4);
        QVERIFY(copy("actionCopyUSIAll").contains("8c8d"));
        const auto sfen = copy("actionCopySFEN");
        qInfo() << "copied SFEN" << sfen << "board" << boardSfen() << window->statusBar()->currentMessage();
        QCOMPARE(sfen, expected);
        const auto bod = copy("actionCopyBOD"); QVERIFY(bod.contains(QStringLiteral("歩")));
    }
    void fileOpenSave_data()
    {
        QTest::addColumn<QString>("extension");
        for (const char* ext : {"kif", "kifu", "ki2", "ki2u", "csa", "jkf", "usi", "usen"})
            QTest::newRow(ext) << QString::fromLatin1(ext);
    }
    void fileOpenSave()
    {
        QFETCH(QString, extension);
        armDialog("file", QStringLiteral(REPO "/tests/fixtures/test_basic.kif"));
        click("actionOpenKifuFile"); QVERIFY(dialogHandled);
        QTRY_VERIFY(record()->kifuView()->model()->rowCount() > 2);
        QTest::mouseClick(record()->stepButtons()->lastButton(), Qt::LeftButton);
        const auto last = boardSfen();
        const QString path = QStringLiteral(AUDIT_DIR "/saved.") + extension;
        QFile::remove(path);
        const bool lossy = extension.startsWith("ki2") || extension == "usi" || extension == "usen";
        armDialog(lossy ? "file-lossy" : "file", path); click("actionSaveAs"); QVERIFY(dialogHandled);
        dialogTimer.stop();
        QVERIFY(QFileInfo(path).size() > 0);
        click("actionSave");
        click("actionNewGame");
        armDialog("file", path); click("actionOpenKifuFile");
        QTRY_VERIFY(record()->kifuView()->model()->rowCount() > 2);
        QTest::mouseClick(record()->stepButtons()->lastButton(), Qt::LeftButton);
        QCOMPARE(boardSfen(), last);
    }
    void imageExport_data()
    {
        QTest::addColumn<QString>("name"); QTest::addColumn<bool>("file");
        QTest::newRow("boardClipboard") << QString("actionCopyBoardToClipboard") << false;
        QTest::newRow("graphClipboard") << QString("actionCopyEvalGraphToClipboard") << false;
        QTest::newRow("boardFile") << QString("actionSaveBoardImage") << true;
        QTest::newRow("graphFile") << QString("actionSaveEvaluationGraph") << true;
    }
    void imageExport()
    {
        QFETCH(QString, name); QFETCH(bool, file);
        QImage img;
        if (file) {
            const QString path = QStringLiteral(AUDIT_DIR "/") + name + ".png";
            QFile::remove(path); armDialog("file", path); click(name);
            QVERIFY(dialogHandled); QVERIFY(img.load(path));
        } else {
            QApplication::clipboard()->clear(); click(name);
            img = QApplication::clipboard()->image();
        }
        QVERIFY(!img.isNull()); QVERIFY(img.width() > 100); QVERIFY(img.height() > 100);
    }
    void legalMoveHighlights()
    {
        const auto destinations = [this]() {
            return board()->highlighting()->highlights(BoardHighlightLayer::LegalDestinations);
        };
        QVERIFY(action("actionLegalMoves"));
        QVERIFY(action("actionLegalMoves")->isChecked());
        armDialog("game"); click("actionStartGame"); QVERIFY(dialogHandled);
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(7, 7));
        QCOMPARE(destinations(), QList<BoardLocation>{BoardLocation::board(7, 6)});
        snapshot("legal-moves-selected");
        click("actionLegalMoves");
        QVERIFY(destinations().isEmpty());
        QVERIFY(!AppSettings::legalMovesVisible());
        click("actionLegalMoves");
        QCOMPARE(destinations(), QList<BoardLocation>{BoardLocation::board(7, 6)});
        click("actionFlipBoard");
        QCOMPARE(destinations(), QList<BoardLocation>{BoardLocation::board(7, 6)});
        snapshot("legal-moves-flipped");
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(7, 6));
        QTRY_COMPARE(record()->kifuView()->model()->rowCount(), 2);
        QVERIFY(destinations().isEmpty());
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(3, 3));
        QCOMPARE(destinations(), QList<BoardLocation>{BoardLocation::board(3, 4)});
        QTest::mouseClick(board(), Qt::RightButton, Qt::NoModifier, squarePoint(3, 3));
        QVERIFY(destinations().isEmpty());
        click("actionLegalMoves");
        armDialog("yes"); click("actionBreakOffGame");
        armDialog("discard"); window->close(); dialogTimer.stop();
        window.reset();
        window = std::make_unique<MainWindow>();
        window->show();
        QVERIFY(!action("actionLegalMoves")->isChecked());
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(7, 7));
        QVERIFY(destinations().isEmpty());
    }
    void humanGame()
    {
        armDialog("game"); click("actionStartGame"); QVERIFY(dialogHandled);
        QVERIFY(action("actionUndoMove")->isEnabled());
        QVERIFY(action("actionResign")->isEnabled());
        QVERIFY(board()->chrome()->card(Turn::Black)->nameLabel()->fullText().contains("Audit Black"));
        QVERIFY(board()->chrome()->card(Turn::White)->nameLabel()->fullText().contains("Audit White"));
        QVERIFY(record()->isNavigationDisabled());
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(7, 7));
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(7, 6));
        QTRY_COMPARE(record()->kifuView()->model()->rowCount(), 2);
        QVERIFY(boardSfen() != initial);
        QCOMPARE(copy("actionCopySFEN"), boardSfen() + " w - 2");
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(3, 3));
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(3, 4));
        QTRY_COMPARE(record()->kifuView()->model()->rowCount(), 3);
        QCOMPARE(copy("actionCopySFEN"), boardSfen() + " b - 3");
        snapshot("human-game");
        click("actionUndoMove"); QCOMPARE(boardSfen(), initial);
        armDialog("yes"); click("actionBreakOffGame");
        QTRY_VERIFY(!record()->isNavigationDisabled());
        QVERIFY(!action("actionUndoMove")->isEnabled());
    }
    void websiteLink()
    {
        click("actionOpenWebsite"); QTRY_COMPARE_WITH_TIMEOUT(urls.size(), 1, 500);
        QCOMPARE(urls.first(), QUrl("https://hnakada123.github.io/ShogiBoardQ/"));
    }
    void bodCurrentPosition_data()
    {
        QTest::addColumn<int>("ply");
        QTest::newRow("one-ply") << 1;
        QTest::newRow("four-plies") << 4;
    }
    void bodCurrentPosition()
    {
        QFETCH(int, ply);
        sampleGame(); QTest::mouseClick(record()->stepButtons()->firstButton(), Qt::LeftButton);
        for (int i = 0; i < ply; ++i) QTest::mouseClick(record()->stepButtons()->nextButton(), Qt::LeftButton);
        const QString last = boardSfen();
        const auto turn = board()->board()->currentPlayer();
        const auto hands = board()->board()->position().handsSfen();
        const auto bod = copy("actionCopyBOD");
        QVERIFY(bod.contains(QStringLiteral("手数＝%1").arg(ply)));
        qInfo() << "BOD" << bod;
        armDialog("discard");
        click("actionNewGame");
        dialogMessages.clear();
        paste(bod);
        QVERIFY2(dialogMessages.isEmpty(), qPrintable(dialogMessages.join("\n")));
        QCOMPARE(boardSfen(), last);
        QCOMPARE(board()->board()->currentPlayer(), turn);
        QCOMPARE(board()->board()->position().handsSfen(), hands);
    }
    void editedPositionCopy()
    {
        startPositionEdit(); click("actionSetTsumePosition");
        const auto sfen = copy("actionCopySFEN");
        qInfo() << "edited board" << boardSfen() << "copied" << sfen;
        QVERIFY(sfen.contains(boardSfen()));
        click("actionSetHiratePosition");
        QCOMPARE(copy("actionCopySFEN"), initial + " b - 1");
        click("actionChangeTurn");
        QCOMPARE(copy("actionCopySFEN"), initial + " w - 1");
    }
    void dockVisibilityAndLock()
    {
        const auto docks = window->findChildren<QDockWidget*>();
        QVERIFY(docks.size() >= 10);
        for (auto* dock : docks) {
            auto* a = dock->toggleViewAction();
            const bool checked = a->isChecked();
            clickAction(a); QCOMPARE(a->isChecked(), !checked);
            clickAction(a); QCOMPARE(a->isChecked(), checked);
        }
        if (!action("actionLockDocks")->isChecked()) click("actionLockDocks");
        for (auto* dock : docks) qInfo() << "locked dock" << dock->windowTitle() << dock->features();
        for (auto* dock : docks) QVERIFY2(!dock->features().testFlag(QDockWidget::DockWidgetMovable), qPrintable(dock->windowTitle()));
        click("actionLockDocks");
        for (auto* dock : docks) QVERIFY(dock->features().testFlag(QDockWidget::DockWidgetMovable));
        armDialog("yes"); click("actionResetDockLayout");
        snapshot("docks");
    }
    void localizedNotation_data()
    {
        QTest::addColumn<QString>("language");
        QTest::addColumn<QString>("notation");
        for (const auto* language : {"ja_JP", "en", "zh_CN", "zh_TW"})
            for (const auto* notation : {"auto", "japanese", "western"})
                QTest::newRow(qPrintable(QStringLiteral("%1-%2").arg(language, notation)))
                    << QString::fromLatin1(language) << QString::fromLatin1(notation);
    }
    void localizedNotation()
    {
        QFETCH(QString, language);
        QFETCH(QString, notation);
        window.reset();
        QTranslator translator;
        QVERIFY(translator.load(QStringLiteral(APP_BUILD "/ShogiBoardQ_") + language + ".qm"));
        qApp->installTranslator(&translator);
        NotationStyle::configure(language, notation, false);
        ApplicationFonts::initialize({}, language);
        const bool western = KifuPresentation::options().notation == KifuPresentation::Notation::Western;
        // 中国語の画面の「言語に合わせる」は、駒名を中国語の字形（歩は簡体字・繁体字とも「步」）にして UI の書体で書く
        const bool chinese = KifuPresentation::options().notation == KifuPresentation::Notation::SimplifiedChinese
            || KifuPresentation::options().notation == KifuPresentation::Notation::TraditionalChinese;
        window = std::make_unique<MainWindow>();
        window->resize(1400, 1000);
        window->show();
        QFile fixture(QStringLiteral(REPO "/tests/fixtures/test_branch.kif"));
        QVERIFY(fixture.open(QIODevice::ReadOnly));
        paste(QString::fromUtf8(fixture.readAll()));
        auto* model = record()->kifuView()->model();
        QTRY_VERIFY(model->rowCount() > 3);
        const QString firstMove = western ? QStringLiteral("P-7f") : chinese ? QStringLiteral("７六步") : QStringLiteral("７六歩");
        QVERIFY2(model->index(1, 0).data().toString().contains(firstMove), qPrintable(model->index(1, 0).data().toString()));
        const QFont cellFont = western || chinese ? record()->kifuView()->font()
            : ApplicationFonts::japaneseFont(record()->kifuView()->font());
        QVERIFY(record()->kifuView()->rowHeight(1) >= QFontMetrics(cellFont).height() + 4);
        const QString saved = copy("actionCopyKIF");
        QVERIFY(saved.contains(QStringLiteral("７六歩")));
        QVERIFY(!saved.contains(QStringLiteral("P-7f")));
        QTest::mouseClick(record()->stepButtons()->firstButton(), Qt::LeftButton);
        for (auto* view : window->findChildren<QTableView*>()) {
            auto* thinking = qobject_cast<ShogiEngineThinkingModel*>(view->model());
            if (!thinking) continue;
            ThinkingInfoRow row;
            row.timeMs = 123000;
            row.depth = 8;
            row.nodes = 10000;
            row.score = UsiScore::cp(35);
            row.pv = PvText::play(initial + QStringLiteral(" b - 1"), QStringLiteral("7g7f 3c3d 8h2b+"));
            thinking->enqueuePrependRow(row, 10);
            thinking->flushPending();
        }
        QTest::qWait(100);
        snapshot(QStringLiteral("i18n-%1-%2").arg(language, notation));
        if (language == QStringLiteral("en") && notation == QStringLiteral("auto")) {
            auto* menu = window->findChild<QMenu*>(QStringLiteral("menuLanguage"));
            QVERIFY(menu);
            menu->popup(window->mapToGlobal(QPoint(40, 40)));
            QTest::qWait(50);
            QVERIFY(menu->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/i18n-language-menu.png")));
            menu->hide();
        }
        for (const auto* name : {"GameInfoDock", "BranchTreeDock"}) {
            auto* dock = window->findChild<QDockWidget*>(QString::fromLatin1(name));
            QVERIFY(dock);
            dock->show();
            dock->raise();
            QTest::qWait(80);
            snapshot(QStringLiteral("i18n-%1-%2-%3").arg(language, notation, QString::fromLatin1(name)));
        }
        const QString position = boardSfen();
        click("actionFlipBoard");
        QCOMPARE(boardSfen(), position);
        if (language == QStringLiteral("en") && notation == QStringLiteral("auto"))
            snapshot(QStringLiteral("i18n-en-flipped"));
        window.reset();
        qApp->removeTranslator(&translator);
        NotationStyle::configure("ja_JP", "auto", false);
        ApplicationFonts::initialize();
    }
    void languageSettings()
    {
        armDialog(); click("actionLanguageEnglish"); QCOMPARE(AppSettings::language(), QString("en"));
        QVERIFY(action("actionLanguageEnglish")->isChecked());
        armDialog(); click("actionLanguageJapanese"); QCOMPARE(AppSettings::language(), QString("ja_JP"));
        armDialog(); click("actionLanguageSystem"); QCOMPARE(AppSettings::language(), QString("system"));
        QTranslator translator;
        QVERIFY(translator.load(QStringLiteral(APP_BUILD "/ShogiBoardQ_en.qm")));
        window.reset(); qApp->installTranslator(&translator);
        window = std::make_unique<MainWindow>(); window->show();
        QCOMPARE(action("actionOpenKifuFile")->text(), QStringLiteral("Open…"));
        snapshot("english");
        window.reset(); qApp->removeTranslator(&translator);
    }
    void sfenCollection()
    {
        selectedCollection.clear();
        armDialog("collection"); click("actionSfenCollectionViewer");
        // ダイアログの操作は30msごとの監視タイマーで行うので、クリックの直後ではなく処理されるまで待つ
        QTRY_VERIFY_WITH_TIMEOUT(!selectedCollection.isEmpty(), 2000); QCOMPARE(boardSfen(), selectedCollection);
    }
    void josekiVisibleDuringDestruction()
    {
        auto* jw = window->findChild<JosekiWindow*>();
        QVERIFY(jw);
        // 定跡ウィンドウはドックに直接配置されている
        auto* dock = window->findChild<QDockWidget*>("JosekiWindowDock");
        QVERIFY(dock);
        dock->show();
        dock->raise();
        QTRY_VERIFY(jw->isVisible());
        QPointer<JosekiWindow> guard(jw);
        window.reset();
        QVERIFY(guard.isNull());
    }
    void josekiLoadAndPlay()
    {
        armDialog("game"); click("actionStartGame");
        auto* jw = window->findChild<JosekiWindow*>(); QVERIFY(jw);
        auto* dock = window->findChild<QDockWidget*>("JosekiWindowDock"); QVERIFY(dock);
        if (!dock->toggleViewAction()->isChecked()) clickAction(dock->toggleViewAction());
        dock->raise();
        QFile f(QStringLiteral(AUDIT_DIR "/audit.db")); QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(("#YANEURAOU-DB2016 1.00\nsfen " + initial + " b - 1\n7g7f 3c3d 30 10 1\n").toUtf8()); f.close();
        QPushButton* open = nullptr;
        for (auto* b : jw->findChildren<QPushButton*>()) if (b->text() == QStringLiteral("開く")) open = b;
        QVERIFY(open); armDialog("file", f.fileName()); QTest::mouseClick(open, Qt::LeftButton);
        auto* table = jw->findChild<QTableView*>(QStringLiteral("josekiTable")); QVERIFY(table);
        QTRY_COMPARE_WITH_TIMEOUT(table->model()->rowCount(), 1, 2000);
        QPushButton* add = nullptr;
        QPushButton* save = nullptr;
        for (auto* button : jw->findChildren<QPushButton*>()) {
            if (button->text() == QStringLiteral("＋追加")) add = button;
            if (button->text() == QStringLiteral("保存")) save = button;
        }
        QVERIFY(add && save);
        armDialog("joseki-add");
        QTest::mouseClick(add, Qt::LeftButton);
        QCOMPARE(table->model()->rowCount(), 2);
        QCoreApplication::processEvents();
        // 「編集」はボタンとして描いた列（列 4）
        armDialog("joseki-edit");
        QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier,
                          table->visualRect(table->model()->index(0, 4)).center());
        QVERIFY(dialogHandled);
        QCOMPARE(table->model()->index(0, 3).data().toString(), QStringLiteral("△８四歩(83)"));
        QVERIFY(save->isEnabled());
        QTest::mouseClick(save, Qt::LeftButton);
        QTRY_VERIFY(table->isEnabled());
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray contents = f.readAll();
        QVERIFY(contents.contains("7g7f 8c8d"));
        QVERIFY(contents.contains("2g2f 8c8d"));
        f.close();
        dock->setFloating(true);
        dock->resize(1120, 620);
        QTest::qWait(30);
        QVERIFY(jw->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/joseki-window.png")));
        auto index = table->model()->index(0, 1);
        armDialog("auto");
        QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier, table->visualRect(index).center());
        QTest::mouseDClick(table->viewport(), Qt::LeftButton, Qt::NoModifier, table->visualRect(index).center());
        QTRY_VERIFY_WITH_TIMEOUT(boardSfen() != initial, 1500);
        QCOMPARE(record()->kifuView()->model()->rowCount(), 2);
    }
    void engineMemoryLifecycle()
    {
        QMap<QString, int> baseline;
        for (int cycle = 0; cycle < 12; ++cycle) {
            armDialog("discard");
            click("actionNewGame");
            engineHumanGame();
            QVERIFY(!QTest::currentTestFailed());
            armDialog("discard"); // 未保存確認だけを閉じ、次の貼り付け画面は操作対象として残す。
            engineAnalysis();
            QVERIFY(!QTest::currentTestFailed());
            armDialog("discard");
            engineMateNoMate();
            QVERIFY(!QTest::currentTestFailed());
            dialogTimer.stop();

            auto* manager = window->findChild<ConsiderationPanel*>();
            QVERIFY(manager);
            auto* toggle = window->findChild<QToolButton*>("btnConsiderationStart");
            if (!toggle) {
                for (auto* button : window->findChildren<QToolButton*>())
                    if (button->text() == QStringLiteral("検討開始")) toggle = button;
            }
            QVERIFY(toggle);
            toggle->click();
            QTRY_COMPARE(toggle->text(), QStringLiteral("検討中止"));
            QTRY_VERIFY(manager->considerationModel()->rowCount() > 0);
            toggle->click();
            QTRY_COMPARE(toggle->text(), QStringLiteral("検討開始"));

            // 同じメイン画面から生成画面を開き直す。開始直後と先行生成中の両方で停止する。
            {
                TsumeshogiGeneratorDialog dialog(window.get());
                dialog.show();
                auto* generator = dialog.findChild<TsumeshogiGenerator*>();
                QSignalSpy started(generator, &TsumeshogiGenerator::searchPhaseStarted);
                for (int run = 0; run < 2; ++run) {
                    started.clear();
                    auto* start = dialog.findChild<QPushButton*>("generatorStart");
                    QVERIFY(start);
                    start->click();
                    QVERIFY(generator->isRunning());
                    if (run == 1) QTRY_VERIFY(!started.isEmpty());
                    dialog.findChild<QPushButton*>("generatorStop")->click();
                    QVERIFY(!generator->isRunning());
                }
                dialog.close();
            }
            QTRY_COMPARE_WITH_TIMEOUT(QThreadPool::globalInstance()->activeThreadCount(), 0, 5000);
            QTRY_VERIFY_WITH_TIMEOUT(qApp->findChildren<QProcess*>().isEmpty(), 7000);
            QTest::qWait(550); // 遅延した列幅設定と deleteLater も完了させる。
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            for (auto* engine : window->findChildren<Usi*>()) QVERIFY(!engine->isRunning());
            QMap<QString, int> counts;
            for (auto* object : window->findChildren<QObject*>())
                ++counts[QString::fromLatin1(object->metaObject()->className())];
            if (cycle == 1) baseline = counts;
            if (cycle > 1) {
                for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
                    QVERIFY2(it.value() <= baseline.value(it.key()),
                             qPrintable(QStringLiteral("cycle %1: %2 grew from %3 to %4")
                                            .arg(cycle).arg(it.key()).arg(baseline.value(it.key())).arg(it.value())));
                }
            }
            QFile status(QStringLiteral("/proc/self/status"));
            if (status.open(QIODevice::ReadOnly)) {
                for (const auto& line : status.readAll().split('\n'))
                    if (line.startsWith("VmRSS:")) qInfo().noquote() << "cycle" << cycle << line;
            }
        }
    }

    void engineHumanGame()
    {
        armDialog("gameEngineWhite"); click("actionStartGame"); QVERIFY(record()->isNavigationDisabled());
        QVERIFY(action("actionUndoMove")->isEnabled());
        QVERIFY(action("actionResign")->isEnabled());
        QVERIFY(board()->chrome()->card(Turn::White)->nameLabel()->fullText().contains("Audit USI"));
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(7, 7));
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(7, 6));
        QTRY_COMPARE_WITH_TIMEOUT(record()->kifuView()->model()->rowCount(), 3, 5000);
        armDialog("auto"); click("actionBreakOffGame");
        QTRY_VERIFY(!record()->isNavigationDisabled());
        QVERIFY(copy("actionCopyUSIAll").contains("7g7f 3c3d"));
    }
    void engineVersusEngine_data()
    {
        QTest::addColumn<bool>("interrupt");
        QTest::newRow("engine-resigns") << false;
        QTest::newRow("user-interrupts") << true;
    }
    void engineVersusEngine()
    {
        QFETCH(bool, interrupt);
        armDialog("gameEngines"); click("actionStartGame");
        QVERIFY(record()->isNavigationDisabled());
        QVERIFY(!action("actionUndoMove")->isEnabled());
        QVERIFY(!action("actionResign")->isEnabled());
        QVERIFY(action("actionBreakOffGame")->isEnabled());
        armDialog("auto");
        if (interrupt) {
            QTRY_VERIFY_WITH_TIMEOUT(record()->kifuView()->model()->rowCount() >= 2, 5000);
            click("actionBreakOffGame");
            QTRY_VERIFY(!record()->isNavigationDisabled());
            const QString kifu = copy("actionCopyKIF");
            QVERIFY(kifu.contains(QStringLiteral("中断")));
            QVERIFY(!kifu.contains(QStringLiteral("投了")));
            snapshot("engine-game-interrupted");
            return;
        }
        QTRY_VERIFY_WITH_TIMEOUT(record()->kifuView()->model()->rowCount() >= 6, 7000);
        QTRY_VERIFY_WITH_TIMEOUT(!record()->isNavigationDisabled(), 3000);
        QVERIFY(copy("actionCopyKIF").contains(QStringLiteral("投了")));
        snapshot("engine-game");
    }
    void engineHumanResignNavigation_data()
    {
        QTest::addColumn<bool>("humanIsBlack");
        QTest::addColumn<bool>("realAnalysis");
        QTest::newRow("human-black") << true << false;
        QTest::newRow("human-white") << false << false;
        QTest::newRow("human-black-real-analysis") << true << true;
    }
    void engineHumanResignNavigation()
    {
        QFETCH(bool, humanIsBlack);
        QFETCH(bool, realAnalysis);
        const QString realEngine = QStringLiteral(APP_BUILD "/Shidare/shidare");
        if (realAnalysis && !QFileInfo::exists(realEngine)) QSKIP("Shidare is not built");
        armDialog(humanIsBlack ? "gameEngineWhite" : "gameEngineBlack");
        click("actionStartGame");
        QVERIFY(dialogHandled);
        QVERIFY(record()->isNavigationDisabled());

        auto* view = record()->kifuView();
        auto* model = qobject_cast<KifuRecordListModel*>(view->model());
        QVERIFY(model);
        if (!humanIsBlack) {
            QTRY_COMPARE_WITH_TIMEOUT(model->rowCount(), 2, 5000);
        }
        const int file = humanIsBlack ? 7 : 3;
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier,
                          squarePoint(file, humanIsBlack ? 7 : 3));
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier,
                          squarePoint(file, humanIsBlack ? 6 : 4));
        const int lastMoveRow = humanIsBlack ? 2 : 3;
        QTRY_COMPARE_WITH_TIMEOUT(model->rowCount(), lastMoveRow + 1, 5000);

        armDialog("auto");
        click("actionResign");
        QTRY_VERIFY_WITH_TIMEOUT(!record()->isNavigationDisabled(), 1500);
        const int terminalRow = lastMoveRow + 1;
        QCOMPARE(model->rowCount(), terminalRow + 1);
        QVERIFY(model->index(terminalRow, 0).data().toString().contains(QStringLiteral("投了")));

        // 投了直後も、カードと手番バッジの強調を保つ。
        auto* activeCard = board()->findChild<QFrame*>(
            humanIsBlack ? QStringLiteral("blackPlayerCard") : QStringLiteral("whitePlayerCard"));
        auto* inactiveCard = board()->findChild<QFrame*>(
            humanIsBlack ? QStringLiteral("whitePlayerCard") : QStringLiteral("blackPlayerCard"));
        const auto* turnLabel = board()->findChild<QLabel*>(
            humanIsBlack ? QStringLiteral("turnLabelBlack") : QStringLiteral("turnLabelWhite"));
        QVERIFY(turnLabel && turnLabel->isVisible());
        QVERIFY(activeCard && inactiveCard);
        QCOMPARE(activeCard->palette().color(QPalette::Window), BoardColors{}.cardBackground);
        QCOMPARE(inactiveCard->palette().color(QPalette::Window), BoardColors{}.cardBackground);
        for (auto* card : {activeCard, inactiveCard}) {
            const QImage image = card->grab().toImage();
            const QColor borderColor = card == activeCard ? BoardColors{}.activeCardBorder : BoardColors{}.cardBorder;
            for (const QPoint& edge : {QPoint(0, image.height() / 2),
                                       QPoint(image.width() - 1, image.height() / 2),
                                       QPoint(image.width() / 2, 0),
                                       QPoint(image.width() / 2, image.height() - 1)}) {
                QCOMPARE(image.pixelColor(edge), borderColor);
            }
        }
        QCOMPARE(turnLabel->palette().color(QPalette::Window), BoardColors{}.turnBackground);
        snapshot(QStringLiteral("resign-highlight-") + QString::fromLatin1(QTest::currentDataTag()));

        QStringList moves = {QStringLiteral("7g7f"), QStringLiteral("3c3d")};
        if (!humanIsBlack) moves.append(QStringLiteral("2g2f"));
        const QStringList sfens = TestReplay::buildSfenRecord(
            initial + QStringLiteral(" b - 1"), moves, /*hasTerminal=*/true);
        QCOMPARE(sfens.size(), model->rowCount());

        // 指し手列・消費時間列の両方から、終局行を含む任意の行を繰り返し選ぶ。
        view->setColumnHidden(1, false);
        const QList<int> rows = {1, 0, terminalRow, lastMoveRow, 1, terminalRow, 0};
        for (int column = 0; column < 2; ++column) {
            for (int row : rows) {
                const QModelIndex index = model->index(row, column);
                view->scrollTo(index);
                QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier,
                                  view->visualRect(index).center());
                QTRY_COMPARE(view->currentIndex().row(), row);
                QTRY_COMPARE(boardSfen(), sfens.at(row).section(QLatin1Char(' '), 0, 0));
                QCOMPARE(board()->board()->currentPlayer(), SfenUtils::sideToMove(sfens.at(row)));
                QCOMPARE(model->currentHighlightRow(), row);
                const QModelIndexList selected = view->selectionModel()->selectedRows();
                QCOMPARE(selected.size(), 1);
                QCOMPARE(selected.first().row(), row);
                for (int other = 0; other < model->rowCount(); ++other) {
                    const QColor background = model->index(other, column)
                        .data(Qt::BackgroundRole).value<QBrush>().color();
                    QCOMPARE(background == TableStyles::selectionBackground(), other == row);
                }
            }
        }
        snapshot(QStringLiteral("resign-navigation-")
                 + QString::fromLatin1(QTest::currentDataTag()));
    }
    void consideration()
    {
        const auto goCount = []() {
            QFile file(qEnvironmentVariable("AUDIT_USI_LOG"));
            return file.open(QIODevice::ReadOnly) ? file.readAll().count(" go infinite\n") : 0;
        };
        sampleGame();
        QDockWidget* dock = nullptr;
        for (auto* d : window->findChildren<QDockWidget*>()) if (d->windowTitle() == QStringLiteral("検討")) dock = d;
        QVERIFY(dock); dock->show(); dock->raise();
        QToolButton* start = nullptr;
        for (auto* b : dock->findChildren<QToolButton*>()) if (b->text() == QStringLiteral("検討開始")) start = b;
        QVERIFY(start); QVERIFY(start->isEnabled());
        auto* manager = window->findChild<ConsiderationPanel*>(); QVERIFY(manager);
        QSignalSpy starts(manager, &ConsiderationPanel::startConsiderationRequested);
        QSignalSpy stops(manager, &ConsiderationPanel::stopConsiderationRequested);
        QTest::mouseClick(start, Qt::LeftButton);
        QTRY_COMPARE_WITH_TIMEOUT(start->text(), QStringLiteral("検討中止"), 3000);
        bool infoFound = false;
        QElapsedTimer timer; timer.start();
        while (timer.elapsed() < 3000 && !infoFound) {
            for (auto* table : dock->findChildren<QTableView*>())
                if (table->model() && table->model()->rowCount() > 0 && table->model()->columnCount() >= 5) infoFound = true;
            QTest::qWait(30);
        }
        QVERIFY(infoFound);
        QTRY_COMPARE(goCount(), 1);
        snapshot("consideration");
        QTest::mouseClick(start, Qt::LeftButton);
        QTRY_COMPARE_WITH_TIMEOUT(start->text(), QStringLiteral("検討開始"), 3000);
        QCOMPARE(starts.size(), 1); QCOMPARE(stops.size(), 1);
        for (int cycle = 2; cycle <= 3; ++cycle) {
            QTest::mouseClick(start, Qt::LeftButton);
            QTRY_COMPARE_WITH_TIMEOUT(start->text(), QStringLiteral("検討中止"), 3000);
            QTRY_COMPARE(goCount(), cycle);
            QTest::mouseClick(start, Qt::LeftButton);
            QTRY_COMPARE_WITH_TIMEOUT(start->text(), QStringLiteral("検討開始"), 3000);
            QCOMPARE(starts.size(), cycle); QCOMPARE(stops.size(), cycle);
        }
        QFile commands(qEnvironmentVariable("AUDIT_USI_LOG"));
        QVERIFY(commands.open(QIODevice::ReadOnly));
        const auto log = commands.readAll();
        QVERIFY2(!log.contains("position sfen startpos"), log.constData());
        // 初期局面はstartposと同じ内容のSFENのどちらでも送信できる。
        const QByteArray initialSfen = " position sfen " + initial.toUtf8() + " b - 1\n";
        QCOMPARE(log.count(" position startpos\n") + log.count(initialSfen), 3);
        QCOMPARE(log.count(" go infinite\n"), 3);
    }
    void evaluationGraphAppearance()
    {
        sampleGame();
        auto* graph = window->composer().analysis().evalChart();
        QVERIFY(graph);
        graph->setChartSettings(EvaluationChartSettings{});   // 自動の範囲・10pt
        window->composer().analysis().evalGraph()->setEngine1Name(QStringLiteral("Hayanagi 1.5.0"));
        window->composer().analysis().evalGraph()->setEngine2Name(QStringLiteral("YaneuraOu"));
        for (int ply = 1; ply <= 40; ++ply) {
            const int score = (ply < 20 ? ply * 45 : (40 - ply) * 75 - 850);
            if (ply % 2 == 1) window->composer().analysis().evalGraph()->plotEngineScore(Turn::Black, ply, UsiScore::cp(score));
            else window->composer().analysis().evalGraph()->plotEngineScore(Turn::White, ply, UsiScore::cp(score - 70).negated());
        }
        window->composer().analysis().evalGraph()->plotEngineScore(Turn::White, 42, UsiScore::mate(-7).negated());
        graph->setCurrentPly(42);
        for (auto* dock : window->findChildren<QDockWidget*>()) {
            if (dock->widget() == graph) { dock->show(); dock->raise(); }
        }
        QTest::qWait(100);
        QVERIFY(graph->isVisible());
        QVERIFY(graph->axes().yLimit <= 2000);
        QVERIFY(graph->chartViewWidget()->accessibleName().contains(QStringLiteral("後手勝ち・7手詰")));
        snapshot("evaluation-graph-main");
        QVERIFY(graph->chartViewWidget()->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/evaluation-graph-export.png")));
    }

    void enginePostGameAnalysis_data()
    {
        QTest::addColumn<bool>("humanIsBlack");
        QTest::addColumn<bool>("realAnalysis");
        QTest::newRow("human-black") << true << false;
        QTest::newRow("human-white") << false << false;
        QTest::newRow("human-black-real-analysis") << true << true;
    }
    void enginePostGameAnalysis()
    {
        QFETCH(bool, humanIsBlack);
        QFETCH(bool, realAnalysis);
        const QString realEngine = QStringLiteral(APP_BUILD "/Shidare/shidare");
        if (realAnalysis && !QFileInfo::exists(realEngine)) QSKIP("Shidare is not built");
        armDialog(humanIsBlack ? "gameEngineWhite" : "gameEngineBlack");
        click("actionStartGame");
        auto* recordView = record()->kifuView();
        auto* recordModel = qobject_cast<KifuRecordListModel*>(recordView->model());
        QVERIFY(recordModel);
        if (!humanIsBlack) QTRY_COMPARE_WITH_TIMEOUT(recordModel->rowCount(), 2, 5000);
        const int file = humanIsBlack ? 7 : 3;
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(file, humanIsBlack ? 7 : 3));
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(file, humanIsBlack ? 6 : 4));
        const int lastPly = humanIsBlack ? 2 : 3;
        QTRY_COMPARE_WITH_TIMEOUT(recordModel->rowCount(), lastPly + 1, 5000);
        armDialog("auto");
        click("actionResign");
        QTRY_VERIFY(!record()->isNavigationDisabled());
        QCOMPARE(recordModel->rowCount(), lastPly + 2);
        QVERIFY(recordModel->index(lastPly + 1, 0).data().toString().contains(QStringLiteral("投了")));
        QStringList moves = {QStringLiteral("7g7f"), QStringLiteral("3c3d")};
        if (!humanIsBlack) moves.append(QStringLiteral("2g2f"));
        const auto sfens = TestReplay::buildSfenRecord(initial + QStringLiteral(" b - 1"), moves, false);
        auto* graph = window->composer().analysis().evalChart();
        QVERIFY(graph && branchTreeView());
        if (realAnalysis) {
            auto& settings = SettingsCommon::openSettings();
            settings.beginWriteArray("Engines");
            settings.setArrayIndex(0);
            settings.setValue("name", "Hayanagi");
            settings.setValue("path", realEngine);
            settings.endArray();
        }
        armDialog("startAnalysis");
        click("actionAnalyzeKifu");
        auto* progress = window->findChild<QProgressBar*>("analysisProgressBar");
        auto* results = window->findChild<QTableView*>("analysisResultsTable");
        QVERIFY(progress && results);
        QCOMPARE(progress->maximum(), lastPly + 1); // 投了は着手後の局面ではない。
        QTRY_VERIFY_WITH_TIMEOUT(!action("actionCancelAnalyzeKifu")->isEnabled(), 8000);
        QCOMPARE(results->model()->rowCount(), lastPly + 1);
        QTRY_COMPARE(graph->series()->count(0), lastPly + 1);
        QCOMPARE(graph->series()->count(1), 0);
        auto* chartView = static_cast<EvaluationChartView*>(graph->chartViewWidget());
        // グラフは届いた点をまとめて描く（モデルより少し遅れる）
        QTRY_COMPARE(chartView->seriesPoints(0).size(), lastPly + 1);
        const QList<QPointF>& scores = chartView->seriesPoints(0);
        for (int ply = 0; ply <= lastPly; ++ply) {
            QCOMPARE(scores.at(ply).x(), double(ply));
            // グラフの縦軸は、はじめは先手の勝率（%）
            const int score = results->model()->index(ply, 3).data().toInt();
            QCOMPARE(scores.at(ply).y(), UsiScore::cp(score).winRatePercent());
        }
        for (const int ply : {0, lastPly, 1, 0}) {
            results->setCurrentIndex(results->model()->index(ply, 0));
            QTest::qWait(150); // グラフの遅延更新後にも選択が戻らないこと。
            QCOMPARE(recordView->currentIndex().row(), ply);
            QCOMPARE(boardSfen(), sfens.at(ply).section(QLatin1Char(' '), 0, 0));
            QCOMPARE(board()->board()->currentPlayer(), SfenUtils::sideToMove(sfens.at(ply)));
            QCOMPARE(graph->currentPly(), ply);
            QCOMPARE(treePly(), ply);
            QCOMPARE(treeLane(), 0);
        }
        // グラフから移動しても棋譜・盤面・ツリーが同期する。
        for (auto* dock : window->findChildren<QDockWidget*>()) {
            if (dock->isAncestorOf(graph)) { dock->show(); dock->raise(); }
        }
        QTest::qWait(50);
        const QPoint graphPoint = chartView->mapToPosition(QPointF(lastPly, 0)).toPoint();
        QTest::mouseClick(chartView, Qt::LeftButton, Qt::NoModifier, graphPoint);
        QTRY_COMPARE(recordView->currentIndex().row(), lastPly);
        QCOMPARE(graph->currentPly(), lastPly);
        QCOMPARE(treePly(), lastPly);
        // 分岐ツリーから開始局面へ戻る。
        auto* treeView = window->findChild<QGraphicsView*>("branchTreeView");
        QVERIFY(treeView);
        for (auto* dock : window->findChildren<QDockWidget*>()) {
            if (dock->isAncestorOf(treeView)) { dock->show(); dock->raise(); }
        }
        QGraphicsItem* startNode = nullptr;
        for (auto* item : treeView->scene()->items()) {
            if (item->data(BranchTreeItemRoles::NodeId).toInt() == window->composer().record().branchTree()->root()->nodeId())
                startNode = item;
        }
        QVERIFY(startNode);
        treeView->ensureVisible(startNode);
        QTest::qWait(50);
        QTest::mouseClick(treeView->viewport(), Qt::LeftButton, Qt::NoModifier,
                         treeView->mapFromScene(startNode->sceneBoundingRect().center()));
        QTRY_COMPARE(recordView->currentIndex().row(), 0);
        QCOMPARE(graph->currentPly(), 0);
        QCOMPARE(boardSfen(), initial);
        QTest::mouseClick(record()->stepButtons()->nextButton(), Qt::LeftButton);
        QCOMPARE(recordView->currentIndex().row(), 1);
        QCOMPARE(graph->currentPly(), 1);
        QCOMPARE(treePly(), 1);
        snapshot(QStringLiteral("post-game-analysis-") + QString::fromLatin1(QTest::currentDataTag()));
        // 同じ対局を最終局面だけ再解析する。古い点と終局行は残さない。
        AnalysisSettings::kifuAnalysisFullRange.set(false);
        AnalysisSettings::kifuAnalysisStartPly.set(lastPly);
        AnalysisSettings::kifuAnalysisEndPly.set(lastPly);
        armDialog("startAnalysis");
        click("actionAnalyzeKifu");
        QTRY_VERIFY_WITH_TIMEOUT(!action("actionCancelAnalyzeKifu")->isEnabled(), 5000);
        QCOMPARE(results->model()->rowCount(), 1);
        QTRY_COMPARE(graph->series()->count(0), 1);
        QCOMPARE(graph->series()->count(1), 0);
        QTRY_COMPARE(chartView->seriesPoints(0).count(), 1);
        QCOMPARE(chartView->seriesPoints(0).at(0).x(), double(lastPly));
        QCOMPARE(recordView->currentIndex().row(), lastPly);
        QCOMPARE(graph->currentPly(), lastPly);
        QCOMPARE(treePly(), lastPly);
    }

    void engineAnalysisBranch()
    {
        QFile f(QStringLiteral(REPO "/tests/fixtures/test_branch.kif"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        paste(QString::fromUtf8(f.readAll()));
        auto* tree = branchTreeView();
        QVERIFY(tree);
        emit tree->nodeActivated(lineNodeId(1, 3));
        QTest::qWait(50);
        QCOMPARE(tree->currentNodeId(), lineNodeId(1, 3));
        const QString branchBoard = boardSfen();
        const QString branchMove = record()->kifuView()->model()->index(3, 0).data().toString();
        AnalysisSettings::kifuAnalysisFullRange.set(false);
        AnalysisSettings::kifuAnalysisStartPly.set(3);
        AnalysisSettings::kifuAnalysisEndPly.set(4);
        armDialog("startAnalysis");
        click("actionAnalyzeKifu");
        QTRY_VERIFY_WITH_TIMEOUT(!action("actionCancelAnalyzeKifu")->isEnabled(), 7000);
        auto* results = window->findChild<QTableView*>("analysisResultsTable");
        QVERIFY(results);
        // 結果の表は絞り込みのプロキシ（KifuAnalysisFilterProxyModel）を通して元のモデルを出す
        auto* proxy = qobject_cast<KifuAnalysisFilterProxyModel*>(results->model());
        QVERIFY(proxy);
        auto* model = proxy->sourceAnalysisModel();
        QVERIFY(model);
        QCOMPARE(model->rowCount(), 2);
        QCOMPARE(model->row(0)->sfen.section(QLatin1Char(' '), 0, 0), branchBoard);
        QCOMPARE(model->index(0, 0).data().toString(), branchMove);
        QCOMPARE(model->row(0)->lastUsiMove, QStringLiteral("6g6f"));
        emit tree->nodeActivated(lineNodeId(0, 4));
        QTest::qWait(50);
        results->setCurrentIndex(proxy->mapFromSource(model->index(0, 0)));
        QTest::qWait(150);
        QCOMPARE(record()->kifuView()->currentIndex().row(), 3);
        QCOMPARE(tree->currentNodeId(), lineNodeId(1, 3));
        QCOMPARE(window->composer().analysis().evalChart()->currentPly(), 3);
        QCOMPARE(boardSfen(), branchBoard);
        // 本譜を表示して条件ダイアログをキャンセルしても、結果の分岐を保持する。
        emit tree->nodeActivated(lineNodeId(0, 4));
        armDialog("auto");
        click("actionAnalyzeKifu");
        auto* graph = window->composer().analysis().evalChart();
        QTRY_COMPARE(graph->series()->count(0), 2);
        auto* chartView = static_cast<EvaluationChartView*>(graph->chartViewWidget());
        for (auto* dock : window->findChildren<QDockWidget*>()) {
            if (dock->isAncestorOf(graph)) { dock->show(); dock->raise(); }
        }
        QTest::qWait(50);
        const QPoint point = chartView->mapToPosition(QPointF(3, 0)).toPoint();
        QTest::mouseClick(chartView, Qt::LeftButton, Qt::NoModifier, point);
        QTRY_COMPARE(record()->kifuView()->currentIndex().row(), 3);
        QCOMPARE(tree->currentNodeId(), lineNodeId(1, 3));
        QCOMPARE(graph->currentPly(), 3);
        QCOMPARE(boardSfen(), branchBoard);
        snapshot("analysis-branch-synchronized");
    }

    void engineAnalysisCancelPreservesGraph()
    {
        sampleGame();
        auto* graph = window->composer().analysis().evalChart();
        window->composer().analysis().evalGraph()->plotEngineScore(Turn::Black, 1, UsiScore::cp(75));
        window->composer().analysis().evalGraph()->plotEngineScore(Turn::White, 2, UsiScore::cp(-120).negated());
        graph->setCurrentPly(2);
        armDialog("auto");
        click("actionAnalyzeKifu");
        QCOMPARE(dialogClass, QStringLiteral("KifuAnalysisDialog"));
        QCOMPARE(graph->series()->count(0), 1);
        QCOMPARE(graph->series()->count(1), 1);
        QCOMPARE(graph->currentPly(), 2);
    }

    void engineAnalysisSettings()
    {
        AnalysisSettings::kifuAnalysisByoyomiSec.set(3);
        {
            KifuAnalysisDialog dialog;
            dialog.setMaxPly(14);
            dialog.show();
            auto* summary = dialog.findChild<QLabel*>("analysisSummary");
            auto* range = dialog.findChild<QRadioButton*>("radioButtonRangePosition");
            auto* start = dialog.findChild<QSpinBox*>("spinBoxStartPly");
            auto* end = dialog.findChild<QSpinBox*>("spinBoxEndPly");
            auto* time = dialog.findChild<QSpinBox*>("byoyomiSec");
            auto* buttons = dialog.findChild<QDialogButtonBox*>();
            QVERIFY(summary && range && start && end && time && buttons);
            QVERIFY(summary->text().contains(QStringLiteral("15局面")));
            QVERIFY(summary->text().contains(QStringLiteral("45秒")));
            QTest::qWait(50);
            QVERIFY(dialog.grab().save(QStringLiteral(AUDIT_DIR "/screenshots/analysis-settings.png")));
            range->click();
            start->setValue(5);
            end->setValue(8);
            time->setValue(10);
            QVERIFY(summary->text().contains(QStringLiteral("4局面")));
            QVERIFY(summary->text().contains(QStringLiteral("40秒")));
            start->setValue(10);
            QCOMPARE(end->value(), 10);
            QVERIFY(summary->text().contains(QStringLiteral("1局面")));
            start->setValue(0);
            end->setValue(0);
            dialog.resize(650, 440);
            QTest::mouseClick(buttons->button(QDialogButtonBox::Ok), Qt::LeftButton);
            QCOMPARE(dialog.result(), int(QDialog::Accepted));
            QCOMPARE(dialog.options().startPly, 0);
            QCOMPARE(dialog.options().endPly, 0);
            QCOMPARE(dialog.options().movetimeMs, 10000);
        }
        {
            KifuAnalysisDialog restored;
            restored.setMaxPly(120);
            restored.show();
            QCOMPARE(restored.findChild<QSpinBox*>("spinBoxEndPly")->value(), 0);
            QVERIFY(restored.findChild<QRadioButton*>("radioButtonRangePosition")->isChecked());
            QCOMPARE(restored.size(), QSize(650, 440));
            auto* increase = restored.findChild<QPushButton*>("btnFontIncrease");
            QVERIFY(increase);
            while (increase->isEnabled()) increase->click();
            QTest::qWait(50);
            auto* ok = restored.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            QVERIFY(restored.rect().contains(QRect(ok->mapTo(&restored, QPoint()), ok->size())));
            for (const QString& name : {QStringLiteral("analysisSummary"), QStringLiteral("rangeHint")}) {
                auto* label = restored.findChild<QLabel*>(name);
                QVERIFY(label);
                QVERIFY2(label->height() >= label->heightForWidth(label->width()), qPrintable(name));
            }
            QVERIFY(restored.grab().save(QStringLiteral(AUDIT_DIR "/screenshots/analysis-settings-large.png")));
            restored.resize(restored.width() + 20, restored.height() + 20);
            const QSize canceledSize = restored.size();
            restored.reject();
            QCOMPARE(AnalysisSettings::kifuAnalysisDialogSize(), canceledSize);
        }
        SettingsCommon::openSettings().remove("Engines");
        KifuAnalysisDialog empty;
        empty.setMaxPly(0);
        QVERIFY(!empty.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->isEnabled());
        QVERIFY(!empty.findChild<QPushButton*>("engineSetting")->isEnabled());
        QVERIFY(!empty.findChild<QLabel*>("engineHint")->isHidden());
    }

    void engineAnalysisLayout()
    {
        KifuAnalysisListModel model;
        // 結果の表は別のウィンドウとして出す（最後に delete する）
        AnalysisResultsPanel& presenter = *new AnalysisResultsPanel(window.get());
        presenter.setWindowFlag(Qt::Window);
        QWidget* container = &presenter;
        container->resize(1100, 480);
        presenter.setModel(&model);
        container->show();
        presenter.beginAnalysis(24, QStringLiteral("Hayanagi 1.5.0"));
        auto* table = presenter.view();
        auto* progress = container->findChild<QProgressBar*>("analysisProgressBar");
        auto* status = container->findChild<QLabel*>("analysisStatusLabel");
        QVERIFY(table && progress && status);
        QCOMPARE(progress->maximum(), 24);
        HeaderDrag::resizeSection(table->horizontalHeader(), 0, 200);
        const QString pv = QStringLiteral("▲７六歩(77)△３四歩(33)▲２六歩(27)△８四歩(83)▲２五歩(26)△８五歩(84)▲７七角(88)");
        for (int row = 0; row < 24; ++row) {
            KifuAnalysisRow item;
            item.ply = row;
            item.move = QStringLiteral("▲７六歩(77)");
            item.evaluation = UsiScore::cp(row * 25);
            // 開始局面の無い読み筋は、エンジンが送った語のまま表示する
            item.pv = PvText::play(QString(), QStringList{pv});
            // 読み筋の列には、その手を指す前の局面（直前の行）の読み筋が出る
            item.beforeSfen = item.sfen = SfenUtils::hirateSfen();
            item.candidateMove = QStringLiteral("▲７六歩(77)");
            model.appendRow(item);
        }
        QCOMPARE(progress->value(), 24);
        presenter.finishAnalysis(true);
        QTest::qWait(50);
        QCOMPARE(table->columnWidth(0), 200);
        QVERIFY(status->text().contains(QStringLiteral("解析完了")));
        // 列は番号で決め打ちせず、モデルの列の enum で指す（列が増えても「盤面」「読み筋」を指す）
        QVERIFY(table->model()->index(1, KifuAnalysisListModel::PvColumn).data(Qt::ToolTipRole).toString().contains(pv));
        QVERIFY(container->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/analysis-layout.png")));
        QSignalSpy boardRequests(&presenter, &AnalysisResultsPanel::boardRequested);
        table->setCurrentIndex(table->model()->index(1, KifuAnalysisListModel::BoardColumn));
        table->setFocus();
        QTest::keyClick(table, Qt::Key_Return);
        QCOMPARE(boardRequests.size(), 1);
        container->resize(520, 400);
        QTest::qWait(50);
        QVERIFY(table->horizontalScrollBar()->maximum() > 0);
        table->scrollTo(table->model()->index(0, KifuAnalysisListModel::PvColumn));
        QVERIFY(table->visualRect(table->model()->index(0, KifuAnalysisListModel::PvColumn)).intersects(table->viewport()->rect()));
        QVERIFY(container->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/analysis-narrow.png")));
        auto* increase = container->findChild<QPushButton*>("analysisFontIncrease");
        QVERIFY(increase);
        const int oldHeight = table->verticalHeader()->defaultSectionSize();
        increase->click();
        QVERIFY(table->verticalHeader()->defaultSectionSize() > oldHeight);
        QCOMPARE(table->columnWidth(0), 200);
        {
            AnalysisResultsPanel restored;
            restored.setModel(&model);
            QTest::qWait(50);
            QCOMPARE(restored.view()->columnWidth(0), 200);
        }
        model.clear();
        QVERIFY(!progress->isVisible());
        QVERIFY(status->text().contains(QStringLiteral("開始してください")));
        delete container;
    }

    void engineAnalysis()
    {
        sampleGame();
        armDialog("startAnalysis"); click("actionAnalyzeKifu");
        QCOMPARE(dialogClass, QString("KifuAnalysisDialog"));
        armDialog("auto");
        QDockWidget* dock = nullptr;
        for (auto* d : window->findChildren<QDockWidget*>()) if (d->windowTitle() == QStringLiteral("棋譜解析")) dock = d;
        QVERIFY(dock); dock->show(); dock->raise();
        auto* table = dock->findChild<QTableView*>(); QVERIFY(table); QVERIFY(table->model());
        QTRY_VERIFY_WITH_TIMEOUT(table->model()->rowCount() >= 4, 7000);
        QTRY_VERIFY_WITH_TIMEOUT(!action("actionCancelAnalyzeKifu")->isEnabled(), 4000);
        auto* progress = dock->findChild<QProgressBar*>("analysisProgressBar");
        auto* status = dock->findChild<QLabel*>("analysisStatusLabel");
        QVERIFY(progress && status);
        QCOMPARE(progress->value(), table->model()->rowCount());
        QCOMPARE(progress->value(), progress->maximum());
        QVERIFY(status->text().contains(QStringLiteral("解析完了")));
        QVERIFY(!QApplication::activeModalWidget());
        snapshot("analysis-results");
    }
    void engineAnalysisRange()
    {
        sampleGame();
        AnalysisSettings::kifuAnalysisFullRange.set(false);
        AnalysisSettings::kifuAnalysisStartPly.set(2);
        AnalysisSettings::kifuAnalysisEndPly.set(3);
        armDialog("startAnalysis");
        click("actionAnalyzeKifu");
        auto* table = window->findChild<QTableView*>("analysisResultsTable");
        auto* progress = window->findChild<QProgressBar*>("analysisProgressBar");
        QVERIFY(table && progress);
        QCOMPARE(progress->maximum(), 2);
        QTRY_VERIFY_WITH_TIMEOUT(!action("actionCancelAnalyzeKifu")->isEnabled(), 7000);
        QCOMPARE(table->model()->rowCount(), 2);
        QCOMPARE(table->model()->index(0, KifuAnalysisListModel::LossColumn).data().toString(), QStringLiteral("-"));
        table->setCurrentIndex(table->model()->index(0, 0));
        QTRY_COMPARE(record()->kifuView()->currentIndex().row(), 2);
        table->setCurrentIndex(table->model()->index(1, 0));
        QTRY_COMPARE(record()->kifuView()->currentIndex().row(), 3);
        snapshot("analysis-range");
    }

    void engineAnalysisRecord()
    {
        const QString engine = QStringLiteral(APP_BUILD "/Shidare/shidare");
        if (!QFileInfo::exists(engine)) QSKIP("Shidare is not built");
        auto& settings = SettingsCommon::openSettings();
        settings.beginWriteArray("Engines");
        settings.setArrayIndex(0);
        settings.setValue("name", "Hayanagi");
        settings.setValue("path", engine);
        settings.endArray();
        const QString kifu = qEnvironmentVariable("ANALYSIS_AUDIT_KIF",
            QStringLiteral(REPO "/tests/fixtures/test_synthetic_comments.kif"));
        armDialog("file", kifu);
        click("actionOpenKifuFile");
        QTRY_VERIFY_WITH_TIMEOUT(record()->kifuView()->model()->rowCount() > 14, 3000);
        AnalysisSettings::kifuAnalysisFullRange.set(false);
        AnalysisSettings::kifuAnalysisStartPly.set(0);
        AnalysisSettings::kifuAnalysisEndPly.set(14);
        armDialog("startAnalysis");
        click("actionAnalyzeKifu");
        auto* table = window->findChild<QTableView*>("analysisResultsTable");
        QVERIFY(table);
        QTRY_VERIFY_WITH_TIMEOUT(!action("actionCancelAnalyzeKifu")->isEnabled(), 22000);
        QCOMPARE(table->model()->rowCount(), 15);
        bool hasScore = false;
        for (int row = 0; row < 15; ++row) {
            bool ok = false;
            // 評価値は符号付きの3桁区切り（「+1,113」）
            table->model()->index(row, KifuAnalysisListModel::EvaluationColumn).data().toString()
                .remove(QLatin1Char(',')).toInt(&ok);
            hasScore = hasScore || ok;
        }
        QVERIFY(hasScore);
        QDockWidget* dock = nullptr;
        for (auto* candidate : window->findChildren<QDockWidget*>()) {
            if (candidate->isAncestorOf(table)) dock = candidate;
        }
        QVERIFY(dock);
        dock->setFloating(true);
        dock->resize(1460, 700);
        dock->show();
        QTest::qWait(100);
        QVERIFY(dock->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/analysis-record.png")));
        table->setCurrentIndex(table->model()->index(7, 0));
        QTRY_COMPARE(record()->kifuView()->currentIndex().row(), 7);
        table->scrollTo(table->model()->index(7, KifuAnalysisListModel::BoardColumn));
        QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier,
                         table->visualRect(table->model()->index(7, KifuAnalysisListModel::BoardColumn)).center());
        QDialog* pv = nullptr;
        for (auto* widget : QApplication::topLevelWidgets()) {
            if (QString::fromLatin1(widget->metaObject()->className()) == "PvBoardDialog")
                pv = qobject_cast<QDialog*>(widget);
        }
        QVERIFY(pv && pv->isVisible());
        pv->close();
    }

    void engineMateNoMate()
    {
        sampleGame();
        armDialog("startAnalysis"); click("actionTsumeShogiSearch");
        QCOMPARE(dialogClass, QString("TsumeShogiSearchDialog"));
        armDialog("auto"); QTest::qWait(700);
        QVERIFY(!action("actionStopTsumeSearch")->isEnabled());
        QVERIFY(window->isVisible());
        QFile commands(qEnvironmentVariable("AUDIT_USI_LOG"));
        QVERIFY(commands.open(QIODevice::ReadOnly));
        QVERIFY(commands.readAll().contains(" go mate 1000\n"));
    }
    void engineGeneratorStartStop()
    {
        armDialog("generator"); click("actionTsumeshogiGenerator");
        QVERIFY(dialogHandled); QCOMPARE(dialogClass, QString("TsumeshogiGeneratorDialog"));
    }
    void registration()
    {
        QCOMPARE(RegisteredEngines::load().entries().size(), 0);
        armDialog("register"); click("actionEngineSettings");
        const auto engines = RegisteredEngines::load().entries();
        QCOMPARE(engines.size(), 1); QCOMPARE(engines.first().name, QString("Audit USI"));
    }
    void gameInfoPresentation()
    {
        auto* dock = window->findChild<QDockWidget*>("GameInfoDock");
        auto* controller = window->findChild<GameInfoPane*>();
        GameInfoTable table{window->findChild<QTableView*>("gameInfoTable")};
        QVERIFY(dock && controller && table.view);
        window->resize(1400, 1120);
        dock->show(); dock->raise();
        QTest::qWait(50);
        QCOMPARE(table.rowCount(), 9);
        QVERIFY(table.text(1, 1).isEmpty());
        // 対局者の名前は空で、入力の案内だけを出す（盤では「先手」「後手」と呼ぶ）
        QVERIFY(table.text(2, 1).isEmpty());
        QVERIFY(table.text(3, 1).isEmpty());
        QVERIFY(table.accessibleText(2, 1).contains(QStringLiteral("名前を入力")));
        QVERIFY(table.text(5, 1).isEmpty());
        QVERIFY(table.accessibleText(1, 1).contains(QStringLiteral("未開始")));
        snapshot("game-info-startup");
        const QString initialKif = copy("actionCopyKIF");
        QVERIFY(!initialKif.contains(QStringLiteral("未開始")));
        QVERIFY(!initialKif.contains(QStringLiteral("未設定")));

        HeaderDrag::resizeSection(table.view->horizontalHeader(), 0, 160);
        armDialog("file", QStringLiteral(REPO "/tests/fixtures/test_synthetic_comments.kif"));
        click("actionOpenKifuFile");
        QVERIFY(dialogHandled);
        QTRY_VERIFY(record()->kifuView()->model()->rowCount() > 90);
        dock->show(); dock->raise();
        QCOMPARE(table.view->columnWidth(0), 160);
        QTest::qWait(50);
        snapshot("game-info-loaded");

        int noteRow = -1;
        for (int row = 0; row < table.rowCount(); ++row)
            if (table.text(row, 0) == QStringLiteral("備考")) noteRow = row;
        QVERIFY(noteRow >= 0);
        window->activateWindow();
        table.view->setFocus();
        QTRY_VERIFY(table.view->hasFocus());
        table.setCurrentCell(noteRow, 1);
        table.view->scrollTo(table.view->currentIndex());
        table.editCurrent();
        auto* editor = qobject_cast<QLineEdit*>(QApplication::focusWidget());
        QVERIFY(editor);
        const QString note = QStringLiteral("長い備考も、ウィンドウの幅に合わせて折り返して表示します。会場や対局条件などの情報を編集できます。");
        editor->setText(note);
        QVERIFY(controller->hasPendingEditor());
        // 入力中のセルも書き出す前に確定する
        const QString saved = copy("actionCopyKIF");
        QCOMPARE(table.text(noteRow, 1), note);
        QVERIFY(!controller->hasPendingEditor());
        QVERIFY(saved.contains(QStringLiteral("備考：") + note));
        armDialog("discard");
        click("actionNewGame");
        QCOMPARE(table.rowCount(), 9);
        QVERIFY(table.text(1, 1).isEmpty());
        QVERIFY(table.text(2, 1).isEmpty());
        QVERIFY(table.text(8, 1).isEmpty());
        // 読み込んだ棋譜の対局者名を将棋盤に残さない
        QVERIFY(board()->chrome()->card(Turn::Black)->nameLabel()->fullText().endsWith(QStringLiteral("先手")));
        QVERIFY(board()->chrome()->card(Turn::White)->nameLabel()->fullText().endsWith(QStringLiteral("後手")));
        QVERIFY(!controller->hasPendingEditor());
        paste(saved);
        dock->show(); dock->raise();
        QCOMPARE(table.view->columnWidth(0), 160);
        QVERIFY(!controller->hasPendingEditor());
        QCOMPARE(table.text(noteRow, 1), note);

        dock->setFloating(true);
        dock->resize(460, 560);
        QTest::qWait(50);
        QVERIFY(dock->width() <= 460);
        auto* toolbar = dock->findChild<QWidget*>("gameInfoToolbar");
        QVERIFY(toolbar);
        for (auto* button : toolbar->findChildren<QAbstractButton*>()) {
            const QRect rect(button->mapTo(toolbar, QPoint()), button->size());
            QVERIFY2(toolbar->rect().contains(rect), qPrintable(button->objectName()));
        }
        QVERIFY(dock->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/game-info-narrow.png")));
        controller->setFontSize(16);
        QTest::qWait(50);
        QVERIFY(table.view->rowHeight(noteRow) > table.view->rowHeight(0));
        QVERIFY(dock->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/game-info-large-font.png")));
    }

    void commentPresentation()
    {
        armDialog("file", QStringLiteral(REPO "/tests/fixtures/test_synthetic_comments.kif"));
        click("actionOpenKifuFile");
        QVERIFY(dialogHandled);
        auto* table = record()->kifuView();
        QTRY_VERIFY(table->model()->rowCount() > 90);
        QTest::mouseClick(record()->stepButtons()->firstButton(), Qt::LeftButton);
        setRecordColumn("kifuToggleComment", true);
        setRecordColumn("kifuToggleBookmark", false);
        auto* edit = window->findChild<QTextEdit*>("kifuCommentEdit");
        QVERIFY(edit);
        auto* dock = qobject_cast<QDockWidget*>(edit->parentWidget()->parentWidget());
        QVERIFY(dock);
        dock->show(); dock->raise();
        auto* panel = window->findChild<CommentEditorPanel*>();
        auto* apply = window->findChild<QPushButton*>("kifuCommentApply");
        auto* position = window->findChild<QLabel*>("kifuCommentPosition");
        QVERIFY(panel && apply && position);
        QTRY_COMPARE(panel->currentMoveIndex(), 0);
        QCOMPARE(position->text(), QStringLiteral("開始局面"));
        QVERIFY(!apply->isEnabled());
        QVERIFY(edit->toPlainText().contains(QStringLiteral("\n\n【テスト用リンク｜コメント表示】")));
        QVERIFY(edit->document()->firstBlock().blockFormat().lineHeight() >= 130);
        const QString opening = edit->toPlainText();
        QCOMPARE(table->model()->data(table->model()->index(0, 3)).toString(), opening.simplified());
        QTextDocument tooltip;
        tooltip.setHtml(table->model()->data(table->model()->index(0, 3), Qt::ToolTipRole).toString());
        QCOMPARE(tooltip.toPlainText(), opening);

        // 通常クリックでは選択・編集でき、Ctrl+クリックだけがリンクを開く。
        auto cursor = edit->document()->find(QStringLiteral("https://example.com/"));
        QVERIFY(!cursor.isNull());
        cursor.setPosition(cursor.selectionStart() + 5);
        edit->setTextCursor(cursor);
        edit->ensureCursorVisible();
        QTest::qWait(30);
        const QPoint linkPoint = edit->cursorRect().center();
        QVERIFY(!edit->anchorAt(linkPoint).isEmpty());
        QTest::mouseClick(edit->viewport(), Qt::LeftButton, Qt::NoModifier, linkPoint);
        QVERIFY(urls.isEmpty());
        QTest::mouseClick(edit->viewport(), Qt::LeftButton, Qt::ControlModifier, linkPoint);
        QCOMPARE(urls.size(), 1);
        QCOMPARE(urls.first(), QUrl("https://example.com/shogiboardq/comments"));
        QVERIFY(!panel->hasUnsavedComment());
        edit->moveCursor(QTextCursor::Start);
        edit->verticalScrollBar()->setValue(0);
        QTest::qWait(50);
        snapshot("comment-presentation");

        // 空行は保存・再読込後も残る。
        const QString saved = copy("actionCopyKIF");
        QVERIFY(saved.contains(QStringLiteral("\n*\n*【テスト用リンク｜コメント表示】")));
        click("actionNewGame");
        paste(saved);
        QTest::mouseClick(record()->stepButtons()->firstButton(), Qt::LeftButton);
        QTRY_COMPARE(edit->toPlainText(), opening);
    }

    void commentEditing()
    {
        sampleGame();
        QTest::mouseClick(record()->stepButtons()->firstButton(), Qt::LeftButton);
        QTest::mouseClick(record()->stepButtons()->nextButton(), Qt::LeftButton);
        auto* edit = window->findChild<QTextEdit*>("kifuCommentEdit");
        auto* apply = window->findChild<QPushButton*>("kifuCommentApply");
        auto* panel = window->findChild<CommentEditorPanel*>();
        auto* position = window->findChild<QLabel*>("kifuCommentPosition");
        QVERIFY(edit && apply && panel && position);
        auto* dock = qobject_cast<QDockWidget*>(edit->parentWidget()->parentWidget());
        QVERIFY(dock);
        dock->show(); dock->raise();
        QTRY_COMPARE(panel->currentMoveIndex(), 1);
        QCOMPARE(position->text(), QStringLiteral("1手目"));
        QVERIFY(edit->toPlainText().isEmpty());
        QVERIFY(!edit->placeholderText().isEmpty());
        QVERIFY(!apply->isEnabled());
        QVERIFY(!panel->hasUnsavedComment());

        const QString comment = QStringLiteral("検討 <b>強調ではない</b> &amp; 2*3\n\n"
                                               "https://example.com/?a=1&b=2*x\n次の段落");
        auto* mime = new QMimeData;
        mime->setText(comment);
        mime->setHtml(QStringLiteral("<h1>書式付きの貼り付け</h1>"));
        QApplication::clipboard()->setMimeData(mime);
        window->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(window.get()));
        edit->setFocus();
        QTRY_VERIFY(edit->hasFocus());
        QTest::keyClick(edit, Qt::Key_V, Qt::ControlModifier);
        QCOMPARE(edit->toPlainText(), comment);
        QVERIFY(panel->hasUnsavedComment());
        QVERIFY(apply->isEnabled());
        QSignalSpy updates(panel, &CommentEditorPanel::commentUpdated);
        QTest::keyClick(edit, Qt::Key_Return, Qt::ControlModifier);
        QCOMPARE(updates.size(), 1);
        QCOMPARE(updates.first().at(0).toString(), comment);
        QCOMPARE(edit->toPlainText(), comment);
        QVERIFY(!panel->hasUnsavedComment());
        QVERIFY(!apply->isEnabled());
        auto* model = record()->kifuView()->model();
        QCOMPARE(model->data(model->index(1, 3)).toString(), comment.simplified());
        QTextDocument tooltip;
        tooltip.setHtml(model->data(model->index(1, 3), Qt::ToolTipRole).toString());
        QCOMPARE(tooltip.toPlainText(), comment);
        QTest::keyClick(edit, Qt::Key_Return, Qt::ControlModifier);
        QCOMPARE(updates.size(), 1);

        QTest::mouseClick(record()->stepButtons()->nextButton(), Qt::LeftButton);
        QTRY_VERIFY(edit->toPlainText().isEmpty());
        QTest::mouseClick(record()->stepButtons()->prevButton(), Qt::LeftButton);
        QTRY_COMPARE(edit->toPlainText(), comment);
        const QString saved = copy("actionCopyKIF");
        QVERIFY(saved.contains(QStringLiteral("2*3\n*\n*https://example.com/?a=1&b=2*x")));
        armDialog("discard"); click("actionNewGame"); paste(saved);
        QTest::mouseClick(record()->stepButtons()->firstButton(), Qt::LeftButton);
        QTest::mouseClick(record()->stepButtons()->nextButton(), Qt::LeftButton);
        QTRY_COMPARE(edit->toPlainText(), comment);
        edit->setFocus();
        QTest::keyClick(edit, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(edit, Qt::Key_Backspace);
        QTest::mouseClick(apply, Qt::LeftButton);
        QVERIFY(edit->toPlainText().isEmpty());
        QVERIFY(!panel->hasUnsavedComment());
        QVERIFY(!apply->isEnabled());
        QVERIFY(model->data(model->index(1, 3), Qt::ToolTipRole).toString().isEmpty());
        QVERIFY(!copy("actionCopyKIF").contains(QStringLiteral("コメントなし")));
    }

    void commentsAndBookmark()
    {
        sampleGame(); QTest::mouseClick(record()->stepButtons()->firstButton(), Qt::LeftButton);
        QTest::mouseClick(record()->stepButtons()->nextButton(), Qt::LeftButton);
        QTest::qWait(80);
        QDockWidget* dock = nullptr;
        for (auto* d : window->findChildren<QDockWidget*>()) if (d->windowTitle() == QStringLiteral("棋譜コメント")) dock = d;
        QVERIFY(dock); dock->show(); dock->raise();
        auto* edit = dock->findChild<QTextEdit*>(); QVERIFY(edit);
        QPushButton* update = nullptr;
        for (auto* b : dock->findChildren<QPushButton*>()) if (b->text() == QStringLiteral("コメント更新")) update = b;
        QVERIFY(update);
        auto* panel = window->findChild<CommentEditorPanel*>(); QVERIFY(panel);
        qInfo() << "comment before editing selected/index" << record()->kifuView()->currentIndex().row() << panel->currentMoveIndex();
        QSignalSpy spy(panel, &CommentEditorPanel::commentUpdated);
        edit->setFocus(); QTest::keyClick(edit, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClicks(edit, "Audit comment at ply one");
        QTest::mouseClick(update, Qt::LeftButton);
        QTest::qWait(80);
        QCOMPARE(spy.size(), 1);
        qInfo() << "comment signal" << spy.first();
        QTest::mouseClick(record()->stepButtons()->lastButton(), Qt::LeftButton);
        QTest::qWait(80);
        QVERIFY(!edit->toPlainText().contains("Audit comment"));
        QTest::mouseClick(record()->stepButtons()->firstButton(), Qt::LeftButton);
        QTest::mouseClick(record()->stepButtons()->nextButton(), Qt::LeftButton);
        QTest::qWait(80);
        qInfo() << "comment after navigating" << panel->currentMoveIndex() << edit->toPlainText() << copy("actionCopyKIF");
        QVERIFY(edit->toPlainText().contains("Audit comment at ply one"));
        QVERIFY(copy("actionCopyKIF").contains("*Audit comment at ply one"));
        armDialog("bookmark", "Audit bookmark"); QTest::mouseClick(record()->bookmarkEditButton(), Qt::LeftButton);
        QVERIFY(dialogHandled);
        const auto saved = copy("actionCopyKIF");
        QVERIFY(saved.contains("&Audit bookmark"));
        armDialog("discard");
        click("actionNewGame"); paste(saved);
        QTest::mouseClick(record()->stepButtons()->nextButton(), Qt::LeftButton);
        QTest::qWait(80);
        QVERIFY(edit->toPlainText().contains("Audit comment at ply one"));
        QVERIFY(copy("actionCopyKIF").contains("&Audit bookmark"));
    }
    void branchPanelCollapse()
    {
        sampleGame();
        auto* toggle = record()->findChild<QToolButton*>(QStringLiteral("kifuBranchToggle"));
        QVERIFY(toggle);
        QVERIFY(toggle->isChecked());
        const int expandedWidth = record()->width();
        const QString originalPosition = boardSfen();
        QTest::mouseClick(toggle, Qt::LeftButton);
        QVERIFY(record()->branchView()->isHidden());
        QTRY_VERIFY(record()->width() < expandedWidth);
        QCOMPARE(boardSfen(), originalPosition);
        QVERIFY(!GameSettings::kifuBranchExpanded());
        {
            RecordPane restored;
            QVERIFY(restored.branchView()->isHidden());
            QVERIFY(!restored.findChild<QToolButton*>(QStringLiteral("kifuBranchToggle"))->isChecked());
        }
        QTest::mouseClick(record()->stepButtons()->nextButton(), Qt::LeftButton);
        QTRY_COMPARE(record()->kifuView()->currentIndex().row(), 1);
        const QString movedPosition = boardSfen();
        QVERIFY(movedPosition != originalPosition);
        board()->chrome()->card(Turn::Black)->setName(QStringLiteral("Hayanagi 1.5.0"));
        board()->chrome()->card(Turn::White)->setName(QStringLiteral("将棋盤Q テスト対局者"));
        snapshot("branch-panel-collapsed");
        QTest::mouseClick(toggle, Qt::LeftButton);
        QVERIFY(record()->branchView()->isVisible());
        QTRY_COMPARE(record()->width(), expandedWidth);
        QCOMPARE(boardSfen(), movedPosition);
        QVERIFY(GameSettings::kifuBranchExpanded());
    }
    void engineConsiderationLayout()
    {
        sampleGame();
        auto* manager = window->findChild<ConsiderationPanel*>(); QVERIFY(manager);
        auto* view = manager->considerationView(); QVERIFY(view);
        auto* model = manager->considerationModel(); QVERIFY(model);
        QDockWidget* dock = nullptr;
        for (auto* d : window->findChildren<QDockWidget*>())
            if (d->windowTitle() == QStringLiteral("検討")) dock = d;
        QVERIFY(dock); dock->show(); dock->raise();
        auto* unlimited = dock->findChild<QRadioButton*>("considerationUnlimited");
        auto* timed = dock->findChild<QRadioButton*>("considerationTimed");
        auto* seconds = dock->findChild<QSpinBox*>("considerationSeconds");
        auto* toolbar = dock->findChild<QWidget*>("considerationToolbar");
        auto* increase = dock->findChild<QToolButton*>("considerationFontIncrease");
        QVERIFY(unlimited && timed && seconds && toolbar && increase);
        QTest::mouseClick(unlimited, Qt::LeftButton);
        QVERIFY(!seconds->isEnabled());
        QTest::mouseClick(timed, Qt::LeftButton);
        QVERIFY(!unlimited->isChecked()); QVERIFY(seconds->isEnabled());
        QTest::mouseClick(unlimited, Qt::LeftButton);
        QVERIFY(!timed->isChecked()); QVERIFY(!seconds->isEnabled());
        QTest::mouseClick(timed, Qt::LeftButton);
        manager->setRunState(ConsiderationPanel::RunState::Running);
        QVERIFY(!seconds->isEnabled()); QVERIFY(!timed->isEnabled());
        manager->setRunState(ConsiderationPanel::RunState::Idle);
        QVERIFY(seconds->isEnabled()); QVERIFY(timed->isEnabled());

        const QString pv = QStringLiteral("▲７六歩(77)△３四歩(33)▲２六歩(27)△８四歩(83)▲２五歩(26)△８五歩(84)▲７七角(88)△３二金(41)");
        for (int rank = 1; rank <= 6; ++rank) {
            ThinkingInfoRow row;
            row.timeMs = 11006;
            row.depth = 22;
            row.nodes = 29113787;
            row.score = UsiScore::cp(150 - rank * 10);
            // 開始局面の無い読み筋は、エンジンが送った語のまま表示する
            row.pv = PvText::play(QString(), QStringList{pv + pv});
            row.multipv = rank;
            model->updateByMultipv(row, 6);
        }
        auto* multiPV = dock->findChild<QComboBox*>("considerationMultiPV"); QVERIFY(multiPV);
        multiPV->setCurrentIndex(multiPV->findData(6));
        QCOMPARE(manager->settings().multiPV, 6);
        manager->setConsiderationEngineName(QStringLiteral("YaneuraOu NNUE 9.10git 64ZEN2"));
        auto* summary = new EngineStatusModel(window.get());
        summary->setEngineName(QStringLiteral("YaneuraOu NNUE 9.10git 64ZEN2"));
        EngineSearchStatus summaryStatus;
        summaryStatus.searchedMove.move = PvText::play(Position::hirateSfen(), {QStringLiteral("7g7f")});
        summaryStatus.depth = 22;
        summaryStatus.seldepth = 40;
        summaryStatus.nodes = 29113787;
        summaryStatus.nps = 2645265;
        summaryStatus.hashfull = 140;
        summary->setStatus(summaryStatus);
        manager->considerationInfo()->setModel(summary);
        QTest::qWait(80);
        QCOMPARE(model->headerData(0, Qt::Horizontal).toString(), QStringLiteral("時間(ms)"));
        QVERIFY(model->index(0, ShogiEngineThinkingModel::PvColumn).data(Qt::ToolTipRole).toString().contains(pv + pv));
        QVERIFY(view->columnWidth(1) < 100);
        QVERIFY(view->columnWidth(ShogiEngineThinkingModel::BoardColumn) < 100);
        QVERIFY(view->columnWidth(ShogiEngineThinkingModel::PvColumn) > view->viewport()->width() / 2);
        QSignalSpy pvClicked(manager, &ConsiderationPanel::pvRowClicked);
        const auto index = model->index(2, ShogiEngineThinkingModel::BoardColumn);
        QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, view->visualRect(index).center());
        QCOMPARE(pvClicked.size(), 1);
        QCOMPARE(pvClicked.first().at(1).toInt(), 2);
        // 盤面ダイアログを閉じてからレイアウトを確認する。
        for (auto* dialog : window->findChildren<QDialog*>()) dialog->close();
        snapshot("consideration-layout");

        HeaderDrag::resizeSection(view->horizontalHeader(), 2, 180);
        if (action("actionLockDocks")->isChecked()) click("actionLockDocks");
        dock->setFloating(true);
        dock->resize(660, 460);
        QTest::qWait(80);
        for (auto* control : toolbar->findChildren<QWidget*>()) {
            if (control->isVisible())
                QVERIFY2(toolbar->rect().contains(QRect(control->mapTo(toolbar, QPoint()), control->size())),
                         qPrintable(control->objectName()));
        }
        QVERIFY(dock->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/consideration-narrow.png")));
        for (int i = 0; i < 4; ++i) QTest::mouseClick(increase, Qt::LeftButton);
        QTest::qWait(80);
        QCOMPARE(manager->considerationFontSize(), AnalysisSettings::considerationFontSize());
        for (int col = 0; col < ShogiEngineThinkingModel::PvColumn; ++col)
            QVERIFY(view->columnWidth(col) >= view->fontMetrics().horizontalAdvance(model->headerData(col, Qt::Horizontal).toString()));
        QCOMPARE(AnalysisSettings::thinkingViewColumnWidths(AnalysisSettings::ThinkingTable::Consideration)().at(2), 180);

        QAction arrows;
        arrows.setCheckable(true);
        ConsiderationPanel restored(&arrows);
        restored.setConsiderationThinkingModel(model);
        QCOMPARE(restored.considerationView()->columnWidth(2), 180);
        restored.findChild<QRadioButton*>("considerationUnlimited")->click();
        QVERIFY(!restored.findChild<QSpinBox*>("considerationSeconds")->isEnabled());
    }
    void engineInfoLayout()
    {
        EngineStatusModel model;
        EngineInfoWidget info;
        model.setEngineName(QStringLiteral("Hayanagi 1.5.0"));
        model.setPredictedMove(QStringLiteral("▲７六歩(77)"));
        EngineSearchStatus status;
        status.searchedMove.move = PvText::play(
            QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/2P6/PP1PPPPPP/1B5R1/LNSGKGSNL w - 2"),
            {QStringLiteral("3c3d")});
        status.depth = 12;
        status.seldepth = 18;
        status.nodes = 1234567;
        status.nps = 456789;
        status.hashfull = 120;
        model.setStatus(status);
        info.setModel(&model);
        info.resize(1400, info.height());
        info.show();
        QVERIFY(QTest::qWaitForWindowExposed(&info));
        const auto* name = info.findChild<ElideLabel*>(QStringLiteral("engineInfoName"));
        const auto* nodes = info.findChild<ElideLabel*>(QStringLiteral("engineInfoNodes"));
        const auto* hash = info.findChild<ElideLabel*>(QStringLiteral("engineInfoHash"));
        QVERIFY(name && nodes && hash);
        QCOMPARE(nodes->fullText(), QStringLiteral("1,234,567"));
        QCOMPARE(hash->fullText(), QStringLiteral("12%"));
        const int oneRow = info.height();
        QCOMPARE(nodes->y(), name->y());

        // 狭いドックでは折り返し、広げれば戻る。項目は帯からはみ出さない
        info.resize(420, info.height());
        QTRY_VERIFY(info.height() > oneRow);
        QVERIFY(info.rect().contains(hash->geometry()));
        info.resize(1400, info.height());
        QTRY_COMPARE(info.height(), oneRow);

        // エンジン名は省略して、全文はツールチップで読める。エンジン名の長さで項目は動かない
        const QRect nodesGeometry = nodes->geometry();
        const QString longName = QStringLiteral("An engine with a very long display name that does not fit in the band at all, really");
        model.setEngineName(longName);
        QCOMPARE(nodes->geometry(), nodesGeometry);
        QCOMPARE(name->fullText(), longName);
        QCOMPARE(name->toolTip(), plainToolTip(longName));
    }
    void branchNavigation()
    {
        QFile f(QStringLiteral(REPO "/tests/fixtures/test_branch.kif")); QVERIFY(f.open(QIODevice::ReadOnly));
        paste(QString::fromUtf8(f.readAll()));
        QTest::mouseClick(record()->stepButtons()->firstButton(), Qt::LeftButton);
        QTest::mouseClick(record()->stepButtons()->nextButton(), Qt::LeftButton);
        QTest::mouseClick(record()->stepButtons()->nextButton(), Qt::LeftButton);
        QTest::mouseClick(record()->stepButtons()->nextButton(), Qt::LeftButton);
        QTest::qWait(80);
        auto* branches = record()->branchView(); QVERIFY(branches->model());
        QVERIFY(branches->model()->rowCount() >= 2);
        const auto idx = branches->model()->index(1, 0);
        QTest::mouseClick(branches->viewport(), Qt::LeftButton, Qt::NoModifier, branches->visualRect(idx).center());
        QTest::qWait(30);
        qInfo() << "selected branch board" << boardSfen();
        QCOMPARE(boardSfen(), QString("lnsgkgsnl/1r5b1/pppppp1pp/6p2/9/2PP5/PP2PPPPP/1B5R1/LNSGKGSNL"));
        QCOMPARE(copy("actionCopySFEN"), boardSfen() + " w - 4");
        QModelIndex back;
        for (int r = 0; r < branches->model()->rowCount(); ++r) {
            const auto candidate = branches->model()->index(r, 0);
            if (candidate.data().toString() == QStringLiteral("本譜へ戻る")) back = candidate;
        }
        QVERIFY(back.isValid());
        QTest::mouseClick(branches->viewport(), Qt::LeftButton, Qt::NoModifier, branches->visualRect(back).center());
        QTest::qWait(50);
        QCOMPARE(boardSfen(), QString("lnsgkgsnl/1r5b1/pppppp1pp/6p2/9/2P4P1/PP1PPPP1P/1B5R1/LNSGKGSNL"));
        QCOMPARE(copy("actionCopySFEN"), boardSfen() + " w - 4");
    }
    void menuDockAction()
    {
        auto* menu = window->findChild<MenuWindow*>(); QVERIFY(menu);
        auto* dock = qobject_cast<QDockWidget*>(menu->parentWidget()); QVERIFY(dock);
        if (!dock->toggleViewAction()->isChecked()) clickAction(dock->toggleViewAction());
        dock->raise();
        auto* tabs = menu->findChild<QTabWidget*>(); QVERIFY(tabs); QCOMPARE(tabs->count(), 7);
        MenuButtonWidget* flip = nullptr;
        for (auto* b : menu->findChildren<MenuButtonWidget*>()) {
            // 保存済みレイアウトが無いときの押せない仮項目はボタンにしない
            QVERIFY(b->actionName() != QStringLiteral("actionSavedLayoutsPlaceholder"));
            if (b->actionName() == "actionFlipBoard") flip = b;
        }
        QVERIFY(flip);
        for (int i = 0; i < tabs->count(); ++i) if (tabs->tabText(i).contains(QStringLiteral("表示"))) tabs->setCurrentIndex(i);
        auto* button = flip->findChild<QPushButton*>(); QVERIFY(button);
        const auto before = board()->flipMode();
        QTest::mouseClick(button, Qt::LeftButton); QCOMPARE(board()->flipMode(), !before);
        snapshot("menu-dock");
    }
    void menuPresentation()
    {
        auto* menu = window->findChild<MenuWindow*>(); QVERIFY(menu);
        auto* dock = qobject_cast<QDockWidget*>(menu->parentWidget()); QVERIFY(dock);
        dock->show();
        dock->raise();
        auto* tabs = menu->findChild<QTabWidget*>(); QVERIFY(tabs);
        int editTab = -1;
        for (int i = 0; i < tabs->count(); ++i)
            if (tabs->tabText(i) == QStringLiteral("編集")) editTab = i;
        QVERIFY(editTab >= 0);
        tabs->setCurrentIndex(editTab);
        auto* area = qobject_cast<QScrollArea*>(tabs->currentWidget()); QVERIFY(area);
        QTest::qWait(100);
        snapshot("menu-presentation");
        QVERIFY(dock->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/menu-panel.png")));
        auto* search = menu->findChild<QLineEdit*>("menuSearch"); QVERIFY(search);
        search->setText(QStringLiteral("USI"));
        QTest::qWait(50);
        int visible = 0;
        for (auto* card : area->findChildren<MenuButtonWidget*>()) {
            if (!card->isVisible()) continue;
            ++visible;
            auto* label = card->findChild<QLabel*>("menuActionText"); QVERIFY(label);
            QVERIFY(label->text().contains(QStringLiteral("USI")));
            QVERIFY(!label->text().contains(QStringLiteral("...")));
            QVERIFY(label->height() >= label->heightForWidth(label->width()));
        }
        QCOMPARE(visible, 2);
        QVERIFY(dock->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/menu-search.png")));
        search->clear();
        dock->setFloating(true);
        dock->resize(350, 600);
        QTest::qWait(100);
        for (auto* card : area->findChildren<MenuButtonWidget*>()) {
            if (card->isHidden()) continue;
            const auto topLeft = card->mapTo(area->viewport(), QPoint(0, 0));
            QVERIFY(topLeft.x() >= 0);
            QVERIFY(topLeft.x() + card->width() <= area->viewport()->width());
        }
        QCOMPARE(area->horizontalScrollBar()->maximum(), 0);
        QVERIFY(area->verticalScrollBar()->maximum() > 0);
        QVERIFY(dock->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/menu-narrow.png")));
        auto* customize = menu->findChild<QToolButton*>("menuCustomize"); QVERIFY(customize);
        QTest::mouseClick(customize, Qt::LeftButton);
        for (auto* card : area->findChildren<MenuButtonWidget*>()) {
            if (card->isVisible() && card->action()->isEnabled()) {
                QTest::mouseClick(card->findChild<QPushButton*>("menuAddFavorite"), Qt::LeftButton);
                break;
            }
        }
        QCOMPARE(menu->favorites().size(), 1);
        tabs->setCurrentIndex(0);
        QTest::qWait(100);
        QVERIFY(dock->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/menu-favorites.png")));
        QTest::mouseClick(customize, Qt::LeftButton);
        QCOMPARE(AppSettings::menuWindowFavorites(), menu->favorites());
    }
    void pieceStyleMenuDock()
    {
        auto* menu = window->findChild<MenuWindow*>();
        QVERIFY(menu);
        auto* dock = qobject_cast<QDockWidget*>(menu->parentWidget());
        QVERIFY(dock);
        if (!dock->toggleViewAction()->isChecked()) clickAction(dock->toggleViewAction());
        dock->raise();
        auto* tabs = menu->findChild<QTabWidget*>();
        for (int i = 0; i < tabs->count(); ++i)
            if (tabs->tabText(i).contains(QStringLiteral("表示"))) tabs->setCurrentIndex(i);
        MenuButtonWidget* appearance = nullptr;
        for (auto* button : menu->findChildren<MenuButtonWidget*>()) {
            QVERIFY(!button->actionName().startsWith(QStringLiteral("actionPieceStyle")));
            QVERIFY(button->actionName() != QStringLiteral("actionBoardColors"));
            if (button->actionName() == "actionBoardAppearance") appearance = button;
        }
        QVERIFY(appearance);
        auto* button = appearance->findChild<QPushButton*>();
        QVERIFY(button);
        QTest::mouseClick(button, Qt::LeftButton);
        auto* dialog = window->findChild<BoardAppearanceDialog*>();
        QVERIFY(dialog && dialog->isVisible());
        QCOMPARE(dialog->findChild<QListWidget*>("appearancePieces")->count(),
                 PieceStyleCatalog::ids().size());
    }
    void pieceStyleMenuBar()
    {
        auto* display = window->findChild<QMenu*>("Display");
        QVERIFY(display);
        QVERIFY(!window->findChild<QMenu*>("menuPieceStyle"));
        QVERIFY(!action("actionBoardColors"));
        QVERIFY(!action("actionPieceStyleStandard"));
        QTest::mouseClick(window->menuBar(), Qt::LeftButton, Qt::NoModifier,
                          window->menuBar()->actionGeometry(display->menuAction()).center());
        QTRY_VERIFY(display->isVisible());
        QTest::mouseClick(display, Qt::LeftButton, Qt::NoModifier,
                          display->actionGeometry(action("actionBoardAppearance")).center());
        auto* dialog = window->findChild<BoardAppearanceDialog*>();
        QVERIFY(dialog && dialog->isVisible());
        QCOMPARE(dialog->windowTitle(), QStringLiteral("対局画面の外観"));
        QCOMPARE(dialog->findChild<QTabWidget*>("appearanceSections")->count(), 6);
        QVERIFY(!hasKifuPasteDialog());
    }
    void humanResignAndDeclaration()
    {
        armDialog("game"); click("actionStartGame");
        QVERIFY(action("actionNyugyokuDeclaration")->isEnabled());
        armDialog(); click("actionNyugyokuDeclaration"); QVERIFY(dialogHandled);
        QVERIFY(record()->isNavigationDisabled());
        armDialog("auto"); click("actionResign");
        QTRY_VERIFY_WITH_TIMEOUT(!record()->isNavigationDisabled(), 1500);
        QVERIFY(copy("actionCopyKIF").contains(QStringLiteral("投了")));
    }
    void engineConsiderationPosition()
    {
        sampleGame(); QTest::mouseClick(record()->stepButtons()->lastButton(), Qt::LeftButton); QTest::qWait(80);
        const auto expected = boardSfen();
        QDockWidget* dock = nullptr;
        for (auto* d : window->findChildren<QDockWidget*>()) if (d->windowTitle() == QStringLiteral("検討")) dock = d;
        QVERIFY(dock); dock->show(); dock->raise();
        QToolButton* start = nullptr;
        for (auto* b : dock->findChildren<QToolButton*>()) if (b->text() == QStringLiteral("検討開始")) start = b;
        QVERIFY(start); QTest::mouseClick(start, Qt::LeftButton); QTest::qWait(300);
        QFile log(QString::fromLocal8Bit(qgetenv("AUDIT_USI_LOG"))); QVERIFY(log.open(QIODevice::ReadOnly));
        const auto commands = QString::fromUtf8(log.readAll());
        qInfo() << "displayed position" << expected << "commands" << commands;
        QVERIFY(commands.contains("position startpos moves 7g7f 3c3d 2g2f 8c8d") || commands.contains("position sfen " + expected));
    }
    void bookmarkDialog()
    {
        sampleGame();
        armDialog(); QTest::mouseClick(record()->bookmarkEditButton(), Qt::LeftButton);
        QVERIFY(dialogHandled);
    }
    void dockReset()
    {
        auto* dock = qobject_cast<QDockWidget*>(record()->parentWidget()); QVERIFY(dock);
        if (action("actionLockDocks")->isChecked()) click("actionLockDocks");
        dock->setFloating(true); QVERIFY(dock->isFloating());
        click("actionResetDockLayout"); QVERIFY(!dock->isFloating()); QVERIFY(dock->isVisible());
    }
    void quitAction()
    {
        QSignalSpy quit(qApp, &QCoreApplication::aboutToQuit);
        QSignalSpy triggered(action("actionQuit"), &QAction::triggered);
        QTimer trigger, watchdog;
        trigger.setSingleShot(true); watchdog.setSingleShot(true);
        connect(&trigger, &QTimer::timeout, this, &GuiAudit::quitFromMenu);
        connect(&watchdog, &QTimer::timeout, qApp, &QCoreApplication::quit);
        trigger.start(50); watchdog.start(1500);
        QElapsedTimer timer; timer.start();
        QCOMPARE(qApp->exec(), 0);
        QCOMPARE(triggered.size(), 1); QCOMPARE(quit.size(), 1); QVERIFY(timer.elapsed() < 1000);
    }
    void engineCancelAnalysis()
    {
        sampleGame(); armDialog("startAnalysis"); click("actionAnalyzeKifu");
        QTRY_VERIFY_WITH_TIMEOUT(action("actionCancelAnalyzeKifu")->isEnabled(), 1500);
        auto* progress = window->findChild<QProgressBar*>("analysisProgressBar");
        QVERIFY(progress);
        QVERIFY(progress->value() < progress->maximum());
        snapshot("analysis-in-progress");
        armDialog("auto"); click("actionCancelAnalyzeKifu");
        QTRY_VERIFY_WITH_TIMEOUT(!action("actionCancelAnalyzeKifu")->isEnabled(), 2500);
        auto* status = window->findChild<QLabel*>("analysisStatusLabel");
        QVERIFY(status && status->text().contains(QStringLiteral("解析中止")));
    }
    void engineStopMate()
    {
        AnalysisSettings::tsumeSearchUnlimitedTime.set(true);
        sampleGame(); armDialog("startAnalysis"); click("actionTsumeShogiSearch");
        QTRY_VERIFY_WITH_TIMEOUT(action("actionStopTsumeSearch")->isEnabled(), 1500);
        const auto searchStarted = [] {
            QFile commands(qEnvironmentVariable("AUDIT_USI_LOG"));
            return commands.open(QIODevice::ReadOnly)
                && commands.readAll().contains(" go mate infinite\n");
        };
        QTRY_VERIFY_WITH_TIMEOUT(searchStarted(), 1500);
        armDialog("auto"); click("actionStopTsumeSearch");
        QTRY_VERIFY_WITH_TIMEOUT(!action("actionStopTsumeSearch")->isEnabled(), 2500);
    }
    void engineImmediateMove()
    {
        armDialog("gameEngineWhite"); click("actionStartGame");
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(7, 7));
        QTest::mouseClick(board(), Qt::LeftButton, Qt::NoModifier, squarePoint(7, 6));
        QTRY_VERIFY_WITH_TIMEOUT(action("actionMakeImmediateMove")->isEnabled(), 1000);
        click("actionMakeImmediateMove");
        QTRY_COMPARE_WITH_TIMEOUT(record()->kifuView()->model()->rowCount(), 3, 3000);
        armDialog("auto"); click("actionBreakOffGame");
    }
};

int main(int argc, char** argv)
{
    // 単体で起動した場合も通常のアプリ設定を読み書きしない。
    QTemporaryDir settingsDir;
    if (!settingsDir.isValid()) return 1;
    qputenv("XDG_CONFIG_HOME", (settingsDir.path() + "/config").toUtf8());
    qputenv("XDG_DATA_HOME", (settingsDir.path() + "/data").toUtf8());
    // 自動保存の棋譜（書類のフォルダ）も隔離する
    qputenv("SHOGIBOARDQ_DATA_HOME", (settingsDir.path() + "/data").toUtf8());
    qputenv("XDG_CACHE_HOME", (settingsDir.path() + "/cache").toUtf8());
    // アプリと同じく、塗りを別のスレッドに分けさせない
    ApplicationRendering::paintOnGuiThreadOnly();
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    app.setApplicationName("ShogiBoardQ-GuiAudit");
    app.setQuitOnLastWindowClosed(false);
    ApplicationRendering::reservePixmapCacheForPieces();
    // アプリと同じスタイル（Fusion。ドックのボタンのアイコンを使い回す版）
    app.setStyle(ApplicationStyle::create());
    ApplicationRendering::useActiveColorsWhenInactive();
    ApplicationFonts::initialize();
    GuiAudit audit;
    return QTest::qExec(&audit, argc, argv);
}

#include "tst_gui_functional.moc"
