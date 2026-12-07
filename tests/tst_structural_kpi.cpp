#include <QtTest>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QMap>
#include <QTextStream>

// CMAKE_SOURCE_DIR is defined via target_compile_definitions
#ifndef SOURCE_DIR
#error "SOURCE_DIR must be defined by CMake"
#endif

class TestStructuralKpi : public QObject
{
    Q_OBJECT

private:
    static int countLines(const QString &filePath)
    {
        QFile file(filePath);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return -1;
        int count = 0;
        while (!file.atEnd()) {
            file.readLine();
            ++count;
        }
        return count;
    }

    static int countMatchingLines(const QString &filePath, const QRegularExpression &pattern)
    {
        QFile file(filePath);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return -1;
        QTextStream in(&file);
        int count = 0;
        while (!in.atEnd()) {
            const QString line = in.readLine();
            if (pattern.match(line).hasMatch())
                ++count;
        }
        return count;
    }

    static int countPatternOccurrences(const QString &filePath, const QRegularExpression &pattern)
    {
        QFile file(filePath);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return -1;
        QTextStream in(&file);
        int count = 0;
        while (!in.atEnd()) {
            const QString line = in.readLine();
            auto it = pattern.globalMatch(line);
            while (it.hasNext()) {
                (void)it.next();
                ++count;
            }
        }
        return count;
    }

    // 既知の例外リスト: ファイルパス(src/からの相対) → 現在の行数上限
    // 例外リスト外のファイルが1000行を超えたらテスト失敗となる。
    // 上限は「1つのクラスを1つのファイルに収められる」大きさにしてある。小さい上限は、
    // 責務ではなく行数でファイルを分けさせ（*_draw.cpp や *_setup.cpp のような分割）、
    // 設計の見直しを妨げたので 2026-10-13 に600行から1000行へ上げ、500/550行の監視は外した。
    static QMap<QString, int> knownLargeFiles()
    {
        return {};
    }

private slots:
    // ================================================================
    // a) ファイル行数上限テスト
    //    - src/ 配下の .cpp/.h ファイルが 1000行以下であることを検証
    //    - 既知の例外リストにあるファイルは、登録された上限値で検証
    // ================================================================
    void fileLineLimits()
    {
        const QString sourceDir = QStringLiteral(SOURCE_DIR);
        const QString srcPath = sourceDir + QStringLiteral("/src");
        constexpr int defaultLimit = 1000;

        const QMap<QString, int> exceptions = knownLargeFiles();

        QDirIterator it(srcPath, {"*.cpp", "*.h"}, QDir::Files, QDirIterator::Subdirectories);

        QStringList violations;
        QStringList shrunkFiles;  // 例外リストより縮小されたファイル

        while (it.hasNext()) {
            it.next();
            const QString absPath = it.filePath();
            const QString relPath = QDir(sourceDir).relativeFilePath(absPath);
            const int lines = countLines(absPath);

            if (lines < 0)
                continue;

            auto exIt = exceptions.find(relPath);
            if (exIt != exceptions.end()) {
                // 既知の例外: 登録された上限を超えていないか
                const int allowedLimit = exIt.value();
                if (lines > allowedLimit) {
                    violations.append(
                        QStringLiteral("%1: %2 lines (allowed: %3)")
                            .arg(relPath)
                            .arg(lines)
                            .arg(allowedLimit));
                }
                // 縮小された場合は報告（上限値の更新を促す）
                if (lines < allowedLimit - 10) {
                    shrunkFiles.append(
                        QStringLiteral("%1: %2 lines (allowed: %3) -> update to %2")
                            .arg(relPath)
                            .arg(lines)
                            .arg(allowedLimit));
                }
            } else {
                // 例外リスト外: デフォルト上限を超えていないか
                if (lines > defaultLimit) {
                    violations.append(
                        QStringLiteral("%1: %2 lines (limit: %3, not in exception list)")
                            .arg(relPath)
                            .arg(lines)
                            .arg(defaultLimit));
                }
            }
        }

        qDebug().noquote()
            << QStringLiteral("KPI: exception_file_count = %1").arg(exceptions.size());

        if (!shrunkFiles.isEmpty()) {
            qDebug().noquote() << "\n=== Files shrunk below their exception limit (update knownLargeFiles) ===";
            for (const auto &msg : std::as_const(shrunkFiles))
                qDebug().noquote() << "  " << msg;
        }

        if (!violations.isEmpty()) {
            QString msg = QStringLiteral("File line limit violations:\n");
            for (const auto &v : std::as_const(violations))
                msg += QStringLiteral("  ") + v + QStringLiteral("\n");
            QFAIL(qPrintable(msg));
        }
    }

    // ================================================================
    // b) MainWindow friend class 上限テスト
    // ================================================================
    void mainWindowFriendClassLimit()
    {
        const QString headerPath =
            QStringLiteral(SOURCE_DIR) + QStringLiteral("/src/app/mainwindow.h");
        constexpr int maxFriendClasses = 0; // 部品は MainWindowComposer が持つ（2026-10-15）

        // 同一行に複数 friend class が並ぶケースも正しくカウントする
        const QRegularExpression pattern(
            QStringLiteral(R"(\bfriend\s+class\s+[A-Za-z_][A-Za-z0-9_:]*)"));
        const int count = countPatternOccurrences(headerPath, pattern);

        QVERIFY2(count >= 0, "Failed to read mainwindow.h");

        qDebug().noquote()
            << QStringLiteral("KPI: mw_friend_classes = %1 (limit: %2)")
                   .arg(count)
                   .arg(maxFriendClasses);

        QVERIFY2(count <= maxFriendClasses,
                 qPrintable(QStringLiteral("MainWindow friend class count: %1 (limit: %2)")
                                .arg(count)
                                .arg(maxFriendClasses)));
    }

    // ================================================================
    // c) MainWindow ensure* 上限テスト
    // ================================================================
    void mainWindowEnsureLimit()
    {
        const QString headerPath =
            QStringLiteral(SOURCE_DIR) + QStringLiteral("/src/app/mainwindow.h");
        constexpr int maxEnsureMethods = 0;

        const QRegularExpression pattern(QStringLiteral(R"(^\s*void\s+ensure)"));
        const int count = countMatchingLines(headerPath, pattern);

        QVERIFY2(count >= 0, "Failed to read mainwindow.h");

        qDebug().noquote()
            << QStringLiteral("KPI: mw_ensure_methods = %1 (limit: %2)")
                   .arg(count)
                   .arg(maxEnsureMethods);

        QVERIFY2(count <= maxEnsureMethods,
                 qPrintable(QStringLiteral("MainWindow ensure* count: %1 (limit: %2)")
                                .arg(count)
                                .arg(maxEnsureMethods)));
    }

    // ================================================================
    // d) 1000行超ファイル数の上限チェック
    //    src/ 配下の .cpp/.h で1000行を超えるファイルの総数を監視
    // ================================================================
    void largeFileCount()
    {
        const int kMaxLargeFiles = 0;
        const int kLargeFileThreshold = 1000;

        const QString sourceDir = QStringLiteral(SOURCE_DIR);
        const QString srcPath = sourceDir + QStringLiteral("/src");

        QDirIterator it(srcPath, {"*.cpp", "*.h"}, QDir::Files, QDirIterator::Subdirectories);

        QStringList largeFiles;
        while (it.hasNext()) {
            it.next();
            const int lines = countLines(it.filePath());
            if (lines > kLargeFileThreshold) {
                largeFiles.append(
                    QStringLiteral("%1: %2 lines")
                        .arg(QDir(sourceDir).relativeFilePath(it.filePath()))
                        .arg(lines));
            }
        }

        qDebug().noquote()
            << QStringLiteral("KPI: files_over_1000 = %1 (limit: %2)")
                   .arg(largeFiles.size())
                   .arg(kMaxLargeFiles);

        if (!largeFiles.isEmpty()) {
            qDebug().noquote() << "  Large files:";
            for (const auto &f : std::as_const(largeFiles))
                qDebug().noquote() << "    " << f;
        }

        QVERIFY2(largeFiles.size() <= kMaxLargeFiles,
                 qPrintable(QStringLiteral("Too many large files (>%1 lines): %2 (limit: %3)")
                                .arg(kLargeFileThreshold)
                                .arg(largeFiles.size())
                                .arg(kMaxLargeFiles)));
    }

    // ================================================================
    // e) delete 件数の上限チェック
    //    src/ 配下の .cpp で delete 文の出現数を監視
    // ================================================================
    void deleteCount()
    {
        const int kMaxDeleteCount = 1; // 実測値: flowlayout.cpp の1件のみ

        const QString sourceDir = QStringLiteral(SOURCE_DIR);
        const QString srcPath = sourceDir + QStringLiteral("/src");

        // delete 文にマッチ（コメント行・#include行は除外）
        const QRegularExpression deletePattern(QStringLiteral(R"(\bdelete\b)"));
        const QRegularExpression commentPattern(QStringLiteral(R"(^\s*//)"));
        const QRegularExpression includePattern(QStringLiteral(R"(^\s*#include)"));

        QDirIterator it(srcPath, {"*.cpp"}, QDir::Files, QDirIterator::Subdirectories);

        int totalCount = 0;
        QStringList details;

        while (it.hasNext()) {
            it.next();
            QFile file(it.filePath());
            if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
                continue;

            QTextStream in(&file);
            int fileCount = 0;
            while (!in.atEnd()) {
                const QString line = in.readLine();
                if (commentPattern.match(line).hasMatch())
                    continue;
                if (includePattern.match(line).hasMatch())
                    continue;
                if (deletePattern.match(line).hasMatch())
                    ++fileCount;
            }

            if (fileCount > 0) {
                totalCount += fileCount;
                details.append(
                    QStringLiteral("%1: %2")
                        .arg(QDir(sourceDir).relativeFilePath(it.filePath()))
                        .arg(fileCount));
            }
        }

        qDebug().noquote()
            << QStringLiteral("KPI: delete_count = %1 (limit: %2)")
                   .arg(totalCount)
                   .arg(kMaxDeleteCount);
        for (const auto &d : std::as_const(details))
            qDebug().noquote() << "    " << d;

        QVERIFY2(totalCount <= kMaxDeleteCount,
                 qPrintable(QStringLiteral("Too many delete statements: %1 (limit: %2)")
                                .arg(totalCount)
                                .arg(kMaxDeleteCount)));
    }

    // ================================================================
    // f) lambda connect 件数の上限チェック
    //    src/ 配下の .cpp で connect() にラムダを使用している箇所を監視
    //    複数行にまたがる connect(..., [...]) も検出する
    // ================================================================
    void lambdaConnectCount()
    {
        const int kMaxLambdaConnects = 0; // 実測値: 0件

        const QString sourceDir = QStringLiteral(SOURCE_DIR);
        const QString srcPath = sourceDir + QStringLiteral("/src");

        // connect( にマッチ（disconnect( は除外）
        const QRegularExpression connectPattern(QStringLiteral(R"((?<!dis)connect\s*\()"));
        const QRegularExpression lambdaPattern(QStringLiteral(R"(\[)"));
        const QRegularExpression commentPattern(QStringLiteral(R"(^\s*//)"));

        QDirIterator it(srcPath, {"*.cpp"}, QDir::Files, QDirIterator::Subdirectories);

        int totalCount = 0;
        QStringList details;

        while (it.hasNext()) {
            it.next();
            QFile file(it.filePath());
            if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
                continue;

            QTextStream in(&file);
            int fileCount = 0;
            int parenDepth = 0;
            QString buffer;
            bool inConnect = false;

            while (!in.atEnd()) {
                const QString line = in.readLine();
                if (commentPattern.match(line).hasMatch())
                    continue;

                if (!inConnect && connectPattern.match(line).hasMatch()) {
                    inConnect = true;
                    buffer.clear();
                    parenDepth = 0;
                }

                if (inConnect) {
                    buffer += line + QLatin1Char('\n');
                    for (QChar ch : line) {
                        if (ch == QLatin1Char('(')) ++parenDepth;
                        if (ch == QLatin1Char(')')) --parenDepth;
                    }
                    if (parenDepth <= 0) {
                        if (lambdaPattern.match(buffer).hasMatch()) {
                            ++fileCount;
                        }
                        inConnect = false;
                        parenDepth = 0;
                    }
                }
            }

            if (fileCount > 0) {
                totalCount += fileCount;
                details.append(
                    QStringLiteral("%1: %2")
                        .arg(QDir(sourceDir).relativeFilePath(it.filePath()))
                        .arg(fileCount));
            }
        }

        qDebug().noquote()
            << QStringLiteral("KPI: lambda_connect_count = %1 (limit: %2)")
                   .arg(totalCount)
                   .arg(kMaxLambdaConnects);
        for (const auto &d : std::as_const(details))
            qDebug().noquote() << "    " << d;

        QVERIFY2(totalCount <= kMaxLambdaConnects,
                 qPrintable(QStringLiteral("Too many lambda connects: %1 (limit: %2)")
                                .arg(totalCount)
                                .arg(kMaxLambdaConnects)));
    }

    // ================================================================
    // g) 旧式 SIGNAL/SLOT マクロ件数の上限チェック
    //    src/ 配下の .cpp で SIGNAL( または SLOT( の出現数を監視
    // ================================================================
    void oldStyleConnectionCount()
    {
        const int kMaxOldStyleConnections = 0;

        const QString sourceDir = QStringLiteral(SOURCE_DIR);
        const QString srcPath = sourceDir + QStringLiteral("/src");

        // SIGNAL( または SLOT( にマッチ（コメント行は除外）
        const QRegularExpression macroPattern(QStringLiteral(R"(\b(SIGNAL|SLOT)\s*\()"));
        const QRegularExpression commentPattern(QStringLiteral(R"(^\s*//)"));

        QDirIterator it(srcPath, {"*.cpp"}, QDir::Files, QDirIterator::Subdirectories);

        int totalCount = 0;
        QStringList details;

        while (it.hasNext()) {
            it.next();
            QFile file(it.filePath());
            if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
                continue;

            QTextStream in(&file);
            int fileCount = 0;
            while (!in.atEnd()) {
                const QString line = in.readLine();
                if (commentPattern.match(line).hasMatch())
                    continue;
                if (macroPattern.match(line).hasMatch())
                    ++fileCount;
            }

            if (fileCount > 0) {
                totalCount += fileCount;
                details.append(
                    QStringLiteral("%1: %2")
                        .arg(QDir(sourceDir).relativeFilePath(it.filePath()))
                        .arg(fileCount));
            }
        }

        qDebug().noquote()
            << QStringLiteral("KPI: old_style_connections = %1 (limit: %2)")
                   .arg(totalCount)
                   .arg(kMaxOldStyleConnections);
        for (const auto &d : std::as_const(details))
            qDebug().noquote() << "    " << d;

        QVERIFY2(totalCount <= kMaxOldStyleConnections,
                 qPrintable(QStringLiteral("Too many old-style SIGNAL/SLOT macros: %1 (limit: %2)")
                                .arg(totalCount)
                                .arg(kMaxOldStyleConnections)));
    }

    // ================================================================
    // h) MainWindow public slots メソッド数上限テスト
    //    public slots: セクション内のメソッド宣言数をカウント
    // ================================================================
    void mainWindowPublicSlotsLimit()
    {
        const QString headerPath =
            QStringLiteral(SOURCE_DIR) + QStringLiteral("/src/app/mainwindow.h");
        constexpr int maxPublicSlots = 0; // 実測値: 0 (2026-10-13)

        QFile file(headerPath);
        QVERIFY2(file.open(QIODevice::ReadOnly | QIODevice::Text),
                 "Failed to open mainwindow.h");

        QTextStream in(&file);
        bool inPublicSlots = false;
        int slotCount = 0;
        const QRegularExpression methodPattern(QStringLiteral(R"(^\s+void\s+\w+\()"));
        const QRegularExpression sectionPattern(
            QStringLiteral(R"(^(public|private|protected|signals)\s*:)"));

        while (!in.atEnd()) {
            const QString line = in.readLine();

            if (line.contains(QStringLiteral("public slots:"))) {
                inPublicSlots = true;
                continue;
            }

            if (inPublicSlots) {
                if (sectionPattern.match(line).hasMatch()) {
                    inPublicSlots = false;
                    continue;
                }
                if (methodPattern.match(line).hasMatch())
                    ++slotCount;
            }
        }

        qDebug().noquote()
            << QStringLiteral("KPI: mw_public_slots = %1 (limit: %2)")
                   .arg(slotCount)
                   .arg(maxPublicSlots);

        QVERIFY2(slotCount <= maxPublicSlots,
                 qPrintable(QStringLiteral("MainWindow public slots: %1 (limit: %2)")
                                .arg(slotCount)
                                .arg(maxPublicSlots)));
    }

    // ================================================================
    // i) app 層の遅延生成禁止
    //    部品は MainWindowComposer が起動時に依存順で作る。ensure*（必要になったら作る）を app 層に置かない
    // ================================================================
    void appLayerHasNoLazyEnsure()
    {
        const QString appDir = QStringLiteral(SOURCE_DIR) + QStringLiteral("/src/app");
        const QRegularExpression pattern(QStringLiteral(R"(^\s*void\s+ensure\w*\()"));
        QStringList offenders;
        QDirIterator it(appDir, {QStringLiteral("*.h")}, QDir::Files);
        while (it.hasNext()) {
            const QString path = it.next();
            const int count = countMatchingLines(path, pattern);
            if (count > 0) offenders.append(QStringLiteral("%1: %2").arg(QFileInfo(path).fileName()).arg(count));
        }
        qDebug().noquote() << QStringLiteral("KPI: app_ensure_methods = %1 files").arg(offenders.size());
        QVERIFY2(offenders.isEmpty(), qPrintable(offenders.join(QStringLiteral(", "))));
    }

    // ================================================================
    // i2) ui・app の知らせは NotificationPresenter、dialogs・widgets は DialogUtils で出す
    //     QMessageBox の静的関数を直接使うと、自動化 API の呼び出し中の記録（ScopedCapture）と
    //     文を HTML として読まない指定（PlainText）を通らない。ErrorBus に流すと題名が「Warning」などの
    //     決まった語になる（ErrorBus は core の知らせだけ。監査 2026-11-01 M16）
    // ================================================================
    void uiAndAppUseNotificationPresenter()
    {
        const QRegularExpression pattern(QStringLiteral(
            R"(QMessageBox::(warning|information|critical)\s*\(|ErrorBus::instance\(\)\s*\.\s*postMessage)"));
        QStringList offenders;
        for (const char* dir : {"/src/ui", "/src/app", "/src/dialogs", "/src/widgets"}) {
            QDirIterator it(QStringLiteral(SOURCE_DIR) + QLatin1String(dir), {QStringLiteral("*.cpp")}, QDir::Files,
                            QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString path = it.next();
                const int count = countPatternOccurrences(path, pattern);
                if (count > 0) offenders.append(QStringLiteral("%1: %2").arg(QFileInfo(path).fileName()).arg(count));
            }
        }
        QVERIFY2(offenders.isEmpty(), qPrintable(offenders.join(QStringLiteral(", "))));
    }

    // ================================================================
    // i3) QCoreApplication::translate を包む補助関数には、文を QT_TRANSLATE_NOOP で渡す
    //     lupdate は tr()・translate() の呼び出ししか読まないので、genTr("盤面") のように直書きした文は
    //     翻訳ファイルに載らない（以前の訳は vanished になり、英語・中国語の画面でも日本語のまま出る。
    //     2026-12-06 の作り替えで、結果の表の見出しや定跡のダイアログの53件がそうなった）
    // ================================================================
    void translationHelpersReceiveNoopStrings()
    {
        // QString name(const char* text) { [// …] return QCoreApplication::translate("Ctx", text); } と、
        // auto name = [](const char* text) { return QCoreApplication::translate("Ctx", text); }
        // moc は生文字列の中の引用符を読めないので、通常の文字列で書く
        const QRegularExpression helperPattern(QStringLiteral(
            "(?:QString|auto)\\s+(\\w+)\\s*(?:=\\s*\\[\\]\\s*)?\\(\\s*const\\s+char\\s*\\*\\s*(\\w+)\\s*\\)[^{;]*\\{\\s*"
            "(?://[^\\n]*\\n\\s*)*return\\s+QCoreApplication::translate\\(\\s*\"\\w+\"\\s*,\\s*\\2\\s*\\)"));
        QStringList offenders;
        QDirIterator it(QStringLiteral(SOURCE_DIR) + QStringLiteral("/src"), {QStringLiteral("*.cpp"), QStringLiteral("*.h")},
                        QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
            const QString text = QString::fromUtf8(file.readAll());
            auto helpers = helperPattern.globalMatch(text);
            while (helpers.hasNext()) {
                const QString name = helpers.next().captured(1);
                // tr という名前なら lupdate がそのまま読む
                if (name == QLatin1String("tr")) continue;
                const QRegularExpression literalCall(QStringLiteral("\\b%1\\(\\s*\"").arg(name));
                int count = 0;
                for (auto calls = literalCall.globalMatch(text); calls.hasNext(); calls.next()) ++count;
                if (count > 0) {
                    offenders.append(QStringLiteral("%1: %2(\"…\") x%3").arg(QFileInfo(path).fileName(), name).arg(count));
                }
            }
        }
        QVERIFY2(offenders.isEmpty(), qPrintable(offenders.join(QStringLiteral(", "))));
    }

    // ================================================================
    // j) テストは非公開メンバを覗かない
    //    `#define private public` を使わず、MainWindow::composer() などの公開 API で検証する
    // ================================================================
    void testsDoNotRedefinePrivate()
    {
        const QString testsDir = QStringLiteral(SOURCE_DIR) + QStringLiteral("/tests");
        const QRegularExpression pattern(QStringLiteral(R"(^\s*#\s*define\s+private\s+public)"));
        QStringList offenders;
        QDirIterator it(testsDir, {QStringLiteral("*.cpp"), QStringLiteral("*.h")}, QDir::Files,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            if (countMatchingLines(path, pattern) > 0) offenders.append(QFileInfo(path).fileName());
        }
        QVERIFY2(offenders.isEmpty(), qPrintable(offenders.join(QStringLiteral(", "))));
    }

    // ================================================================
    // l) mainwindow.cpp の include 数上限チェック
    //    依存削減の追跡用
    // ================================================================
    void mainWindowIncludeCount()
    {
        constexpr int kMaxIncludes = 14; // 実測値: 12 (2026-10-13、CompositionRoot / RuntimeRefs を削除)

        const QString filePath =
            QStringLiteral(SOURCE_DIR) + QStringLiteral("/src/app/mainwindow.cpp");

        // #include 行をカウント（コメント行を除く）
        const QRegularExpression includePattern(QStringLiteral(R"(^\s*#\s*include\s)"));
        const int count = countMatchingLines(filePath, includePattern);

        QVERIFY2(count >= 0, "Failed to read mainwindow.cpp");

        qDebug().noquote()
            << QStringLiteral("KPI: mainwindow_include_count = %1 (limit: %2)")
                   .arg(count)
                   .arg(kMaxIncludes);

        QVERIFY2(count <= kMaxIncludes,
                 qPrintable(QStringLiteral("mainwindow.cpp include count: %1 (limit: %2)")
                                .arg(count)
                                .arg(kMaxIncludes)));
    }

    // ================================================================
    // m) 長関数の上限チェック
    //    メソッド定義開始行から次のメソッド定義開始行までの行数を簡易推定
    // ================================================================
    void longFunctionMonitor()
    {
        constexpr int kFunctionLengthWarning = 100;
        constexpr int kMaxLongFunctionsOver100 = 25; // 実測値: 19 (2026-11-07)

        const QString sourceDir = QStringLiteral(SOURCE_DIR);
        const QString srcPath = sourceDir + QStringLiteral("/src");

        // 戻り値付き/コンストラクタ/デストラクタを含む ClassName::methodName( を簡易検出。定義は行頭に書くので、
        // 字下げした呼び出しの行（return QString::fromUtf8(...) など）は数えない
        const QRegularExpression methodDefPattern(
            QStringLiteral(R"(^(?:[\w:<>,~*&]+\s+)?\w[\w:]*::[~\w]+\s*\()"));
        const QRegularExpression commentPattern(QStringLiteral(R"(^\s*//)"));

        QDirIterator it(srcPath, {"*.cpp"}, QDir::Files, QDirIterator::Subdirectories);

        int longFunctionCount = 0;
        QStringList longFunctions;

        while (it.hasNext()) {
            it.next();
            QFile file(it.filePath());
            if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
                continue;

            QTextStream in(&file);
            const QString relPath = QDir(sourceDir).relativeFilePath(it.filePath());

            QString currentMethod;
            int methodStartLine = 0;
            int lineNum = 0;

            while (!in.atEnd()) {
                const QString line = in.readLine();
                ++lineNum;

                if (commentPattern.match(line).hasMatch())
                    continue;

                if (methodDefPattern.match(line).hasMatch()) {
                    // 前のメソッドの行数を確定
                    if (!currentMethod.isEmpty()) {
                        const int length = lineNum - methodStartLine;
                        if (length > kFunctionLengthWarning) {
                            ++longFunctionCount;
                            longFunctions.append(
                                QStringLiteral("  %1:%2 %3 (%4 lines)")
                                    .arg(relPath)
                                    .arg(methodStartLine)
                                    .arg(currentMethod)
                                    .arg(length));
                        }
                    }
                    // 新しいメソッドの開始を記録
                    const auto parenPos = line.indexOf(QLatin1Char('('));
                    currentMethod = (parenPos > 0) ? line.left(parenPos).trimmed() : line.trimmed();
                    methodStartLine = lineNum;
                }
            }

            // 最後のメソッド
            if (!currentMethod.isEmpty()) {
                const int length = lineNum - methodStartLine + 1;
                if (length > kFunctionLengthWarning) {
                    ++longFunctionCount;
                    longFunctions.append(
                        QStringLiteral("  %1:%2 %3 (%4 lines)")
                            .arg(relPath)
                            .arg(methodStartLine)
                            .arg(currentMethod)
                            .arg(length));
                }
            }
        }

        qDebug().noquote()
            << QStringLiteral("KPI: long_functions_over_%1 = %2 (limit: %3)")
                   .arg(kFunctionLengthWarning)
                   .arg(longFunctionCount)
                   .arg(kMaxLongFunctionsOver100);

        if (!longFunctions.isEmpty()) {
            qDebug().noquote() << "  Long functions (>" << kFunctionLengthWarning << "lines):";
            for (const auto &f : std::as_const(longFunctions))
                qDebug().noquote() << f;
        }

        QVERIFY2(longFunctionCount <= kMaxLongFunctionsOver100,
                 qPrintable(QStringLiteral("Too many long functions (>%1 lines): %2 (limit: %3)")
                                .arg(kFunctionLengthWarning)
                                .arg(longFunctionCount)
                                .arg(kMaxLongFunctionsOver100)));
    }
};

QTEST_MAIN(TestStructuralKpi)
#include "tst_structural_kpi.moc"
