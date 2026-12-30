#ifndef GAMERESULTPRESENTER_H
#define GAMERESULTPRESENTER_H

/// @file gameresultpresenter.h
/// @brief 終局の結果を棋譜欄の上の帯に出す

#include <QObject>

class GameResultPanel;
class KifuDocument;
struct GameResultContent;

/**
 * @brief ローカル対局の終局の結果の表示
 *
 * 渡された内容を GameResultPanel に出し、棋譜の保存先を文書に合わせる。帯は、次の対局を始めるか、
 * 棋譜を置き換えるか、利用者が閉じるまで出しておく（局面を戻して見直しても消えない）。
 */
class GameResultPresenter : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        GameResultPanel* panel = nullptr;                 ///< 棋譜欄の上の帯（必須）
        const KifuDocument* document = nullptr;           ///< 棋譜の保存先（必須）
    };

    explicit GameResultPresenter(const Deps& deps, QObject* parent = nullptr);

    /// 結果を出す。棋譜欄が見えていなければ何もせずに false（呼び出し側がほかの方法で知らせる）
    bool present(const GameResultContent& content);

public slots:
    /// 帯を消す（次の対局の開始・棋譜の置き換え）
    void clear();
    /// 棋譜を保存した
    void updateSavedState();

private:
    Deps m_deps;
};

#endif // GAMERESULTPRESENTER_H
