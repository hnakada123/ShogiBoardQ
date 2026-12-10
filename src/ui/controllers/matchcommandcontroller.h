#ifndef MATCHCOMMANDCONTROLLER_H
#define MATCHCOMMANDCONTROLLER_H

/// @file matchcommandcontroller.h
/// @brief ローカル・CSA・P2P 全対局共通の GameChannels 経由ユーザー操作コントローラ

#include <QObject>

class GameChannels;
class KifuDocument;
class QWidget;

/**
 * @brief 全対局共通の操作（投了・中断・即指し・入玉宣言・「新規」時のチャネル後始末）を仲介するコントローラ
 *
 * 対局の種類（ローカル・CSA・P2P）には依存せず、現在稼働中の GameChannel に委譲する。
 * 棋譜の受け手（MatchRecordSink）は MatchRecordSession が単独で担う。
 */
class MatchCommandController : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        GameChannels* channels = nullptr;       ///< 投了・中断・即指し・入玉宣言・新規後始末の送り先
        const KifuDocument* document = nullptr; ///< 入玉宣言確認ダイアログでの駒落ち名称判定
        QWidget* parentWidget = nullptr;        ///< 投了・入玉宣言の案内／確認ダイアログの親
    };

    explicit MatchCommandController(const Deps& deps, QObject* parent = nullptr);
    ~MatchCommandController() override;

public slots:
    void resign();
    void breakOff();
    void makeEngineMoveNow();
    void declareNyugyoku();
    /// 「新規」時の各チャネル後始末（CSA の切断・ローカルの終局状態解除など）
    void abandonChannels();

private:
    Deps m_deps;
};

#endif // MATCHCOMMANDCONTROLLER_H
