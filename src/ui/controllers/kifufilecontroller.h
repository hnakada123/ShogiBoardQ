#ifndef KIFUFILECONTROLLER_H
#define KIFUFILECONTROLLER_H

/// @file kifufilecontroller.h
/// @brief 棋譜の文書とファイル（開く・保存・上書き・自動保存・貼り付け・クリップボードへのコピー）

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <memory>

#include "kifuformat.h"

class AppActivityState;
class KifuDocument;
class KifuLoader;
class KifuPasteDialog;
class KifuRecordSnapshot;
class OperationPolicy;
class PendingDocumentEditors;
class QProgressDialog;
class SfenCollectionDialog;
class QWidget;

/**
 * @brief 開いている棋譜の文書（KifuDocument）とファイルをつなぐ
 *
 * 読み込み（ファイル・貼り付け・局面）と保存（名前を付けて・上書き・自動）。コピーは KifuClipboardController。
 * 画面からの操作（ダイアログ・非同期の読み込み）と自動化 API の操作（ダイアログなし・同期）は、
 * 読み込み・保存の後始末（上書き保存先と未保存の状態）を同じ関数で行う。
 */
class KifuFileController : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        QWidget* parentWidget = nullptr;                ///< ダイアログの親（必須）
        KifuDocument* document = nullptr;               ///< 開いている棋譜（必須）
        KifuLoader* loader = nullptr; ///< 読み込み（全部の読み込みで1つを使い回す。必須）
        /// 動作状態（OperationPolicy 未指定時のフォールバック）
        const AppActivityState* activity = nullptr;
        /// 未確定の画面入力の確定・問い合わせ（省略可）
        const PendingDocumentEditors* pendingEditors = nullptr;
        /// 操作可否の集約ポリシー（棋譜を置き換えてよいかの判定）
        const OperationPolicy* operationPolicy = nullptr;
    };

    explicit KifuFileController(const Deps& deps, QObject* parent = nullptr);

    /// 未保存変更の確認。保存失敗・キャンセルのほか、確かめている間に別の棋譜に替わった（通信対局の次の局が
    /// 始まったなど）ときも、答えは前の棋譜についてのものなので、呼び出し元の操作を中止する（false）
    [[nodiscard]] bool confirmDiscardUnsaved();

public slots:
    /// 棋譜ファイルを選択して開く
    void chooseAndLoadKifuFile();
    /// 指定されたパスの棋譜ファイルを未保存確認のうえで非同期に開く（棋譜ライブラリ連携用）
    void openKifuFromPath(const QString& filePath);
    /// 名前を付けて保存
    void saveKifuToFile();
    /// 上書き保存
    void overwriteKifuFile();
    /// クリップボードから棋譜を貼り付け
    void pasteKifuFromClipboard();
    /// 棋譜貼り付けダイアログからの取り込み
    void onKifuPasteImportRequested(const QString& content);
    /// 局面集ビューアを開く（開いていれば前面に出す）。選んだ局面は onSfenCollectionPositionSelected で反映する
    void openSfenCollection();
    /// SFEN局面集から選択された局面を反映
    void onSfenCollectionPositionSelected(const QString& sfen);
    /// 開いている棋譜とは別の棋譜を、利用者がほかの画面で保存した（知らせるだけで、上書き保存先は変えない）
    void announceSavedElsewhere(const QString& filePath);

public:
    /// 棋譜を saveDir へ自動保存する（対局の終局時。形式は拡張子 extension）。保存したファイルを上書き保存先にする
    void autoSaveKifu(const QString& saveDir, const QString& extension);

    // --- 自動化 API 用の非対話 API（確認ダイアログを出さない。未保存の確認は呼び出し側が行う）---

    /// 未保存の変更があるか
    bool hasUnsavedChanges() const;
    /// 棋譜を読み込み・局面の反映で置き換えてよいか（待機中だけ。対局・検討・解析・局面編集の間は置き換えない）
    bool canReplaceRecord() const;
    /// 棋譜ファイルを読み込む（拡張子で形式を判定）。成功時は上書き保存先を更新する
    [[nodiscard]] bool loadKifuFile(const QString& filePath);
    /// 棋譜テキストを読み込む（形式は内容から判定）。上書き保存先はクリアする
    [[nodiscard]] bool loadKifuText(const QString& content);
    /// SFEN 局面を反映する。上書き保存先はクリアする
    [[nodiscard]] bool applySfenPosition(const QString& sfen);
    /// 指定パスへ保存する（形式は拡張子で決定）。ダイアログは出さず、失敗理由を errorText に返す。
    /// 成功時は上書き保存先を更新する
    [[nodiscard]] bool saveKifuToPath(const QString& filePath, QString* errorText = nullptr);
    /// 指定パスへ棋譜を書き出す（自動化 API 用: 上書き保存先や未保存状態を変更しない。L13）
    [[nodiscard]] bool exportKifuToPath(const QString& filePath, QString* errorText = nullptr);
    /// 開いている棋譜の format の行（未確定の画面入力も確定してから書き出す）
    QStringList exportLines(KifuFormat format, KifuEncoding encoding = KifuEncoding::Utf8) const;

signals:
    /// ステータスバーに出す知らせ
    void statusMessage(const QString& message, int timeout);
    /// 棋譜ファイルが保存（手動保存・上書き保存・自動保存・詰将棋の画面での保存）された
    void kifuSaved(const QString& filePath);
    /// 棋譜ファイルを開いた、または利用者が保存した（終局の自動保存では出さない）
    void kifuFileUsed(const QString& filePath);

private slots:
    void onAsyncLoadFinished(bool success);

private:
    /// 棋譜を置き換えられない状態なら知らせて true
    bool refuseReplacingRecord();
    /// 棋譜を置き換えてよい状態で、未保存の棋譜の確認も済んだか（ダイアログの後に状態も確かめ直す）
    [[nodiscard]] bool prepareToReplaceRecord();

    /// 読み込んだものの出どころ（読み込みの後始末が違う）
    enum class Source {
        File,         ///< 棋譜ファイル（上書き保存先にし、変更なしとする）
        Text,         ///< 貼り付けた・自動化 API で渡した棋譜の文字（ファイルにない内容として未保存にする）
        Position,     ///< 自動化 API で反映した局面（未保存にする）
        Collection,   ///< 局面集から反映した局面（局面集に残っているので変更なしとし、上書き保存先は持たない）
    };

    /// 保存ファイル名の既定値（対局情報の対局者名と今の日時。拡張子は extension）
    QString defaultFileName(const QString& extension) const;
    void startAsyncLoad(const QString& input, Source source);
    /// 読み込みの後始末（画面・自動化 API のどちらの読み込みでも同じ）
    void finishLoad(bool success, Source source, const QString& path);

    /**
     * @brief 保存を始めたときの棋譜と、その保存先
     *
     * 保存先・形式を聞いている間にも、通信対局の次の局が始まって文書は別の棋譜に替わる。聞く前に写しを取り、
     * 最後までそれを書く
     */
    struct SavingRecord {
        std::unique_ptr<const KifuRecordSnapshot> record;
        quint64 generation = 0;     ///< KifuDocument::generation（保存の後、別の棋譜に替わっていないかを見る）
        QString filePath;           ///< 上書き保存先（なければ空）
        QString defaultFileName;    ///< 名前を付けて保存の既定のファイル名
        bool modified = false;      ///< 未保存の変更があるか
    };
    /// 入力中の編集を確定して、今の棋譜の写しを取る
    SavingRecord beginSaving() const;
    /// 今の棋譜の写し（入力中の編集は確定しない）
    SavingRecord currentRecord() const;
    /// 名前を付けて保存する（保存したら true）
    bool saveWithDialog(const SavingRecord& saving);
    /// 上書き保存する（保存先がなければ名前を付けて保存する。保存したら true）
    bool saveInPlace(const SavingRecord& saving);
    /// path に保存する（形式は拡張子）。dialogParent があれば、失うものと Shift_JIS で表せない文字を確認する
    bool writeToPath(const SavingRecord& saving, const QString& filePath, QWidget* dialogParent, QString* errorText);
    void markSaved(const QString& filePath, const QString& message);
    /// 保存を終える。保存を始めたときから別の棋譜に替わっていれば、今の棋譜は保存済みにせず、上書き保存先にもしない
    void finishSaving(const SavingRecord& saving, const QString& filePath, const QString& message);

    Deps m_deps;
    QPointer<KifuPasteDialog> m_kifuPasteDialog;
    /// 局面集ビューア（開いている間は1つだけ。閉じると破棄される）
    QPointer<SfenCollectionDialog> m_sfenCollectionDialog;
    QPointer<QProgressDialog> m_loadProgress;
    QString m_pendingLoadPath;
    Source m_pendingSource = Source::File;
    bool m_asyncLoadPending = false;   ///< このクラスが始めた非同期の読み込みの終わりを待っている
};

#endif // KIFUFILECONTROLLER_H
