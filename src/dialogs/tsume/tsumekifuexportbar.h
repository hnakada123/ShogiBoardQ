#ifndef TSUMEKIFUEXPORTBAR_H
#define TSUMEKIFUEXPORTBAR_H

/// @file tsumekifuexportbar.h
/// @brief 詰将棋を解く画面の「棋譜をコピー」「棋譜を保存…」

#include "tsumekifuexport.h"

#include <QWidget>

#include <optional>

class QPushButton;
class TsumePlayCoordinator;
class TsumeReplayPresenter;

/// 表示中の手順と、この問題で調べた変化を、変化付きの棋譜にしてコピー・保存する
class TsumeKifuExportBar : public QWidget
{
    Q_OBJECT
public:
    TsumeKifuExportBar(const TsumePlayCoordinator* coordinator, const TsumeReplayPresenter* presenter,
                       QWidget* parent = nullptr);

    void setExportEnabled(bool enabled);

signals:
    /// 盤の下に出す知らせ（コピーした・保存した）
    void notice(const QString& text);
    /// 棋譜をファイルに保存した
    void kifuSaved(const QString& filePath);

private slots:
    void copyKifu();
    void saveKifu();

private:
    /// 手順の再生中でなければ nullopt
    std::optional<TsumeKifuExport::Record> record() const;

    const TsumePlayCoordinator* m_coordinator = nullptr;
    const TsumeReplayPresenter* m_presenter = nullptr;
    QPushButton* m_copy = nullptr;
    QPushButton* m_save = nullptr;
};

#endif // TSUMEKIFUEXPORTBAR_H
