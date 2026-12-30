#ifndef MISTAKEREVIEWCONTROLLER_H
#define MISTAKEREVIEWCONTROLLER_H

/// @file mistakereviewcontroller.h
/// @brief 過去の悪手の復習帳（対局をまたぐ復習）の操作

#include <QList>
#include <QObject>
#include <QPointer>
#include <QStringList>

#include "mistakedeck.h"
#include "shogitypes.h"

class JosekiStudyUiController;
class KifuAnalysisListModel;
class KifuAnalysisSession;
class KifuDocument;
class MistakeReviewDialog;
class OperationPolicy;
class QMenu;
class QStatusBar;
class QWidget;


/**
 * @brief 棋譜解析の結果から悪手を復習帳に入れ、日をあけて解き直す画面を開く
 *
 * 解析が最後まで終わったら、棋譜の対局者名が自分の名前（ownNames()）と同じ側の悪手・疑問手を入れる
 * （設定で止められる）。ほかの人の棋譜の手や選んだ1手は、解析の結果のメニューから入れる。
 */
class MistakeReviewController : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        QWidget* parentWidget = nullptr;                      ///< ダイアログの親（必須）
        const KifuDocument* document = nullptr;               ///< 解析した棋譜の対局者名（必須）
        const KifuAnalysisListModel* analysisModel = nullptr; ///< 解析の結果（必須）
        const KifuAnalysisSession* analysis = nullptr;        ///< 解析の終わりの知らせ（必須）
        JosekiStudyUiController* studyUi = nullptr;           ///< 解く画面の起動先（必須）
        const OperationPolicy* operationPolicy = nullptr;     ///< 動作状態に基づく起動可否判定（任意）
        QStatusBar* statusBar = nullptr;                      ///< 入れた数の知らせ（任意）
        QString dataDirectory;                                ///< 復習帳の置き場所（空ならアプリのデータの場所）
    };

    explicit MistakeReviewController(const Deps& deps, QObject* parent = nullptr);
    ~MistakeReviewController() override;

    /// 自分の名前（対局開始の画面の対局者名と、棋譜ライブラリの戦績で指定した名前）
    static QStringList ownNames();

    /// 「復習ドリル…」のメニューに、判定の重い手 severeRows を先手・後手ごとに入れる項目と、復習帳を開く項目を足す
    void addMenuItems(QMenu* menu, const QList<int>& severeRows);
    /// 結果の行の右クリックのメニューに、その手を入れる項目を足す
    void addRowItem(QMenu* menu, int row);

    /// 解析の結果の行を復習帳に入れ、入れた数を知らせる。新しく増えた数を返す（失敗は -1）
    int addRows(const QList<int>& rows);
    MistakeDeck& deck() { return m_deck; }

public slots:
    /// 復習帳を開く（待機中だけ）
    void openReview();

private slots:
    void onAnalysisFinished(bool completed);
    void onAddTriggered();
    void onDrillRequested(const QList<MistakeQuestion>& questions);

private:
    QList<int> rowsOf(const QList<int>& rows, Turn side) const;
    void addAction(QMenu* menu, const QString& text, const QList<int>& rows, const QString& objectName);

    Deps m_deps;
    MistakeDeck m_deck;
    QPointer<MistakeReviewDialog> m_dialog;
};

#endif // MISTAKEREVIEWCONTROLLER_H
