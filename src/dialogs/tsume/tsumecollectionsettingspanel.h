#ifndef TSUMECOLLECTIONSETTINGSPANEL_H
#define TSUMECOLLECTIONSETTINGSPANEL_H

/// @file tsumecollectionsettingspanel.h
/// @brief 詰将棋問題一覧の「判定と履歴の設定」（判定エンジン・判定時間・表示件数・履歴の初期化）

#include "engineentry.h"

#include <QFrame>

#include <optional>

class EngineSelector;
class QComboBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QVBoxLayout;

/// ふだんは隠しておく欄。値を持って知らせるだけで、判定・履歴の操作は持ち主が行う
class TsumeCollectionSettingsPanel : public QFrame
{
    Q_OBJECT

public:
    explicit TsumeCollectionSettingsPanel(QWidget* parent = nullptr);

    /// 選んでいるエンジン（内蔵の判定なら nullopt）
    std::optional<EngineEntry> selectedEngine() const;
    void saveEngineSelection();
    int timeoutSec() const;
    void setTimeoutSec(int seconds);
    int pageSize() const;
    void setPageSize(int count);
    /// 局面集を開いているか（開いていなければ、その履歴は初期化できない）
    void setCollectionOpen(bool open);

signals:
    void engineChanged();
    void timeoutChanged(int seconds);
    void pageSizeChanged();
    void reanalyzeRequested();
    void resetCollectionRequested();
    void resetAllRequested();

private slots:
    void updateNotice();

private:
    void buildEngineRow(QVBoxLayout* layout);
    void buildHistoryRow(QVBoxLayout* layout);

    QComboBox* m_engine = nullptr;
    EngineSelector* m_engineSelector = nullptr;
    QSpinBox* m_timeout = nullptr;
    QLabel* m_notice = nullptr;
    QComboBox* m_pageSize = nullptr;
    QPushButton* m_resetCollection = nullptr;
};

#endif // TSUMECOLLECTIONSETTINGSPANEL_H
