/// @file josekimergedialog.cpp
/// @brief 棋譜の手を選んで定跡に登録するダイアログの実装

#include "josekimergedialog.h"
#include "themecolors.h"
#include "dialogutils.h"

#include "apptheme.h"
#include "dialogfontscale.h"
#include "fontsizehelper.h"
#include "josekibook.h"
#include "josekibooksession.h"
#include "josekiimport.h"
#include "josekisettings.h"
#include "kifumovedelegate.h"
#include "kifupresentation.h"
#include "plaintooltip.h"
#include "sfenutils.h"
#include "tablebuttondelegate.h"

#include <QAbstractTableModel>
#include <QCoreApplication>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSet>
#include <QTableView>
#include <QVBoxLayout>

namespace {
constexpr QSize kMinimumSize{500, 400};

enum MergeColumn {
    ColPly = 0,
    ColMove,
    ColRegister,
    ColStatus,
    ColCount
};

QString mergeTr(const char *text)
{
    return QCoreApplication::translate("JosekiMergeDialog", text);
}
} // namespace

/// 棋譜マージ一覧のテーブルモデル（セルウィジェットを使わず TableButtonDelegate で登録ボタンを描く）
class JosekiMergeModel final : public QAbstractTableModel
{
public:
    explicit JosekiMergeModel(QObject *parent = nullptr)
        : QAbstractTableModel(parent)
    {
    }

    void setRows(const QList<JosekiMergeDialog::Row> &rows, int currentPly)
    {
        beginResetModel();
        m_rows = rows;
        m_currentPly = currentPly;
        endResetModel();
    }

    int rowCount(const QModelIndex &parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
    }

    int columnCount(const QModelIndex &parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : ColCount;
    }

    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override
    {
        if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size()) return {};
        const JosekiMergeDialog::Row &row = m_rows.at(index.row());
        switch (role) {
        case Qt::DisplayRole:
            switch (index.column()) {
            case ColPly: return QString::number(row.ply);
            case ColMove: return row.moveText;
            case ColRegister: return row.registered ? mergeTr(QT_TRANSLATE_NOOP("JosekiMergeDialog", "登録済")) : mergeTr(QT_TRANSLATE_NOOP("JosekiMergeDialog", "登録"));
            case ColStatus: return row.registered ? mergeTr(QT_TRANSLATE_NOOP("JosekiMergeDialog", "✓登録済")) : QString();
            default: return {};
            }
        case Qt::TextAlignmentRole:
            if (index.column() == ColPly || index.column() == ColStatus) return static_cast<int>(Qt::AlignCenter);
            return {};
        case Qt::ForegroundRole:
            if (index.column() == ColStatus && row.registered) return AppTheme::shade(QColor(0, 128, 0));
            return {};
        case Qt::BackgroundRole:
            if (row.ply == m_currentPly) return AppTheme::shade(QColor(255, 255, 200));
            return {};
        default:
            return {};
        }
    }

    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override
    {
        if (orientation != Qt::Horizontal || role != Qt::DisplayRole) return {};
        switch (section) {
        case ColPly: return mergeTr(QT_TRANSLATE_NOOP("JosekiMergeDialog", "手数"));
        case ColMove: return mergeTr(QT_TRANSLATE_NOOP("JosekiMergeDialog", "指し手"));
        case ColRegister: return mergeTr(QT_TRANSLATE_NOOP("JosekiMergeDialog", "登録"));
        case ColStatus: return mergeTr(QT_TRANSLATE_NOOP("JosekiMergeDialog", "状態"));
        default: return {};
        }
    }

    Qt::ItemFlags flags(const QModelIndex &index) const override
    {
        if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size()) return Qt::NoItemFlags;
        if (index.column() == ColRegister && m_rows.at(index.row()).registered) {
            return Qt::ItemIsSelectable;
        }
        return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    }

private:
    QList<JosekiMergeDialog::Row> m_rows;
    int m_currentPly = 0;
};

JosekiMergeDialog::JosekiMergeDialog(JosekiBookSession *session, const RecordLine &line, QWidget *parent)
    : AppDialog(parent)
    , m_session(session)
    , m_currentPly(line.currentPly)
{
    Q_ASSERT(m_session);
    // 手順の指し手（終局の行は登録しない）。表記は棋譜欄と同じ
    for (qsizetype i = 0; i < line.entries.size(); ++i) {
        const RecordEntry &entry = line.entries.at(i);
        if (entry.isTerminal()) break;
        Row row;
        row.ply = line.startPly + static_cast<int>(i);
        row.sfen = line.sfenAt(static_cast<int>(i));
        row.usiMove = entry.move.move.toString();
        if (row.usiMove.isEmpty()) continue;
        row.moveText = KifuPresentation::entryLabel(entry, row.sfen);
        m_rows.append(row);
    }
    setupUi();
    connect(m_session, &JosekiBookSession::contentChanged, this, &JosekiMergeDialog::updateTable);
    connect(m_session, &JosekiBookSession::busyChanged, this, &JosekiMergeDialog::updateEnabled);
    connect(m_session, &JosekiBookSession::deferredLoadChanged, this, &JosekiMergeDialog::updateEnabled);
    connect(m_session, &JosekiBookSession::filePathChanged, this, &JosekiMergeDialog::updateTargetLabel);
    updateTargetLabel();
    updateTable();
    updateEnabled();
}

JosekiMergeDialog::~JosekiMergeDialog() = default;

void JosekiMergeDialog::setupUi()
{
    setWindowTitle(tr("棋譜から定跡にマージ"));
    setMinimumSize(kMinimumSize);

    auto *mainLayout = new QVBoxLayout(this);

    m_fontDecreaseBtn = new QPushButton(this);
    m_fontIncreaseBtn = new QPushButton(this);
    m_statusLabel = new QLabel(m_rows.isEmpty() ? tr("登録する指し手がありません。") : tr("%1手の棋譜").arg(m_rows.size()), this);
    m_statusLabel->setWordWrap(true);

    // === マージ先ファイル表示 ===
    m_targetFileLabel = new QLabel(this);
    m_targetFileLabel->setObjectName(QStringLiteral("mergeTargetLabel"));
    m_targetFileLabel->setWordWrap(true);
    m_targetFileLabel->setTextFormat(Qt::PlainText);
    AppTheme::setRole(m_targetFileLabel, AppTheme::Role::BoldText);
    mainLayout->addWidget(m_targetFileLabel);

    auto *descLabel = new QLabel(tr("棋譜の指し手を定跡に登録します。「登録」ボタンで個別に、「全て登録」で一括登録できます。"), this);
    descLabel->setWordWrap(true);
    mainLayout->addWidget(descLabel);

    auto *saveLabel = new QLabel(tr("※ 登録した手は、定跡ウィンドウの「保存」で定跡ファイルに保存してください"), this);
    saveLabel->setWordWrap(true);
    mainLayout->addWidget(saveLabel);

    // やねうら王は既定（BookDepthLimit=16）では深さ16未満の定跡手を使わない
    auto *engineNoteLabel = new QLabel(tr("※ 登録した手は評価値0・深さ0になります。やねうら王に読ませるときは、"
                                          "エンジン設定で BookDepthLimit を 0 にしてください（既定の16では使われません）"),
                                       this);
    engineNoteLabel->setObjectName(QStringLiteral("engineNoteLabel"));
    engineNoteLabel->setWordWrap(true);
    mainLayout->addWidget(engineNoteLabel);

    // === テーブル（Model/View + TableButtonDelegate） ===
    m_model = new JosekiMergeModel(this);
    m_tableView = new QTableView(this);
    m_tableView->setModel(m_model);
    m_tableView->setItemDelegateForColumn(ColMove, new KifuMoveDelegate(m_tableView));
    m_tableView->setItemDelegateForColumn(ColRegister, new TableButtonDelegate(m_tableView));
    m_tableView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tableView->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tableView->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tableView->setAlternatingRowColors(true);
    m_tableView->verticalHeader()->setVisible(false);
    m_tableView->horizontalHeader()->setStretchLastSection(true);
    m_tableView->viewport()->setMouseTracking(true);
    connect(m_tableView, &QTableView::clicked, this, &JosekiMergeDialog::onTableClicked);

    mainLayout->addWidget(m_statusLabel);
    mainLayout->addWidget(m_tableView, 1);

    // === ボタン行 ===
    auto *buttonLayout = new QHBoxLayout();
    buttonLayout->addWidget(m_fontDecreaseBtn);
    buttonLayout->addWidget(m_fontIncreaseBtn);
    buttonLayout->addStretch();

    m_registerAllButton = new QPushButton(tr("全て登録"), this);
    m_registerAllButton->setObjectName(QStringLiteral("registerAllMoves"));
    m_registerAllButton->setAutoDefault(false);
    m_registerAllButton->setToolTip(tr("全ての指し手を定跡に登録"));
    AppTheme::setRole(m_registerAllButton, AppTheme::Role::PrimaryAction);
    buttonLayout->addWidget(m_registerAllButton);

    m_closeButton = new QPushButton(tr("閉じる"), this);
    AppTheme::setRole(m_closeButton, AppTheme::Role::SecondaryAction);
    buttonLayout->addWidget(m_closeButton);
    mainLayout->addLayout(buttonLayout);

    connect(m_registerAllButton, &QPushButton::clicked, this, &JosekiMergeDialog::onRegisterAllButtonClicked);
    connect(m_closeButton, &QPushButton::clicked, this, &QDialog::accept);

    // 文字の大きさとウィンドウの大きさ（どの閉じ方でも保存する）
    DialogFontScale::Options fontOptions;
    fontOptions.maxSize = 20;
    fontOptions.decrease = m_fontDecreaseBtn;
    fontOptions.increase = m_fontIncreaseBtn;
    fontOptions.size = JosekiSettings::josekiMergeDialogSize;
    const DialogFontScale *scale = setupFontScale(JosekiSettings::josekiMergeDialogFontSize, fontOptions);
    connect(scale->fontSize(), &FontSizeHelper::fontSizeChanged, this, &JosekiMergeDialog::fitRowsToFont);
}

bool JosekiMergeDialog::isRegistered(const Row &row) const
{
    return m_session->hasMove(row.sfen, row.usiMove);
}

void JosekiMergeDialog::updateTable()
{
    bool hasUnregistered = false;
    for (Row &row : m_rows) {
        row.registered = isRegistered(row);
        hasUnregistered = hasUnregistered || !row.registered;
    }
    m_model->setRows(m_rows, m_currentPly);
    m_registerAllButton->setEnabled(hasUnregistered);
    // 行を入れてから列幅を合わせる（空の表で合わせると指し手が縦に折り返し、登録ボタンの文字が切れる）
    fitRowsToFont();
}

void JosekiMergeDialog::updateEnabled()
{
    setEnabled(m_session->canEdit());
}

void JosekiMergeDialog::updateTargetLabel()
{
    const QString filePath = m_session->filePath();
    m_targetFileLabel->setText(filePath.isEmpty() ? tr("マージ先: (未設定)")
                                                  : tr("マージ先: %1").arg(QFileInfo(filePath).fileName()));
    m_targetFileLabel->setToolTip(plainToolTip(filePath));
}

void JosekiMergeDialog::onTableClicked(const QModelIndex &index)
{
    if (!index.isValid() || index.column() != ColRegister) return;
    onRegisterButtonClicked(index.row());
}

void JosekiMergeDialog::onRegisterButtonClicked(int index)
{
    if (index < 0 || index >= m_rows.size() || !m_session->canEdit()) return;
    const Row &row = m_rows.at(index);
    if (isRegistered(row)) return;
    // 定跡が変わると updateTable で表を作り直す
    m_session->importMoves({JosekiImport::Move{row.sfen, row.usiMove, 1, {}}});
}

void JosekiMergeDialog::onRegisterAllButtonClicked()
{
    if (!m_session->canEdit()) return;
    QList<JosekiImport::Move> pending;
    QSet<QString> pendingKeys;
    for (const Row &row : std::as_const(m_rows)) {
        const QString key = JosekiImport::moveKey(row.sfen, row.usiMove);
        if (isRegistered(row) || pendingKeys.contains(key)) continue;
        pendingKeys.insert(key);
        pending.append(JosekiImport::Move{row.sfen, row.usiMove, 1, {}});
    }
    if (pending.isEmpty()) {
        DialogUtils::information(this, tr("情報"), tr("登録する指し手がありません。"));
        return;
    }
    const JosekiBookSession::ImportStats stats = m_session->importMoves(pending);
    DialogUtils::information(this, tr("一括登録完了"), tr("%1件の指し手を定跡に登録しました。").arg(stats.added));
}

void JosekiMergeDialog::fitRowsToFont()
{
    m_tableView->verticalHeader()->setDefaultSectionSize(QFontMetrics(m_tableView->font()).height() + 16);
    m_tableView->resizeRowsToContents();
    // 最後の「状態」の列は表の右端まで伸ばす（内容の幅に縮めない）
    for (int column = 0; column < m_model->columnCount() - 1; ++column) m_tableView->resizeColumnToContents(column);
}
