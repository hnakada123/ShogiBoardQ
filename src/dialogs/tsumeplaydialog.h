#ifndef TSUMEPLAYDIALOG_H
#define TSUMEPLAYDIALOG_H

#include <QDialog>
#include <QPointer>
#include <QTimer>
#include "boardinputroute.h"
#include "shogitypes.h"
#include "tsumecollection.h"
#include "tsumegamesession.h"

class ShogiBoard;
class ShogiView;
class BoardViewerWidget;
class BoardInteractionController;
class TsumeProgressStore;
class TsumeLineReplay;
class TsumeReplySurvey;
class TsumeHintControl;
class TsumeReplyListWindow;
class PvMoveStripArea;
class PvBoardDialog;
class QAction;
class QHBoxLayout;
class QVBoxLayout;
class QStackedWidget;
class QLabel;
class QPushButton;
class QSpinBox;
namespace TsumeKifuExport {
class Record;
}

/// 一覧で選んだ1問を、既存の ShogiView で解く画面。盤で指した手の行き先（BoardInputRoute）は解答の受け付け
class TsumePlayDialog : public QDialog, private BoardInputRoute
{
    Q_OBJECT
public:
    explicit TsumePlayDialog(QWidget* parent = nullptr);
    ~TsumePlayDialog() override;
    void setProblem(const TsumeProblem& problem, int number, const QString& enginePath,
                    TsumeProgressStore* store, int timeoutSec);
    /// 一覧の前後に問題があるときだけ「前の問題」「次の問題」を押せるようにする。
    void setProblemNavigation(bool hasPrevious, bool hasNext);
    int timeoutSec() const;

signals:
    void previousProblemRequested();
    void nextProblemRequested();
    /// 対局中の攻め方・玉方の指し手と、手順の再生中に盤で指した玉方の応手を、盤に反映した
    /// （駒音を鳴らすため。局面送りでは出さない）
    void movePlayed();

protected:
    void done(int result) override;

private:
    // --- BoardInputRoute（盤で指した手） ---
    bool acceptsInput() const override;
    void submit(const QPoint& from, const QPoint& to) override;

private slots:
    void selectProblem();
    void updatePosition(const QString& sfen, const QString& move);
    void onSessionPositionChanged(const QString& sfen, const QString& move);
    void updateState();
    void showOutcome(TsumeGameSession::Outcome outcome, int remaining);
    void showPendingOutcome();
    void rejectMove();
    void updateTimeLimit();
    /// 「正解手順」: 正解手順を開始局面から再生する
    void openSolution();
    /// 「応手を調べる」: 対局で指した手順を出し、玉方が応手を選んだ局面で別の応手を指せるようにする
    void examineReplies();
    void replayFirst();
    void replayPrevious();
    void replayNext();
    void replayLast();
    /// 表示中の手順の ply 手目を指した局面を出す（0 は開始局面。手順の帯の語を押したときも）
    void seekReplay(int ply);
    /// 「元の手順に戻る」: 変化をやめ、分かれた局面へ戻る
    void leaveVariation();
    /// 「詰み手順を見る」: 別の応手の後の詰みまでの手順を、読み筋盤の別のウィンドウで開く
    void openMateLine();
    /// 「応手の一覧」: 玉方が指せる応手をすべて並べ、それぞれの後の詰みまでの手数を別のウィンドウに出す
    void openReplyList();
    /// 「応手の一覧」で選んだ応手を、表示中の手順の ply 手目の局面で指す
    void chooseReply(int ply, const QString& move);
    void copyLine();
    /// 「棋譜をコピー」: 表示している元の手順と、この問題で調べた変化を、変化付きの KIF でクリップボードに入れる
    void copyKifu();
    /// 「棋譜を保存…」: 同じ棋譜を、本体の「名前を付けて保存」と同じダイアログ・形式でファイルに保存する
    void saveKifu();
    void returnToGame();
    void stopSearch();
    void retrySearch();
    void onFlipToggled(bool flipped);
    void cancelBoardSelection();

private:
    void buildUi();
    void buildActionControls(QVBoxLayout* layout);
    void buildReplayUi();
    void buildBoardControls(QVBoxLayout* layout);
    /// 操作列 row に、手順の再生の間だけ button を出す場所を足す（出さないときは空のページ idle）
    QStackedWidget* addReviewSlot(QPushButton* button, QWidget** idle, QHBoxLayout* row);
    void applyBoardOrientation();
    /// 盤に出す対局者名（攻め方は「あなた」、玉方は Hayanagi）
    QString playerName(Turn side) const;
    /// 手順の再生で開いたウィンドウ（詰み手順の読み筋盤・応手の一覧）を閉じる（対局中は手順を見せない）
    void closeReviewWindows();
    /// 表示している元の手順を本譜、この問題で調べた変化を変化にした棋譜（「棋譜をコピー」「棋譜を保存…」）
    TsumeKifuExport::Record examinedRecord() const;
    /// 「応手の一覧」を開いていれば、表示中の局面の応手を確かめさせる
    void surveyReplies();
    /// 詰んだ局面 mateSfen で、攻め方に残る持ち駒の表記
    QString attackerHand(const QString& mateSfen) const;
    /// 案内の欄（手順の表示と状態表示）を、今の動作と探索の状態に合わせる
    void updateReplayInfo();
    /// 手順の帯の語を、表示中の手順（入れ替わっていれば作り直す）と今の局面に合わせる
    void showReplayLine();
    /// 再生中の手順の見出し（「正解手順: 15 / 31手」など）
    QString replayHeading() const;
    /// 再生中の手順の案内（変化の結果・別の応手を指せること）
    QString replayGuide() const;
    /// 手順の再生を始める（対局中の状態表示を覚える）
    void enterReview();
    /// 手順を再生できる（詰み手数が分かり、応手を探索していない）
    bool canReview() const;
    int timeoutMs() const;
    /// 部品の有効・無効と切り替える欄を、controlStates() の表に合わせる
    void applyControlStates();
    void cancelPendingOutcome();
    /// 案内文と状態表示の高さを今の文字に合わせる（盤を文字の大きさで動かさない）
    void fitInfoToFont();

    /// 上段: 問題番号・前後の問題・判定時間・挑戦履歴
    struct ProblemBar {
        QLabel* header = nullptr;
        QPushButton* previous = nullptr;
        QPushButton* next = nullptr;
        QSpinBox* timeout = nullptr;
        QLabel* history = nullptr;
    };
    /// 盤の上下の案内: 案内文と手順（正解手順・対局の手順・変化）を切り替える領域、盤の下の状態表示
    struct InfoPanel {
        QStackedWidget* stack = nullptr;
        QLabel* lineStatus = nullptr;
        PvMoveStripArea* line = nullptr;   ///< 手順の手の帯（今の局面の手を塗り、押した手の局面へ移る）
        QAction* copyLine = nullptr;       ///< 帯の右クリックのメニューの「正解手順をコピー」
        QLabel* status = nullptr;
    };
    /// 盤の下の操作: 対局中の操作と、探索の中止・再判定
    struct ActionPanel {
        QStackedWidget* stack = nullptr;
        QWidget* game = nullptr;
        QPushButton* restart = nullptr;
        QPushButton* undo = nullptr;
        QPushButton* examine = nullptr;   ///< 「応手を調べる」
        QStackedWidget* search = nullptr;   ///< 「探索中止」と「再判定」を切り替える場所（どちらも出さないときは空）
        QWidget* searchIdle = nullptr;
        QPushButton* stop = nullptr;
        QPushButton* retry = nullptr;
    };
    /// 手順の再生: 局面送り・変化から戻るボタン（盤の下）と、詰み手順・応手の一覧を開くボタンと、対局・再生を切り替えるボタン（盤の上）
    struct ReplayPanel {
        QWidget* row = nullptr;
        QPushButton* first = nullptr;
        QPushButton* previous = nullptr;
        QPushButton* next = nullptr;
        QPushButton* last = nullptr;
        QPushButton* leaveVariation = nullptr;   ///< 「元の手順に戻る」
        QStackedWidget* mateLineSlot = nullptr;  ///< 「詰み手順を見る」を出す場所（出さないときは空）
        QWidget* mateLineIdle = nullptr;
        QPushButton* mateLine = nullptr;         ///< 「詰み手順を見る」
        QStackedWidget* replyListSlot = nullptr; ///< 「応手の一覧」を出す場所（対局中は「ヒント」の m_hintControl）
        QWidget* replyListIdle = nullptr;
        QPushButton* replyList = nullptr;        ///< 「応手の一覧」
        QStackedWidget* copyKifuSlot = nullptr;  ///< 「棋譜をコピー」を出す場所（最下段の「一覧に戻る」の左。対局中は空）
        QWidget* copyKifuIdle = nullptr;
        QPushButton* copyKifu = nullptr;         ///< 「棋譜をコピー」
        QStackedWidget* saveKifuSlot = nullptr;  ///< 「棋譜を保存…」を出す場所（「棋譜をコピー」の右。対局中は空）
        QWidget* saveKifuIdle = nullptr;
        QPushButton* saveKifu = nullptr;         ///< 「棋譜を保存…」
        QStackedWidget* modeButton = nullptr;
        QPushButton* showSolution = nullptr;
        QPushButton* returnToGame = nullptr;
    };

    /// 対局（自分で解く）と、手順の再生（正解手順か対局で指した手順。玉方の別の応手も調べられる）
    enum class Mode { Playing, Reviewing };

    /// 動作状態ごとの部品の有効・無効の表（1か所で決める）
    struct ControlStates {
        bool restart = false;
        bool undo = false;
        bool stop = false;
        bool retry = false;
        bool showSolution = false;
        bool examine = false;         ///< 「応手を調べる」
        bool replayBack = false;      ///< 「開始局面へ」「1手戻る」
        bool replayForward = false;   ///< 「1手進む」「詰み局面へ」
        bool leaveVariation = false;  ///< 「元の手順に戻る」
        bool replyList = false;       ///< 「応手の一覧」（手順を再生している）
        bool copyKifu = false;        ///< 「棋譜をコピー」「棋譜を保存…」（手順を再生している）
        bool mateLine = false;        ///< 「詰み手順を見る」（別の応手の後に詰む変化を表示している）
        bool returnToGame = false;
        bool hint = false;            ///< 「ヒント」（対局中の攻め方の手番）
    };
    ControlStates controlStates() const;
    bool reviewing() const { return m_mode == Mode::Reviewing; }

    QTimer m_outcomeTimer;
    QString m_pendingOutcome;
    TsumeGameSession* m_session = nullptr;
    TsumeLineReplay* m_replay = nullptr;
    TsumeReplySurvey* m_survey = nullptr;   ///< 「応手の一覧」の応手の結果（問題を替えるまで覚える）
    TsumeHintControl* m_hintControl = nullptr;  ///< 「ヒント」「ヒント解除」と、ヒントの駒を光らせる表示（局面が変わるとやめる）
    Mode m_mode = Mode::Playing;
    /// 手順の帯に出している手順の番号（TsumeLineReplay::lineRevision()。帯に手順が無ければ -1）と、その語
    int m_stripRevision = -1;
    QStringList m_lineLabels;
    bool m_boardRotated = false;
    QString m_savedStatus;
    ShogiBoard* m_board = nullptr;          ///< 解いている局面の盤
    BoardViewerWidget* m_viewer = nullptr;  ///< 盤と縮小・拡大・回転の操作列
    ShogiView* m_view = nullptr;            ///< m_viewer の盤
    BoardInteractionController* m_interaction = nullptr;
    QPointer<PvBoardDialog> m_mateLineWindow;  ///< 「詰み手順を見る」で開いた読み筋盤（1つだけ）
    QPointer<TsumeReplyListWindow> m_replyListWindow;  ///< 「応手の一覧」（1つだけ）
    TsumeProblem m_problem;
    int m_number = 0;
    int m_totalPlies = 0;
    TsumeProgressStore* m_store = nullptr;  ///< 挑戦履歴の表示に読む（記録は TsumeGameSession が付ける）
    ProblemBar m_problemUi;
    InfoPanel m_infoUi;
    ActionPanel m_actionUi;
    ReplayPanel m_replayUi;
};

#endif
