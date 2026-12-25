#ifndef JOSEKIREFUTATIONREPLAY_H
#define JOSEKIREFUTATIONREPLAY_H

/// @file josekirefutationreplay.h
/// @brief 定跡学習で、悪手・定跡外の手に対する相手の反撃手順を1手ずつ見る状態

#include <QString>
#include <QStringList>

/// 反撃手順と、盤で再生している位置（手順を持っていても、start() するまでは再生していない）
class JosekiRefutationReplay
{
public:
    /// 手順の出どころ
    enum class Origin {
        Lesson, ///< 教材に書かれた悪手への反撃
        Engine, ///< 定跡外の手を調べたエンジンの読み筋
    };

    /// 手順を入れ替える（再生はやめる）。合法でない手から先は捨てる
    void setLine(const QString& startSfen, const QStringList& moves, Origin origin);
    /// 手順を捨てる（再生もやめる）
    void clear();

    bool hasLine() const { return !m_sfens.isEmpty(); }
    Origin origin() const { return m_origin; }
    int length() const { return static_cast<int>(m_moves.size()); }

    /// 反撃の1手目を指した局面から再生を始める（手順がなければ false）
    bool start();
    void stop() { m_active = false; }
    bool isActive() const { return m_active; }

    int ply() const { return m_ply; }
    bool canGoBack() const { return m_active && m_ply > 0; }
    bool canGoForward() const { return m_active && m_ply < length(); }
    bool goBack();
    bool goForward();

    /// 再生している局面と、そこに至った手（最初の局面では空）
    QString currentSfen() const { return m_sfens.value(m_ply); }
    QString lastMoveUsi() const { return m_ply > 0 ? m_moves.value(m_ply - 1) : QString(); }

private:
    QStringList m_sfens; ///< 0..length() 手目の局面
    QStringList m_moves;
    Origin m_origin = Origin::Lesson;
    int m_ply = 0;
    bool m_active = false;
};

#endif // JOSEKIREFUTATIONREPLAY_H
