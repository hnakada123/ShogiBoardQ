#ifndef JOSEKISTUDYUICONTROLLER_H
#define JOSEKISTUDYUICONTROLLER_H

/// @file josekistudyuicontroller.h
/// @brief 定跡学習（コース一覧・定跡ファイル暗記・メイン画面連携・操作可否ガード）

#include <QObject>
#include <QString>
#include <functional>

#include "josekistudydialog.h"
#include "shogitypes.h"

class JosekiBookSession;
class KifuFileController;
class KifuNavigationState;
class OperationPolicy;
class PieceSoundPlayer;
class QWidget;

/**
 * @brief メニュー・定跡ウィンドウ・定跡ツリー・ステータスバーの戦型からの「定跡学習」起動と
 *        メイン画面連携を統括する UI コントローラ
 */
class JosekiStudyUiController : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        QWidget* parentWidget = nullptr;                      ///< ダイアログの親（必須）
        PieceSoundPlayer* pieceSoundPlayer = nullptr;         ///< 学習画面の駒音再生先（任意）
        const OperationPolicy* operationPolicy = nullptr;     ///< 動作状態に基づく起動可否判定（任意）
        const JosekiBookSession* josekiBook = nullptr;        ///< 開いている定跡ファイル（任意）
        const KifuNavigationState* navState = nullptr;        ///< メイン画面の現在局面・手順取得（任意）
        KifuFileController* kifuFileController = nullptr;     ///< 未保存確認・SFEN 局面反映（任意）
    };

    explicit JosekiStudyUiController(const Deps& deps, QObject* parent = nullptr);

    /// メイン画面側（対局開始・検討ドック前面化）の連携フックを設定する
    void setMainWindowHandoffs(std::function<void(Turn)> openShidareMatchFromCurrent,
                               std::function<void()> showConsiderationDock);

    /// 実戦の悪手のやり直しドリルを開く（待機中のみ許可。解いた記録は progress があるときだけ付ける）。
    /// 解いていた局面をメイン画面（対局・検討）へ渡して閉じたら true（呼んだ側の画面も閉じて、メイン画面をふさがない）
    bool openPracticalDrill(const QList<JosekiReview::Item>& items, const QString& title,
                            JosekiStudyProgressRepository* progress = nullptr);

public slots:
    /// 定跡学習コース一覧ダイアログを開く（待機中のみ許可）
    void openCourseDialog();
    /// 指定コースを選択した状態でコース一覧ダイアログを開く（待機中のみ許可）
    void openCourseDialogForCourse(const QString& storageId);
    /// 開いている定跡ファイルから指定局面（空なら現在局面／平手）起点の暗記練習を直接開く
    void openBookDrillFromPosition(const QString& startSfen = {});

signals:
    /// コースの一覧が変わった（取り込み・削除）
    void courseCatalogChanged();

private slots:
    void dispatchPendingHandoff();

private:
    enum class PendingHandoff { None, PlayShidare, Consider };

    bool canOpenStudy() const;
    QString currentMainSfen() const;
    JosekiStudyDialog::MainWindowHandoff buildHandoff();
    bool applyPositionToMainWindow(const QString& sfen);
    bool requestPlayFromPosition(const QString& sfen, Turn learnerSide);
    bool requestConsiderPosition(const QString& sfen);

    Deps m_deps;
    std::function<void(Turn)> m_openShidareMatch;
    std::function<void()> m_showConsiderationDock;
    PendingHandoff m_pendingHandoff = PendingHandoff::None;
    Turn m_pendingHumanSide = Turn::Black;
};

#endif // JOSEKISTUDYUICONTROLLER_H
