/// @file enginesettingsoptionhandler.cpp
/// @brief エンジン設定オプションのウィジェット生成・データ管理ハンドラの実装

#include "enginesettingsoptionhandler.h"
#include "automationmeta.h"
#include "engineoptiondescriptions.h"
#include "engineprofilestore.h"
#include "apptheme.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QDir>
#include <QFileDialog>
#include <QVBoxLayout>
#include <utility>


namespace {

/// 値の入力欄の最大の幅（広いダイアログで入力欄だけが横に伸びすぎない）
constexpr int kNumberEditorMaxWidth = 260;

/// 押すと入る・切れるボタン（USI の button 型）。:checked の見た目切替は AppTheme 側で行う
class OptionToggleButton : public QPushButton
{
public:
    OptionToggleButton(const QString& text, QWidget* parent) : QPushButton(text, parent)
    {
        setAutoDefault(false);
        setCheckable(true);
        AppTheme::setRole(this, AppTheme::Role::OptionToggle);
    }
};

/// ファイル・フォルダを選んで入力欄に入れるボタン
class PathSelectButton : public QPushButton
{
public:
    PathSelectButton(QLineEdit* target, EngineSettings::FileType fileType, QWidget* parent)
        : QPushButton(parent), m_target(target), m_fileType(fileType)
    {
        setAutoDefault(false);
        AppTheme::setRole(this, AppTheme::Role::SecondaryAction);
        setText(fileType == EngineSettings::FileType::Directory
                    ? EngineSettingsOptionHandler::tr("フォルダ・ディレクトリの選択")
                    : EngineSettingsOptionHandler::tr("ファイルの選択"));
        connect(this, &QPushButton::clicked, this, &PathSelectButton::selectPath);
    }

private:
    void selectPath()
    {
        const QString selected = m_fileType == EngineSettings::FileType::Directory
            ? QFileDialog::getExistingDirectory(window(), EngineSettingsOptionHandler::tr("フォルダ・ディレクトリの選択"))
            : QFileDialog::getOpenFileName(window(), EngineSettingsOptionHandler::tr("ファイルの選択"));
        if (!selected.isEmpty()) m_target->setText(QDir::toNativeSeparators(selected));
    }

    QLineEdit* m_target;
    EngineSettings::FileType m_fileType;
};

} // namespace

EngineSettingsOptionHandler::EngineSettingsOptionHandler(QWidget* parentWidget, QObject* parent)
    : QObject(parent)
    , m_parentWidget(parentWidget)
{
}

// 選択したエンジンの保存したオプションを読み込む。
void EngineSettingsOptionHandler::readEngineOptions()
{
    m_optionList = EngineProfileStore::loadOptions(m_engineName);
}

// オプションウィジェットを生成してレイアウトに追加する。
void EngineSettingsOptionHandler::buildOptionWidgets(QVBoxLayout* layout)
{
    // カテゴリ別にオプションの番号を分ける（GUI 共通の USI_Ponder は先読みの欄で扱う）
    QMap<EngineOptionCategory, QList<qsizetype>> categoryIndexes;
    for (qsizetype i = 0; i < m_optionList.size(); ++i) {
        const auto& option = m_optionList.at(i);
        if (EngineProfileStore::isPonderOption(option.name)) continue;
        categoryIndexes[EngineOptionDescriptions::category(m_engineName, option.name)].append(i);
    }

    // 入力欄・行・開いたときの値は m_optionList と同じ並びで持つ
    m_editors.clear();
    m_editors.resize(m_optionList.size());
    m_rows.clear();
    m_rows.resize(m_optionList.size());
    m_originalValues.clear();
    m_originalValues.resize(m_optionList.size());
    m_origins.clear();
    m_origins.resize(m_optionList.size());
    m_groups.clear();
    m_editorIndexes.clear();
    m_spinBoxes.clear();

    const QList<EngineOptionCategory> categoryOrder = EngineOptionDescriptions::allCategories();
    for (const EngineOptionCategory category : categoryOrder) {
        const QList<qsizetype> indexes = categoryIndexes.value(category);
        if (indexes.isEmpty()) continue;

        CategoryGroup group;
        group.box = new CollapsibleGroupBox(EngineOptionDescriptions::categoryDisplayName(category), m_parentWidget);
        group.indexes = indexes;
        // 行の左の帯と背景を囲みの端まで届かせる（行の間は行の上の線で分ける）
        group.box->contentLayout()->setContentsMargins(0, 0, 0, 0);
        group.box->contentLayout()->setSpacing(0);
        for (const qsizetype index : indexes) {
            const EngineOption& option = m_optionList.at(index);
            auto* row = new EngineOptionRow(option.name, m_parentWidget);
            m_editors[index] = createEditor(option, row);
            m_rows[index] = row;
            m_originalValues[index] = m_editors.at(index).value ? m_editors.at(index).value() : option.currentValue;
            group.box->contentLayout()->addWidget(row);
            connect(row, &EngineOptionRow::revertRequested, this, &EngineSettingsOptionHandler::onRevertRequested);
        }
        layout->addWidget(group.box);
        m_groups.append(group);
    }
}

// ============================================================
// 入力欄
// ============================================================

EngineSettingsOptionHandler::OptionEditor EngineSettingsOptionHandler::createEditor(const EngineOption& option,
                                                                                    EngineOptionRow* row)
{
    row->setDescription(EngineOptionDescriptions::description(m_engineName, option.name));
    if (option.type == EngineOption::kTypeFilename || option.type == EngineOption::kTypeString)
        return createTextBox(option, row);
    if (option.type == EngineOption::kTypeSpin) return createSpinBox(option, row);
    if (option.type == EngineOption::kTypeCheck) return createCheckBox(option, row);
    if (option.type == EngineOption::kTypeButton) return createButton(option, row);
    if (option.type == EngineOption::kTypeCombo) return createComboBox(option, row);
    row->setTitle(option.name);
    return {};
}

void EngineSettingsOptionHandler::watchEditor(QObject* editor, qsizetype index)
{
    m_editorIndexes.insert(editor, index);
}

EngineSettingsOptionHandler::OptionEditor EngineSettingsOptionHandler::createTextBox(const EngineOption& option,
                                                                                     EngineOptionRow* row)
{
    QLabel* name = row->setTitle(option.name);
    row->setHint(option.defaultValue.isEmpty() ? tr("既定値なし") : tr("既定値 %1").arg(option.defaultValue));

    auto* lineEdit = new QLineEdit(row);
    lineEdit->setText(option.currentValue);
    lineEdit->setObjectName(option.name);
    lineEdit->setAccessibleName(option.name);
    name->setBuddy(lineEdit);
    row->addEditor(lineEdit);
    watchEditor(lineEdit, indexOf(option.name));
    connect(lineEdit, &QLineEdit::textChanged, this, &EngineSettingsOptionHandler::onEditorChanged);

    // filename 型またはオプション名に "Dir"・"File"・"Log"・"Path" を含むときは、
    // 自動化 API からの書き換えを禁止し、ファイル・フォルダ選択ボタンを出す
    const bool directory = option.name.contains(QLatin1String("Dir"), Qt::CaseInsensitive);
    const bool pathOption = option.type == EngineOption::kTypeFilename
        || directory
        || option.name.contains(QLatin1String("File"), Qt::CaseInsensitive)
        || option.name.contains(QLatin1String("Log"), Qt::CaseInsensitive)
        || option.name.contains(QLatin1String("Path"), Qt::CaseInsensitive);
    if (pathOption) {
        // 自動化 API から置き場所を変えさせない（エンジンがそこへ書く）
        AutomationMeta::setAccess(lineEdit, AutomationMeta::Access::Forbidden);
        auto* select = new PathSelectButton(
            lineEdit, directory ? EngineSettings::FileType::Directory : EngineSettings::FileType::File, row);
        AutomationMeta::setAccess(select, AutomationMeta::Access::Forbidden);
        row->addEditor(select);
    }
    return {std::bind(&QLineEdit::setText, lineEdit, std::placeholders::_1), std::bind(&QLineEdit::text, lineEdit)};
}

EngineSettingsOptionHandler::OptionEditor EngineSettingsOptionHandler::createSpinBox(const EngineOption& option,
                                                                                     EngineOptionRow* row)
{
    QLabel* name = row->setTitle(option.name);
    const OptionResourceKind kind = EngineResourceAdvisor::classifyOption(option);
    const bool memory = kind == OptionResourceKind::MainHash || kind == OptionResourceKind::AuxHash;

    // 入力できる範囲と既定値（ハッシュの上限はとても大きいので下限だけを書く）
    row->setHint(option.name == QLatin1String("USI_Hash")
                     ? tr("%1 以上（既定値 %2）").arg(option.min, option.defaultValue)
                     : tr("%1〜%2（既定値 %3）").arg(option.min, option.max, option.defaultValue));

    auto* field = new QWidget(row);
    auto* fieldLayout = new QHBoxLayout(field);
    fieldLayout->setContentsMargins(0, 0, 0, 0);
    fieldLayout->setSpacing(6);
    auto* spinBox = new LongLongSpinBox(field);
    spinBox->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    spinBox->setMaximumWidth(kNumberEditorMaxWidth);
    spinBox->setSpinBoxRange(option.min.toLongLong(), option.max.toLongLong());
    spinBox->setSpinBoxValue(option.currentValue.toLongLong());
    spinBox->setFocusPolicy(Qt::StrongFocus);
    spinBox->installEventFilter(this);
    spinBox->setObjectName(option.name);
    spinBox->setAccessibleName(option.name);
    name->setBuddy(spinBox);
    fieldLayout->addWidget(spinBox, 1);
    if (memory) {
        auto* unit = new QLabel(QStringLiteral("MB"), field);
        AppTheme::setRole(unit, AppTheme::Role::MutedText);
        fieldLayout->addWidget(unit, 0);
    }
    row->addEditor(field);
    m_spinBoxes.insert(option.name, spinBox);
    watchEditor(spinBox, indexOf(option.name));
    connect(spinBox, &LongLongSpinBox::valueChanged, this, &EngineSettingsOptionHandler::onEditorChanged);

    return {[spinBox](const QString& value) { spinBox->setSpinBoxValue(value.toLongLong()); },
            [spinBox] { return QString::number(spinBox->value()); }};
}

EngineSettingsOptionHandler::OptionEditor EngineSettingsOptionHandler::createCheckBox(const EngineOption& option,
                                                                                      EngineOptionRow* row)
{
    row->setTitle(option.name);
    row->setHint(tr("既定値 %1").arg(option.defaultValue == QLatin1String("true") ? tr("オン") : tr("オフ")));
    auto* checkBox = new QCheckBox(tr("有効にする"), row);
    checkBox->setChecked(option.currentValue == QLatin1String("true"));
    checkBox->setObjectName(option.name);
    checkBox->setAccessibleName(option.name);
    row->addEditor(checkBox);
    watchEditor(checkBox, indexOf(option.name));
    connect(checkBox, &QCheckBox::toggled, this, &EngineSettingsOptionHandler::onEditorChanged);
    return {[checkBox](const QString& value) { checkBox->setChecked(value == QLatin1String("true")); },
            [checkBox] { return checkBox->isChecked() ? QStringLiteral("true") : QStringLiteral("false"); }};
}

EngineSettingsOptionHandler::OptionEditor EngineSettingsOptionHandler::createButton(const EngineOption& option,
                                                                                    EngineOptionRow* row)
{
    row->setTitle(option.name);
    auto* button = new OptionToggleButton(option.name, row);
    button->setChecked(option.currentValue == QLatin1String("on"));
    button->setObjectName(option.name);
    row->addEditor(button);
    watchEditor(button, indexOf(option.name));
    connect(button, &QPushButton::toggled, this, &EngineSettingsOptionHandler::onEditorChanged);
    return {[button](const QString& value) { button->setChecked(value == QLatin1String("on")); },
            [button] { return button->isChecked() ? QStringLiteral("on") : QString(); }};
}

EngineSettingsOptionHandler::OptionEditor EngineSettingsOptionHandler::createComboBox(const EngineOption& option,
                                                                                      EngineOptionRow* row)
{
    QLabel* name = row->setTitle(option.name);
    row->setHint(tr("既定値 %1").arg(option.defaultValue));

    auto* comboBox = new QComboBox(row);
    comboBox->setFocusPolicy(Qt::StrongFocus);
    comboBox->installEventFilter(this);
    comboBox->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    comboBox->setMinimumContentsLength(12);
    comboBox->addItems(option.valueList);
    const int current = comboBox->findText(option.currentValue);
    if (current != -1) comboBox->setCurrentIndex(current);
    comboBox->setObjectName(option.name);
    comboBox->setAccessibleName(option.name);
    name->setBuddy(comboBox);
    row->addEditor(comboBox);
    watchEditor(comboBox, indexOf(option.name));
    connect(comboBox, &QComboBox::currentIndexChanged, this, &EngineSettingsOptionHandler::onEditorChanged);
    return {[comboBox](const QString& value) {
                const int index = comboBox->findText(value);
                if (index != -1) comboBox->setCurrentIndex(index);
            },
            std::bind(&QComboBox::currentText, comboBox)};
}

// ============================================================
// 値と変更の印
// ============================================================

QHash<QString, qint64> EngineSettingsOptionHandler::currentSpinValues() const
{
    QHash<QString, qint64> values;
    values.reserve(m_spinBoxes.size());
    for (auto it = m_spinBoxes.cbegin(); it != m_spinBoxes.cend(); ++it) {
        if (it.value()) values.insert(it.key(), it.value()->value());
    }
    return values;
}

qsizetype EngineSettingsOptionHandler::indexOf(const QString& optionName) const
{
    for (qsizetype i = 0; i < m_optionList.size(); ++i) {
        if (m_optionList.at(i).name == optionName) return i;
    }
    return -1;
}

QString EngineSettingsOptionHandler::displayValue(qsizetype index, const QString& value) const
{
    const EngineOption& option = m_optionList.at(index);
    if (option.type == EngineOption::kTypeCheck) return value == QLatin1String("true") ? tr("オン") : tr("オフ");
    if (option.type == EngineOption::kTypeButton) return value == QLatin1String("on") ? tr("オン") : tr("オフ");
    if (value.isEmpty()) return tr("（空）");
    const OptionResourceKind kind = EngineResourceAdvisor::classifyOption(option);
    if (kind == OptionResourceKind::MainHash || kind == OptionResourceKind::AuxHash) {
        return EngineResourceAdvisor::formatOptionValue(kind, value.toLongLong());
    }
    return value;
}

void EngineSettingsOptionHandler::setValues(const QHash<qsizetype, QString>& values, ChangeOrigin origin)
{
    m_suppressChangeSignal = true;
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        const OptionEditor& editor = m_editors.at(it.key());
        if (!editor.setValue || !editor.value) continue;
        if (editor.value() == it.value()) continue;   // 値の変わらない項目の変わった理由は替えない
        editor.setValue(it.value());
        m_origins[it.key()] = origin;
    }
    m_suppressChangeSignal = false;
    refreshChangeMarks();
    emit optionValuesChanged();
}

void EngineSettingsOptionHandler::applyOptionValues(const QHash<QString, QString>& values, ChangeOrigin origin)
{
    QHash<qsizetype, QString> byIndex;
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        const qsizetype index = indexOf(it.key());
        if (index >= 0 && index < m_editors.size()) byIndex.insert(index, it.value());
    }
    setValues(byIndex, origin);
}

// エンジンオプションを既定値に戻す。
void EngineSettingsOptionHandler::restoreDefaultOptions()
{
    QHash<qsizetype, QString> values;
    for (qsizetype i = 0; i < m_optionList.size() && i < m_editors.size(); ++i) {
        values.insert(i, m_optionList.at(i).defaultValue);
    }
    setValues(values, ChangeOrigin::Defaults);
}

void EngineSettingsOptionHandler::revertOption(const QString& optionName)
{
    const qsizetype index = indexOf(optionName);
    if (index < 0 || index >= m_originalValues.size()) return;
    setValues({{index, m_originalValues.at(index)}}, ChangeOrigin::None);
}

void EngineSettingsOptionHandler::revertAllOptions()
{
    QHash<qsizetype, QString> values;
    for (qsizetype i = 0; i < m_originalValues.size(); ++i) values.insert(i, m_originalValues.at(i));
    setValues(values, ChangeOrigin::None);
}

QList<EngineSettingsOptionHandler::OptionChange> EngineSettingsOptionHandler::changes() const
{
    QList<OptionChange> list;
    for (qsizetype i = 0; i < m_rows.size(); ++i) {
        if (!m_rows.at(i) || !m_editors.at(i).value) continue;
        const QString current = m_editors.at(i).value();
        if (current == m_originalValues.at(i)) continue;
        list.append({m_optionList.at(i).name, displayValue(i, m_originalValues.at(i)), displayValue(i, current),
                     m_origins.at(i) == ChangeOrigin::None ? ChangeOrigin::Manual : m_origins.at(i)});
    }
    return list;
}

void EngineSettingsOptionHandler::refreshChangeMarks()
{
    for (qsizetype i = 0; i < m_rows.size(); ++i) {
        EngineOptionRow* row = m_rows.at(i);
        if (!row || !m_editors.at(i).value) continue;
        const bool differs = m_editors.at(i).value() != m_originalValues.at(i);
        if (!differs) {
            m_origins[i] = ChangeOrigin::None;
        } else if (m_origins.at(i) == ChangeOrigin::None) {
            m_origins[i] = ChangeOrigin::Manual;
        }
        row->setChange(m_origins.at(i), displayValue(i, m_originalValues.at(i)));
    }
    for (const CategoryGroup& group : std::as_const(m_groups)) {
        qsizetype count = 0;
        for (const qsizetype index : group.indexes) {
            if (m_rows.at(index) && m_rows.at(index)->isChanged()) ++count;
        }
        group.box->setBadgeText(count > 0 ? tr("変更 %1").arg(count) : QString());
    }
    if (m_onlyChanged) applyRowVisibility();
}

void EngineSettingsOptionHandler::setOnlyChangedVisible(bool onlyChanged)
{
    if (m_onlyChanged == onlyChanged) return;
    m_onlyChanged = onlyChanged;
    applyRowVisibility();
}

void EngineSettingsOptionHandler::applyRowVisibility()
{
    for (const CategoryGroup& group : std::as_const(m_groups)) {
        bool anyShown = false;
        for (const qsizetype index : group.indexes) {
            EngineOptionRow* row = m_rows.at(index);
            if (!row) continue;
            const bool shown = !m_onlyChanged || row->isChanged();
            if (row->isVisibleTo(group.box) != shown) row->setVisible(shown);
            anyShown = anyShown || shown;
        }
        if (group.box->isVisibleTo(m_parentWidget) != anyShown) group.box->setVisible(anyShown);
        // 変わった項目だけを出すときは、たたんだ区分も開いて見せる
        if (m_onlyChanged && anyShown) group.box->setExpanded(true, false);
    }
}

EngineOptionRow* EngineSettingsOptionHandler::revealOption(const QString& optionName)
{
    const qsizetype index = indexOf(optionName);
    if (index < 0 || index >= m_rows.size() || !m_rows.at(index)) return nullptr;
    for (const CategoryGroup& group : std::as_const(m_groups)) {
        if (group.indexes.contains(index)) group.box->setExpanded(true, false);
    }
    return m_rows.at(index);
}

void EngineSettingsOptionHandler::commitPendingEdits()
{
    for (auto it = m_spinBoxes.cbegin(); it != m_spinBoxes.cend(); ++it) {
        if (it.value()) it.value()->commitEditing();
    }
}

bool EngineSettingsOptionHandler::setOptionWarnings(const QHash<QString, ResourceFinding>& warnings)
{
    bool changed = false;
    for (EngineOptionRow* row : std::as_const(m_rows)) {
        if (!row) continue;
        const auto found = warnings.constFind(row->optionName());
        changed |= found != warnings.cend() ? row->setWarning(found->severity, found->message)
                                            : row->setWarning(ResourceSeverity::Ok, QString());
    }
    return changed;
}

void EngineSettingsOptionHandler::onEditorChanged()
{
    if (m_suppressChangeSignal) return;
    // 利用者が入力欄を変えた（印は値が開いたときと違えば「手入力で変更」）
    const qsizetype index = m_editorIndexes.value(sender(), -1);
    if (index >= 0 && index < m_origins.size()) m_origins[index] = ChangeOrigin::Manual;
    refreshChangeMarks();
    emit optionValuesChanged();
}

void EngineSettingsOptionHandler::onRevertRequested(const QString& optionName)
{
    revertOption(optionName);
}

// ウィジェットの現在値を読み取り設定ファイルに保存する。
void EngineSettingsOptionHandler::writeEngineOptions()
{
    if (m_optionList.size() != m_editors.size()) {
        qWarning() << "writeEngineOptions: リストサイズ不一致 - m_optionList:" << m_optionList.size()
                   << "m_editors:" << m_editors.size();
        return;
    }
    // 入力欄のないオプション（GUI 共通の USI_Ponder）は読んだ値のまま書く
    for (qsizetype i = 0; i < m_optionList.size(); ++i) {
        if (m_editors.at(i).value) m_optionList[i].currentValue = m_editors.at(i).value();
    }
    // 名前・型・選択肢も含めて全体を書き戻す（読み込んだときの並びに頼らない）
    EngineProfileStore::saveOptions(m_engineName, m_optionList);
}

// イベントフィルター（スピンボックス・コンボボックスのホイール操作抑止）
bool EngineSettingsOptionHandler::eventFilter(QObject* obj, QEvent* e)
{
    if (e->type() == QEvent::Wheel) {
        QComboBox* combo = qobject_cast<QComboBox *>(obj);
        if (combo && !combo->hasFocus()) return true;

        LongLongSpinBox* spin = qobject_cast<LongLongSpinBox*>(obj);
        if (spin && !spin->hasFocus()) return true;
    }
    return false;
}
