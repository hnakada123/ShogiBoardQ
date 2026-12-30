#ifndef TSUMEPROGRESSFILTERBAR_H
#define TSUMEPROGRESSFILTERBAR_H

/// @file tsumeprogressfilterbar.h
/// @brief 詰将棋問題一覧の、挑戦状況での絞り込み（題数つきの4つのボタン）

#include <QWidget>

#include <array>

class QButtonGroup;

/// すべて・まだ・未正解・正解の4つから1つを選ぶ。番号の並びは TsumeCollectionSession::Filter と同じ
class TsumeProgressFilterBar : public QWidget
{
    Q_OBJECT

public:
    explicit TsumeProgressFilterBar(QWidget* parent = nullptr);

    int count() const;
    int currentIndex() const;
    /// 選択を替え、変われば currentIndexChanged を出す
    void setCurrentIndex(int index);
    /// 知らせずに選択を替える
    void setCurrentIndexSilently(int index);
    void setCounts(const std::array<int, 4>& counts);

signals:
    void currentIndexChanged(int index);

private slots:
    void onIdToggled(int id, bool checked);

private:
    QButtonGroup* m_group = nullptr;
};

#endif // TSUMEPROGRESSFILTERBAR_H
