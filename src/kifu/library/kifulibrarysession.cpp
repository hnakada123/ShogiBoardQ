/// @file kifulibrarysession.cpp
/// @brief 棋譜ライブラリの持ち主の実装

#include "kifulibrarysession.h"

#include "builtinengines.h"
#include "gamesettings.h"
#include "josekicoursecatalog.h"
#include "josekicoursetext.h"
#include "kifulibraryfolders.h"
#include "registeredengines.h"

#include <QFileInfo>

#include <algorithm>
#include <utility>

KifuLibrarySession::KifuLibrarySession(const QString& dataDirectory, QObject* parent)
    : QObject(parent)
    , m_index(dataDirectory)
{
    m_scan.connectProgressRange(this, &KifuLibrarySession::onScanRange);
    m_scan.connectProgressValue(this, &KifuLibrarySession::onScanValue);
    m_scan.connectFinished(this, &KifuLibrarySession::onScanFinished);
}

KifuLibrarySession::~KifuLibrarySession()
{
    m_scan.cancelAndWait();
}

QStringList KifuLibrarySession::folders() const
{
    return GameSettings::kifuLibraryFolderList();
}

QString KifuLibrarySession::addFolder(const QString& directoryPath)
{
    if (isScanning() || directoryPath.isEmpty()) return {};
    QString canonical = QFileInfo(directoryPath).canonicalFilePath();
    if (canonical.isEmpty()) return {};
    QStringList list = folders();
    if (!list.contains(canonical)) {
        list.append(canonical);
        GameSettings::kifuLibraryFolders.set(list);
        emit libraryChanged();
    }
    startScan();
    return canonical;
}

void KifuLibrarySession::removeFolder(const QString& folder)
{
    QStringList list = folders();
    if (isScanning() || list.removeAll(folder) == 0) return;
    GameSettings::kifuLibraryFolders.set(list);
    m_index.removeOutside(list);
    emit libraryChanged();
}

void KifuLibrarySession::startScan()
{
    const QStringList targets = folders();
    if (isScanning() || targets.isEmpty()) return;
    const QHash<QString, KifuLibraryScanner::FileStamp> stamps = m_index.knownFileStamps();
    m_scannedFolders = targets;
    m_savedDuringScan.clear();
    m_progress = {};
    m_scan.startWithProgress(
        [targets, stamps, detector = detector()](QPromise<KifuLibraryScanner::BatchResult>& promise,
                                                 const CancelFlag& cancel) {
            KifuLibraryScanner::BatchResult batch = KifuLibraryScanner::scanDirectories(
                targets, stamps, detector, cancel, [&promise](int current, int total) {
                    promise.setProgressRange(0, qMax(1, total));
                    promise.setProgressValue(current);
                });
            promise.addResult(std::move(batch));
        },
        []() {
            // 途中で落ちた走査の結果では、何も足さず、何も外さない
            KifuLibraryScanner::BatchResult failed;
            failed.canceled = true;
            return failed;
        });
    emit scanningChanged();
}

void KifuLibrarySession::onScanRange(int minimum, int maximum)
{
    m_progress.total = maximum - minimum;
    emit progressChanged();
}

void KifuLibrarySession::onScanValue(int value)
{
    m_progress.done = value;
    emit progressChanged();
}

void KifuLibrarySession::onScanFinished()
{
    std::optional<KifuLibraryScanner::BatchResult> batch = m_scan.takeResult();
    if (batch && !batch->canceled) {
        // スキャン中に保存した棋譜は、走査した内容より索引のほうが新しい（ファイルの一覧にも無いことがある）
        batch->updated.removeIf([this](const KifuLibraryScannedGame& game) {
            return m_savedDuringScan.contains(game.record.filePath);
        });
        if (!batch->updated.isEmpty()) m_index.upsertGames(batch->updated);
        // スキャンの間に対象フォルダが変わっていたら（自動保存先を替えたなど）、整理は次のスキャンに任せる
        if (m_scannedFolders == folders()) {
            QSet<QString> present(batch->presentPaths.cbegin(), batch->presentPaths.cend());
            present.unite(m_savedDuringScan);
            m_index.pruneAfterScan(m_scannedFolders, present);
        }
    }
    emit scanningChanged();
    emit libraryChanged();
}

void KifuLibrarySession::addSavedFile(const QString& filePath)
{
    if (!KifuLibraryFolders(folders()).coversFile(filePath)) return;
    if (!m_index.upsertSingleFile(filePath, detector())) return;
    // 走査のスレッドは索引に書かないので、スキャン中でもすぐ入れられる。走査の結果のほうが古いことだけ覚えておく
    if (isScanning()) m_savedDuringScan.insert(QFileInfo(filePath).canonicalFilePath());
    emit libraryChanged();
}

void KifuLibrarySession::loadOpenings()
{
    if (m_openingsLoaded) return;
    m_openingsLoaded = true;
    JosekiCourseCatalog catalog;
    catalog.reload();
    m_detector.buildFromCatalog(catalog);
    m_openingTitles.clear();
    const QString locale = JosekiCourseText::currentLocaleCode();
    const QList<JosekiCourse> courses = catalog.courses();
    for (const JosekiCourse& course : courses)
        m_openingTitles.insert(course.storageId, course.translate(course.titleKey, locale));
}

const JosekiOpeningDetector& KifuLibrarySession::detector()
{
    loadOpenings();
    return m_detector;
}

const QHash<QString, QString>& KifuLibrarySession::openingTitles()
{
    loadOpenings();
    return m_openingTitles;
}

void KifuLibrarySession::reloadOpenings()
{
    m_openingsLoaded = false;
    emit openingTitlesChanged();
}

QStringList KifuLibrarySession::frequentHumanNames(int maxCount)
{
    // 棋譜では「Shidare 1.0.9」「名前（5級）」のように、エンジンの名前の後ろに版や強さが付く
    QStringList engines{QLatin1String(BuiltinEngines::kShidareName)};
    engines += RegisteredEngines::load().names();
    const auto isEngine = [&engines](const QString& name) {
        return std::any_of(engines.cbegin(), engines.cend(), [&name](const QString& engine) {
            if (!name.startsWith(engine)) return false;
            const QStringView rest = QStringView(name).mid(engine.size());
            return rest.isEmpty() || rest.front() == u' ' || rest.front() == u'（';
        });
    };
    constexpr int kSearchedNames = 50;
    QStringList names = m_index.frequentPlayerNames(kSearchedNames);
    names.removeIf(isEngine);
    return names.mid(0, maxCount);
}
