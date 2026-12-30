#ifndef GAMERESULTPANEL_H
#define GAMERESULTPANEL_H

/// @file gameresultpanel.h
/// @brief 終局の結果と、次にすること（解析・もう一局・保存）を棋譜欄の上に出す帯

#include <QFrame>
#include <QString>

class QLabel;
class QPushButton;
class QToolButton;

/// 帯に出す内容（文は作る側が訳して渡す）
struct GameResultContent {
    enum class Tone { Win, Loss, Neutral };

    Tone tone = Tone::Neutral;   ///< 自分が勝った・負けた・どちらでもない（見出しの色）
    QString title;               ///< 「あなたの勝ち」
    QString detail;              ///< 「後手の投了・91手・消費時間 3分48秒」
    bool canRematch = false;     ///< 「同じ条件でもう一局」を出す
    QString suggestion;          ///< 強さを変えて指すボタンの文（空なら出さない）
};

/**
 * @brief 終局の結果の帯
 *
 * 盤と棋譜を隠さないよう、ダイアログではなく棋譜欄の上に出す。表示と意図のシグナルだけを持ち、
 * 何をするかは受け手が決める。「×」で閉じる。
 */
class GameResultPanel : public QFrame
{
    Q_OBJECT

public:
    explicit GameResultPanel(QWidget* parent = nullptr);

    /// 結果を出す
    void showResult(const GameResultContent& content);
    /// 保存した棋譜の場所（空なら保存していない）
    void setSavedPath(const QString& path);

public slots:
    /// 棋譜解析・対局を始められるか（メニューの項目の有効・無効に合わせる）
    void setAnalyzeEnabled(bool enabled);
    void setStartEnabled(bool enabled);

signals:
    void analyzeRequested();
    void rematchRequested();
    void suggestionRequested();
    void libraryRequested();
    void saveRequested();

private slots:
    void onRecordLinkClicked();

private:
    QPushButton* makeButton(const QString& text, const char* objectName);

    QLabel* m_title = nullptr;
    QLabel* m_detail = nullptr;
    QPushButton* m_analyze = nullptr;
    QPushButton* m_rematch = nullptr;
    QPushButton* m_suggestion = nullptr;
    QLabel* m_saved = nullptr;
    QPushButton* m_recordLink = nullptr;   ///< 保存してあれば棋譜ライブラリ、なければ保存
    bool m_isSaved = false;
};

#endif // GAMERESULTPANEL_H
