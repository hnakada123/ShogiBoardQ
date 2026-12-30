/// @file engineregistrationdialog.cpp
/// @brief エンジン登録ダイアログクラスの実装

#include "engineregistrationdialog.h"
#include "themeicons.h"
#include "automationmeta.h"
#include "builtinengines.h"
#include "dialogutils.h"
#include "dialogfontscale.h"
#include "plaintooltip.h"
#include "engineregistrationhandler.h"
#include "enginedialogsettings.h"
#include "ui_engineregistrationdialog.h"
#include "changeenginesettingsdialog.h"
#include "apptheme.h"
#include <memory>
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QAbstractItemModel>
#include <QPainter>
#include <QStyledItemDelegate>
#include <utility>

namespace {

/// 一覧の行に持たせる値（表示の文字はエンジンの登録名。内蔵は「（内蔵）」を添える）
constexpr int kAuthorRole = Qt::UserRole;
constexpr int kPathRole = Qt::UserRole + 1;
constexpr int kMissingRole = Qt::UserRole + 2;
constexpr int kBuiltinRole = Qt::UserRole + 3;
constexpr int kEngineNameRole = Qt::UserRole + 4;

/// 実行ファイルが見つからない印（アプリのリソースを含めないテストでは Qt の注意のアイコン）
QIcon missingIcon(const QWidget* widget)
{
    const QString path = QStringLiteral(":/images/actions/engineMissing.svg");
    if (QFile::exists(path)) return AppTheme::icon(path);
    return (widget ? widget->style() : QApplication::style())->standardIcon(QStyle::SP_MessageBoxWarning);
}

/**
 * @brief 登録エンジンの一覧の1行（登録名と、その下に小さく作者。実行ファイルが無ければ右に印）
 *
 * 文字は行の font から決めるので、A-/A+ で一覧の文字の大きさが変わると行の高さも変わる。
 */
class EngineListDelegate final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const QWidget* widget = opt.widget;
        const QStyle* style = widget ? widget->style() : QApplication::style();
        // 背景（選択・ホバー）だけを描き、文字は2行で描く
        const QString name = opt.text;
        opt.text.clear();
        opt.icon = QIcon();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, widget);

        const QRect area = opt.rect.adjusted(kPaddingX, kPaddingY, -kPaddingX, -kPaddingY);
        int textRight = area.right();
        if (index.data(kMissingRole).toBool()) {
            const int size = opt.fontMetrics.height();
            const QRect iconRect(area.right() - size + 1, area.center().y() - size / 2, size, size);
            missingIcon(widget).paint(painter, iconRect);
            textRight = iconRect.left() - kIconGap;
        }
        const int width = qMax(0, textRight - area.left() + 1);

        const bool selected = opt.state & QStyle::State_Selected;
        // 背景を描いたスタイルと同じ色の組（前面にないウィンドウは Inactive）で文字を描く
        QPalette::ColorGroup group = (opt.state & QStyle::State_Enabled) ? QPalette::Normal : QPalette::Disabled;
        if (group == QPalette::Normal && !(opt.state & QStyle::State_Active)) group = QPalette::Inactive;
        const QColor textColor = opt.palette.color(group, selected ? QPalette::HighlightedText : QPalette::Text);
        QColor authorColor = textColor;
        authorColor.setAlphaF(selected ? 0.85F : 0.68F);

        painter->save();
        const QFont nameFont = this->nameFont(opt.font, selected);
        const QFontMetrics nameMetrics(nameFont);
        painter->setFont(nameFont);
        painter->setPen(textColor);
        const QRect nameRect(area.left(), area.top(), width, nameMetrics.height());
        painter->drawText(nameRect, Qt::AlignLeft | Qt::AlignVCenter,
                          nameMetrics.elidedText(name, Qt::ElideRight, width));

        const QString author = index.data(kAuthorRole).toString();
        if (!author.isEmpty()) {
            const QFont font = authorFont(opt.font);
            const QFontMetrics metrics(font);
            painter->setFont(font);
            painter->setPen(authorColor);
            const QRect authorRect(area.left(), nameRect.bottom() + 1 + kLineGap, width, metrics.height());
            painter->drawText(authorRect, Qt::AlignLeft | Qt::AlignVCenter,
                              metrics.elidedText(author, Qt::ElideRight, width));
        }
        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const int height = QFontMetrics(nameFont(opt.font, true)).height() + kLineGap
                           + QFontMetrics(authorFont(opt.font)).height() + 2 * kPaddingY;
        return {QFontMetrics(opt.font).horizontalAdvance(opt.text) + 2 * kPaddingX, height};
    }

private:
    static constexpr int kPaddingX = 10;
    static constexpr int kPaddingY = 7;
    static constexpr int kLineGap = 2;
    static constexpr int kIconGap = 6;

    /// 選んだ行の登録名は太字
    static QFont nameFont(QFont font, bool bold)
    {
        font.setBold(bold);
        return font;
    }

    /// 作者は登録名より一回り小さく
    static QFont authorFont(QFont font)
    {
        if (font.pointSizeF() > 0) font.setPointSizeF(qMax(6.0, font.pointSizeF() * 0.88));
        return font;
    }
};

} // namespace

// 将棋エンジン登録ダイアログを表示する。
EngineRegistrationDialog::EngineRegistrationDialog(QWidget *parent)
    : AppDialog(parent),
    ui(std::make_unique<Ui::EngineRegistrationDialog>()),
    m_handler(new EngineRegistrationHandler(this))
{
    // Qt Designerで作成されたUIをプログラムのウィンドウに読み込み、初期化する。
    ui->setupUi(this);
    ui->engineListWidget->setItemDelegate(new EngineListDelegate(ui->engineListWidget));
    applyAppearance();

    // シグナル・スロットの接続を行う。
    initializeSignals();

    // 設定ファイルから登録エンジンを読み込む（画面の一覧は enginesChanged で作る）
    m_handler->loadEnginesFromSettings();

    // 文字の大きさ（A-/A+ は .ui に置いたボタン）
    DialogFontScale::Options fontOptions;
    fontOptions.maxSize = 20;
    fontOptions.decrease = ui->fontDecreaseButton;
    fontOptions.increase = ui->fontIncreaseButton;
    fontOptions.size = EngineDialogSettings::engineRegistrationDialogSize;
    setupFontScale(EngineDialogSettings::engineRegistrationFontSize, fontOptions);

    if (ui->engineListWidget->count() > 0) ui->engineListWidget->setCurrentRow(0);
    ui->engineListWidget->setAccessibleName(tr("登録済みエンジン"));
    ui->moveUpButton->setAccessibleName(tr("上へ移動"));
    ui->moveDownButton->setAccessibleName(tr("下へ移動"));
    ui->addEngineButton->setAutoDefault(false);
    // 追加は選んだ実行ファイルを起動するので、自動化 API からは一切操作させない（GUI の操作を許した MCP でも
    // 任意のプログラムを実行させない。セキュリティ監査 S8）。場所の指定し直しも、次に使うときに起動する
    // ファイルを決めるので同じく断る
    AutomationMeta::setAccess(ui->addEngineButton, AutomationMeta::Access::Forbidden);
    AutomationMeta::setAccess(ui->relocateButton, AutomationMeta::Access::Forbidden);
    AutomationMeta::setAccess(ui->enginePathEdit, AutomationMeta::Access::Forbidden);
    AutomationMeta::setAccess(ui->copyPathButton, AutomationMeta::Access::Forbidden);
    ui->engineNameLabel->setTextFormat(Qt::PlainText);
    ui->engineAuthorLabel->setTextFormat(Qt::PlainText);
    for (QPushButton* button : {ui->removeEngineButton, ui->configureEngineButton, ui->moveUpButton,
                                ui->moveDownButton, ui->copyPathButton, ui->relocateButton}) {
        button->setAutoDefault(false);
    }
    // 実行ファイルをドロップしても登録できる
    setAcceptDrops(true);
    updateSelectionState();
}

EngineRegistrationDialog::~EngineRegistrationDialog()
{
    // 子ウィジェットの破棄中に modelReset が発生しても、破棄済みの案内欄を更新しない。
    disconnect(ui->engineListWidget->model(), nullptr, this, nullptr);
    disconnect(ui->engineListWidget, nullptr, this, nullptr);
    // 進行中の登録処理をキャンセルする
    m_handler->cancelRegistration();
}

void EngineRegistrationDialog::applyAppearance()
{
    AppTheme::setRole(ui->detailCard, AppTheme::Role::PlainBox);
    AppTheme::setRole(ui->missingBanner, AppTheme::Role::WarningBanner);
    for (QLabel* heading : {ui->listHeadingLabel, ui->pathHeadingLabel, ui->settingsHeadingLabel}) {
        AppTheme::setRole(heading, AppTheme::Role::BoldText);
    }
    for (QLabel* note : {ui->engineCountLabel, ui->orderHintLabel, ui->engineAuthorLabel,
                         ui->settingsDescriptionLabel, ui->engineHintLabel, ui->emptyGuideLabel}) {
        AppTheme::setRole(note, AppTheme::Role::MutedText);
    }
    AppTheme::setRole(ui->pathFoundLabel, AppTheme::Role::SuccessBoldText);

    // 選んだエンジンの名前は大きな太字（A-/A+ はこの大きさからの差で変わる）
    QFont nameFont = ui->engineNameLabel->font();
    if (nameFont.pointSizeF() > 0) nameFont.setPointSizeF(nameFont.pointSizeF() * 1.45);
    nameFont.setBold(true);
    ui->engineNameLabel->setFont(nameFont);
    // 実行ファイルの場所は等幅
    QFont pathFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    if (ui->enginePathEdit->font().pointSizeF() > 0) pathFont.setPointSizeF(ui->enginePathEdit->font().pointSizeF());
    ui->enginePathEdit->setFont(pathFont);

    AppTheme::setRole(ui->addEngineButton, AppTheme::Role::PrimaryAction);
    AppTheme::setRole(ui->removeEngineButton, AppTheme::Role::DangerAction);
    for (QPushButton* button : {ui->configureEngineButton, ui->closeButton, ui->copyPathButton, ui->relocateButton,
                                ui->moveUpButton, ui->moveDownButton}) {
        AppTheme::setRole(button, AppTheme::Role::SecondaryAction);
    }

    // アイコンはアプリのリソースにある（リソースを含めないテストでは文字にする）
    const auto setIcon = [this](QPushButton* button, const QString& path, const QString& fallback) {
        if (QFile::exists(path)) {
            // 「追加...」は青い地に白い線の絵なので、どちらの配色でもそのまま使う
            button->setIcon(button == ui->addEngineButton ? QIcon(path) : AppTheme::icon(path));
            button->setIconSize(QSize(16, 16));
        } else if (!fallback.isEmpty()) {
            button->setText(fallback);
        }
    };
    setIcon(ui->addEngineButton, QStringLiteral(":/images/actions/engineAdd.svg"), QString());
    setIcon(ui->moveUpButton, QStringLiteral(":/images/actions/moveUp.svg"), QStringLiteral("↑"));
    setIcon(ui->moveDownButton, QStringLiteral(":/images/actions/moveDown.svg"), QStringLiteral("↓"));
    setIcon(ui->copyPathButton, QStringLiteral(":/images/actions/editCopy.svg"), QString());
    setIcon(ui->configureEngineButton, QStringLiteral(":/images/actions/actionEngineSettings.svg"), QString());
    ui->missingIconLabel->setPixmap(missingIcon(this).pixmap(QSize(18, 18)));
    ui->missingIconLabel->setAlignment(Qt::AlignTop);
}

// シグナル・スロットの接続を行う。
void EngineRegistrationDialog::initializeSignals() const
{
    connect(ui->engineListWidget, &QListWidget::itemSelectionChanged,
            this, &EngineRegistrationDialog::updateSelectionState);
    connect(ui->engineListWidget->model(), &QAbstractItemModel::rowsInserted,
            this, &EngineRegistrationDialog::updateSelectionState);
    connect(ui->engineListWidget->model(), &QAbstractItemModel::rowsRemoved,
            this, &EngineRegistrationDialog::updateSelectionState);
    connect(ui->engineListWidget->model(), &QAbstractItemModel::modelReset,
            this, &EngineRegistrationDialog::updateSelectionState);
    connect(ui->engineListWidget, &QListWidget::itemDoubleClicked,
            this, &EngineRegistrationDialog::configureEngine);
    connect(ui->addEngineButton, &QPushButton::clicked, this, &EngineRegistrationDialog::addEngineFromFileSelection);
    connect(ui->removeEngineButton, &QPushButton::clicked, this, &EngineRegistrationDialog::removeEngine);
    connect(ui->configureEngineButton, &QPushButton::clicked, this, &EngineRegistrationDialog::configureEngine);
    connect(ui->moveUpButton, &QPushButton::clicked, this, &EngineRegistrationDialog::moveSelectedUp);
    connect(ui->moveDownButton, &QPushButton::clicked, this, &EngineRegistrationDialog::moveSelectedDown);
    connect(ui->copyPathButton, &QPushButton::clicked, this, &EngineRegistrationDialog::copyEnginePath);
    connect(ui->relocateButton, &QPushButton::clicked, this, &EngineRegistrationDialog::relocateSelectedEngine);
    connect(ui->closeButton, &QPushButton::clicked, this, &QDialog::accept);

    // ハンドラシグナルの接続
    connect(m_handler, &EngineRegistrationHandler::enginesChanged, this, &EngineRegistrationDialog::rebuildEngineList);
    connect(m_handler, &EngineRegistrationHandler::engineRegistered, this, &EngineRegistrationDialog::onEngineRegistered);
    connect(m_handler, &EngineRegistrationHandler::errorOccurred, this, &EngineRegistrationDialog::onHandlerError);
    connect(m_handler, &EngineRegistrationHandler::registrationInProgressChanged, this, &EngineRegistrationDialog::onRegistrationInProgressChanged);
}

// 追加ボタンが押されたときに呼び出されるスロット
// エンジン登録ダイアログで選択したエンジンを追加する。
void EngineRegistrationDialog::addEngineFromFileSelection()
{
    // ファイルの選択ダイアログを表示し、選択されたファイル名を取得する。
    QString fileName = QFileDialog::getOpenFileName(this, tr("ファイルの選択"), QDir::homePath());

    // fileNameのパス区切りを、実行環境のネイティブな形式に変換する。
    fileName = QDir::toNativeSeparators(fileName);

    // ファイルが選択されなかった場合、処理を中断する。
    if (fileName.isEmpty()) {
        return;
    }

    // エンジン登録処理を開始する（登録できないファイルの理由は errorOccurred で届く）。
    m_handler->startRegistration(fileName);
}

int EngineRegistrationDialog::selectedRow() const
{
    const QList<QListWidgetItem*> items = ui->engineListWidget->selectedItems();
    return items.size() == 1 ? ui->engineListWidget->row(items.first()) : -1;
}

// 削除ボタンが押されたときに呼び出されるスロット
// 選択した登録エンジンを削除する。
void EngineRegistrationDialog::removeEngine()
{
    const int row = selectedRow();
    if (row < 0) {
        DialogUtils::critical(this, tr("エラー"), tr("将棋エンジンを1つ選択してください。"));
        return;
    }

    // ハンドラの一覧から消す（画面の一覧は enginesChanged で作り直す）
    m_handler->removeEngineAt(row);
}

// 設定ボタンが押されたときに呼び出されるスロット
// 選択したエンジンの設定を変更する。
void EngineRegistrationDialog::configureEngine()
{
    if (m_handler->isRegistrationInProgress()) return;
    const int row = selectedRow();
    if (row < 0 || row >= m_handler->engines().entries().size()) {
        DialogUtils::critical(this, tr("エラー"), tr("将棋エンジンを1つ選択してください。"));
        return;
    }

    // 選択されたエンジンの設定変更ダイアログを表示する（見出しに作者名も出す）
    ChangeEngineSettingsDialog::showFor(m_handler->engines().entries().at(row), this);
}

void EngineRegistrationDialog::moveSelectedUp()
{
    moveSelected(-1);
}

void EngineRegistrationDialog::moveSelectedDown()
{
    moveSelected(1);
}

void EngineRegistrationDialog::moveSelected(int offset)
{
    if (m_handler->isRegistrationInProgress()) return;
    const int row = selectedRow();
    if (row < 0) return;
    // 一覧は enginesChanged で作り直し、動かしたエンジンを名前で選び直す
    m_handler->moveEngine(row, row + offset);
}

void EngineRegistrationDialog::copyEnginePath()
{
    const QString path = ui->enginePathEdit->text();
    if (path.isEmpty()) return;
    QApplication::clipboard()->setText(path);
    ui->engineHintLabel->setText(tr("実行ファイルの場所をコピーしました。"));
}

void EngineRegistrationDialog::relocateSelectedEngine()
{
    if (m_handler->isRegistrationInProgress()) return;
    const int row = selectedRow();
    if (row < 0 || row >= m_handler->engines().entries().size()) return;
    const EngineEntry engine = m_handler->engines().entries().at(row);
    // 元のフォルダが残っていればそこから、無ければホームから選ぶ
    const QString folder = QFileInfo(engine.path).absolutePath();
    const QString start = QFileInfo(folder).isDir() ? folder : QDir::homePath();
    const QString fileName = QDir::toNativeSeparators(
        QFileDialog::getOpenFileName(this, tr("%1 の実行ファイルの選択").arg(engine.name), start));
    if (fileName.isEmpty()) return;
    // ファイルを選ぶ間に一覧が変わっても、同じ登録名のエンジンを直す
    const int index = m_handler->engines().indexOfName(engine.name);
    if (index >= 0) m_handler->relocateEngine(index, fileName);
}

void EngineRegistrationDialog::rebuildEngineList()
{
    const QListWidgetItem* current = ui->engineListWidget->currentItem();
    const QString selectedName = current ? current->data(kEngineNameRole).toString() : QString();
    const int selectedRow = ui->engineListWidget->currentRow();
    ui->engineListWidget->clear();
    int restoreRow = -1;
    const auto& entries = m_handler->engines().entries();
    for (qsizetype i = 0; i < entries.size(); ++i) {
        const EngineEntry& engine = entries.at(i);
        const QString display = BuiltinEngines::displayName(engine);
        const QString displayName = engine.builtin ? tr("%1（内蔵）").arg(display) : display;
        auto* item = new QListWidgetItem(displayName, ui->engineListWidget);
        item->setData(kAuthorRole, engine.author);
        item->setData(kPathRole, engine.path);
        item->setData(kMissingRole, !EngineRegistrationHandler::isRunnableFile(engine.path));
        item->setData(kBuiltinRole, engine.builtin);
        item->setData(kEngineNameRole, engine.name);
        item->setToolTip(plainToolTip(engine.path));
        if (!selectedName.isEmpty() && engine.name == selectedName) restoreRow = static_cast<int>(i);
    }
    ui->engineCountLabel->setText(tr("%1件").arg(ui->engineListWidget->count()));
    if (restoreRow >= 0) ui->engineListWidget->setCurrentRow(restoreRow);
    else if (ui->engineListWidget->count() > 0)
        ui->engineListWidget->setCurrentRow(qBound(0, selectedRow, ui->engineListWidget->count() - 1));
    updateSelectionState();
}

// エンジン登録完了時のスロット（登録したエンジンを選ぶ）
void EngineRegistrationDialog::onEngineRegistered(const QString& engineName)
{
    for (int i = 0; i < ui->engineListWidget->count(); ++i) {
        if (ui->engineListWidget->item(i)->data(kEngineNameRole).toString() == engineName) {
            ui->engineListWidget->setCurrentRow(i);
            return;
        }
    }
}

// ハンドラエラー時のスロット
void EngineRegistrationDialog::onHandlerError(const QString& errorMessage)
{
    // エラーメッセージを表示する。
    DialogUtils::critical(this, tr("エラー"), errorMessage);
}

// 登録処理の進行状態変化時のスロット
void EngineRegistrationDialog::onRegistrationInProgressChanged(bool inProgress)
{
    ui->addEngineButton->setEnabled(!inProgress);
    ui->addEngineButton->setText(inProgress ? tr("登録中...") : tr("追加…"));
    updateSelectionState();
}

void EngineRegistrationDialog::updateSelectionState()
{
    const bool registering = m_handler->isRegistrationInProgress();
    const int count = ui->engineListWidget->count();
    const int row = selectedRow();
    const QListWidgetItem* item = row >= 0 ? ui->engineListWidget->item(row) : nullptr;
    const bool available = !registering && item != nullptr;
    const bool builtin = available && item->data(kBuiltinRole).toBool();
    const bool prevBuiltin = row > 0 && ui->engineListWidget->item(row - 1)->data(kBuiltinRole).toBool();
    const bool nextBuiltin = row + 1 < count && ui->engineListWidget->item(row + 1)->data(kBuiltinRole).toBool();
    ui->removeEngineButton->setEnabled(available && !builtin);
    ui->configureEngineButton->setEnabled(available);
    ui->relocateButton->setEnabled(available && !builtin);
    ui->moveUpButton->setEnabled(available && !builtin && row > 0 && !prevBuiltin);
    ui->moveDownButton->setEnabled(available && !builtin && row + 1 < count && !nextBuiltin);
    if (registering) {
        ui->engineHintLabel->setText(tr("エンジンの情報を取得しています…"));
    } else if (builtin) {
        ui->engineHintLabel->setText(
            tr("内蔵エンジンは登録せずにそのまま対局・検討・解析に使えます。「思考設定を開く…」で強さやスレッド数を変更できます。"));
    } else {
        ui->engineHintLabel->setText(tr("実行ファイルをこの画面にドロップしても追加できます。"));
    }
    showDetail(row);
}

void EngineRegistrationDialog::showDetail(int row)
{
    const QListWidgetItem* item = row >= 0 ? ui->engineListWidget->item(row) : nullptr;
    if (!item) {
        ui->emptyGuideLabel->setText(ui->engineListWidget->count() == 0
            ? tr("エンジンが登録されていません。\n「追加…」でエンジンの実行ファイルを選ぶか、\n"
                 "実行ファイルをこの画面にドロップしてください。")
            : tr("左の一覧からエンジンを選んでください。"));
        ui->detailStack->setCurrentWidget(ui->emptyPage);
        return;
    }
    const QString path = item->data(kPathRole).toString();
    const QString author = item->data(kAuthorRole).toString();
    // ファイルを動かした後に選び直したときも、今の有無で出す
    const bool missing = !EngineRegistrationHandler::isRunnableFile(path);
    if (item->data(kMissingRole).toBool() != missing) {
        ui->engineListWidget->item(row)->setData(kMissingRole, missing);
    }
    constexpr qsizetype kMaxDisplayChars = 500;
    const QString displayName = item->text();
    ui->engineNameLabel->setText(displayName.size() > kMaxDisplayChars
                                     ? displayName.left(kMaxDisplayChars) + QStringLiteral("…")
                                     : displayName);
    // 作者（id author）を報告しないエンジンもある
    const QString displayAuthor = author.size() > kMaxDisplayChars
        ? author.left(kMaxDisplayChars) + QStringLiteral("…")
        : author;
    ui->engineAuthorLabel->setText(tr("作者　%1").arg(displayAuthor));
    ui->engineAuthorLabel->setVisible(!author.isEmpty());
    ui->enginePathEdit->setText(path);
    ui->enginePathEdit->setCursorPosition(0);
    ui->enginePathEdit->setToolTip(plainToolTip(path));
    ui->copyPathButton->setEnabled(!path.isEmpty());
    ui->pathFoundLabel->setVisible(!missing);
    ui->missingBanner->setVisible(missing);
    ui->detailStack->setCurrentWidget(ui->engineDetailPage);
}

QString EngineRegistrationDialog::droppedEnginePath(const QMimeData* mimeData) const
{
    if (m_handler->isRegistrationInProgress()) return {};
    const QStringList paths = DialogUtils::localPaths(mimeData);
    if (paths.size() != 1 || !QFileInfo(paths.first()).isFile()) return {};
    return QDir::toNativeSeparators(paths.first());
}

void EngineRegistrationDialog::dragEnterEvent(QDragEnterEvent* event)
{
    if (!droppedEnginePath(event->mimeData()).isEmpty()) event->acceptProposedAction();
}

void EngineRegistrationDialog::dropEvent(QDropEvent* event)
{
    const QString path = droppedEnginePath(event->mimeData());
    if (path.isEmpty()) return;
    event->acceptProposedAction();
    // 登録できないファイルの理由は、「追加…」と同じく errorOccurred で届く
    m_handler->startRegistration(path);
}
