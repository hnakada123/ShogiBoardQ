/// @file tst_automation_dispatcher.cpp
/// @brief AutomationDispatcher（JSON-RPC 2.0 解析・メソッド表）のユニットテスト

#include <QtTest>

#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QPointer>
#include <QTemporaryDir>

#include "automationdispatcher.h"
#include "automationserver.h"
#include "automationcommands.h"
#include "automationinteractions.h"
#include "automationparams.h"

class TestAutomationDispatcher : public QObject
{
    Q_OBJECT

private:
    static QJsonObject parse(const QByteArray& response)
    {
        return QJsonDocument::fromJson(response).object();
    }

    static int errorCode(const QJsonObject& response)
    {
        return response.value(QStringLiteral("error")).toObject().value(QStringLiteral("code")).toInt();
    }

    static OperationSpec emptySpec(const QString& name)
    {
        return {name, QString(), {}, {}, {}};
    }

    static AutomationDispatcher makeDispatcher()
    {
        AutomationDispatcher dispatcher;
        dispatcher.registerMethod(
            {QStringLiteral("echo"), QString(), {ParamSpecs::string(QStringLiteral("k"), QString())}, {}, {}},
            [](const QJsonObject& params) {
                return QJsonValue(params);
            });
        dispatcher.registerMethod(
            {QStringLiteral("add"), QString(),
             {ParamSpecs::integer(QStringLiteral("a"), QString(), -1000, 1000).require(),
              ParamSpecs::integer(QStringLiteral("b"), QString(), -1000, 1000).withDefault(0)},
             {}, {}},
            [](const QJsonObject& params) {
                const int a = AutomationParams::requireInt(params, QStringLiteral("a"), -1000, 1000);
                const int b = AutomationParams::optionalInt(params, QStringLiteral("b"), 0, -1000, 1000);
                return QJsonValue(a + b);
            });
        dispatcher.registerMethod(emptySpec(QStringLiteral("fail")), [](const QJsonObject&) -> QJsonValue {
            throw AutomationError(ErrorKind::NotAllowed, QStringLiteral("nope"), QStringLiteral("try something else"));
        });
        dispatcher.registerMethod(emptySpec(QStringLiteral("crash")), [](const QJsonObject&) -> QJsonValue {
            throw std::runtime_error("boom");
        });
        return dispatcher;
    }

    QTemporaryDir m_config;

    /// サーバー側の接続ソケット（QLocalServer の子）の数
    static qsizetype serverSocketCount(const AutomationServer& server)
    {
        return server.findChildren<QLocalSocket*>().size();
    }

    static QByteArray request(const QString& socketPath, const QByteArray& line)
    {
        QLocalSocket client;
        client.connectToServer(socketPath);
        if (!client.waitForConnected(3000)) return QByteArray();
        client.write(line);
        client.flush();
        QByteArray response;
        QElapsedTimer timer;
        timer.start();
        while (!response.endsWith('\n') && timer.elapsed() < 3000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            response += client.readAll();
        }
        return response;
    }

private slots:
    void initTestCase()
    {
        // listen() が書くエンドポイント情報をユーザーの設定ディレクトリに作らない
        QVERIFY(m_config.isValid());
        qputenv("XDG_CONFIG_HOME", m_config.path().toUtf8());
        qputenv("SHOGIBOARDQ_CONFIG_HOME", m_config.path().toUtf8());
    }

    /// ハンドラの実行中（入れ子のイベントループ）に届いた別の要求は実行せず -32002 を返す
    void requestDuringRunningHandlerIsRejected()
    {
        AutomationDispatcher dispatcher;
        QByteArray nestedResponse;
        bool pingRan = false;
        dispatcher.registerMethod(emptySpec(QStringLiteral("ping")), [&](const QJsonObject&) {
            pingRan = true;
            return QJsonValue(QStringLiteral("pong"));
        });
        dispatcher.registerMethod(emptySpec(QStringLiteral("outer")), [&](const QJsonObject&) {
            nestedResponse = dispatcher.handleLine(R"({"jsonrpc":"2.0","id":2,"method":"ping"})");
            return QJsonValue(true);
        });
        const QJsonObject outer = parse(dispatcher.handleLine(R"({"jsonrpc":"2.0","id":1,"method":"outer"})"));
        QCOMPARE(outer.value(QStringLiteral("result")).toBool(), true);
        QVERIFY(!pingRan);
        const QJsonObject nested = parse(nestedResponse);
        QCOMPARE(nested.value(QStringLiteral("error")).toObject().value(QStringLiteral("code")).toInt(), -32002);
        // 実行中でなければ通常どおり処理する
        const QJsonObject ping = parse(dispatcher.handleLine(R"({"jsonrpc":"2.0","id":3,"method":"ping"})"));
        QCOMPARE(ping.value(QStringLiteral("result")).toString(), QStringLiteral("pong"));
    }

    /// ダイアログ表示中（入れ子のイベントループ）にクライアントが切断しても、
    /// 処理中の接続を入れ子のループで削除せず（readyRead を通知中の Qt が削除済みの
    /// ソケットに触れないように）、ハンドラが戻ってから削除し、以後の接続を受け付けられる。
    void clientDisconnectDuringNestedLoopIsSafe()
    {
        QTemporaryDir dir(QDir::tempPath() + QStringLiteral("/sbq-XXXXXX"));
        QVERIFY(dir.isValid());
        const QString socketPath = dir.filePath(QStringLiteral("a.sock"));

        AutomationServer server;
        QPointer<QLocalSocket> client = new QLocalSocket(this);
        bool handled = false;
        bool socketKeptDuringHandler = false;
        server.dispatcher().registerMethod(emptySpec(QStringLiteral("nested")), [&](const QJsonObject&) {
            client->abort();
            // 切断を受け取るまで入れ子のイベントループを回す（削除の予約も処理させる）
            QElapsedTimer timer;
            timer.start();
            while (timer.elapsed() < 1000) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
                QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            }
            socketKeptDuringHandler = serverSocketCount(server) > 0;
            handled = true;
            return QJsonValue(true);
        });
        server.dispatcher().registerMethod(emptySpec(QStringLiteral("ping")), [](const QJsonObject&) {
            return QJsonValue(QStringLiteral("pong"));
        });
        QString error;
        QVERIFY2(server.listen(socketPath, &error), qPrintable(error));

        client->connectToServer(socketPath);
        QVERIFY(client->waitForConnected(3000));
        // 2行目は切断後に処理されてはならない
        client->write(R"({"jsonrpc":"2.0","id":1,"method":"nested"})" "\n"
                      R"({"jsonrpc":"2.0","id":2,"method":"nested"})" "\n");
        client->flush();
        QTRY_VERIFY_WITH_TIMEOUT(handled, 5000);
        QVERIFY(socketKeptDuringHandler);
        // ハンドラが戻った後に削除される
        QTRY_COMPARE_WITH_TIMEOUT(serverSocketCount(server), qsizetype(0), 3000);
        handled = false;
        QTest::qWait(100);
        QVERIFY(!handled);

        const QJsonObject pong = parse(request(socketPath, R"({"jsonrpc":"2.0","id":3,"method":"ping"})" "\n"));
        QCOMPARE(pong.value(QStringLiteral("result")).toString(), QStringLiteral("pong"));
        server.close();
    }

    /// ソケットの用意は、利用者のファイルとフォルダを壊さず、ほかの待ち受けを奪わない（セキュリティ監査 S10・S11）
    void listenDoesNotTouchOtherFiles()
    {
#ifdef Q_OS_WIN
        QSKIP("Windows uses named pipes");
#endif
        QTemporaryDir dir(QDir::tempPath() + QStringLiteral("/sbq-XXXXXX"));
        QVERIFY(dir.isValid());
        QString error;
        {
            AutomationServer server;
            QVERIFY(!server.listen(QStringLiteral("relative.sock"), &error));
            QVERIFY(error.contains(QStringLiteral("absolute")));
        }
        // ソケットでないファイルは消さない
        const QString plain = dir.filePath(QStringLiteral("plain"));
        {
            QFile file(plain);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("keep");
        }
        {
            AutomationServer server;
            QVERIFY(!server.listen(plain, &error));
            QVERIFY(QFile::exists(plain));
        }
        // 既にあるフォルダの権限は変えない。ほかの利用者が書けるフォルダは使わない
        const QString shared = dir.filePath(QStringLiteral("shared"));
        QVERIFY(QDir().mkpath(shared));
        const QFile::Permissions open = QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ReadGroup
                                        | QFile::ExeGroup | QFile::ReadOther | QFile::WriteOther | QFile::ExeOther;
        QVERIFY(QFile::setPermissions(shared, open));
        {
            AutomationServer server;
            QVERIFY(!server.listen(QDir(shared).filePath(QStringLiteral("a.sock")), &error));
            QVERIFY(error.contains(QStringLiteral("others cannot write")));
            QCOMPARE(QFile::permissions(shared) & open, open);
        }
        // 待ち受け中のソケットは奪わない。終わった後の残骸は消して使い直す
        const QString socketPath = QDir(dir.filePath(QStringLiteral("own"))).filePath(QStringLiteral("a.sock"));
        AutomationServer first;
        QVERIFY2(first.listen(socketPath, &error), qPrintable(error));
        QVERIFY(QFileInfo(QFileInfo(socketPath).absolutePath()).permissions().testFlag(QFile::ExeOwner));
        QVERIFY(!(QFileInfo(QFileInfo(socketPath).absolutePath()).permissions() & (QFile::WriteGroup | QFile::WriteOther)));
        {
            AutomationServer second;
            QVERIFY(!second.listen(socketPath, &error));
            QVERIFY(error.contains(QStringLiteral("already listening")));
        }
        QVERIFY(QFile::exists(AutomationEndpoint::endpointFilePath()));   // 後の失敗は前の情報を消さない
        first.close();
        QVERIFY(!QFile::exists(AutomationEndpoint::endpointFilePath()));
        AutomationServer again;
        QVERIFY2(again.listen(socketPath, &error), qPrintable(error));
        again.close();
    }

    void deferredCallbackMayDeleteItsParent()
    {
        auto* parent = new QObject;
        bool called = false;
        AutomationDeferredCall::schedule([parent, &called]() { delete parent; called = true; }, parent);
        QTRY_VERIFY(called);

        auto* cancelledParent = new QObject;
        bool cancelledCalled = false;
        AutomationDeferredCall::schedule([&cancelledCalled]() { cancelledCalled = true; }, cancelledParent);
        delete cancelledParent;
        QCoreApplication::processEvents();
        QVERIFY(!cancelledCalled);
    }

    /// 応答の後に行う操作の結果は握りつぶさず、番号で引ける（実行・失敗・実行前の取り消し）
    void queuedInteractionsRecordTheirOutcome()
    {
        AutomationInteractionTracker tracker;
        const auto queue = [&](QueuedInteraction interaction, QJsonObject response) {
            return tracker.queue(std::move(interaction), std::move(response));
        };
        const auto status = [&](int id) { return tracker.status(id); };
        auto* target = new QObject;
        bool performed = false;
        const QJsonObject done = queue({target, {}, [&performed]() { performed = true; }},
                                       QJsonObject{{QStringLiteral("name"), QStringLiteral("x")}});
        QCOMPARE(done.value(QStringLiteral("queued")).toBool(), true);
        QCOMPARE(done.value(QStringLiteral("name")).toString(), QStringLiteral("x"));
        const int doneId = done.value(QStringLiteral("interaction")).toInt();
        QCOMPARE(status(doneId).value(QStringLiteral("state")).toString(), QStringLiteral("pending"));
        QTRY_VERIFY(performed);
        QCOMPARE(status(doneId).value(QStringLiteral("state")).toString(), QStringLiteral("done"));

        // 予約の時点の検査で止まった操作は、予約せずにその場で失敗する
        bool notPerformed = true;
        bool rejected = false;
        try {
            queue({target, []() { throw AutomationError(ErrorKind::InvalidState, QStringLiteral("hidden")); },
                   [&notPerformed]() { notPerformed = false; }},
                  {});
        } catch (const AutomationError&) {
            rejected = true;
        }
        QVERIFY(rejected);

        // 実行の直前の検査で止まった操作は、分類つきの失敗として残る
        bool hidden = false;
        const int failedId = queue({target,
                                    [&hidden]() {
                                        if (hidden) throw AutomationError(ErrorKind::InvalidState, QStringLiteral("hidden"));
                                    },
                                    [&notPerformed]() { notPerformed = false; }},
                                   {}).value(QStringLiteral("interaction")).toInt();
        hidden = true;   // 応答の後に対象が隠れた
        QTRY_COMPARE(status(failedId).value(QStringLiteral("state")).toString(), QStringLiteral("failed"));
        QVERIFY(notPerformed);
        const QJsonObject error = status(failedId).value(QStringLiteral("error")).toObject();
        QCOMPARE(error.value(QStringLiteral("message")).toString(), QStringLiteral("hidden"));
        QCOMPARE(error.value(QStringLiteral("data")).toObject().value(QStringLiteral("slug")).toString(),
                 ErrorKinds::slug(ErrorKind::InvalidState));

        // 操作の中の失敗も残る
        const int thrownId = queue({target, {}, []() { throw AutomationError(ErrorKind::NotFound, QStringLiteral("gone")); }},
                                   {}).value(QStringLiteral("interaction")).toInt();
        QTRY_COMPARE(status(thrownId).value(QStringLiteral("state")).toString(), QStringLiteral("failed"));

        // 実行前に対象が消えたら取り消し
        const int cancelledId = queue({target, {}, [&notPerformed]() { notPerformed = false; }}, {})
                                    .value(QStringLiteral("interaction")).toInt();
        delete target;
        QCoreApplication::processEvents();
        QCOMPARE(status(cancelledId).value(QStringLiteral("state")).toString(), QStringLiteral("cancelled"));
        QVERIFY(notPerformed);

        // 知らない番号は NotFound
        try {
            status(cancelledId + 1000);
            QFAIL("unknown interaction must throw");
        } catch (const AutomationError& unknown) {
            QCOMPARE(unknown.kind(), ErrorKind::NotFound);
        }
    }

    void resultAndParams()
    {
        const AutomationDispatcher dispatcher = makeDispatcher();
        const QJsonObject r = parse(dispatcher.handleLine(R"({"jsonrpc":"2.0","id":7,"method":"add","params":{"a":2,"b":3}})"));
        QCOMPARE(r.value(QStringLiteral("jsonrpc")).toString(), QStringLiteral("2.0"));
        QCOMPARE(r.value(QStringLiteral("id")).toInt(), 7);
        QCOMPARE(r.value(QStringLiteral("result")).toInt(), 5);
        QVERIFY(!r.contains(QStringLiteral("error")));

        const QJsonObject s = parse(dispatcher.handleLine(R"({"jsonrpc":"2.0","id":"x","method":"echo","params":{"k":"v"}})"));
        QCOMPARE(s.value(QStringLiteral("id")).toString(), QStringLiteral("x"));
        QCOMPARE(s.value(QStringLiteral("result")).toObject().value(QStringLiteral("k")).toString(), QStringLiteral("v"));

        // params 省略は空オブジェクトとして扱う
        const QJsonObject t = parse(dispatcher.handleLine(R"({"jsonrpc":"2.0","id":1,"method":"echo"})"));
        QVERIFY(t.value(QStringLiteral("result")).isObject());
    }

    void standardErrors()
    {
        const AutomationDispatcher dispatcher = makeDispatcher();
        QCOMPARE(errorCode(parse(dispatcher.handleLine("{not json"))), AutomationErrorCode::ParseError);
        QCOMPARE(errorCode(parse(dispatcher.handleLine("[]"))), AutomationErrorCode::InvalidRequest);
        QCOMPARE(errorCode(parse(dispatcher.handleLine(R"({"id":1,"method":"echo"})"))), AutomationErrorCode::InvalidRequest);
        const QJsonObject unknown = parse(dispatcher.handleLine(R"({"jsonrpc":"2.0","id":2,"method":"nope"})"));
        QCOMPARE(errorCode(unknown), AutomationErrorCode::MethodNotFound);
        QVERIFY(unknown.value(QStringLiteral("error")).toObject().value(QStringLiteral("data")).toObject()
                    .value(QStringLiteral("hint")).toString().contains(QStringLiteral("echo")));
        QCOMPARE(errorCode(parse(dispatcher.handleLine(R"({"jsonrpc":"2.0","id":3,"method":"echo","params":[1]})"))),
                 AutomationErrorCode::InvalidParams);
        // 必須パラメータ欠落と範囲外
        QCOMPARE(errorCode(parse(dispatcher.handleLine(R"({"jsonrpc":"2.0","id":4,"method":"add","params":{}})"))),
                 AutomationErrorCode::InvalidParams);
        QCOMPARE(errorCode(parse(dispatcher.handleLine(R"({"jsonrpc":"2.0","id":5,"method":"add","params":{"a":5000}})"))),
                 AutomationErrorCode::InvalidParams);
    }

    void handlerErrorsAndExceptions()
    {
        const AutomationDispatcher dispatcher = makeDispatcher();
        const QJsonObject fail = parse(dispatcher.handleLine(R"({"jsonrpc":"2.0","id":9,"method":"fail"})"));
        const QJsonObject error = fail.value(QStringLiteral("error")).toObject();
        QCOMPARE(error.value(QStringLiteral("code")).toInt(), AutomationErrorCode::NotAllowed);
        QCOMPARE(error.value(QStringLiteral("message")).toString(), QStringLiteral("nope"));
        QCOMPARE(error.value(QStringLiteral("data")).toObject().value(QStringLiteral("hint")).toString(), QStringLiteral("try something else"));
        // 分類の語も添える（CLI と MCP サーバーが同じ語を使う）
        QCOMPARE(error.value(QStringLiteral("data")).toObject().value(QStringLiteral("slug")).toString(), QStringLiteral("not_allowed"));
        QCOMPARE(fail.value(QStringLiteral("id")).toInt(), 9);

        const QJsonObject crash = parse(dispatcher.handleLine(R"({"jsonrpc":"2.0","id":10,"method":"crash"})"));
        QCOMPARE(errorCode(crash), AutomationErrorCode::InternalError);
        QVERIFY(crash.value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString().contains(QStringLiteral("boom")));
    }

    void notificationsAndBlankLines()
    {
        const AutomationDispatcher dispatcher = makeDispatcher();
        QVERIFY(dispatcher.handleLine(R"({"jsonrpc":"2.0","method":"echo","params":{}})").isEmpty());
        QVERIFY(dispatcher.handleLine(R"({"jsonrpc":"2.0","method":"nope"})").isEmpty());
        QVERIFY(dispatcher.handleLine("   \r\n").isEmpty());
        QVERIFY(dispatcher.handleLine(R"({"jsonrpc":"2.0","id":1,"method":"echo"})").endsWith('\n'));
        QCOMPARE(dispatcher.methodNames(), QStringList({QStringLiteral("add"), QStringLiteral("crash"), QStringLiteral("echo"), QStringLiteral("fail")}));
    }
};

QTEST_GUILESS_MAIN(TestAutomationDispatcher)
#include "tst_automation_dispatcher.moc"
