/// @file engineregistrationhandler.cpp
/// @brief エンジン登録ハンドラクラスの実装（usi〜usiok の問い合わせ・オプションの解析・設定の保存）

#include "engineregistrationhandler.h"
#include "usienginesession.h"
#include "usilineparser.h"
#include "engineprofilestore.h"
#include "logcategories.h"
#include <QFileInfo>
#include <utility>


namespace {
/// 起動から usiok までの待ち時間（オプションの多いエンジンは報告に時間がかかる）
constexpr int kUsiOkTimeoutMs = 30000;
} // namespace

EngineRegistrationHandler::EngineRegistrationHandler(QObject *parent)
    : QObject(parent)
    , m_probe(new UsiEngineSession(this))
{
    m_probe->setInitializationTimeoutMs(kUsiOkTimeoutMs);
    connect(m_probe, &UsiEngineSession::ready, this, &EngineRegistrationHandler::onProbeReady);
    connect(m_probe, &UsiEngineSession::errorOccurred, this, &EngineRegistrationHandler::onProbeError);
}

EngineRegistrationHandler::~EngineRegistrationHandler()
{
    // 応答しないエンジンも、終了の監視へ引き渡して待たずに戻る
    m_probe->quit();
}

// 設定ファイルからエンジンリストを読み込む。
void EngineRegistrationHandler::loadEnginesFromSettings()
{
    m_engines = RegisteredEngines::load();
    emit enginesChanged();
}

bool EngineRegistrationHandler::isRunnableFile(const QString& filePath)
{
    QFileInfo fi(filePath);
    return fi.exists() && fi.isFile() && fi.isExecutable();
}

void EngineRegistrationHandler::setRegistrationInProgress(bool inProgress)
{
    if (m_registrationInProgress == inProgress) return;
    m_registrationInProgress = inProgress;
    emit registrationInProgressChanged(inProgress);
}

void EngineRegistrationHandler::startRegistration(const QString& filePath)
{
    if (m_registrationInProgress) return;

    m_errorOccurred = false;
    m_fileName = RegisteredEngines::canonicalPath(filePath);
    m_engineIdName.clear();
    m_engineIdAuthor.clear();

    if (!QFileInfo(filePath).isFile()) {
        setError(tr("エンジンファイルが見つかりません: %1").arg(filePath));
        return;
    }
    // 同じ実行ファイル（パスを正規化して比べる）は二重に登録しない（内蔵エンジンは別枠）
    if (const std::optional<EngineEntry> existing = m_engines.findUserByPath(filePath)) {
        setError(tr("エンジン %1 は既に追加されています。").arg(existing->name));
        return;
    }
    if (!isRunnableFile(filePath)) {
        setError(tr("指定したファイルは実行可能なエンジンではありません: %1").arg(filePath));
        return;
    }
    setRegistrationInProgress(true);
    // 起動できなかったときは、戻った後に onProbeError で届く
    m_probe->probeAsync(QFileInfo(filePath).absoluteFilePath());
}

void EngineRegistrationHandler::cancelRegistration()
{
    if (!m_registrationInProgress) return;
    m_probe->quit();
    setRegistrationInProgress(false);
}

bool EngineRegistrationHandler::isRegistrationInProgress() const
{
    return m_registrationInProgress;
}

void EngineRegistrationHandler::onProbeReady()
{
    const QString engineName = m_probe->reportedEngineName();
    const QString engineAuthor = m_probe->reportedEngineAuthor();
    const QList<UsiProtocolMachine::ReportedOptionEntry> optionEntries = m_probe->reportedOptionEntries();
    m_probe->quit();
    if (engineName.trimmed().isEmpty()) {
        setRegistrationInProgress(false);
        setError(tr("エンジン名(id name)を取得できませんでした"));
        return;
    }
    registerEngine(engineName, engineAuthor, optionEntries);
}

void EngineRegistrationHandler::onProbeError(const QString& message)
{
    if (!m_registrationInProgress) return;
    qCWarning(lcEngine) << "engine registration failed:" << message;
    setRegistrationInProgress(false);
    setError(m_probe->lastErrorKind() == UsiErrorKind::HandshakeTimeout
                 ? tr("エンジンからの応答がタイムアウトしました")
                 : tr("エンジンの起動に失敗しました: %1").arg(m_fileName));
}

void EngineRegistrationHandler::registerEngine(const QString& engineName, const QString& engineAuthor,
                                               const QList<UsiProtocolMachine::ReportedOptionEntry>& optionEntries)
{
    // 別の実行ファイルが同じ id name を名乗る
    // （評価関数だけ違うビルドなど）ときは、登録名に番号を付けて別のエンジンとして登録する。
    // 登録名は設定（オプション・先読み）を保存する名前にもなるので、エンジンごとに設定が分かれる
    m_engineIdName = m_engines.uniqueName(engineName);
    m_engineIdAuthor = engineAuthor;

    // オプションを読めたエンジンだけを一覧に足す（読めなければ一覧も設定も変えない）
    collectValidatedOptions(optionEntries);
    if (m_errorOccurred) {
        setRegistrationInProgress(false);
        return;
    }

    EngineEntry engine;
    engine.name = m_engineIdName;
    engine.path = m_fileName;
    engine.author = m_engineIdAuthor;
    // ユーザー登録エンジンは内蔵エンジンの前（ユーザー登録の末尾）に追加する
    m_engines.insert(m_engines.userEngineCount(), engine);

    EngineProfileStore::saveEngines(m_engines.entries());
    EngineProfileStore::saveOptions(m_engineIdName, m_engineOptions);

    setRegistrationInProgress(false);
    emit enginesChanged();
    emit engineRegistered(m_engineIdName);
}

void EngineRegistrationHandler::registerEngine(const QString& engineName, const QString& engineAuthor,
                                               const QStringList& optionLines)
{
    QList<UsiProtocolMachine::ReportedOptionEntry> entries;
    entries.reserve(optionLines.size());
    for (const QString& line : optionLines) {
        QString parseError;
        std::optional<EngineOption> parsed = UsiLineParser::parseOption(line, &parseError);
        entries.append(UsiProtocolMachine::ReportedOptionEntry{line, std::move(parsed), std::move(parseError)});
    }
    registerEngine(engineName, engineAuthor, entries);
}

// 指定インデックスのエンジンを削除し設定を更新する。
void EngineRegistrationHandler::removeEngineAt(int index)
{
    if (index < 0 || index >= m_engines.entries().size()) {
        qCWarning(lcEngine) << "removeEngineAt: invalid index" << index;
        return;
    }
    if (m_engines.entries().at(index).builtin) return;

    const QString removeEngineName = m_engines.entries().at(index).name;
    m_engines.removeAt(index);

    EngineProfileStore::saveEngines(m_engines.entries());
    EngineProfileStore::removeEngine(removeEngineName);
    emit enginesChanged();
}

void EngineRegistrationHandler::moveEngine(int from, int to)
{
    const auto size = m_engines.entries().size();
    if (from == to || from < 0 || from >= size || to < 0 || to >= size) return;
    if (m_engines.entries().at(from).builtin || m_engines.entries().at(to).builtin) return;
    m_engines.move(from, to);
    // 思考設定は登録名で保存しているので、順を変えても一覧の保存だけでよい
    EngineProfileStore::saveEngines(m_engines.entries());
    emit enginesChanged();
}

bool EngineRegistrationHandler::relocateEngine(int index, const QString& filePath)
{
    if (index < 0 || index >= m_engines.entries().size()) return false;
    if (m_engines.entries().at(index).builtin) return false;
    if (!isRunnableFile(filePath)) {
        setError(tr("指定したファイルは実行可能なエンジンではありません: %1").arg(filePath));
        return false;
    }
    // 別の登録と同じ実行ファイルにはしない（同じ登録の同じ場所は、そのまま保存し直すだけ）
    const int existing = m_engines.indexOfUserPath(filePath);
    if (existing >= 0 && existing != index) {
        setError(tr("エンジン %1 は既に追加されています。").arg(m_engines.entries().at(existing).name));
        return false;
    }
    m_engines.setPath(index, RegisteredEngines::canonicalPath(filePath));
    EngineProfileStore::saveEngines(m_engines.entries());
    emit enginesChanged();
    return true;
}

// --- USIプロトコル解析・検証 ---

// ハンドシェイク中に解析済みのオプション一覧を検証し、m_engineOptions へ格納する。
void EngineRegistrationHandler::collectValidatedOptions(
    const QList<UsiProtocolMachine::ReportedOptionEntry>& entries)
{
    // optionリストを初期化する。これをしないと以前読み込んだエンジンのoptionリストが残ってしまう。
    m_engineOptions.clear();
    m_engineOptions.reserve(entries.size() + 1);
    QSet<QString> seenNames;
    seenNames.reserve(entries.size() + 1);

    for (const UsiProtocolMachine::ReportedOptionEntry& entry : entries) {
        appendValidatedOption(entry, seenNames);
        if (m_errorOccurred) return;
    }

    // USI_Hashオプションが存在しない場合は追加する。
    if (!seenNames.contains(QStringLiteral("USI_Hash"))) {
        addOption(QStringLiteral("USI_Hash"), QString::fromLatin1(EngineOption::kTypeSpin),
                  QStringLiteral("1024"), QStringLiteral("1"), QStringLiteral("2000"), QStringLiteral("1024"));
        qCDebug(lcEngine) << tr("USI_Hash option added.");
    }

    // USI_Ponderは自動追加しない。先読み許可と未報告オプションへの通知方針は
    // EngineProfileStore の先読みの設定で管理し、エンジン設定画面の共通項目で変更する。
}

void EngineRegistrationHandler::appendValidatedOption(
    const UsiProtocolMachine::ReportedOptionEntry& entry, QSet<QString>& seenNames)
{
    if (!entry.option) {
        qCWarning(lcEngine) << "parseOptionLine: invalid option line:" << entry.parseError << entry.rawLine;
        setError(tr("オプション行の形式が無効です。"));
        return;
    }

    if (seenNames.contains(entry.option->name)) {
        setError(tr("重複したエンジンオプションが見つかりました。"));
        return;
    }

    seenNames.insert(entry.option->name);
    m_engineOptions.append(*entry.option); // 値は既定値から始める
}

// テスト互換口: 将棋エンジンから送信されたオプション行を解析し、エンジンオプションリストに追加する。
void EngineRegistrationHandler::parseOptionLine(const QString& line)
{
    QString parseError;
    UsiProtocolMachine::ReportedOptionEntry entry;
    entry.rawLine = line;
    entry.option = UsiLineParser::parseOption(line, &parseError);
    entry.parseError = std::move(parseError);

    QSet<QString> seenNames;
    seenNames.reserve(m_engineOptions.size() + 1);
    for (const EngineOption& existing : std::as_const(m_engineOptions)) {
        seenNames.insert(existing.name);
    }
    appendValidatedOption(entry, seenNames);
}

// エンジンオプション構造体に値を設定する。
void EngineRegistrationHandler::addOption(const QString& name, const QString& type, const QString& defaultValue, const QString& min, const QString& max, const QString& currentValue)
{
    EngineOption option{name, type, defaultValue, min, max, currentValue, QStringList()};
    m_engineOptions.append(option);
}

// エラー設定＋シグナル送出
void EngineRegistrationHandler::setError(const QString& message)
{
    m_errorOccurred = true;
    emit errorOccurred(message);
}
