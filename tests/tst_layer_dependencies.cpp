#include <QtTest>

#include <algorithm>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QTextStream>

// CMAKE_SOURCE_DIR is defined via target_compile_definitions
#ifndef SOURCE_DIR
#error "SOURCE_DIR must be defined by CMake"
#endif

class TestLayerDependencies : public QObject
{
    Q_OBJECT

private:
    /// 層の決まりの例外（file だけが allowedDir を使ってよい）
    struct Exception {
        QString file;
        QString allowedDir;
    };

    struct LayerRule {
        QString sourceDir;
        QStringList forbiddenDirs;
        QList<Exception> exceptions = {};
        QStringList forbiddenTopLevelDirs = {}; ///< サブディレクトリを除き直下の .h のみ禁止
        QStringList forbiddenHeaders = {};      ///< 個別の禁止ヘッダファイル名
        bool recursiveSource = true;            ///< false なら sourceDir 直下のファイルのみ走査
    };

    /// 下の層は上の層をインクルードしない。下から順に
    /// common（ログ・エラー通知）・core → services → kifu・engine → game → analysis・network
    /// → style（ウィジェットの書体・見た目）→ models → widgets → views（盤の描画。部品の ElideLabel・GlobalToolTip を
    /// 使う）→ board → dialogs → ui → app。
    /// automation・cli は外側の入口。headless（CLI・自動化 API・MCP が共有する部品）は core・common・services・kifu だけを使う
    static QList<LayerRule> layerRules()
    {
        const auto dirs = [](std::initializer_list<const char*> names) {
            QStringList list;
            for (const char* name : names) list.append(QString::fromLatin1(name) + QLatin1Char('/'));
            return list;
        };
        const QStringList gui =
            dirs({"app", "ui", "audio", "dialogs", "widgets", "views", "board", "automation", "cli", "style", "headless"});
        return {
            // ログの分類（logcategories）とエラーの通知（errorbus）は common の土台を使う
            {QStringLiteral("src/core"),
             gui + dirs({"services", "kifu", "engine", "game", "analysis", "tsume", "network", "models"})},
            {QStringLiteral("src/common"),
             gui + dirs({"core", "services", "kifu", "engine", "game", "analysis", "tsume", "network", "models"})},
            {QStringLiteral("src/services"),
             gui + dirs({"kifu", "engine", "game", "analysis", "tsume", "network", "models"})},
            {QStringLiteral("src/audio"),
             dirs({"app", "ui", "dialogs", "widgets", "views", "board", "automation", "cli", "style", "headless",
                   "kifu", "engine", "game", "analysis", "tsume", "network", "models"})},
            // audio/config（音声値型・設定キー）は再生器実体（audio 直下）に逆依存しない
            {QStringLiteral("src/audio/config"),
             dirs({"app", "ui", "dialogs", "widgets", "views", "board", "automation", "cli", "style", "headless",
                   "kifu", "engine", "game", "analysis", "tsume", "network", "models"}),
             {}, dirs({"audio"})},
            {QStringLiteral("src/kifu"), gui + dirs({"engine", "game", "analysis", "tsume", "network", "models"})},
            // kifu 内部の責務分割（model ← text ← formats ← kifu トップ、model ← text ← joseki、formats ⇸ joseki、kifu トップ ⇸ joseki）
            {QStringLiteral("src/kifu"), dirs({"kifu/joseki"}), {}, {}, {}, false},
            {QStringLiteral("src/kifu/model"),
             dirs({"kifu/text", "kifu/formats", "kifu/joseki"}), {}, dirs({"kifu"})},
            {QStringLiteral("src/kifu/text"),
             dirs({"kifu/formats", "kifu/joseki"}), {}, dirs({"kifu"})},
            {QStringLiteral("src/kifu/formats"),
             dirs({"kifu/joseki"}), {}, dirs({"kifu"})},
            {QStringLiteral("src/kifu/joseki"),
             dirs({"kifu/formats"})},
            // 定跡学習（kifu/joseki/study）は kifu/formats・engine・analysis・tsume・style・gui 非依存
            {QStringLiteral("src/kifu/joseki/study"),
             gui + dirs({"kifu/formats", "engine", "game", "analysis", "tsume", "network", "models"})},
            // 棋譜ライブラリ（kifu/library）は SQLite・戦型判定・KifuLoadParser のみを使い、formats 直接参照や engine・gui 等非依存
            {QStringLiteral("src/kifu/library"),
             gui + dirs({"kifu/formats", "engine", "game", "analysis", "tsume", "network", "models"})},
            {QStringLiteral("src/engine"),
             gui + dirs({"game", "analysis", "tsume", "network", "models"}), {}, {},
             {QStringLiteral("kifupresentation.h")}},
            {QStringLiteral("src/game"),
             gui + dirs({"analysis", "tsume", "network", "models"}), {}, {},
             {QStringLiteral("kifupresentation.h"), QStringLiteral("kifudocument.h")}},
            // game 直下はサブディレクトリ（game/p2p）へ逆依存しない
            {QStringLiteral("src/game"), dirs({"game/p2p"}), {}, {}, {}, false},
            {QStringLiteral("src/game/p2p"),
             gui + dirs({"network", "analysis", "tsume", "models"})},
            {QStringLiteral("src/analysis"), gui + dirs({"tsume", "network", "models"})},
            // 詰将棋 4 領域の循環ゼロ DAG（common ← solver ← {play, gen}、play ⇸ gen、gen ⇸ play）
            {QStringLiteral("src/tsume/common"),
             gui + dirs({"network", "models", "analysis", "kifu", "game", "engine",
                         "tsume/solver", "tsume/play", "tsume/gen"})},
            {QStringLiteral("src/tsume/solver"),
             gui + dirs({"network", "models", "analysis", "kifu", "game", "tsume/play", "tsume/gen"})},
            {QStringLiteral("src/tsume/play"),
             gui + dirs({"network", "models", "analysis", "game", "engine", "tsume/gen"})},
            {QStringLiteral("src/tsume/gen"),
             gui + dirs({"network", "models", "analysis", "kifu", "game", "tsume/play"})},
            {QStringLiteral("src/network"), gui + dirs({"analysis", "tsume", "models"})},
            // network 直下は csa / p2p サブディレクトリへ逆依存しない
            {QStringLiteral("src/network"), dirs({"network/csa", "network/p2p"}), {}, {}, {}, false},
            // network 内部の責務分割（csa と p2p は非依存、p2p は {peer, storage} ← match ← lobby）
            {QStringLiteral("src/network/csa"), dirs({"network/p2p"})},
            {QStringLiteral("src/network/p2p/peer"),
             dirs({"network/csa", "network/p2p/storage", "network/p2p/match", "network/p2p/lobby"}),
             {}, dirs({"network"})},
            {QStringLiteral("src/network/p2p/storage"),
             dirs({"network/csa", "network/p2p/peer", "network/p2p/match", "network/p2p/lobby"}),
             {}, dirs({"network"})},
            {QStringLiteral("src/network/p2p/match"),
             dirs({"network/csa", "network/p2p/lobby"})},
            {QStringLiteral("src/network/p2p/lobby"),
             dirs({"network/csa"})},
            {QStringLiteral("src/style"), dirs({"app", "ui", "audio", "dialogs", "widgets", "views", "board", "automation", "cli",
                                                "headless", "kifu", "engine", "game", "analysis", "tsume", "network", "models"})},
            {QStringLiteral("src/models"), dirs({"app", "ui", "audio", "dialogs", "widgets", "views", "board", "automation", "cli",
                                                 "headless", "services", "game", "analysis", "tsume", "network"})},
            // views/render（盤面描画コア）は GUI ビュー（views 直下）・widgets・models・ドメイン層非依存
            {QStringLiteral("src/views/render"),
             dirs({"app", "ui", "audio", "dialogs", "widgets", "board", "automation", "cli", "headless",
                   "models", "kifu", "engine", "game", "analysis", "tsume", "network"}),
             {}, dirs({"views"})},
            {QStringLiteral("src/views"),
             dirs({"app", "ui", "audio", "dialogs", "board", "automation", "cli", "headless",
                   "models", "widgets/panels", "kifu", "engine", "game", "analysis", "tsume", "network"})},
            // widgets は音声再生器実体（audio 直下）へ依存せず、audio/config の値型のみ参照可
            {QStringLiteral("src/widgets"),
             dirs({"app", "ui", "dialogs", "views", "board", "automation", "cli", "headless",
                   "game", "engine", "analysis", "tsume", "network"}),
             {}, dirs({"audio"})},
            // widgets 直下の汎用ウィジェット部品はドック固有パネル（widgets/panels）・models・kifu 非依存
            {QStringLiteral("src/widgets"), dirs({"widgets/panels", "models", "kifu"}), {}, {}, {}, false},
            {QStringLiteral("src/board"),
             dirs({"app", "ui", "audio", "dialogs", "automation", "cli", "headless",
                   "kifu", "engine", "game", "analysis", "tsume", "network", "models", "widgets"})},
            // dialogs は音声再生器実体（audio 直下）と詰将棋ソルバ（tsume/solver）には依存しない
            // （audio/config・tsume/common の値型・設定キーのみ参照可）
            {QStringLiteral("src/dialogs"),
             dirs({"app", "ui", "automation", "cli", "headless", "tsume/solver"}), {}, dirs({"audio"})},
            // dialogs 直下は機能別サブディレクトリへ逆依存しない
            {QStringLiteral("src/dialogs"),
             dirs({"dialogs/engine", "dialogs/joseki", "dialogs/kifu", "dialogs/match",
                   "dialogs/p2p", "dialogs/settings", "dialogs/tsume"}),
             {}, {}, {}, false},
            // dialogs 内部の機能別 DAG（settings/engine/joseki は独立、{kifu, p2p} ← engine、{match, tsume} ← engine 等）
            {QStringLiteral("src/dialogs/settings"),
             dirs({"dialogs/p2p", "dialogs/tsume", "dialogs/engine", "dialogs/joseki", "dialogs/match", "dialogs/kifu"})},
            {QStringLiteral("src/dialogs/engine"),
             dirs({"dialogs/p2p", "dialogs/tsume", "dialogs/joseki", "dialogs/match", "dialogs/kifu", "dialogs/settings"})},
            {QStringLiteral("src/dialogs/p2p"),
             dirs({"dialogs/tsume", "dialogs/joseki", "dialogs/match", "dialogs/kifu", "dialogs/settings"})},
            {QStringLiteral("src/dialogs/joseki"),
             dirs({"dialogs/p2p", "dialogs/tsume", "dialogs/engine", "dialogs/match", "dialogs/kifu", "dialogs/settings"})},
            {QStringLiteral("src/dialogs/kifu"),
             dirs({"dialogs/p2p", "dialogs/tsume", "dialogs/joseki", "dialogs/match", "dialogs/settings"})},
            {QStringLiteral("src/dialogs/match"),
             dirs({"dialogs/p2p", "dialogs/tsume", "dialogs/kifu", "dialogs/settings"})},
            {QStringLiteral("src/dialogs/tsume"),
             dirs({"dialogs/p2p", "dialogs/joseki", "dialogs/match", "dialogs/settings"})},
            {QStringLiteral("src/ui"), dirs({"app", "automation", "cli", "headless"})},
            // ui 内部の責務分割（policy ← presenters ← controllers、policy は widgets・network・dialogs 等非依存）
            {QStringLiteral("src/ui/policy"),
             dirs({"ui/controllers", "ui/presenters", "ui/docks", "widgets", "network",
                   "dialogs", "audio", "views", "board", "analysis", "tsume", "engine", "models"})},
            {QStringLiteral("src/ui/presenters"),
             dirs({"ui/controllers", "ui/docks", "dialogs", "network", "audio", "board", "game", "tsume"})},
            {QStringLiteral("src/ui/docks"),
             dirs({"ui/controllers", "ui/policy", "dialogs", "app", "automation", "cli", "headless",
                   "network", "game", "engine", "analysis", "tsume", "kifu", "views", "board", "models", "audio"})},
            // app 直下は cli・headless へ依存しない
            {QStringLiteral("src/app"), dirs({"cli", "headless"}), {}, {}, {}, false},
            // app/modules は合成ルート（src/app 直下）・cli・headless へ逆依存しない（循環防止）
            {QStringLiteral("src/app/modules"),
             dirs({"cli", "headless"}), {}, dirs({"app"})},
            // CLI・自動化 API・MCP が共有する部品は GUI・通信対局・解析・エンジン・詰将棋・P2P に依存しない
            {QStringLiteral("src/headless"), dirs({"app", "ui", "audio", "dialogs", "widgets", "views", "board", "automation", "cli",
                                                   "style", "network", "models", "analysis", "engine", "tsume", "game/p2p"})},
            // 自動化 API は MainWindow・ダイアログ・ウィジェット・通信対局・エンジン・盤操作に依存しない
            {QStringLiteral("src/automation"),
             dirs({"app", "audio", "dialogs", "widgets", "cli", "network", "board", "engine", "tsume", "models", "game"})},
            // CLI は自動化 API にも画面にも依存しない。盤面画像（render-board）だけは描画コア（views/render）を使う
            {QStringLiteral("src/cli"),
             dirs({"app", "audio", "dialogs", "widgets", "views/render", "ui", "automation", "network", "board", "models"}),
             {{QStringLiteral("src/cli/boardimagerenderer.cpp"), QStringLiteral("views/render/")}},
             dirs({"views"})},
        };
    }

    /// 指定ディレクトリの .h ファイル名セットを収集する（フラットinclude検出用）
    static QSet<QString> collectHeaderNames(const QString &rootDir, const QString &forbiddenDir,
                                            bool recursive = true)
    {
        QSet<QString> names;
        // forbiddenDir は "dialogs/" のような形式。src/ 配下にマップする
        const QString dirPath = rootDir + QStringLiteral("/src/") + forbiddenDir;
        if (!QDir(dirPath).exists())
            return names;
        const QDirIterator::IteratorFlags flags = recursive ? QDirIterator::Subdirectories
                                                            : QDirIterator::NoIteratorFlags;
        QDirIterator it(dirPath, {QStringLiteral("*.h")}, QDir::Files, flags);
        while (it.hasNext())
            names.insert(QFileInfo(it.next()).fileName());
        return names;
    }

    static QStringList findViolations(const QString &rootDir, const LayerRule &rule)
    {
        QStringList violations;
        const QString scanDir = rootDir + QStringLiteral("/") + rule.sourceDir;

        // #include "xxx.h" 形式のみ対象（<xxx> はスキップ）
        const QRegularExpression includePattern(
            QStringLiteral("^\\s*#\\s*include\\s+\"([^\"]+)\""));
        // コメント行を除外
        const QRegularExpression commentPattern(QStringLiteral("^\\s*//"));

        // フラットinclude検出用: 各禁止ディレクトリのヘッダファイル名セットを収集
        QHash<QString, QSet<QString>> forbiddenFileNames;
        for (const auto &forbidden : std::as_const(rule.forbiddenDirs))
            forbiddenFileNames[forbidden] = collectHeaderNames(rootDir, forbidden, true);
        QHash<QString, QSet<QString>> forbiddenTopLevelFileNames;
        for (const auto &forbidden : std::as_const(rule.forbiddenTopLevelDirs))
            forbiddenTopLevelFileNames[forbidden] = collectHeaderNames(rootDir, forbidden, false);
        const QSet<QString> forbiddenSingleHeaders(rule.forbiddenHeaders.cbegin(), rule.forbiddenHeaders.cend());

        const QDirIterator::IteratorFlags sourceFlags =
            rule.recursiveSource ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags;
        QDirIterator it(scanDir, {QStringLiteral("*.cpp"), QStringLiteral("*.h")}, QDir::Files, sourceFlags);

        while (it.hasNext()) {
            it.next();
            const QString absPath = it.filePath();
            const QString relPath = QDir(rootDir).relativeFilePath(absPath);

            QFile file(absPath);
            if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
                continue;

            QTextStream in(&file);
            int lineNum = 0;

            while (!in.atEnd()) {
                const QString line = in.readLine();
                ++lineNum;

                // コメント行はスキップ
                if (commentPattern.match(line).hasMatch())
                    continue;

                const auto match = includePattern.match(line);
                if (!match.hasMatch())
                    continue;

                const QString includePath = match.captured(1);
                // フラットinclude（パス区切りなし）の場合はファイル名そのものを使う
                const QString includeBasename = QFileInfo(includePath).fileName();

                for (const auto &forbidden : std::as_const(rule.forbiddenDirs)) {
                    const bool excepted = std::any_of(rule.exceptions.cbegin(), rule.exceptions.cend(),
                                                      [&](const Exception &e) {
                                                          return e.file == relPath && e.allowedDir == forbidden;
                                                      });
                    if (excepted)
                        continue;
                    // パスベースの検出: "../dialogs/foo.h" のような形式
                    if (includePath.contains(forbidden)) {
                        violations.append(
                            QStringLiteral("  %1:%2 includes \"%3\" (forbidden: %4)")
                                .arg(relPath)
                                .arg(lineNum)
                                .arg(includePath)
                                .arg(forbidden));
                        continue;
                    }
                    // ファイル名ベースの検出: "foo.h" が禁止ディレクトリに存在する場合
                    if (forbiddenFileNames.value(forbidden).contains(includeBasename)) {
                        violations.append(
                            QStringLiteral("  %1:%2 includes \"%3\" (forbidden flat include from: %4)")
                                .arg(relPath)
                                .arg(lineNum)
                                .arg(includePath)
                                .arg(forbidden));
                    }
                }
                for (const auto &forbidden : std::as_const(rule.forbiddenTopLevelDirs)) {
                    const bool excepted = std::any_of(rule.exceptions.cbegin(), rule.exceptions.cend(),
                                                      [&](const Exception &e) {
                                                          return e.file == relPath && e.allowedDir == forbidden;
                                                      });
                    if (excepted)
                        continue;
                    if (forbiddenTopLevelFileNames.value(forbidden).contains(includeBasename)) {
                        violations.append(
                            QStringLiteral("  %1:%2 includes \"%3\" (forbidden flat include from top-level: %4)")
                                .arg(relPath)
                                .arg(lineNum)
                                .arg(includePath)
                                .arg(forbidden));
                    }
                }
                if (forbiddenSingleHeaders.contains(includeBasename)) {
                    violations.append(
                        QStringLiteral("  %1:%2 includes \"%3\" (forbidden header)")
                            .arg(relPath)
                            .arg(lineNum)
                            .arg(includePath));
                }
            }
        }

        return violations;
    }

private slots:
    void verifyLayerDependencies()
    {
        const QString rootDir = QStringLiteral(SOURCE_DIR);
        const QList<LayerRule> rules = layerRules();

        QStringList allViolations;

        for (const auto &rule : std::as_const(rules)) {
            const QStringList violations = findViolations(rootDir, rule);
            if (!violations.isEmpty()) {
                allViolations.append(
                    QStringLiteral("[%1] -> forbidden includes:").arg(rule.sourceDir));
                allViolations.append(violations);
            }
        }

        if (!allViolations.isEmpty()) {
            QString msg = QStringLiteral("Layer dependency violations found:\n");
            for (const auto &v : std::as_const(allViolations))
                msg += v + QStringLiteral("\n");
            QFAIL(qPrintable(msg));
        }
    }
};

QTEST_MAIN(TestLayerDependencies)
#include "tst_layer_dependencies.moc"
