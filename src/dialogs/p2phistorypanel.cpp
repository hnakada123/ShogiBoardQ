/// @file p2phistorypanel.cpp
/// @brief P2P対局の記録の一覧の実装（純粋ビュー：表示と意図シグナルのみ）

#include "p2phistorypanel.h"

#include <QAbstractTableModel>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QPushButton>
#include <QTableView>
#include <QVBoxLayout>

namespace {

enum Column { Date, Opponent, Side, Result, Category, ColumnCount };

QString historyTr(const char* text)
{
    return QCoreApplication::translate("P2pHistoryPanel", text);
}

} // namespace

/// P2P対局記録一覧のテーブルモデル（QTableView 用）
class P2pHistoryModel final : public QAbstractTableModel
{
public:
    explicit P2pHistoryModel(QObject* parent = nullptr)
        : QAbstractTableModel(parent)
    {
    }

    void resetRows(QList<P2pHistoryPanel::DisplayRow> rows)
    {
        beginResetModel();
        m_rows = std::move(rows);
        endResetModel();
    }

    void updateRows(QList<P2pHistoryPanel::DisplayRow> rows)
    {
        if (rows.size() != m_rows.size()) {
            resetRows(std::move(rows));
            return;
        }
        int firstChanged = -1;
        int lastChanged = -1;
        for (qsizetype i = 0; i < rows.size(); ++i) {
            if (!(rows.at(i) == m_rows.at(i))) {
                if (firstChanged < 0) firstChanged = static_cast<int>(i);
                lastChanged = static_cast<int>(i);
                m_rows[i] = std::move(rows[i]);
            }
        }
        if (firstChanged >= 0) {
            emit dataChanged(index(firstChanged, 0), index(lastChanged, ColumnCount - 1));
        }
    }

    int rowCount(const QModelIndex& parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
    }

    int columnCount(const QModelIndex& parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : ColumnCount;
    }

    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override
    {
        if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size()) return {};
        const P2pHistoryPanel::DisplayRow& row = m_rows.at(index.row());
        switch (role) {
        case Qt::DisplayRole:
            switch (index.column()) {
            case Date: return row.dateText;
            case Opponent: return row.opponentText;
            case Side: return row.sideText;
            case Result: return row.resultText;
            case Category: return row.categoryText;
            default: return {};
            }
        case Qt::ToolTipRole:
            if (index.column() == Opponent) return row.opponentToolTip;
            if (index.column() == Result) return row.resultToolTip;
            return {};
        case Qt::UserRole:
            if (index.column() == Date) return row.evidencePath;
            return {};
        case Qt::UserRole + 1:
            if (index.column() == Date) return row.gameId;
            return {};
        default:
            return {};
        }
    }

    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override
    {
        if (orientation != Qt::Horizontal || role != Qt::DisplayRole) return {};
        switch (section) {
        case Date: return historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "終わった日時"));
        case Opponent: return historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "相手（表示名）"));
        case Side: return historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "あなた"));
        case Result: return historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "あなたの結果"));
        case Category: return historyTr(QT_TRANSLATE_NOOP("P2pHistoryPanel", "記録の区分"));
        default: return {};
        }
    }

    int rowForGameId(const QByteArray& gameId) const
    {
        if (gameId.isEmpty()) return -1;
        for (qsizetype i = 0; i < m_rows.size(); ++i) {
            if (m_rows.at(i).gameId == gameId) return static_cast<int>(i);
        }
        return -1;
    }

private:
    QList<P2pHistoryPanel::DisplayRow> m_rows;
};

P2pHistoryPanel::P2pHistoryPanel(QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    auto* note = new QLabel(tr("「記録の区分」は証跡を検証した結果です。双方で確定した記録だけが、双方が同じ結果に同意したことを示します。"
                               "記録は思考時間の正しさ・実際にだれが指したか（人間かエンジンかは双方の申告です）・対局の日時を証明しません。"),
                            this);
    note->setWordWrap(true);
    layout->addWidget(note);
    m_model = new P2pHistoryModel(this);
    m_table = new QTableView(this);
    m_table->setModel(m_model);
    m_table->setObjectName(QStringLiteral("p2pRecordTable"));
    // 結果は自分から見た勝ち負けで出し、結果の決まらなかった対局は終わり方を出す（終わり方は、どの行でもツールチップで読める）
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    // 列は中身と見出しが切れない幅に合わせ、最後の列は残りの幅まで伸ばす（resizeColumnsToContents は最後の列の伸びを外す）
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->verticalHeader()->setVisible(false);
    connect(m_table->selectionModel(), &QItemSelectionModel::selectionChanged, this, &P2pHistoryPanel::onSelectionChanged);
    layout->addWidget(m_table, 1);
    auto* buttons = new QHBoxLayout;
    m_verify = new QPushButton(tr("検証する"), this);
    m_verify->setObjectName(QStringLiteral("p2pRecordVerify"));
    m_export = new QPushButton(tr("証跡を書き出す…"), this);
    m_export->setObjectName(QStringLiteral("p2pRecordExport"));
    m_remove = new QPushButton(tr("記録を削除"), this);
    m_remove->setObjectName(QStringLiteral("p2pRecordRemove"));
    connect(m_verify, &QPushButton::clicked, this, &P2pHistoryPanel::onVerify);
    connect(m_export, &QPushButton::clicked, this, &P2pHistoryPanel::onExport);
    connect(m_remove, &QPushButton::clicked, this, &P2pHistoryPanel::onRemove);
    buttons->addWidget(m_verify);
    buttons->addWidget(m_export);
    buttons->addStretch();
    buttons->addWidget(m_remove);
    layout->addLayout(buttons);
    onSelectionChanged();
}

P2pHistoryPanel::~P2pHistoryPanel() = default;

void P2pHistoryPanel::setRows(QList<DisplayRow> rows)
{
    const QByteArray selected = selectedGameId();
    m_model->resetRows(std::move(rows));
    const int selectedRow = m_model->rowForGameId(selected);
    if (selectedRow >= 0) {
        m_table->selectRow(selectedRow);
        m_table->selectionModel()->setCurrentIndex(m_model->index(selectedRow, Date), QItemSelectionModel::NoUpdate);
    }
    onSelectionChanged();
}

void P2pHistoryPanel::updateRows(QList<DisplayRow> rows)
{
    m_model->updateRows(std::move(rows));
    onSelectionChanged();
}

void P2pHistoryPanel::reload()
{
    emit reloadRequested();
}

QString P2pHistoryPanel::selectedPath() const
{
    if (!m_table || !m_table->selectionModel()) return QString();
    const QModelIndexList rows = m_table->selectionModel()->selectedRows();
    if (!rows.isEmpty()) return m_model->index(rows.constFirst().row(), Date).data(Qt::UserRole).toString();
    const QModelIndex idx = m_table->currentIndex();
    return idx.isValid() && m_table->selectionModel()->isRowSelected(idx.row())
        ? m_model->index(idx.row(), Date).data(Qt::UserRole).toString()
        : QString();
}

QByteArray P2pHistoryPanel::selectedGameId() const
{
    if (!m_table || !m_table->selectionModel()) return QByteArray();
    const QModelIndexList rows = m_table->selectionModel()->selectedRows();
    if (!rows.isEmpty()) return m_model->index(rows.constFirst().row(), Date).data(Qt::UserRole + 1).toByteArray();
    const QModelIndex idx = m_table->currentIndex();
    return idx.isValid() && m_table->selectionModel()->isRowSelected(idx.row())
        ? m_model->index(idx.row(), Date).data(Qt::UserRole + 1).toByteArray()
        : QByteArray();
}

void P2pHistoryPanel::onSelectionChanged()
{
    const bool selected = !selectedPath().isEmpty();
    for (QPushButton* b : {m_verify, m_export, m_remove}) b->setEnabled(selected);
}

void P2pHistoryPanel::onVerify()
{
    const QString path = selectedPath();
    if (!path.isEmpty()) emit verifyRequested(path);
}

void P2pHistoryPanel::onExport()
{
    const QString path = selectedPath();
    if (!path.isEmpty()) emit exportRequested(path);
}

void P2pHistoryPanel::onRemove()
{
    const QByteArray gameId = selectedGameId();
    if (!gameId.isEmpty()) emit removeRequested(gameId);
}
