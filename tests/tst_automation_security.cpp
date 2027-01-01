#include <QtTest>
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QGraphicsView>
#include <QLabel>
#include <QDialog>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSet>
#include <QTemporaryDir>
#include <QTextEdit>
#include <QToolButton>
#include <QXmlStreamReader>

#include "appactivitystate.h"
#include "automationactionpolicy.h"
#include "automationcommands.h"
#include "automationcontext.h"
#include "automationdispatcher.h"
#include "automationmeta.h"
#include "automationselectorregistry.h"
#include "automationserver.h"
#include "automationwidgetadapters.h"
#include "automationwidgetadapters_internal.h"
#include "automationwidgets.h"
#include "branchtree_test_util.h"
#include "branchtreeview.h"
#include "csagamedialog.h"
#include "csalogpanel.h"
#include "engineregistrationdialog.h"
#include "enginesettingsoptionhandler.h"
#include "errorkinds.h"
#include "inputpath.h"
#include "operationpolicy.h"
#include "kifubranchtree.h"
#include "kifudocument.h"
#include "kifufilecontroller.h"
#include "kifuloader.h"
#include "kifunavigationcontroller.h"
#include "kifunavigationstate.h"
#include "mainwindowactionpolicy.h"
#include "menubuttonwidget.h"
#include "networksettings.h"
#include "outputpath.h"
#include "pathpolicy.h"
#include "pendingdocumenteditors.h"
#include "sfencollectiondialog.h"
#include "sfenutils.h"
#include "startgamedialog.h"
#include "ui_mainwindow.h"

#include <memory>

class TestAutomationSecurity : public QObject
{
    Q_OBJECT
    QTemporaryDir m_config;

    static QJsonObject call(AutomationDispatcher& dispatcher, const QString& method, const QJsonObject& params)
    {
        return dispatcher.handleRequest({{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
            {QStringLiteral("id"), 1}, {QStringLiteral("method"), method}, {QStringLiteral("params"), params}});
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_config.isValid());
        qputenv("SHOGIBOARDQ_CONFIG_HOME", m_config.path().toUtf8());
    }

    /// 自動化 API は GUI の規則を迂回しない。kifu.goto は棋譜欄と同じ規則で、対局中・局面編集中は
    /// 移らずに invalid_state を返す（監査 2026-11-01 F9。OperationPolicy::canBrowseRecord）
    void kifuGotoFollowsTheBrowseRule()
    {
        KifuBranchTree tree;
        tree.setRootSfen(QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1"));
        KifuBranchNode* first = TestTree::addMove(tree, tree.root(), ShogiMove(), QStringLiteral("▲７六歩(77)"),
                                                  QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/2P6/PP1PPPPPP/1B5R1/LNSGKGSNL w - 2"));
        KifuNavigationState state(&tree);
        KifuNavigationController nav(&state);
        nav.goToNode(first);
        AppActivityState activity;
        OperationPolicy::Deps policyDeps;
        policyDeps.activity = &activity;
        const OperationPolicy policy(policyDeps);
        AutomationContext context;
        context.branchTree = &tree;
        context.activity = &activity;
        context.navState = &state;
        context.navigationController = &nav;
        context.operationPolicy = &policy;
        AutomationDispatcher dispatcher;
        AutomationCommands::registerKifuCommands(dispatcher, context);
        const QJsonObject params{{QStringLiteral("ply"), 0}};

        QObject owner;
        for (const auto refused : {AppActivityState::Activity::DuringGame,
                                   AppActivityState::Activity::DuringPositionEdit}) {
            const ActivityLease lease = activity.begin(refused, &owner);
            const QJsonObject response = call(dispatcher, QStringLiteral("kifu.goto"), params);
            QCOMPARE(response.value(QStringLiteral("error")).toObject().value(QStringLiteral("data")).toObject()
                         .value(QStringLiteral("slug")).toString(),
                     ErrorKinds::slug(ErrorKind::InvalidState));
            QCOMPARE(state.currentNode(), first);
        }
        // 検討中は移れる（検討は表示中の局面を追う）
        const ActivityLease consideration = activity.begin(AppActivityState::Activity::DuringConsideration, &owner);
        const QJsonObject response = call(dispatcher, QStringLiteral("kifu.goto"), params);
        QVERIFY2(!response.contains(QStringLiteral("error")), QJsonDocument(response).toJson().constData());
        QCOMPARE(state.currentNode(), tree.root());
    }

    /// モーダルのダイアログが開いている間は、棋譜を移らない（ダイアログが持っているノードと食い違う）
    void kifuGotoIsRefusedWhileAModalDialogIsOpen()
    {
        KifuBranchTree tree;
        tree.setRootSfen(QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1"));
        KifuBranchNode* first = TestTree::addMove(tree, tree.root(), ShogiMove(), QStringLiteral("▲７六歩(77)"),
                                                  QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/2P6/PP1PPPPPP/1B5R1/LNSGKGSNL w - 2"));
        KifuNavigationState state(&tree);
        KifuNavigationController nav(&state);
        state.setCurrentNode(first);
        AutomationContext context;
        context.branchTree = &tree;
        context.navState = &state;
        context.navigationController = &nav;
        AutomationDispatcher dispatcher;
        AutomationCommands::registerKifuCommands(dispatcher, context);

        QDialog dialog;
        dialog.setModal(true);
        dialog.show();
        QTRY_VERIFY(QApplication::activeModalWidget() == &dialog);
        const QJsonObject response = call(dispatcher, QStringLiteral("kifu.goto"), {{QStringLiteral("ply"), 0}});
        QCOMPARE(response.value(QStringLiteral("error")).toObject().value(QStringLiteral("data")).toObject()
                     .value(QStringLiteral("slug")).toString(),
                 ErrorKinds::slug(ErrorKind::InvalidState));
        QCOMPARE(state.currentNode(), first);
    }

    /// エンジンへのコマンドの欄とファイルの置き場所の欄は、非制限モードの書き込みでも使えない。
    /// また widget.text（describeWidgets）や adapter の読み取りからも除外される（V26 / S8）
    void forbiddenControlsRejectEvenSensitiveWrites()
    {
        QWidget root;
        auto* edit = new QLineEdit(QStringLiteral("/secret/path/engine"), &root);
        edit->setObjectName(QStringLiteral("forbiddenEdit"));
        AutomationMeta::setAccess(edit, AutomationMeta::Access::Forbidden);
        root.show();
        QVERIFY_THROWS_EXCEPTION(AutomationError, AutomationWidgets::requireInteractive(edit, false, true));

        QJsonObject obj;
        QVERIFY(!AutomationWidgetAdapters::describe(edit, 10, obj));
        const QJsonArray all = AutomationWidgets::describeWidgets(&root, QString(), 10);
        QVERIFY(all.isEmpty());
        const QJsonArray direct = AutomationWidgets::describeWidgets(&root, QStringLiteral("forbiddenEdit"), 10);
        QVERIFY(direct.isEmpty());
    }

    /// dialog.clickButton は未登録ボタンを走査しても AutomationSelectorRegistry へ新規採番しない
    void dialogClickButtonLookupIsNonDestructive()
    {
        QDialog dialog;
        dialog.setObjectName(QStringLiteral("testClickDialog"));
        QPushButton other(QStringLiteral("Other"), &dialog);
        auto* target = new QPushButton(QStringLiteral("Accept"), &dialog);
        target->setObjectName(QStringLiteral("acceptBtn"));
        dialog.show();

        AutomationContext context;
        AutomationDispatcher dispatcher;
        AutomationCommands::registerDialogCommands(dispatcher, context);
        const QJsonObject res = call(dispatcher, QStringLiteral("dialog.clickButton"),
                                     {{QStringLiteral("target"), QStringLiteral("testClickDialog")},
                                      {QStringLiteral("widget"), QStringLiteral("acceptBtn")},
                                      {QStringLiteral("index"), 0}});
        QVERIFY(!res.contains(QStringLiteral("error")));
        QVERIFY(AutomationSelectorRegistry::instance().existingSelector(&other).isEmpty());
        QVERIFY(AutomationSelectorRegistry::instance().existingSelector(target).isEmpty());
    }

    /// エンジン追加ボタン・実行ファイルの場所の指定し直しは Sensitive ではなく Forbidden として保護される（S8）
    void engineAddButtonIsForbidden()
    {
        EngineRegistrationDialog dialog;
        dialog.show();
        auto* addButton = dialog.findChild<QPushButton*>(QStringLiteral("addEngineButton"));
        QVERIFY(addButton);
        QCOMPARE(AutomationMeta::access(addButton), AutomationMeta::Access::Forbidden);
        QVERIFY_THROWS_EXCEPTION(AutomationError, AutomationWidgets::requireInteractive(addButton, false, true));
        // 実行ファイルの場所の指定し直しも、次に使うときに起動するファイルを決めるので同じく断る
        auto* relocate = dialog.findChild<QPushButton*>(QStringLiteral("relocateButton"));
        QVERIFY(relocate);
        QCOMPARE(AutomationMeta::access(relocate), AutomationMeta::Access::Forbidden);
    }

    /// AutomationSelectorRegistry は検索時に QObject を変更せず、破棄時に自動掃除する
    void selectorRegistryIsNonDestructiveAndCleansUp()
    {
        QWidget root;
        auto* named = new QLabel(QStringLiteral("hello"), &root);
        named->setObjectName(QStringLiteral("namedLabel"));
        auto unnamed = std::make_unique<QPushButton>(QStringLiteral("ok"), &root);

        // objectName 検索は未登録ウィジェットに動的プロパティやセレクタを付与しない
        QCOMPARE(AutomationWidgets::findWidget(&root, QStringLiteral("namedLabel")), named);
        QVERIFY(AutomationSelectorRegistry::instance().existingSelector(named).isEmpty());
        QVERIFY(AutomationSelectorRegistry::instance().existingSelector(unnamed.get()).isEmpty());
        QVERIFY(named->dynamicPropertyNames().isEmpty());

        // selector() で発行した ID は O(1) で逆引きでき、動的プロパティを増やさない
        const QString id = AutomationWidgets::selector(unnamed.get());
        QVERIFY(id.startsWith(QStringLiteral("@widget-")));
        QVERIFY(unnamed->dynamicPropertyNames().isEmpty());
        QCOMPARE(AutomationWidgets::findWidget(&root, id), unnamed.get());
        QCOMPARE(AutomationSelectorRegistry::instance().lookup(id), unnamed.get());

        // 破棄後はレジストリから自動除去される
        unnamed.reset();
        QCOMPARE(AutomationSelectorRegistry::instance().lookup(id), nullptr);
        QCOMPARE(AutomationWidgets::findWidget(&root, id), nullptr);
    }

    /// 通常の QGraphicsView は分岐ツリーとして誤認されず、明示タグ付きの BranchTreeView のみ対象になる
    void branchTreeAdapterRequiresExplicitTag()
    {
        QGraphicsView plainView;
        QJsonObject plainObj;
        QVERIFY(!AutomationWidgetAdapters::describe(&plainView, 10, plainObj));

        BranchTreeView branchView;
        QJsonObject branchObj;
        QVERIFY(AutomationWidgetAdapters::describe(&branchView, 10, branchObj));
        QVERIFY(branchObj.contains(QStringLiteral("nodes")));
    }

    /// mainwindow.ui の全 QAction が許可リストまたは明示的拒否リストのどちらか一方に必ず分類されていること
    void allMainWindowUiActionsAreExplicitlyClassified()
    {
        QFile uiFile(QStringLiteral(SOURCE_DIR "/src/app/mainwindow.ui"));
        QVERIFY2(uiFile.open(QIODevice::ReadOnly | QIODevice::Text), qPrintable(uiFile.fileName()));
        QSet<QString> uiActions;
        QXmlStreamReader xml(&uiFile);
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isStartElement() && xml.name() == QLatin1String("action")) {
                const QString name = xml.attributes().value(QLatin1String("name")).toString();
                if (!name.isEmpty()) uiActions.insert(name);
            }
        }
        QVERIFY(!xml.hasError());
        QCOMPARE(uiActions.size(), 81);

        const QSet<QString> deniedActions = {
            QStringLiteral("actionAboutQt"),
            QStringLiteral("actionOpenGuide"),
            QStringLiteral("actionOpenWebsite"),
            QStringLiteral("actionP2pGame"),
            QStringLiteral("actionQuit"),
            QStringLiteral("actionResetSettings"),
            QStringLiteral("actionSave"),
            QStringLiteral("actionSavedLayoutsPlaceholder"),
        };

        const QByteArray saved = qgetenv(AutomationActionPolicy::kP2pDocsLabVariable);
        qunsetenv(AutomationActionPolicy::kP2pDocsLabVariable);

        QMainWindow mainWindow;
        Ui::MainWindow ui;
        ui.setupUi(&mainWindow);
        MainWindowActionPolicy::apply(ui);

        QHash<QString, QAction*> actionByName;
        const QList<QAction*> directActions =
            mainWindow.findChildren<QAction*>(QString(), Qt::FindDirectChildrenOnly);
        for (QAction* action : directActions) {
            if (!action->objectName().isEmpty()) {
                actionByName.insert(action->objectName(), action);
            }
        }

        QSet<QString> allowedInUi;
        for (auto it = actionByName.constBegin(); it != actionByName.constEnd(); ++it) {
            if (!uiActions.contains(it.key())) continue;
            if (AutomationActionPolicy::isAllowed(it.value())) {
                allowedInUi.insert(it.key());
            }
        }

        // 許可と拒否の重複禁止
        const QSet<QString> overlap = allowedInUi & deniedActions;
        QVERIFY2(overlap.isEmpty(), qPrintable(QStringList(overlap.cbegin(), overlap.cend()).join(QStringLiteral(", "))));

        // mainwindow.ui の全アクションがいずれかに分類済みであること
        const QSet<QString> unclassified = uiActions - (allowedInUi | deniedActions);
        QVERIFY2(unclassified.isEmpty(),
                 qPrintable(QStringLiteral("Unclassified QAction(s) in mainwindow.ui: %1")
                                .arg(QStringList(unclassified.cbegin(), unclassified.cend()).join(QStringLiteral(", ")))));

        // 実際の判定結果も一致すること
        for (const QString& name : allowedInUi) {
            QVERIFY2(AutomationActionPolicy::isAllowed(actionByName.value(name)), qPrintable(name));
        }
        for (const QString& name : deniedActions) {
            QVERIFY2(actionByName.contains(name), qPrintable(name));
            QVERIFY2(!AutomationActionPolicy::isAllowed(actionByName.value(name)), qPrintable(name));
        }
        QCOMPARE(allowedInUi | deniedActions, uiActions);
        QCOMPARE(allowedInUi.size(), 73);

        // action.list / action.trigger も QAction メタデータと一致すること
        AutomationContext ctx;
        ctx.mainWindow = &mainWindow;
        AutomationDispatcher disp;
        AutomationCommands::registerActionCommands(disp, ctx);
        const QJsonObject listRes = call(disp, QStringLiteral("action.list"), {});
        QCOMPARE(listRes[QStringLiteral("result")].toObject()[QStringLiteral("actions")].toArray().size(), 73);
        const QJsonObject quitRes = call(disp, QStringLiteral("action.trigger"),
                                         {{QStringLiteral("name"), QStringLiteral("actionQuit")}});
        QCOMPARE(quitRes[QStringLiteral("error")].toObject()[QStringLiteral("code")].toInt(),
                 AutomationErrorCode::NotAllowed);

        if (saved.isNull()) qunsetenv(AutomationActionPolicy::kP2pDocsLabVariable);
        else qputenv(AutomationActionPolicy::kP2pDocsLabVariable, saved);
    }

    /// 浮動ドック内の MenuButtonWidget や未タグ QAction でも実行可否が正しく強制される
    void floatingMenuButtonAndUntaggedActionEnforcePolicy()
    {
        QMainWindow mainWindow;
        Ui::MainWindow ui;
        ui.setupUi(&mainWindow);
        MainWindowActionPolicy::apply(ui);

        // MainWindow とは別トップレベル（浮動ドック相当）にボタンを配置しても QAction 紐付けが効く
        QDialog floatingDock;
        MenuButtonWidget allowedBtn(ui.actionFlipBoard, &floatingDock);
        MenuButtonWidget deniedBtn(ui.actionQuit, &floatingDock);
        auto* untaggedAction = new QAction(QStringLiteral("Untagged"), &mainWindow);
        untaggedAction->setObjectName(QStringLiteral("actionCustomUntagged"));
        MenuButtonWidget untaggedBtn(untaggedAction, &floatingDock);
        auto* nameOnlyBtn = new QPushButton(QStringLiteral("NameOnly"), &floatingDock);
        AutomationMeta::bindActionName(nameOnlyBtn, QStringLiteral("actionFlipBoard"));
        floatingDock.show();

        auto* allowedMain = allowedBtn.findChild<QPushButton*>();
        auto* deniedMain = deniedBtn.findChild<QPushButton*>();
        auto* untaggedMain = untaggedBtn.findChild<QPushButton*>();
        QVERIFY(allowedMain && deniedMain && untaggedMain);

        AutomationWidgets::requireInteractive(allowedMain);
        QVERIFY_THROWS_EXCEPTION(AutomationError, AutomationWidgets::requireInteractive(deniedMain));
        QVERIFY_THROWS_EXCEPTION(AutomationError, AutomationWidgets::requireInteractive(untaggedMain));
        // QAction 紐付けが無い名前のみのボタンもフェイルクローズで拒否される
        QVERIFY_THROWS_EXCEPTION(AutomationError, AutomationWidgets::requireInteractive(nameOnlyBtn));
        QVERIFY(!AutomationActionPolicy::isAllowed(nullptr));
        QVERIFY(!AutomationActionPolicy::isAllowed(untaggedAction));

        // パネル内ローカル編集ボタン（無名 defaultAction）は許可され、名前付き拒否アクションの QToolButton は拒否される
        auto* localAction = new QAction(QStringLiteral("Undo"), &floatingDock);
        auto* localToolBtn = new QToolButton(&floatingDock);
        localToolBtn->setDefaultAction(localAction);
        localToolBtn->show();
        AutomationWidgets::requireInteractive(localToolBtn);

        auto* deniedToolBtn = new QToolButton(&floatingDock);
        deniedToolBtn->setDefaultAction(ui.actionSave);
        deniedToolBtn->show();
        QVERIFY_THROWS_EXCEPTION(AutomationError, AutomationWidgets::requireInteractive(deniedToolBtn));
    }

    void manuallyRevealedPasswordRemainsPrivate()
    {
        QMainWindow main;
        CsaGameDialog dialog(&main);
        auto* password = dialog.findChild<QLineEdit*>(QStringLiteral("lineEditPassword"));
        auto* reveal = dialog.findChild<QCheckBox*>(QStringLiteral("checkBoxShowPassword"));
        QVERIFY(password);
        QVERIFY(reveal);
        password->setText(QStringLiteral("audit-secret"));
        dialog.show();
        reveal->setChecked(true); // A user may reveal it locally; RPC still must not expose it.
        QCOMPARE(password->echoMode(), QLineEdit::Normal);
        AutomationContext context;
        context.mainWindow = &main;
        AutomationDispatcher dispatcher;
        AutomationCommands::registerScreenshotCommands(dispatcher, context);
        AutomationCommands::registerWidgetCommands(dispatcher, context);
        const QString target = AutomationWidgets::selector(&dialog);
        const auto text = call(dispatcher, QStringLiteral("widget.text"),
            {{QStringLiteral("target"), target}, {QStringLiteral("widget"), QStringLiteral("lineEditPassword")}});
        QVERIFY(!text.contains(QStringLiteral("error")));
        QCOMPARE(text[QStringLiteral("result")].toObject()[QStringLiteral("widgets")].toArray().first()
                     .toObject()[QStringLiteral("text")].toString(), QStringLiteral("*****"));
        const auto screenshot = call(dispatcher, QStringLiteral("screenshot.capture"),
            {{QStringLiteral("target"), target}, {QStringLiteral("output_dir"), m_config.path()}});
        QCOMPARE(screenshot[QStringLiteral("error")].toObject()[QStringLiteral("code")].toInt(),
                 AutomationErrorCode::NotAllowed);
        const auto click = call(dispatcher, QStringLiteral("widget.click"),
            {{QStringLiteral("target"), target}, {QStringLiteral("widget"), QStringLiteral("checkBoxShowPassword")}});
        QCOMPARE(click[QStringLiteral("error")].toObject()[QStringLiteral("code")].toInt(),
                 AutomationErrorCode::NotAllowed);
    }

    void passwordAcceptsWriteOnlyInput()
    {
        QMainWindow main;
        CsaGameDialog dialog(&main);
        dialog.show();
        auto* password = dialog.findChild<QLineEdit*>(QStringLiteral("lineEditPassword"));
        QVERIFY(password);
        AutomationContext context;
        context.mainWindow = &main;
        AutomationDispatcher dispatcher;
        AutomationCommands::registerWidgetCommands(dispatcher, context);
        const auto response = call(dispatcher, QStringLiteral("widget.setValue"),
            {{QStringLiteral("target"), AutomationWidgets::selector(&dialog)},
             {QStringLiteral("widget"), QStringLiteral("lineEditPassword")},
             {QStringLiteral("value"), QStringLiteral("audit-secret")}});
        QVERIFY(!response.contains(QStringLiteral("error")));
        QVERIFY(!QJsonDocument(response).toJson().contains("audit-secret"));
        QTRY_COMPARE(password->text(), QStringLiteral("audit-secret"));
        QCOMPARE(password->echoMode(), QLineEdit::Password);
    }

    void tlsSettingDefaultsAndRoundTrips()
    {
        NetworkSettings::csaUseTls.remove();
        QVERIFY(!NetworkSettings::csaUseTls());
        CsaGameDialog local;
        QVERIFY(!(local.selection().start.transport == CsaClient::Transport::Tls));
        auto* transport = local.findChild<QComboBox*>(QStringLiteral("comboBoxTransport"));
        auto* warning = local.findChild<QLabel*>(QStringLiteral("labelPlaintextWarning"));
        QVERIFY(transport);
        QVERIFY(warning);
        QCOMPARE(transport->currentIndex(), 0);
        QVERIFY(!warning->isHidden());
        transport->setCurrentIndex(1);
        QVERIFY((local.selection().start.transport == CsaClient::Transport::Tls));
        QVERIFY(warning->isHidden());
        transport->setCurrentIndex(0);
        QVERIFY(!(local.selection().start.transport == CsaClient::Transport::Tls));
        QVERIFY(!warning->isHidden());
        NetworkSettings::csaUseTls.set(true);
        CsaGameDialog tls;
        QVERIFY((tls.selection().start.transport == CsaClient::Transport::Tls));
    }

    /// P2P対局は、ガイドの画像を撮るためのビルド（ENABLE_P2P_DOCS_AUTOMATION）だけ自動化 API から操作できる。
    /// ふだんのビルドでは、ローカルのソケットから招待・対局・確定を始めさせないので、P2P対局のメニュー項目を
    /// 許可リストに入れない（--automation のときに P2P対局の部品を作らないのも allowsP2pPlay で決める）
    void p2pPlayIsDrivableOnlyInTheDocsBuild()
    {
        // 撮影の環境だと明示しないときは、撮影用のビルドでも操作できない（誤って配ったビルドを、ふだんの起動で
        // 動かさない。監査 2026-11-13 I-e）
        QMainWindow mainWindow;
        Ui::MainWindow ui;
        ui.setupUi(&mainWindow);
        MainWindowActionPolicy::apply(ui);

        const QByteArray saved = qgetenv(AutomationActionPolicy::kP2pDocsLabVariable);
        qunsetenv(AutomationActionPolicy::kP2pDocsLabVariable);
        QVERIFY(!AutomationActionPolicy::allowsP2pPlay());
        QVERIFY(!AutomationActionPolicy::isAllowed(ui.actionP2pGame));
        qputenv(AutomationActionPolicy::kP2pDocsLabVariable, "1");
#ifdef SBQ_P2P_DOCS_AUTOMATION
        QVERIFY(AutomationActionPolicy::allowsP2pPlay());
        QVERIFY(AutomationActionPolicy::isAllowed(ui.actionP2pGame));
#else
        // ふだんのビルドでは、環境変数があっても操作できない
        QVERIFY(!AutomationActionPolicy::allowsP2pPlay());
        QVERIFY(!AutomationActionPolicy::isAllowed(ui.actionP2pGame));
#endif
        if (saved.isNull()) qunsetenv(AutomationActionPolicy::kP2pDocsLabVariable);
        else qputenv(AutomationActionPolicy::kP2pDocsLabVariable, saved);
    }

    /// 制限モードの自動化 API は app / position / kifu / coach.context のみを公開する（監査 2026-12-06 M15）
    void restrictedRegistrationExposesOnlySafeNamespaces()
    {
        AutomationContext context;
        AutomationDispatcher dispatcher;
        AutomationCommands::registerRestricted(dispatcher, context);
        const QStringList methods = dispatcher.methodNames();
        QVERIFY(methods.contains(QStringLiteral("app.state")));
        QVERIFY(methods.contains(QStringLiteral("coach.context")));
        QVERIFY(methods.contains(QStringLiteral("position.get")));
        QVERIFY(methods.contains(QStringLiteral("kifu.load")));
        QVERIFY(!methods.contains(QStringLiteral("action.trigger")));
        QVERIFY(!methods.contains(QStringLiteral("widget.text")));
        QVERIFY(!methods.contains(QStringLiteral("board.click")));
        QVERIFY(!methods.contains(QStringLiteral("dock.configure")));
        QVERIFY(!methods.contains(QStringLiteral("dialog.list")));
        QVERIFY(!methods.contains(QStringLiteral("screenshot.capture")));
        QVERIFY(!methods.contains(QStringLiteral("ui.interaction")));
        QCOMPARE(methods.size(), 11);

        // coachSnapshot フック未設定時は unavailable を返す
        const QJsonObject coachRes = call(dispatcher, QStringLiteral("coach.context"), {}).value(QStringLiteral("result")).toObject();
        QCOMPARE(coachRes.value(QStringLiteral("can_coach")).toBool(), false);
        QCOMPARE(coachRes.value(QStringLiteral("open")).toBool(), false);
        QCOMPARE(coachRes.value(QStringLiteral("state")).toString(), QStringLiteral("unavailable"));
    }

    /// describeWidgets と menu.items は別ウィンドウ所属のウィジェットを返さない（監査 2026-12-06 A4）
    void crossWindowSelectorsAreRejected()
    {
        QMainWindow main;
        QDialog other;
        auto* otherLabel = new QLabel(QStringLiteral("secret-in-other"), &other);
        otherLabel->setObjectName(QStringLiteral("otherLabel"));
        auto* otherMenu = new QMenu(&other);
        otherMenu->addAction(QStringLiteral("OtherAction"));
        main.show();
        other.show();

        const QString labelSel = AutomationWidgets::selector(otherLabel);
        QVERIFY(AutomationWidgets::describeWidgets(&main, labelSel, 10).isEmpty());

        AutomationContext context;
        context.mainWindow = &main;
        AutomationDispatcher dispatcher;
        AutomationCommands::registerMenuCommands(dispatcher, context);
        const QJsonObject res = call(dispatcher, QStringLiteral("menu.items"),
                                     {{QStringLiteral("target"), QStringLiteral("main")},
                                      {QStringLiteral("widget"), AutomationWidgets::selector(otherMenu)}});
        QVERIFY(res.contains(QStringLiteral("error")));
    }

    /// CsaGameDialog は reject / refreshChoices / clearPassword でパスワードと表示状態を消去する（監査 2026-12-06 L2）
    void csaDialogClearsPasswordOnRejectAndRefresh()
    {
        CsaGameDialog dialog;
        auto* password = dialog.findChild<QLineEdit*>(QStringLiteral("lineEditPassword"));
        auto* reveal = dialog.findChild<QCheckBox*>(QStringLiteral("checkBoxShowPassword"));
        QVERIFY(password && reveal);

        password->setText(QStringLiteral("secret-1"));
        reveal->setChecked(true);
        dialog.reject();
        QVERIFY(password->text().isEmpty());
        QVERIFY(!reveal->isChecked());
        QCOMPARE(password->echoMode(), QLineEdit::Password);

        password->setText(QStringLiteral("secret-2"));
        reveal->setChecked(true);
        dialog.refreshChoices();
        QVERIFY(password->text().isEmpty());
        QVERIFY(!reveal->isChecked());
        QCOMPARE(password->echoMode(), QLineEdit::Password);
    }

    /// 制限モード app.state は棋譜フルパスをファイル名のみへ縮退し、開いているダイアログ一覧を露出しない（監査 2026-12-10 H10）
    void restrictedAppStateRedactsKifuPathAndDialogs()
    {
        QMainWindow main;
        QDialog secretDialog(&main);
        secretDialog.setWindowTitle(QStringLiteral("Private Dialog Title"));
        main.show();
        secretDialog.show();

        KifuDocument doc;
        doc.markSaved(QStringLiteral("/home/secret-user/private/game.kif"));

        AutomationContext context;
        context.mainWindow = &main;
        context.document = &doc;
        AutomationDispatcher dispatcher;
        AutomationCommands::registerRestricted(dispatcher, context);

        const QJsonObject res = call(dispatcher, QStringLiteral("app.state"), {});
        QVERIFY(!res.contains(QStringLiteral("error")));
        const QJsonObject result = res.value(QStringLiteral("result")).toObject();
        QCOMPARE(result.value(QStringLiteral("kifu_file")).toString(), QStringLiteral("game.kif"));
        QVERIFY(result.value(QStringLiteral("dialogs")).toArray().isEmpty());
    }

    /// Forbidden/Sensitive の祖先継承・QPlainTextEdit マスク・EngineRegistrationDialog 保護（監査 2026-12-10 M8 / L6）
    void ancestorForbiddenAndPlainTextEditSensitiveAreEnforced()
    {
        QWidget root;
        auto* forbiddenBox = new QWidget(&root);
        AutomationMeta::setAccess(forbiddenBox, AutomationMeta::Access::Forbidden);
        auto* childEdit = new QLineEdit(QStringLiteral("/secret/nested/path"), forbiddenBox);
        childEdit->setObjectName(QStringLiteral("nestedChildEdit"));

        auto* sensitivePlain = new QPlainTextEdit(QStringLiteral("invite-secret-token"), &root);
        sensitivePlain->setObjectName(QStringLiteral("sensitivePlain"));
        AutomationMeta::setAccess(sensitivePlain, AutomationMeta::Access::Sensitive);
        root.show();

        QVERIFY(AutomationWidgets::isForbidden(childEdit));
        QVERIFY_THROWS_EXCEPTION(AutomationError, AutomationWidgets::requireInteractive(childEdit, false, true));
        QJsonObject childObj;
        QVERIFY(!AutomationWidgetAdapters::describe(childEdit, 10, childObj));

        QJsonObject plainObj;
        QVERIFY(AutomationWidgetAdapters::describe(sensitivePlain, 10, plainObj));
        QCOMPARE(plainObj.value(QStringLiteral("text")).toString(), QStringLiteral("*****"));

        // M8: EngineRegistrationDialog のパス欄/コピーボタンは Forbidden、名前/作者ラベルは PlainText
        EngineRegistrationDialog regDialog;
        auto* pathEdit = regDialog.findChild<QLineEdit*>(QStringLiteral("enginePathEdit"));
        auto* copyBtn = regDialog.findChild<QPushButton*>(QStringLiteral("copyPathButton"));
        auto* nameLabel = regDialog.findChild<QLabel*>(QStringLiteral("engineNameLabel"));
        auto* authorLabel = regDialog.findChild<QLabel*>(QStringLiteral("engineAuthorLabel"));
        QVERIFY(pathEdit && copyBtn && nameLabel && authorLabel);
        QVERIFY(AutomationWidgets::isForbidden(pathEdit));
        QVERIFY(AutomationWidgets::isForbidden(copyBtn));
        QCOMPARE(nameLabel->textFormat(), Qt::PlainText);
        QCOMPARE(authorLabel->textFormat(), Qt::PlainText);
    }

    /// PathPolicy は末尾スラッシュ付きシンボリックリンク・..・Windows UNC・COM0/LPT0 を拒否する（監査 2026-12-10 M2 / M18）
    void pathPolicyRejectsTrailingSlashSymlinkUncAndReservedNames()
    {
        QVERIFY(PathPolicy::isWindowsReservedName(QStringLiteral("COM0")));
        QVERIFY(PathPolicy::isWindowsReservedName(QStringLiteral("LPT0")));
        QVERIFY(PathPolicy::hasUnsafeSyntax(QStringLiteral("\\\\evil-host\\share\\game.kif")));
        QVERIFY(PathPolicy::hasUnsafeSyntax(QStringLiteral("//evil-host/share/game.kif")));
        QVERIFY(PathPolicy::hasUnsafeSyntax(QStringLiteral("/\\evil-host\\share\\game.kif")));
        QVERIFY(PathPolicy::hasUnsafeSyntax(QStringLiteral("\\/evil-host/share/game.kif")));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(PathPolicy::checkExistingDirectory(dir.path() + QStringLiteral("/../") + QFileInfo(dir.path()).fileName(),
                                                   QStringLiteral("dir")).has_value());
#ifdef Q_OS_UNIX
        const QString realSub = dir.filePath(QStringLiteral("real"));
        QVERIFY(QDir().mkpath(realSub));
        const QString linkSub = dir.filePath(QStringLiteral("link"));
        QVERIFY(QFile::link(realSub, linkSub));
        QVERIFY(PathPolicy::checkExistingDirectory(linkSub, QStringLiteral("dir"), true).has_value());
        QVERIFY(PathPolicy::checkExistingDirectory(linkSub + QLatin1Char('/'), QStringLiteral("dir"), true).has_value());
        QVERIFY(PathPolicy::checkExistingDirectory(linkSub + QStringLiteral("/."), QStringLiteral("dir"), true).has_value());
#endif
    }

    /// screenshot.capture は Sensitive 属性付きの可視 QLabel / QPlainTextEdit も拒否する
    void screenshotRefusesRevealedSensitiveLabelAndPlainTextEdit()
    {
        QMainWindow main;
        AutomationContext context;
        context.mainWindow = &main;
        AutomationDispatcher dispatcher;
        AutomationCommands::registerScreenshotCommands(dispatcher, context);

        {
            QDialog dlg(&main);
            auto* label = new QLabel(QStringLiteral("p2p-invite-secret"), &dlg);
            AutomationMeta::setAccess(label, AutomationMeta::Access::Sensitive);
            dlg.show();
            const QString target = AutomationWidgets::selector(&dlg);
            const auto res = call(dispatcher, QStringLiteral("screenshot.capture"),
                                  {{QStringLiteral("target"), target},
                                   {QStringLiteral("output_dir"), m_config.path()}});
            QCOMPARE(res[QStringLiteral("error")].toObject()[QStringLiteral("code")].toInt(),
                     AutomationErrorCode::NotAllowed);
        }

        {
            QDialog dlg(&main);
            auto* plain = new QPlainTextEdit(QStringLiteral("p2p-secret-blob"), &dlg);
            AutomationMeta::setAccess(plain, AutomationMeta::Access::Sensitive);
            dlg.show();
            const QString target = AutomationWidgets::selector(&dlg);
            const auto res = call(dispatcher, QStringLiteral("screenshot.capture"),
                                  {{QStringLiteral("target"), target},
                                   {QStringLiteral("output_dir"), m_config.path()}});
            QCOMPARE(res[QStringLiteral("error")].toObject()[QStringLiteral("code")].toInt(),
                     AutomationErrorCode::NotAllowed);
        }

        // L-5: PasswordEchoOnEdit の機密 QLineEdit も平文表示と同等に拒否する
        {
            QDialog dlg(&main);
            auto* edit = new QLineEdit(QStringLiteral("temp-secret"), &dlg);
            edit->setEchoMode(QLineEdit::PasswordEchoOnEdit);
            AutomationMeta::setAccess(edit, AutomationMeta::Access::Sensitive);
            dlg.show();
            const QString target = AutomationWidgets::selector(&dlg);
            const auto res = call(dispatcher, QStringLiteral("screenshot.capture"),
                                  {{QStringLiteral("target"), target},
                                   {QStringLiteral("output_dir"), m_config.path()}});
            QCOMPARE(res[QStringLiteral("error")].toObject()[QStringLiteral("code")].toInt(),
                     AutomationErrorCode::NotAllowed);
        }
    }

    /// L-5: ディレクトリ参照ボタンは Forbidden として保護される
    void directoryBrowseButtonsAreForbidden()
    {
        CsaGameDialog csaDialog;
        auto* csaBrowse = csaDialog.findChild<QPushButton*>(QStringLiteral("pushButtonAutoSaveDir"));
        QVERIFY(csaBrowse);
        QCOMPARE(AutomationMeta::access(csaBrowse), AutomationMeta::Access::Forbidden);

        StartGameDialog startDialog;
        auto* startBrowse = startDialog.findChild<QPushButton*>(QStringLiteral("pushButtonSelectKifuDir"));
        QVERIFY(startBrowse);
        QCOMPARE(AutomationMeta::access(startBrowse), AutomationMeta::Access::Forbidden);
    }

    /// L-2: OutputPath::check と AutomationServer::listen は '..' セグメントと symlink 親ディレクトリを拒否する
    void outputPathAndSocketRejectDotDotAndSymlinkParent()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(OutputPath::check(dir.path() + QStringLiteral("/../escape.kif"), true, QStringLiteral("--overwrite")).has_value());
        const auto inputDotDot = InputPath::check(dir.path() + QStringLiteral("/../escape.kif"));
        QVERIFY(inputDotDot.has_value());
        QCOMPARE(inputDotDot->kind, ErrorKind::InvalidArgument);

        AutomationServer server;
        QString err;
        QVERIFY(!server.listen(dir.path() + QStringLiteral("/../escape.sock"), &err));
        QVERIFY(err.contains(QStringLiteral("..")));
        QVERIFY(!server.listen(QStringLiteral("//server/share/escape.sock"), &err));

#ifdef Q_OS_UNIX
        const QString realSub = dir.filePath(QStringLiteral("real"));
        const QString realNested = realSub + QStringLiteral("/nested");
        QVERIFY(QDir().mkpath(realNested));
        const QString linkSub = dir.filePath(QStringLiteral("link"));
        QVERIFY(QFile::link(realSub, linkSub));
        const auto parentLinkErr = OutputPath::check(linkSub + QStringLiteral("/game.kif"), true, QStringLiteral("--overwrite"));
        QVERIFY(parentLinkErr.has_value());
        QCOMPARE(parentLinkErr->kind, ErrorKind::InvalidArgument);
        // 中間祖先ディレクトリが symlink の場合も拒否する（監査 2026-12-18 H10）
        const auto ancestorLinkErr =
            OutputPath::check(linkSub + QStringLiteral("/nested/game.kif"), true, QStringLiteral("--overwrite"));
        QVERIFY(ancestorLinkErr.has_value());
        QCOMPARE(ancestorLinkErr->kind, ErrorKind::InvalidArgument);
        const auto dirAncestorErr = PathPolicy::checkExistingDirectory(
            linkSub + QStringLiteral("/nested"), QStringLiteral("output_dir"), true);
        QVERIFY(dirAncestorErr.has_value());
        QCOMPARE(dirAncestorErr->kind, ErrorKind::InvalidArgument);
#endif
    }

    /// H-1: app.version は restricted フラグを返し、kifu.save の export_only は非制限でも保存先を変更しない
    void appVersionReportsRestrictedMode()
    {
        AutomationContext context;
        AutomationDispatcher restrictedDisp;
        AutomationCommands::registerRestricted(restrictedDisp, context);
        const QJsonObject rRes = call(restrictedDisp, QStringLiteral("app.version"), {});
        QCOMPARE(rRes[QStringLiteral("result")].toObject()[QStringLiteral("restricted")].toBool(), true);

        AutomationDispatcher fullDisp;
        AutomationCommands::registerAll(fullDisp, context);
        const QJsonObject fRes = call(fullDisp, QStringLiteral("app.version"), {});
        QCOMPARE(fRes[QStringLiteral("result")].toObject()[QStringLiteral("restricted")].toBool(), false);
    }

    /// 読取専用 kifu.get(format="kif") が未確定編集を commitAll() しない（監査 2026-12-18 H6）
    void kifuGetDoesNotCommitPendingEdits()
    {
        KifuBranchTree tree;
        KifuDocument doc(&tree);
        doc.startNew(SfenUtils::hirateSfen());
        PendingDocumentEditors pending;
        int commitCount = 0;
        QObject owner;
        pending.add(&owner, [&commitCount]() { ++commitCount; }, []() { return true; });

        KifuLoader loader(&doc);
        KifuFileController::Deps fileDeps;
        fileDeps.document = &doc;
        fileDeps.loader = &loader;
        fileDeps.pendingEditors = &pending;
        KifuFileController fileCtrl(fileDeps);

        AutomationContext context;
        context.document = &doc;
        context.branchTree = &tree;
        context.kifuFileController = &fileCtrl;
        AutomationDispatcher disp;
        AutomationCommands::registerKifuCommands(disp, context);

        const QJsonObject res = call(disp, QStringLiteral("kifu.get"), {{QStringLiteral("format"), QStringLiteral("kif")}});
        QVERIFY(res.contains(QStringLiteral("result")));
        QCOMPARE(commitCount, 0);
        QVERIFY(pending.hasPendingEdits());
    }

    /// writePlainText（QPlainTextEdit / QTextEdit）は kMaxPlainTextLength まで許可し、上限+1 を拒否する
    void writePlainTextEnforcesLengthLimit()
    {
        const qsizetype maxLen = AutomationWidgetAdapters::Detail::kMaxPlainTextLength;
        const QString atLimit(maxLen, QLatin1Char('a'));
        const QString overLimit(maxLen + 1, QLatin1Char('a'));

        QPlainTextEdit plainEdit;
        const auto okPlain = AutomationWidgetAdapters::writer(&plainEdit, {{QStringLiteral("value"), atLimit}});
        okPlain();
        QCOMPARE(plainEdit.toPlainText().size(), maxLen);

        bool plainRejected = false;
        try {
            const auto ignored = AutomationWidgetAdapters::writer(&plainEdit, {{QStringLiteral("value"), overLimit}});
            Q_UNUSED(ignored);
        } catch (const AutomationError& err) {
            plainRejected = true;
            QCOMPARE(err.kind(), ErrorKind::InvalidArgument);
        }
        QVERIFY(plainRejected);

        QTextEdit richEdit;
        const auto okRich = AutomationWidgetAdapters::writer(&richEdit, {{QStringLiteral("value"), atLimit}});
        okRich();
        QCOMPARE(richEdit.toPlainText().size(), maxLen);

        bool richRejected = false;
        try {
            const auto ignored = AutomationWidgetAdapters::writer(&richEdit, {{QStringLiteral("value"), overLimit}});
            Q_UNUSED(ignored);
        } catch (const AutomationError& err) {
            richRejected = true;
            QCOMPARE(err.kind(), ErrorKind::InvalidArgument);
        }
        QVERIFY(richRejected);
    }

    /// M4: CSA 生コマンド入力・EvalWeights・自動保存ディレクトリ欄・SFEN ファイル選択ボタンが Forbidden であること
    void audit20261218ControlsAreForbidden()
    {
        CsaLogPanel csaLog;
        auto* csaInput = csaLog.findChild<QLineEdit*>(QStringLiteral("csaCommandInput"));
        auto* csaSend = csaLog.findChild<QPushButton*>(QStringLiteral("csaSendButton"));
        QVERIFY(csaInput && csaSend);
        QCOMPARE(AutomationMeta::access(csaInput), AutomationMeta::Access::Forbidden);
        QCOMPARE(AutomationMeta::access(csaSend), AutomationMeta::Access::Forbidden);

        StartGameDialog startDialog;
        auto* kifuDir = startDialog.findChild<QLineEdit*>(QStringLiteral("lineEditKifuSaveDir"));
        QVERIFY(kifuDir);
        QCOMPARE(AutomationMeta::access(kifuDir), AutomationMeta::Access::Forbidden);

        CsaGameDialog csaDialog;
        auto* csaAutoSaveDir = csaDialog.findChild<QLineEdit*>(QStringLiteral("lineEditAutoSaveDir"));
        QVERIFY(csaAutoSaveDir);
        QCOMPARE(AutomationMeta::access(csaAutoSaveDir), AutomationMeta::Access::Forbidden);

        SfenCollectionDialog sfenDialog;
        auto* sfenOpenBtn = sfenDialog.findChild<QPushButton*>(QStringLiteral("sfenOpenFileButton"));
        QVERIFY(sfenOpenBtn);
        QCOMPARE(AutomationMeta::access(sfenOpenBtn), AutomationMeta::Access::Forbidden);

        EngineOption evalWeightsFilename{QStringLiteral("EvalWeights"), QStringLiteral("filename"),
                                         QStringLiteral("<empty>"), {}, {}, QStringLiteral("<empty>"), {}};
        EngineOption evalWeightsString{QStringLiteral("EvalWeights"), QStringLiteral("string"),
                                       QStringLiteral("<empty>"), {}, {}, QStringLiteral("<empty>"), {}};
        QVERIFY(EngineSettingsOptionHandler::isPathOption(evalWeightsFilename));
        QVERIFY(EngineSettingsOptionHandler::isPathOption(evalWeightsString));
    }
};

QTEST_MAIN(TestAutomationSecurity)
#include "tst_automation_security.moc"
