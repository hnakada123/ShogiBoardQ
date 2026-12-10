#ifndef P2PHISTORYPANEL_H
#define P2PHISTORYPANEL_H

/// @file p2phistorypanel.h
/// @brief P2P対局の記録の一覧（結果と署名の状態を分けて出す。検証・書き出し・削除は意図シグナルで通知。実装仕様 9章・11章）

#include <QByteArray>
#include <QList>
#include <QString>
#include <QWidget>

class P2pHistoryModel;
class QPushButton;
class QTableView;

class P2pHistoryPanel : public QWidget
{
    Q_OBJECT
public:
    struct DisplayRow {
        QString dateText;
        QString evidencePath;
        QByteArray gameId;
        QString opponentText;
        QString opponentToolTip;
        QString sideText;
        QString resultText;
        QString resultToolTip;
        QString categoryText;

        bool operator==(const DisplayRow& other) const
        {
            return dateText == other.dateText && evidencePath == other.evidencePath && gameId == other.gameId
                && opponentText == other.opponentText && opponentToolTip == other.opponentToolTip
                && sideText == other.sideText && resultText == other.resultText
                && resultToolTip == other.resultToolTip && categoryText == other.categoryText;
        }
    };

    explicit P2pHistoryPanel(QWidget* parent = nullptr);
    ~P2pHistoryPanel() override;

    /// 表示行を差し替える（選択中の対局があれば選択を維持する）
    void setRows(QList<DisplayRow> rows);
    /// 表示行の差分を更新する（非同期検証の完了時など）
    void updateRows(QList<DisplayRow> rows);

signals:
    /// 記録の再読み込みを要求する
    void reloadRequested();
    /// 選んだ記録の証跡ファイルを検証する
    void verifyRequested(const QString& evidencePath);
    /// 選んだ記録の証跡ファイルを書き出す
    void exportRequested(const QString& evidencePath);
    /// 選んだ記録を削除する
    void removeRequested(const QByteArray& gameId);

public slots:
    /// 記録の再読み込みをコントローラへ要求する
    void reload();

private slots:
    void onVerify();
    void onExport();
    void onRemove();
    void onSelectionChanged();

private:
    QString selectedPath() const;
    QByteArray selectedGameId() const;

    P2pHistoryModel* m_model = nullptr;
    QTableView* m_table = nullptr;
    QPushButton* m_verify = nullptr;
    QPushButton* m_export = nullptr;
    QPushButton* m_remove = nullptr;
};

#endif // P2PHISTORYPANEL_H
