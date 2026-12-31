#ifndef KIFULIBRARYSESSION_H
#define KIFULIBRARYSESSION_H

/// @file kifulibrarysession.h
/// @brief 棋譜ライブラリ（索引・対象フォルダ・スキャン・戦型の判定器）の持ち主

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include "asynctaskrunner.h"
#include "josekiopeningdetector.h"
#include "kifulibraryrepository.h"
#include "kifulibraryscanner.h"

/**
 * @brief 対象フォルダの棋譜を索引に入れ、保存した棋譜を反映する
 *
 * 画面（KifuLibraryDialog）は表示と操作だけを受け持ち、開いていない間も、スキャンと、保存した棋譜の反映は
 * ここで続く。索引と判定器は初めて使うときに用意する（作っただけではファイルを作らない）。
 * 対象フォルダの正本は設定（GameSettings::kifuLibraryFolderList）で、使うたびに読む（一度も登録していない間は
 * 対局の自動保存先に従う）。
 */
class KifuLibrarySession : public QObject
{
    Q_OBJECT

public:
    /// dataDirectory は索引の置き場所（空ならアプリのデータの場所）
    explicit KifuLibrarySession(const QString& dataDirectory = {}, QObject* parent = nullptr);
    ~KifuLibrarySession() override;

    /// 索引（検索・戦績）
    KifuLibraryRepository& index() { return m_index; }

    QStringList folders() const;
    /// フォルダを登録してスキャンを始める。登録したフォルダの正規化したパス（スキャン中・無いフォルダなら空）を返す
    QString addFolder(const QString& directoryPath);
    /// フォルダの登録を解除し、ほかの対象フォルダの下にもない棋譜を索引から外す（スキャン中は何もしない）
    void removeFolder(const QString& folder);

    /// 対象フォルダの新しい棋譜・変わった棋譜を読む（スキャン中・対象フォルダが無いときは何もしない）
    void startScan();
    /// スキャン中か（走査を終えて、結果を索引に入れる前も含む）
    bool isScanning() const { return m_scan.isPending(); }
    /// スキャンの進み（読む棋譜の数がまだ分からない間は total が 0）
    struct Progress {
        int done = 0;
        int total = 0;
    };
    Progress progress() const { return m_progress; }

    /// 戦型・囲いの番号から、今の表示言語の名前
    const QHash<QString, QString>& openingTitles();

    /// 索引によく出る対局者の名前（登録エンジンの名前を除く。「自分の対局者名」の候補）
    QStringList frequentHumanNames(int maxCount);

public slots:
    /// 保存した棋譜が対象フォルダの下にあれば、すぐ索引に入れる（スキャン中でもよい）
    void addSavedFile(const QString& filePath);
    /// 定跡学習のコースが変わった（次に使うときに読み直す）
    void reloadOpenings();

signals:
    /// スキャンを始めた・終えた
    void scanningChanged();
    void progressChanged();
    /// 索引か対象フォルダが変わった
    void libraryChanged();
    void openingTitlesChanged();

private slots:
    void onScanRange(int minimum, int maximum);
    void onScanValue(int value);
    void onScanFinished();

private:
    const JosekiOpeningDetector& detector();
    void loadOpenings();

    KifuLibraryRepository m_index;
    AsyncTaskRunner<KifuLibraryScanner::BatchResult> m_scan;
    Progress m_progress;
    QStringList m_scannedFolders;    ///< 進行中のスキャンの対象
    QSet<QString> m_savedDuringScan; ///< スキャン中に保存されて索引に入れた棋譜（正規化済みのパス）

    bool m_openingsLoaded = false;
    JosekiOpeningDetector m_detector;
    QHash<QString, QString> m_openingTitles;
};

#endif // KIFULIBRARYSESSION_H
