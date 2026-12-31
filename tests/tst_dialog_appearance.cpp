#include <QtTest>
#include <QApplication>
#include <QAbstractButton>
#include <QColorDialog>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QDir>
#include <QInputDialog>
#include <QLabel>
#include <QLibraryInfo>
#include <QListWidget>
#include <QLineEdit>
#include <QClipboard>
#include <QMimeData>
#include <QStackedWidget>
#include <QComboBox>
#include <QMessageBox>
#include <QPushButton>
#include <QScopeGuard>
#include <QAbstractAnimation>
#include <QProgressBar>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTranslator>
#include <QVBoxLayout>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QWheelEvent>
#include <QTabWidget>
#include <QSignalSpy>
#include <QRadioButton>
#include <QCheckBox>
#include <QTimer>
#include <QHeaderView>
#include <QTableView>
#include <QLibraryInfo>
#include <memory>

#include "engine_profile_format_helper.h"
#include "pvtext.h"
#include "applicationfonts.h"
#include "appsettings.h"
#include "soundsettings.h"
#include "settingscommon.h"
#include "appdialog.h"
#include "appnotice.h"
#include "dialogfontscale.h"
#include "fontsizecontrol.h"
#include "boardappearancedialog.h"
#include "boardappearancepreview.h"
#include "custompiecemetadatadialog.h"
#include "custompiecepack.h"
#include "piececreatordialog.h"
#include "pieceimagepanel.h"
#include "pieceimageplacementview.h"
#include "piecestylecatalog.h"
#include "piecesetrecipe.h"
#include "changeenginesettingsdialog.h"
#include "csagamedialog.h"
#include "kifufilefilter.h"
#include "matchautosave.h"
#include "networksettings.h"
#include "csawaitingdialog.h"
#include "engineregistrationdialog.h"
#include "engineprofilestore.h"
#include "registeredengines.h"
#include "fontsettingsdialog.h"
#include "shortcutlistdialog.h"
#include "jishogiscoredialog.h"
#include "josekibookdrillsetupdialog.h"
#include "josekibooksession.h"
#include "josekicoursedialog.h"
#include "josekimergedialog.h"
#include "josekimovedialog.h"
#include "josekistudydialog.h"
#include "kifuanalysisdialog.h"
#include "kifulibrarydialog.h"
#include "kifulibrarysession.h"
#include "kifupastedialog.h"
#include "byoyomisoundsettingsdialog.h"
#include "piecesoundsettingsdialog.h"
#include "promotedialog.h"
#include "pvboarddialog.h"
#include "sfencollectiondialog.h"
#include "shogiposition.h"
#include "sfenutils.h"
#include "shogiview.h"
#include "boardviewerwidget.h"
#include "gamesettings.h"
#include "startgamedialog.h"
#include "tsumebundledcollections.h"
#include "tsumecollectiondialog.h"
#include "tsumeplaydialog.h"
#include "tsumeshogigeneratordialog.h"
#include "tsumeshogisearchdialog.h"
#include "versiondialog.h"
#include "evaluationchartsettingsdialog.h"
#include "longlongspinbox.h"
#include "test_replay.h"
#include "tsumepositionpreview.h"

namespace {
// テストで作る入力ダイアログの文字の大きさとウィンドウの大きさの保存先
const Setting<int> kInputFontSize{"DialogAppearance/input/fontSize", 0};
const Setting<int> kInputTestFontSize{"DialogAppearance/inputDialogTest/fontSize", 0};
const Setting<int> kFooterTestFontSize{"DialogAppearance/footerTest/fontSize", 0};
const Setting<QSize> kInputTestSize{"DialogAppearance/inputDialogTest/size", QSize()};
const Setting<int> kWrappedTextTestFontSize{"DialogAppearance/wrappedTextTest/fontSize", 0};

/// 欠けた折り返しの文か、親の外へはみ出したラベルか、同じ親の中でほかの部品と重なったラベルがあれば、その説明を返す
QString labelLayoutProblem(QWidget* dialog)
{
    const QList<QWidget*> widgets = dialog->findChildren<QWidget*>();
    for (QWidget* widget : widgets) {
        auto* label = qobject_cast<QLabel*>(widget);
        if (!label || !label->isVisible()) continue;
        if (label->wordWrap() && label->height() < label->heightForWidth(label->width())) {
            return QStringLiteral("clipped: %1").arg(label->text());
        }
        if (label->parentWidget() && !label->parentWidget()->rect().contains(label->geometry())) {
            return QStringLiteral("outside the parent: %1").arg(label->text());
        }
        for (QWidget* other : widgets) {
            if (other == label || !other->isVisible() || other->parentWidget() != label->parentWidget()) continue;
            if (label->geometry().intersects(other->geometry())) {
                return QStringLiteral("overlap: %1 / %2").arg(label->text(), other->objectName());
            }
        }
    }
    return QString();
}
/// スクロールの領域のビューポートの中の部品か（中身はスクロールして見る）
bool isInsideScrollViewport(const QWidget* widget, const QWidget* window)
{
    for (const QWidget* p = widget->parentWidget(); p && p != window; p = p->parentWidget()) {
        if (qobject_cast<const QAbstractScrollArea*>(p->parentWidget())
            && static_cast<const QAbstractScrollArea*>(p->parentWidget())->viewport() == p)
            return true;
    }
    return false;
}

/// 最小の幅まで縮めたダイアログで、文の切れた決定ボタン・横にはみ出したスクロールの領域の中身・ダイアログの
/// 右端の外へ出た部品があれば、その説明を返す（盤のスクロールの領域は、盤を縮めずにスクロールさせる作りなので除く）
QString narrowWidthProblem(QDialog* dialog)
{
    const auto boxes = dialog->findChildren<QDialogButtonBox*>();
    for (auto* box : boxes) {
        if (box->window() != dialog || !box->isVisible()) continue;
        for (QAbstractButton* button : box->buttons()) {
            if (button->isVisible() && button->width() < button->sizeHint().width())
                return QStringLiteral("button narrower than its text: %1 (%2 < %3)")
                    .arg(button->text()).arg(button->width()).arg(button->sizeHint().width());
        }
    }
    // 中身が画面より広いときは、画面に収まる幅で横にスクロールさせる（テストの画面は幅800と狭い）
    const bool screenLimited = dialog->minimumWidth() >= dialog->screen()->availableGeometry().width() - 42;
    const auto areas = dialog->findChildren<QScrollArea*>();
    for (auto* area : areas) {
        if (area->window() != dialog || !area->isVisible() || !area->widget()) continue;
        if (area->objectName() == QLatin1String("boardScrollArea") || screenLimited) continue;
        if (area->horizontalScrollBar()->isVisible()
            || area->viewport()->width() < area->widget()->minimumSizeHint().width())
            return QStringLiteral("scroll area narrower than its content: %1 (%2 < %3)")
                .arg(area->objectName()).arg(area->viewport()->width()).arg(area->widget()->minimumSizeHint().width());
    }
    const auto widgets = dialog->findChildren<QWidget*>();
    for (QWidget* widget : widgets) {
        if (widget->window() != dialog || !widget->isVisible() || isInsideScrollViewport(widget, dialog)) continue;
        const QRect rect(widget->mapTo(dialog, QPoint()), widget->size());
        if (rect.right() > dialog->width())
            return QStringLiteral("outside the dialog: %1 %2 (right %3 > %4)")
                .arg(QString::fromLatin1(widget->metaObject()->className()), widget->objectName())
                .arg(rect.right()).arg(dialog->width());
    }
    return QString();
}
} // namespace

class TestDialogAppearance : public QObject
{
    Q_OBJECT

    std::unique_ptr<QDialog> create(const QString& name)
    {
        if (name == QLatin1String("boardColors")) return std::make_unique<BoardAppearanceDialog>();
        if (name == QLatin1String("pieceCreator")) return std::make_unique<PieceCreatorDialog>();
        if (name == QLatin1String("customPieceMetadata")) {
            CustomPiecePack::Metadata meta;
            meta.name = QStringLiteral("Custom");
            return std::make_unique<CustomPieceMetadataDialog>(meta);
        }
        if (name == QLatin1String("engineOptions")) {
            auto& settings = SettingsCommon::openSettings();
            settings.beginWriteArray(EngineProfileFormat::engineOptionsGroup(QStringLiteral("Test engine")), 2);
            settings.setArrayIndex(0);
            settings.setValue(QStringLiteral("name"), QStringLiteral("Threads"));
            settings.setValue(QStringLiteral("type"), QStringLiteral("spin"));
            settings.setValue(QStringLiteral("default"), QStringLiteral("1"));
            settings.setValue(QStringLiteral("value"), QStringLiteral("4"));
            settings.setValue(QStringLiteral("min"), QStringLiteral("1"));
            settings.setValue(QStringLiteral("max"), QStringLiteral("1024"));
            settings.setArrayIndex(1);
            settings.setValue(QStringLiteral("name"), QStringLiteral("BookFile"));
            settings.setValue(QStringLiteral("type"), QStringLiteral("combo"));
            settings.setValue(QStringLiteral("default"), QStringLiteral("standard_book.db"));
            settings.setValue(QStringLiteral("value"), QStringLiteral("standard_book.db"));
            settings.setValue(QStringLiteral("valueList"), QStringLiteral("[\"standard_book.db\",\"long_book_filename_for_selection.db\"]"));
            settings.endArray();
            settings.sync();
            return std::make_unique<ChangeEngineSettingsDialog>(
                EngineEntry{QStringLiteral("Test engine"), QString(), QString()});
        }
        if (name == QLatin1String("csaGame")) return std::make_unique<CsaGameDialog>();
        if (name == QLatin1String("csaWaiting")) return std::make_unique<CsaWaitingDialog>(nullptr);
        if (name == QLatin1String("engines")) return std::make_unique<EngineRegistrationDialog>();
        if (name == QLatin1String("fontSettings")) return std::make_unique<FontSettingsDialog>();
        if (name == QLatin1String("shortcutList")) {
            const QList<ShortcutListDialog::Section> sections{
                {QStringLiteral("ファイル(&F)"), {{QStringLiteral("名前を付けて保存…"), QStringLiteral("Ctrl+Shift+S")},
                                                  {QStringLiteral("開く…"), QStringLiteral("Ctrl+O")}}},
                {QStringLiteral("空の見出し"), {}},
                {QStringLiteral("棋譜を移る"), {{QStringLiteral("1手進む"), QStringLiteral("Right")}}}};
            return std::make_unique<ShortcutListDialog>(sections);
        }
        if (name == QLatin1String("jishogi")) return std::make_unique<JishogiScoreDialog>(JishogiCalculator::JishogiResult{}, false, false);
        if (name == QLatin1String("josekiBookDrill")) {
            JosekiBook book;
            book.putMove(SfenUtils::hirateSfen(), {QStringLiteral("7g7f"), QStringLiteral("none"), 10, 20, 50, QString()});
            return std::make_unique<JosekiBookDrillSetupDialog>(book, QStringLiteral("sample.db"), SfenUtils::hirateSfen());
        }
        if (name == QLatin1String("josekiCourse")) return std::make_unique<JosekiCourseDialog>();
        if (name == QLatin1String("josekiMerge")) {
            // 登録先の定跡はダイアログと一緒に消す
            auto* book = new JosekiBookSession;
            auto dialog = std::make_unique<JosekiMergeDialog>(book, RecordLine{});
            book->setParent(dialog.get());
            return dialog;
        }
        if (name == QLatin1String("josekiMove")) return std::make_unique<JosekiMoveDialog>();
        if (name == QLatin1String("josekiStudy")) return std::make_unique<JosekiStudyDialog>();
        if (name == QLatin1String("kifuLibrary")) {
            // 棋譜ライブラリはダイアログと一緒に消す
            auto* library = new KifuLibrarySession;
            auto dialog = std::make_unique<KifuLibraryDialog>(library);
            library->setParent(dialog.get());
            return dialog;
        }
        if (name == QLatin1String("analysis")) return std::make_unique<KifuAnalysisDialog>();
        if (name == QLatin1String("paste")) return std::make_unique<KifuPasteDialog>();
        if (name == QLatin1String("sound")) return std::make_unique<PieceSoundSettingsDialog>(SoundSettings::pieceSoundVolume.defaultValue(), PieceSoundTone{});
        if (name == QLatin1String("byoyomiSound"))
            return std::make_unique<ByoyomiSoundSettingsDialog>(SoundSettings::byoyomiSoundVolume.defaultValue(), SoundEqualizer{}, QString());
        if (name == QLatin1String("promotion")) return std::make_unique<PromoteDialog>();
        if (name == QLatin1String("pv"))
            return std::make_unique<PvBoardDialog>(PvText::play(SfenUtils::hirateSfen(), QStringList{QStringLiteral("7g7f")}));
        if (name == QLatin1String("sfen")) return std::make_unique<SfenCollectionDialog>();
        if (name == QLatin1String("startGame")) return std::make_unique<StartGameDialog>();
        if (name == QLatin1String("tsumeCollection")) return std::make_unique<TsumeCollectionDialog>();
        if (name == QLatin1String("tsumePlay")) return std::make_unique<TsumePlayDialog>();
        if (name == QLatin1String("generator")) return std::make_unique<TsumeshogiGeneratorDialog>();
        if (name == QLatin1String("tsumeSearch")) return std::make_unique<TsumeShogiSearchDialog>();
        if (name == QLatin1String("version")) return std::make_unique<VersionDialog>();
        if (name == QLatin1String("messageBox")) {
            auto box = std::make_unique<QMessageBox>(QMessageBox::Warning, QStringLiteral("時間設定"),
                QStringLiteral("エンジンが参加する対局は、時間無制限（持ち時間・秒読み・加算がすべて0秒）にできません。\n"
                               "エンジンは使える時間を0秒と受け取り、ほとんど考えずに指してしまいます。"
                               "持ち時間・秒読み・加算のいずれかを設定してください。"));
            DialogFontScale::install(box.get(), AppSettings::messageBoxFontSize);
            return box;
        }
        if (name == QLatin1String("messageBoxChoices")) {
            auto box = std::make_unique<QMessageBox>(QMessageBox::Warning, QStringLiteral("未保存の棋譜"),
                QStringLiteral("棋譜が保存されていません。保存しますか？"),
                QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
            DialogFontScale::install(box.get(), AppSettings::messageBoxFontSize);
            return box;
        }
        auto dialog = std::make_unique<QInputDialog>();
        dialog->setLabelText(QStringLiteral("しおり名:"));
        dialog->setTextValue(QStringLiteral("重要な局面"));
        dialog->ensurePolished();
        DialogFontScale::install(dialog.get(), kInputFontSize);
        return dialog;
    }

    QList<QAbstractButton*> fontButtons(QDialog* dialog)
    {
        QAbstractButton* down = nullptr;
        QAbstractButton* up = nullptr;
        for (auto* button : dialog->findChildren<QAbstractButton*>()) {
            if (button->window() != dialog) continue;
            const QString role = button->property(FontSizeControl::kRoleProperty).toString();
            if (role == QLatin1String(FontSizeControl::kDecreaseRole)) down = button;
            if (role == QLatin1String(FontSizeControl::kIncreaseRole)) up = button;
        }
        return {down, up};
    }

    void snapshot(QDialog* dialog, const QString& name)
    {
        const QString directory = qEnvironmentVariable("SHOGIBOARDQ_DIALOG_SCREENSHOTS");
        if (directory.isEmpty()) return;
        QDir().mkpath(directory);
        QVERIFY(dialog->grab().save(directory + QLatin1Char('/') + name + QStringLiteral(".png")));
    }

private slots:
    void init()
    {
        QVERIFY(SettingsCommon::resetAllSettings());
        TsumeBundledCollections::setDirectoryOverride(QStringLiteral(SOURCE_DIR "/data/tsumeshogi"));
        ApplicationFonts::initialize();
    }

    void dialogs_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("english");
        for (const auto* name : {"boardColors", "pieceCreator", "customPieceMetadata", "engineOptions", "csaGame", "csaWaiting", "engines",
             "fontSettings", "shortcutList", "jishogi", "josekiBookDrill", "josekiCourse", "josekiMerge", "josekiMove", "josekiStudy", "kifuLibrary", "analysis", "paste", "sound", "byoyomiSound", "promotion",
             "pv", "sfen", "startGame", "tsumeCollection", "tsumePlay", "generator", "tsumeSearch", "version", "input",
             "messageBox", "messageBoxChoices"}) {
            for (bool english : {false, true})
                QTest::newRow(qPrintable(QString::fromLatin1(name) + (english ? "-en" : "-ja"))) << QString::fromLatin1(name) << english;
        }
    }

    void dialogs()
    {
        QFETCH(QString, name);
        QFETCH(bool, english);
        QTranslator translator;
        QTranslator qtTranslator;
        if (qtTranslator.load(english ? QStringLiteral("qtbase_en") : QStringLiteral("qtbase_ja"),
                              QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
            qApp->installTranslator(&qtTranslator);
        if (english) {
            QVERIFY(translator.load(QStringLiteral(TRANSLATIONS_DIR "/ShogiBoardQ_en.qm")));
            qApp->installTranslator(&translator);
        }
        ApplicationFonts::initialize({}, english ? QStringLiteral("en") : QStringLiteral("ja_JP"));
        auto dialog = create(name);
        dialog->show();
        QVERIFY(QTest::qWaitForWindowExposed(dialog.get()));
        QTest::qWait(30);
        const auto buttons = fontButtons(dialog.get());
        QVERIFY2(buttons[0] && buttons[1], qPrintable(name + " has no font controls"));
        snapshot(dialog.get(), QString::fromLatin1(QTest::currentDataTag()));
        const int initial = dialog->font().pointSize();
        for (int i = 0; i < 32 && buttons[1]->isEnabled(); ++i) {
            QTest::mouseClick(buttons[1], Qt::LeftButton);
            QCoreApplication::processEvents();
        }
        QVERIFY2(!buttons[1]->isEnabled(), "Increase must be disabled at the upper limit");
        QTest::qWait(30);
        QVERIFY(dialog->isVisible());
        for (auto* button : buttons) {
            QVERIFY(button->isVisible());
            QVERIFY(!button->accessibleName().isEmpty());
            QVERIFY(button->focusPolicy() != Qt::NoFocus);
            QVERIFY(button->width() >= button->fontMetrics().horizontalAdvance(button->text()) + 12);
            QVERIFY(dialog->rect().contains(QRect(button->mapTo(dialog.get(), QPoint()), button->size())));
            QVERIFY2(button->visibleRegion().boundingRect().contains(button->rect()), "Font controls must remain fully visible");
        }
        snapshot(dialog.get(), QString::fromLatin1(QTest::currentDataTag()) + "-large");
        for (int i = 0; i < 32 && buttons[0]->isEnabled(); ++i) {
            QTest::mouseClick(buttons[0], Qt::LeftButton);
            QCoreApplication::processEvents();
        }
        QVERIFY(!buttons[0]->isEnabled());
        if (name != QLatin1String("jishogi")) QVERIFY(dialog->font().pointSize() <= initial);
        dialog->reject();
    }

    void dialogsAtMinimumWidth_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("english");
        // QMessageBox は大きさを自分で決めて固定するので除く
        for (const auto* name : {"boardColors", "pieceCreator", "customPieceMetadata", "engineOptions", "csaGame", "csaWaiting", "engines",
             "fontSettings", "shortcutList", "jishogi", "josekiBookDrill", "josekiCourse", "josekiMerge", "josekiMove", "josekiStudy", "kifuLibrary", "analysis", "paste", "sound", "byoyomiSound", "promotion",
             "pv", "sfen", "startGame", "tsumeCollection", "tsumePlay", "generator", "tsumeSearch", "version", "input"}) {
            for (bool english : {false, true})
                QTest::newRow(qPrintable(QString::fromLatin1(name) + (english ? "-en" : "-ja"))) << QString::fromLatin1(name) << english;
        }
    }

    /// 最小の幅まで縮めても、決定ボタンの文・スクロールの領域の中身・部品の右端が切れない。最小の幅は配置に要る
    /// 幅で、縮めた後に広げ直さない（ウィンドウマネージャーに中身の切れる幅まで縮めさせない）
    void dialogsAtMinimumWidth()
    {
        QFETCH(QString, name);
        QFETCH(bool, english);
        QTranslator translator;
        if (english) {
            QVERIFY(translator.load(QStringLiteral(TRANSLATIONS_DIR "/ShogiBoardQ_en.qm")));
            qApp->installTranslator(&translator);
        }
        ApplicationFonts::initialize({}, english ? QStringLiteral("en") : QStringLiteral("ja_JP"));
        auto dialog = create(name);
        dialog->show();
        QVERIFY(QTest::qWaitForWindowExposed(dialog.get()));
        // 盤のビューアがウィンドウを盤に合わせ終える（合わせ直しの間は、縮めても盤の大きさまで広げ直す）
        QTest::qWait(400);
        dialog->resize(1, dialog->height());
        QTest::qWait(100);
        const int narrowed = dialog->width();
        QCOMPARE(narrowed, dialog->minimumWidth());
        const QString problem = narrowWidthProblem(dialog.get());
        QVERIFY2(problem.isEmpty(), qPrintable(problem));
        dialog->reject();
    }

    void licenseDocuments_data()
    {
        QTest::addColumn<QString>("language");
        QTest::addColumn<QString>("noticeText");
        QTest::addColumn<QString>("sourceTitle");
        QTest::newRow("ja_JP") << QStringLiteral("ja_JP") << QStringLiteral("ShogiBoardQ は Qt を使用しています。")
                             << QStringLiteral("ソースコードの入手");
        QTest::newRow("en") << QStringLiteral("en") << QStringLiteral("ShogiBoardQ uses Qt.")
                          << QStringLiteral("Obtaining source code");
        QTest::newRow("zh_CN") << QStringLiteral("zh_CN") << QStringLiteral("ShogiBoardQ 使用 Qt。")
                             << QStringLiteral("获取源代码");
        QTest::newRow("zh_TW") << QStringLiteral("zh_TW") << QStringLiteral("ShogiBoardQ 使用 Qt。")
                             << QStringLiteral("取得原始碼");
    }

    void licenseDocuments()
    {
        QFETCH(QString, language);
        QFETCH(QString, noticeText);
        QFETCH(QString, sourceTitle);
        QTranslator translator;
        QVERIFY(translator.load(QStringLiteral(TRANSLATIONS_DIR "/ShogiBoardQ_") + language + ".qm"));
        qApp->installTranslator(&translator);
        VersionDialog dialog;
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* documents = dialog.findChild<QComboBox*>(QStringLiteral("licenseDocuments"));
        auto* browser = dialog.findChild<QTextBrowser*>(QStringLiteral("licenseBrowser"));
        QVERIFY(documents && browser);
        QVERIFY(browser->toPlainText().contains(noticeText));
        const QRegularExpression japanese(QStringLiteral("[\\p{Hiragana}\\p{Katakana}\\p{Han}]"));
        if (language == QLatin1String("en")) QVERIFY(!japanese.match(browser->toPlainText()).hasMatch());
        snapshot(&dialog, QStringLiteral("license-notice-") + language);

        // 本文中のリンクも同じ言語の案内文書を開く。
        const QRegularExpression sourceLink(QStringLiteral("qrc:/licenses/SOURCE_CODE[^\"]*\\.md"));
        const auto link = sourceLink.match(browser->toHtml());
        QVERIFY(link.hasMatch());
        browser->setSource(QUrl(link.captured()));
        QVERIFY(browser->toPlainText().startsWith(sourceTitle));
        if (language == QLatin1String("en")) QVERIFY(!japanese.match(browser->toPlainText()).hasMatch());
        documents->setCurrentIndex(3);
        QVERIFY(browser->toPlainText().startsWith(sourceTitle));
        if (language == QLatin1String("en")) QVERIFY(!japanese.match(browser->toPlainText()).hasMatch());
        snapshot(&dialog, QStringLiteral("license-source-") + language);

        // ライセンス本文は翻訳・短縮せず、収録した原文を全文表示する。
        for (int index : {1, 2}) {
            documents->setCurrentIndex(index);
            QFile original(index == 1 ? QStringLiteral(":/licenses/GPL-3.0.txt")
                                      : QStringLiteral(":/licenses/LGPL-3.0.txt"));
            QVERIFY(original.open(QIODevice::ReadOnly));
            QCOMPARE(browser->toPlainText().trimmed(), QString::fromUtf8(original.readAll()).trimmed());
        }
    }

    void bundledLibraryNotices()
    {
        // 配布版の licenses に同梱ライブラリの一覧があるときだけ選択肢に出し、その文書を表示する。
        const QDir appDir(QCoreApplication::applicationDirPath());
        if (appDir.exists(QStringLiteral("licenses"))) QSKIP("licenses already exists beside the test executable");
        QVERIFY(appDir.mkdir(QStringLiteral("licenses")));
        const auto cleanup = qScopeGuard([&appDir] {
            QDir(appDir.filePath(QStringLiteral("licenses"))).removeRecursively();
        });
        // 拡張子のない本文にも、改行や <…> をそのまま含める。
        const QByteArray license = "Copyright <authors@example.org>\n\n  Indented line\n";
        QVERIFY(appDir.mkpath(QStringLiteral("licenses/third-party/openssl")));
        for (const auto& [name, text] : {std::pair{"NOTICE.md", QByteArray("# Notice\n")},
                                         std::pair{"THIRD-PARTY-NOTICES.md", QByteArray(
                                             "# Bundled library licenses\n\n## openssl 3.6.0-1\n\n"
                                             "- License texts: [third-party/openssl/LICENSE](third-party/openssl/LICENSE)\n")},
                                         std::pair{"third-party/openssl/LICENSE", license}}) {
            QFile file(appDir.filePath(QStringLiteral("licenses/") + QLatin1String(name)));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(text);
        }
        VersionDialog dialog;
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* documents = dialog.findChild<QComboBox*>(QStringLiteral("licenseDocuments"));
        auto* browser = dialog.findChild<QTextBrowser*>(QStringLiteral("licenseBrowser"));
        QVERIFY(documents && browser);
        // Qt の一覧がない場合も、選択肢と表示する文書が対応する（P2P対局のライブラリの一覧は、その後ろに足す）。
        QCOMPARE(documents->findData(QStringLiteral("QT-NOTICES.md")), -1);
        QCOMPARE(documents->findData(QStringLiteral("THIRD-PARTY-NOTICES.md")), 4);
        QCOMPARE(documents->itemText(4), QStringLiteral("同梱ライブラリのライセンス一覧"));
        documents->setCurrentIndex(4);
        QVERIFY(browser->toPlainText().contains(QStringLiteral("openssl 3.6.0-1")));

        // 一覧のリンク（licenses 内の相対パス）から本文を開ける。起動時のフォルダには依存しない。
        browser->setFocus();
        QTest::keyClick(browser, Qt::Key_Tab);
        QTest::keyClick(browser, Qt::Key_Return);
        QCOMPARE(browser->toPlainText(), QString::fromUtf8(license));
        // 同じ項目を選び直すと一覧に戻る。
        documents->activated(4);
        QVERIFY(browser->toPlainText().contains(QStringLiteral("openssl 3.6.0-1")));
        documents->setCurrentIndex(0);
        QVERIFY(browser->toPlainText().startsWith(QStringLiteral("Notice")));
    }

#ifdef SBQ_ENABLE_P2P
    /// P2P対局の通信プロセスに取り込んだ Rust のライブラリの一覧は、アプリに内蔵してあり、配布物の licenses が
    /// なくても選べる。ライセンスの本文は原文のまま出す
    void p2pLibraryNotices()
    {
        VersionDialog dialog;
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* documents = dialog.findChild<QComboBox*>(QStringLiteral("licenseDocuments"));
        auto* browser = dialog.findChild<QTextBrowser*>(QStringLiteral("licenseBrowser"));
        QVERIFY(documents && browser);
        const int index = documents->findData(QStringLiteral("RUST-NOTICES.md"));
        QCOMPARE(index, documents->count() - 1);
        QCOMPARE(documents->itemText(index), QStringLiteral("P2P対局のライブラリのライセンス一覧"));
        QElapsedTimer timer;
        timer.start();
        documents->setCurrentIndex(index);
        const QString text = browser->toPlainText();
        // 250 を超えるクレートの一覧と本文（約 500 KB）を、待たせずに出す。時間は Release 版の Qt で測る
        // （Windows の Debug ビルドが使う Debug 版の Qt は、Markdown の読み込みが約10倍遅い）
        if (!QLibraryInfo::isDebugBuild())
            QVERIFY2(timer.elapsed() < 3000, qPrintable(QStringLiteral("%1 ms").arg(timer.elapsed())));
        QVERIFY(text.startsWith(QStringLiteral("Rust library licenses")));
        QVERIFY(text.contains(QStringLiteral("libp2p")));
        // 本文は折り返しや記号を変えずに出す（Markdown として解釈しない）
        QVERIFY(text.contains(QStringLiteral("Permission is hereby granted, free of charge, to any person obtaining a copy\n"
                                             "of this software and associated documentation files (the \"Software\"), to deal")));
        QVERIFY(text.contains(QStringLiteral("TERMS AND CONDITIONS FOR USE, REPRODUCTION, AND DISTRIBUTION")));
        // 著作権表示の文書からのリンクでも開ける
        documents->setCurrentIndex(0);
        QVERIFY(browser->toHtml().contains(QStringLiteral("qrc:/licenses/RUST-NOTICES.md")));
        browser->setSource(QUrl(QStringLiteral("qrc:/licenses/RUST-NOTICES.md")));
        QVERIFY(browser->toPlainText().startsWith(QStringLiteral("Rust library licenses")));
    }
#endif

    /// 詰将棋問題一覧のプレビューは、盤と駒台の周りを盤の背景色で塗らず、カードの地のままにする
    void tsumePreviewKeepsCardBackground()
    {
        QWidget card;
        card.setAutoFillBackground(true);
        QPalette palette = card.palette();
        palette.setColor(QPalette::Window, Qt::white);
        card.setPalette(palette);
        auto* preview = new TsumePositionPreview(QStringLiteral("4k4/9/9/9/9/9/9/9/9 b G 1"), &card);
        preview->resize(preview->sizeHint());
        card.resize(preview->sizeHint());
        const QImage image = card.grab().toImage();
        // 見出しの行のすぐ下の左端は盤・駒台の外
        QCOMPARE(image.pixelColor(1, preview->sizeHint().height() - 2).rgb(), QColor(Qt::white).rgb());
    }

    void soundNumericInput()
    {
        PieceSoundSettingsDialog dialog(SoundSettings::pieceSoundVolume.defaultValue(), PieceSoundTone{});
        for (const auto* name : {"pieceSoundVolume", "pieceSoundPitch", "pieceSoundLow", "pieceSoundMid", "pieceSoundHigh"}) {
            auto* slider = dialog.findChild<QSlider*>(QString::fromLatin1(name));
            auto* input = dialog.findChild<QSpinBox*>(QString::fromLatin1(name) + "Value");
            QVERIFY(slider && input);
            input->setValue(input->maximum());
            QCOMPARE(slider->value(), input->maximum());
            slider->setValue(slider->minimum());
            QCOMPARE(input->value(), slider->minimum());
        }
    }

    /// 変えた値はすぐに知らせて試聴を頼み、キャンセルでは開いたときの値を知らせる（鳴らすのは受け手）
    void soundChangesAreSignaled()
    {
        PieceSoundTone opening;
        opening.pitchSemitones = 2;
        PieceSoundSettingsDialog dialog(40, opening);
        QSignalSpy volumes(&dialog, &PieceSoundSettingsDialog::volumeChanged);
        QSignalSpy tones(&dialog, &PieceSoundSettingsDialog::toneChanged);
        QSignalSpy previews(&dialog, &PieceSoundSettingsDialog::previewRequested);
        auto* volume = dialog.findChild<QSlider*>(QStringLiteral("pieceSoundVolume"));
        auto* pitch = dialog.findChild<QSlider*>(QStringLiteral("pieceSoundPitch"));
        QVERIFY(volume && pitch);
        QCOMPARE(volume->value(), 40);
        QCOMPARE(pitch->value(), 2);
        QCOMPARE(volumes.count() + tones.count() + previews.count(), 0);
        volume->setValue(55);
        QCOMPARE(volumes.count(), 1);
        QCOMPARE(volumes.last().at(0).toInt(), 55);
        QCOMPARE(previews.count(), 1);
        pitch->setValue(-3);
        QCOMPARE(tones.count(), 1);
        QCOMPARE(qvariant_cast<PieceSoundTone>(tones.last().at(0)).pitchSemitones, -3);
        QCOMPARE(previews.count(), 2);
        dialog.reject();
        QCOMPARE(volumes.last().at(0).toInt(), 40);
        QVERIFY(qvariant_cast<PieceSoundTone>(tones.last().at(0)) == opening);
    }

    /// 音の高さが ±1 半音のときは英語の単位を単数形（1 semitone）にする
    void soundPitchSingularUnit()
    {
        QTranslator translator;
        QVERIFY(translator.load(QStringLiteral(TRANSLATIONS_DIR "/ShogiBoardQ_en.qm")));
        qApp->installTranslator(&translator);
        PieceSoundSettingsDialog dialog(SoundSettings::pieceSoundVolume.defaultValue(), PieceSoundTone{});
        auto* slider = dialog.findChild<QSlider*>(QStringLiteral("pieceSoundPitch"));
        auto* input = dialog.findChild<QSpinBox*>(QStringLiteral("pieceSoundPitchValue"));
        QVERIFY(slider && input);
        const QList<QPair<int, QString>> cases{
            {0, QStringLiteral("0 semitones")}, {1, QStringLiteral("1 semitone")},
            {-1, QStringLiteral("-1 semitone")}, {2, QStringLiteral("2 semitones")}};
        for (const auto& [value, text] : cases) {
            slider->setValue(value);
            QCOMPARE(input->text(), text);
        }
    }

    void footerReflowsWithoutHidingActions()
    {
        PieceSoundSettingsDialog dialog(SoundSettings::pieceSoundVolume.defaultValue(), PieceSoundTone{});
        dialog.resize(1000, 500);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* box = dialog.findChild<QDialogButtonBox*>();
        auto* scale = dialog.findChild<QWidget*>(QStringLiteral("dialogFontScale"));
        QVERIFY(box && scale);
        QTRY_VERIFY(qAbs(box->geometry().center().y() - scale->geometry().center().y()) <= 2);
        for (int i = 0; i < 14; ++i) QTest::mouseClick(fontButtons(&dialog)[1], Qt::LeftButton);
        dialog.resize(qMax(box->minimumSizeHint().width(), scale->minimumSizeHint().width()) + 32, 750);
        QTRY_VERIFY(box->geometry().top() >= scale->geometry().bottom());
        QTest::qWait(50);
        for (auto* button : box->buttons()) {
            QVERIFY(button->visibleRegion().boundingRect().contains(button->rect()));
            QVERIFY(dialog.rect().contains(QRect(button->mapTo(&dialog, QPoint()), button->size())));
        }
        dialog.resize(1600, 800);
        QTRY_VERIFY(qAbs(box->geometry().center().y() - scale->geometry().center().y()) <= 2);
        dialog.reject();
    }

    /// ダイアログを推奨より高くしたときの余りは本文の欄が使い、文字サイズ操作と決定ボタンの段は伸びない
    /// （段が余りを取ると、本文が伸びずに、ボタンの上下に空白ができる）
    void footerLeavesExtraHeightToContent()
    {
        QDialog dialog;
        auto* layout = new QVBoxLayout(&dialog);
        // 折り返すラベル（高さが幅で決まる部品）があると、縦の配置は部品ごとの「幅に対する高さ」を使う
        auto* note = new QLabel(QStringLiteral("説明の文。").repeated(30), &dialog);
        note->setWordWrap(true);
        layout->addWidget(note);
        auto* content = new QListWidget(&dialog);
        layout->addWidget(content);
        auto* box = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
        layout->addWidget(box);
        DialogFontScale::install(&dialog, kFooterTestFontSize);
        dialog.resize(600, 400);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* scale = dialog.findChild<QWidget*>(QStringLiteral("dialogFontScale"));
        QVERIFY(scale);
        QTest::qWait(50);
        const int contentBefore = content->height();
        const int gapBefore = dialog.height() - box->geometry().bottom();

        dialog.resize(600, 800);
        QTRY_COMPARE(dialog.height(), 800);
        QTest::qWait(50);
        // 増えた高さは本文の欄に入り、決定ボタンは下の端から同じ距離のまま
        QVERIFY2(content->height() >= contentBefore + 380,
                 qPrintable(QStringLiteral("%1 -> %2").arg(contentBefore).arg(content->height())));
        QCOMPARE(dialog.height() - box->geometry().bottom(), gapBefore);
        QVERIFY(qAbs(box->geometry().center().y() - scale->geometry().center().y()) <= 2);
        dialog.reject();
    }

    /// 表示した後に折り返すラベルの文を替えて行が増えたら、ダイアログを広げて欠けさせない（直下のラベルも、囲みの中の
    /// ラベルも）。DialogFontScale は折り返すラベルの高さを表示したときの文で決めていて、最小の高さの計算は折り返す
    /// ラベルを1行として数えるので、1行の文を複数行の文に替えてもダイアログは広がらず、行が欠けるか下の部品に重なった
    void wrappedTextChangeGrowsDialog()
    {
        QDialog dialog;
        auto* layout = new QVBoxLayout(&dialog);
        auto* note = new QLabel(QStringLiteral("説明の文。").repeated(12), &dialog);
        note->setWordWrap(true);
        layout->addWidget(note);
        auto* status = new QLabel(QStringLiteral("待っています。"), &dialog);
        status->setWordWrap(true);
        layout->addWidget(status);
        auto* group = new QGroupBox(QStringLiteral("囲み"), &dialog);
        auto* groupLayout = new QVBoxLayout(group);
        auto* detail = new QLabel(QStringLiteral("詳しい説明。"), group);
        detail->setWordWrap(true);
        groupLayout->addWidget(detail);
        layout->addWidget(group);
        auto* box = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
        layout->addWidget(box);
        DialogFontScale::install(&dialog, kWrappedTextTestFontSize);
        dialog.resize(360, 10);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        QTest::qWait(50);
        QVERIFY2(labelLayoutProblem(&dialog).isEmpty(), qPrintable(labelLayoutProblem(&dialog)));
        const int heightBefore = dialog.height();

        status->setText(QStringLiteral("状態が変わったことを知らせる長い文。").repeated(6));
        detail->setText(QStringLiteral("囲みの中の長い説明の文。").repeated(6));
        QTRY_VERIFY2(labelLayoutProblem(&dialog).isEmpty(), qPrintable(labelLayoutProblem(&dialog)));
        QVERIFY(dialog.height() > heightBefore);
        // 決定ボタンは見えたまま
        QVERIFY(dialog.rect().contains(box->geometry()));
        dialog.reject();
    }

    /// 推奨の高さより低く縮めても、最小の高さ以上なら縮めた高さを保つ（小さい画面でも決定ボタンまで表示できる）
    void dialogKeepsHeightBelowPreferred()
    {
        BoardAppearanceDialog dialog;
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        QVERIFY(dialog.sizeHint().height() > 720);
        dialog.resize(1120, 700);
        QTest::qWait(100);
        QCOMPARE(dialog.height(), 700);
        dialog.reject();
    }

    /// 通信対局の待機ダイアログの「待機中」の帯は静的インジケータであり、待機中に再描画し続けない
    void csaWaitingBarStaysStill()
    {
        CsaWaitingDialog waiting(nullptr);
        waiting.show();
        QVERIFY(QTest::qWaitForWindowExposed(&waiting));
        auto* bar = waiting.findChild<QWidget*>(QStringLiteral("csaWaitingBar"));
        QVERIFY(bar);
        QVERIFY(bar->isVisible());
        QVERIFY(bar->width() > 0 && bar->height() > 0);
        QVERIFY(bar->findChildren<QAbstractAnimation*>().isEmpty());
        QTest::qWait(200);
        struct PaintCounter : QObject {
            int paints = 0;
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::Paint) ++paints;
                return QObject::eventFilter(watched, event);
            }
        } counter;
        bar->installEventFilter(&counter);
        QTest::qWait(500);
        bar->removeEventFilter(&counter);
        QCOMPARE(counter.paints, 0);
    }

    void boardZoomResizesWindow_data()
    {
        QTest::addColumn<QString>("name");
        QTest::newRow("pv") << QStringLiteral("pv");
        QTest::newRow("sfen") << QStringLiteral("sfen");
    }

    /// 盤の拡大・縮小でウィンドウも盤に合わせ、スクロール領域の中で盤が切れない
    void boardZoomResizesWindow()
    {
        QFETCH(QString, name);
        auto dialog = create(name);
        dialog->show();
        QVERIFY(QTest::qWaitForWindowExposed(dialog.get()));
        QTest::qWait(50);
        QAbstractButton* reduce = nullptr;
        QAbstractButton* enlarge = nullptr;
        for (auto* button : dialog->findChildren<QAbstractButton*>()) {
            if (button->toolTip() == QStringLiteral("将棋盤を縮小する")) reduce = button;
            if (button->toolTip() == QStringLiteral("将棋盤を拡大する")) enlarge = button;
        }
        QVERIFY(reduce && enlarge);
        auto* scroll = dialog->findChild<QScrollArea*>(QStringLiteral("boardScrollArea"));
        auto* view = dialog->findChild<ShogiView*>();
        QVERIFY(scroll && view);

        // offscreen の小さい画面（800x800）でも盤全体が入る大きさまで縮めてから拡大する
        for (int i = 0; i < 40; ++i) reduce->click();
        const QSize reduced = dialog->size();
        for (int i = 0; i < 10; ++i) enlarge->click();
        // 拡大では、ウィンドウが広がってから盤を合わせる（広がる前に、スクロールバー付きで1度描かない）
        QTRY_COMPARE(view->size(), view->sizeHint());
        QVERIFY(dialog->width() > reduced.width() && dialog->height() > reduced.height());
        // スクロールバーはイベント処理の後に消える
        QTRY_VERIFY(!scroll->horizontalScrollBar()->isVisible() && !scroll->verticalScrollBar()->isVisible());
        dialog->reject();
    }

    /// 表示時に文字サイズ操作を足す QInputDialog でも決定ボタンが隠れない（以前の版で保存した小さいサイズを含む）
    void inputDialogKeepsActionsVisible()
    {
        kInputTestSize.set(QSize(250, 130));
        QInputDialog dialog;
        dialog.setLabelText(QStringLiteral("レイアウト名:"));
        dialog.ensurePolished();
        DialogFontScale::Options options;
        options.size = kInputTestSize;
        DialogFontScale::install(&dialog, kInputTestFontSize, options);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        QVERIFY(dialog.findChild<QWidget*>(QStringLiteral("dialogFontScale")));
        auto* box = dialog.findChild<QDialogButtonBox*>();
        QVERIFY(box);
        QTest::qWait(50);
        for (auto* button : box->buttons()) {
            QVERIFY(dialog.rect().contains(QRect(button->mapTo(&dialog, QPoint()), button->size())));
            QVERIFY(button->width() >= button->sizeHint().width());
        }
        dialog.reject();
    }

    void emptyStatesAndMergeSelection()
    {
        EngineRegistrationDialog registration;
        auto* list = registration.findChild<QListWidget*>();
        auto* guide = registration.findChild<QLabel*>(QStringLiteral("emptyGuideLabel"));
        auto* stack = registration.findChild<QStackedWidget*>(QStringLiteral("detailStack"));
        QVERIFY(list && guide && stack);
        // 登録が無ければ、右のカードに追加のしかたを出す
        QCOMPARE(stack->currentWidget()->objectName(), QStringLiteral("emptyPage"));
        QVERIFY(guide->text().contains(QStringLiteral("追加")));
        list->addItem(QStringLiteral("Test engine"));
        list->setCurrentRow(0);
        QCOMPARE(stack->currentWidget()->objectName(), QStringLiteral("engineDetailPage"));
        list->clear();
        QCOMPARE(stack->currentWidget()->objectName(), QStringLiteral("emptyPage"));
        QVERIFY(guide->text().contains(QStringLiteral("追加")));

        // マージ: 指し手が無ければ「全て登録」を押せない。登録済みかは定跡の中身で決まる
        JosekiBookSession josekiBook;
        JosekiMergeDialog emptyMerge(&josekiBook, RecordLine{});
        QVERIFY(!emptyMerge.findChild<QPushButton*>(QStringLiteral("registerAllMoves"))->isEnabled());
        const QString sfen = SfenUtils::hirateSfen();
        RecordLine line = TestReplay::recordLine({sfen, Position::sfenAfter(sfen, QStringLiteral("7g7f"))},
                                                    {ShogiMove(*UsiMove::parse(u"7g7f"), Piece::BlackPawn)});
        line.entries[0].displayText = QStringLiteral("▲７六歩(77)");
        JosekiMergeDialog merge(&josekiBook, line);
        auto* all = merge.findChild<QPushButton*>(QStringLiteral("registerAllMoves"));
        auto* table = merge.findChild<QTableView*>();
        QVERIFY(all && table);
        QVERIFY(all->isEnabled());
        QVERIFY(josekiBook.addMove(sfen, {QStringLiteral("7g7f"), QStringLiteral("none"), 0, 0, 1, {}}));
        QVERIFY(!all->isEnabled());
        QVERIFY(!(table->model()->flags(table->model()->index(0, 2)) & Qt::ItemIsEnabled));
        QVERIFY(josekiBook.removeMove(sfen, QStringLiteral("7g7f")));
        QVERIFY(all->isEnabled());
        merge.show();
        QVERIFY(QTest::qWaitForWindowExposed(&merge));
        // 最後の「状態」の列は表の右端まで伸びる（文字の大きさを変えても）
        const auto lastColumnReachesRight = [table]() {
            const QHeaderView* header = table->horizontalHeader();
            return header->sectionViewportPosition(3) + header->sectionSize(3) >= table->viewport()->width();
        };
        QVERIFY(lastColumnReachesRight());
        for (int i = 0; i < 12; ++i) QTest::mouseClick(fontButtons(&merge)[1], Qt::LeftButton);
        QTest::qWait(30);
        QVERIFY(table->rowHeight(0) >= table->fontMetrics().height() + 12);
        QVERIFY(lastColumnReachesRight());
        snapshot(&merge, QStringLiteral("joseki-merge-populated-large"));
        merge.reject();

        SfenCollectionDialog collection;
        auto* file = collection.findChild<QLabel*>(QStringLiteral("collectionFileLabel"));
        QVERIFY(file);
        QVERIFY(file->text().contains(QStringLiteral("ファイルを開く")));
    }

    /// 選んだエンジンの詳細（名前・作者・実行ファイルの有無）・並べ替え・場所のコピー・ドロップ
    void engineRegistrationDetail()
    {
#ifdef Q_OS_WIN
        const QString suffix = QStringLiteral(".exe");
#else
        const QString suffix;
#endif
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString runnable = dir.filePath(QStringLiteral("engine") + suffix);
        {
            QFile file(runnable);
            QVERIFY(file.open(QIODevice::WriteOnly));
        }
        QVERIFY(QFile::setPermissions(runnable, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        const QString missing = dir.filePath(QStringLiteral("moved/engine") + suffix);
        EngineProfileStore::saveEngines({{QStringLiteral("Alpha"), runnable, QStringLiteral("Author A")},
                                         {QStringLiteral("Beta"), missing, QString()}});
        const auto cleanup = qScopeGuard([] { EngineProfileStore::saveEngines({}); });

        EngineRegistrationDialog registration;
        registration.show();
        QVERIFY(QTest::qWaitForWindowExposed(&registration));
        auto* list = registration.findChild<QListWidget*>(QStringLiteral("engineListWidget"));
        auto* stack = registration.findChild<QStackedWidget*>(QStringLiteral("detailStack"));
        auto* name = registration.findChild<QLabel*>(QStringLiteral("engineNameLabel"));
        auto* author = registration.findChild<QLabel*>(QStringLiteral("engineAuthorLabel"));
        auto* path = registration.findChild<QLineEdit*>(QStringLiteral("enginePathEdit"));
        auto* found = registration.findChild<QLabel*>(QStringLiteral("pathFoundLabel"));
        auto* banner = registration.findChild<QFrame*>(QStringLiteral("missingBanner"));
        auto* up = registration.findChild<QPushButton*>(QStringLiteral("moveUpButton"));
        auto* down = registration.findChild<QPushButton*>(QStringLiteral("moveDownButton"));
        auto* copy = registration.findChild<QPushButton*>(QStringLiteral("copyPathButton"));
        auto* count = registration.findChild<QLabel*>(QStringLiteral("engineCountLabel"));
        QVERIFY(list && stack && name && author && path && found && banner && up && down && copy && count);

        QCOMPARE(list->count(), 2);
        QVERIFY(count->text().contains(QLatin1Char('2')));
        QCOMPARE(list->currentRow(), 0);
        QCOMPARE(stack->currentWidget()->objectName(), QStringLiteral("engineDetailPage"));
        QCOMPARE(name->text(), QStringLiteral("Alpha"));
        QVERIFY(author->isVisible() && author->text().contains(QStringLiteral("Author A")));
        QCOMPARE(path->text(), runnable);
        QVERIFY(found->isVisible());
        QVERIFY(!banner->isVisible());
        QVERIFY(!up->isEnabled());
        QVERIFY(down->isEnabled());
        // 2行の行（登録名と作者）は1行の文字より高い
        QVERIFY(list->visualItemRect(list->item(0)).height() > 2 * list->fontMetrics().height());

        // 実行ファイルが無いエンジンは、詳細に指定し直しの案内を出す（作者を報告しないエンジンは作者の行を出さない）
        list->setCurrentRow(1);
        QCOMPARE(name->text(), QStringLiteral("Beta"));
        QVERIFY(!author->isVisible());
        QVERIFY(banner->isVisible());
        QVERIFY(!found->isVisible());
        QVERIFY(up->isEnabled());
        QVERIFY(!down->isEnabled());

        // 上へ動かすと保存した順が変わり、動かしたエンジンを選んだまま
        QTest::mouseClick(up, Qt::LeftButton);
        QCOMPARE(RegisteredEngines::load().names(), QStringList({QStringLiteral("Beta"), QStringLiteral("Alpha")}));
        QCOMPARE(list->currentRow(), 0);
        QCOMPARE(list->currentItem()->text(), QStringLiteral("Beta"));
        QVERIFY(!up->isEnabled());

        list->setCurrentRow(1);
        QTest::mouseClick(copy, Qt::LeftButton);
        QCOMPARE(QGuiApplication::clipboard()->text(), runnable);

        // 実行ファイルを1つだけドロップしたときに受ける（2つ以上・フォルダは受けない）
        const auto accepts = [&registration](const QList<QUrl>& urls) {
            QMimeData mime;
            mime.setUrls(urls);
            QDragEnterEvent enter(QPointF(10, 10), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&registration, &enter);
            return enter.isAccepted();
        };
        QVERIFY(registration.acceptDrops());
        QVERIFY(accepts({QUrl::fromLocalFile(runnable)}));
        QVERIFY(!accepts({QUrl::fromLocalFile(runnable), QUrl::fromLocalFile(runnable)}));
        QVERIFY(!accepts({QUrl::fromLocalFile(dir.path())}));

        // 実行ファイルの無いエンジンを選んで、最小の幅まで縮めても切れない（日本語と英語）
        list->setCurrentRow(0);
        for (bool english : {false, true}) {
            QTranslator translator;
            if (english) {
                QVERIFY(translator.load(QStringLiteral(TRANSLATIONS_DIR "/ShogiBoardQ_en.qm")));
                qApp->installTranslator(&translator);
            }
            EngineRegistrationDialog narrow;
            narrow.show();
            QVERIFY(QTest::qWaitForWindowExposed(&narrow));
            narrow.findChild<QListWidget*>()->setCurrentRow(0);
            narrow.resize(narrow.minimumWidth(), narrow.height());
            QTest::qWait(50);
            QVERIFY(narrow.findChild<QFrame*>(QStringLiteral("missingBanner"))->isVisible());
            const QString problem = narrowWidthProblem(&narrow);
            QVERIFY2(problem.isEmpty(), qPrintable(problem));
            snapshot(&narrow, english ? QStringLiteral("engine-registration-detail-en")
                                      : QStringLiteral("engine-registration-detail-ja"));
            narrow.reject();
            if (english) qApp->removeTranslator(&translator);
        }
        registration.reject();
    }

    void engineSelectionAndKeyboard()
    {
        EngineRegistrationDialog registration;
        auto* list = registration.findChild<QListWidget*>();
        auto* configure = registration.findChild<QPushButton*>(QStringLiteral("configureEngineButton"));
        auto* remove = registration.findChild<QPushButton*>(QStringLiteral("removeEngineButton"));
        QVERIFY(list && configure && remove);
        QVERIFY(!configure->isEnabled());
        QVERIFY(!remove->isEnabled());
        list->addItem(QStringLiteral("Test engine"));
        list->setCurrentRow(0);
        QVERIFY(configure->isEnabled());
        QVERIFY(remove->isEnabled());
        list->clearSelection();
        QVERIFY(!configure->isEnabled());

        auto options = create(QStringLiteral("engineOptions"));
        auto* threads = options->findChild<LongLongSpinBox*>(QStringLiteral("Threads"));
        auto* book = options->findChild<QComboBox*>(QStringLiteral("BookFile"));
        QVERIFY(threads && book);
        QVERIFY(threads->focusPolicy() & Qt::TabFocus);
        QCOMPARE(threads->value(), 4);
        QCOMPARE(book->currentText(), QStringLiteral("standard_book.db"));
        QVERIFY(book->maximumWidth() > 200);
    }

    void savedFontAndSize()
    {
        {
            PromoteDialog dialog;
            dialog.show();
            QVERIFY(QTest::qWaitForWindowExposed(&dialog));
            QTest::mouseClick(fontButtons(&dialog)[1], Qt::LeftButton);
            dialog.resize(540, 280);
            dialog.reject();
            QCOMPARE(AppSettings::promotionDialogFontSize.valueOr(10), dialog.font().pointSize());
            QCOMPARE(AppSettings::promotionDialogSize(), dialog.size());
        }
        PromoteDialog reopened;
        QCOMPARE(reopened.size(), QSize(540, 280));
        QCOMPARE(reopened.font().pointSize(), AppSettings::promotionDialogFontSize.valueOr(10));
    }

    /// 通信対局の自動保存の形式は「名前を付けて保存」と同じ表・同じ見出しで、選んだことがなければローカル対局と
    /// 同じ既定の形式（.kifu）。保存した選択はそのまま戻す（監査 2026-11-01 F21・U6）
    void csaAutoSaveFormatsFollowTheSaveTable()
    {
        const QList<KifuFormats::SaveTarget>& targets = KifuFormats::saveTargets();
        {
            CsaGameDialog dialog;
            auto* combo = dialog.findChild<QComboBox*>(QStringLiteral("comboBoxAutoSaveFormat"));
            QVERIFY(combo);
            QCOMPARE(combo->count(), targets.size());
            for (int i = 0; i < combo->count(); ++i) {
                QCOMPARE(combo->itemData(i).toString(), targets.at(i).suffix);
                QCOMPARE(combo->itemText(i), KifuFileFilter::saveLabel(targets.at(i)));
            }
            QCOMPARE(combo->currentData().toString(), MatchAutoSave().extension);
            QCOMPARE(MatchAutoSave().extension, QStringLiteral("kifu"));
        }
        NetworkSettings::csaAutoSaveFormat.set(QStringLiteral("usen"));
        CsaGameDialog reopened;
        auto* combo = reopened.findChild<QComboBox*>(QStringLiteral("comboBoxAutoSaveFormat"));
        QVERIFY(combo);
        QCOMPARE(combo->currentData().toString(), QStringLiteral("usen"));
    }

    /// 局面集ビューアは、閉じるボタンや Esc（reject）で閉じても盤の大きさを保存する（ウィンドウは盤に合わせる）
    void sfenCollectionSavesBoardSizeOnReject()
    {
        int saved = 0;
        {
            SfenCollectionDialog dialog;
            dialog.show();
            QVERIFY(QTest::qWaitForWindowExposed(&dialog));
            auto* viewer = dialog.findChild<BoardViewerWidget*>();
            QVERIFY(viewer);
            viewer->enlargeBoard();
            saved = viewer->view()->squareSize();
            dialog.reject();
        }
        QCOMPARE(GameSettings::sfenCollectionSquareSize(), saved);
        SfenCollectionDialog reopened;
        QCOMPARE(reopened.findChild<BoardViewerWidget*>()->view()->squareSize(), saved);
    }

    /// AppNotice で出すメッセージボックスに文字サイズ操作が付き、決定ボタンと同じ段に並ぶ
    void messageBoxFontControls()
    {
        bool inspected = false;
        int enlarged = 0;
        QTimer::singleShot(0, this, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            const auto close = qScopeGuard([box] { box->reject(); });
            auto* scale = box->findChild<QWidget*>(QStringLiteral("dialogFontScale"));
            auto* ok = box->button(QMessageBox::Ok);
            const auto buttons = fontButtons(box);
            QVERIFY(scale && ok && buttons[0] && buttons[1]);
            QTRY_VERIFY(qAbs(scale->mapTo(box, scale->rect().center()).y() - ok->mapTo(box, ok->rect().center()).y()) <= 2);
            // 既定のボタンの強調（アプリ共通のスタイル）とフォーカスは残す（Enter で決定できる）
            QVERIFY(ok->styleSheet().isEmpty());
            QCOMPARE(box->focusWidget(), ok);
            auto* label = box->findChild<QLabel*>(QStringLiteral("qt_msgbox_label"));
            QVERIFY(label);
            const int initial = label->font().pointSize();
            const QSize initialSize = box->size();
            QTest::mouseClick(buttons[1], Qt::LeftButton);
            QCOMPARE(label->font().pointSize(), initial + 1);
            QTRY_VERIFY(box->width() > initialSize.width() || box->height() > initialSize.height());
            enlarged = label->font().pointSize();
            inspected = true;
        });
        AppNotice::show(nullptr, AppNotice::Kind::Warning, QStringLiteral("時間設定"), QStringLiteral("人間が選択されています。"));
        QVERIFY(inspected);
        QCOMPARE(AppSettings::messageBoxFontSize(), enlarged);

        // 文字サイズはメッセージボックス全体で共有する
        QMessageBox* next = AppNotice::createModeless(nullptr, QMessageBox::Information,
                                                      QStringLiteral("情報"), QStringLiteral("登録する指し手がありません。"));
        QVERIFY(next);
        QCOMPARE(DialogFontScale::messageBoxFont(next->font()).pointSize(), enlarged);
        next->show();
        QVERIFY(QTest::qWaitForWindowExposed(next));
        QCOMPARE(next->findChild<QLabel*>(QStringLiteral("qt_msgbox_label"))->font().pointSize(), enlarged);
        next->reject();
    }

    /// QMessageBox がレイアウトを作り直しても、文字サイズ操作を決定ボタンの横に入れ直す
    void messageBoxKeepsFontControlsAfterRelayout()
    {
        QMessageBox box(QMessageBox::Warning, QStringLiteral("履歴の初期化"), QStringLiteral("初期化しますか？"),
                        QMessageBox::Yes | QMessageBox::Cancel);
        DialogFontScale::install(&box, AppSettings::messageBoxFontSize);
        box.show();
        QVERIFY(QTest::qWaitForWindowExposed(&box));
        auto* scale = box.findChild<QWidget*>(QStringLiteral("dialogFontScale"));
        auto* actions = box.findChild<QDialogButtonBox*>();
        QVERIFY(scale && actions);
        box.setIcon(QMessageBox::Question);
        box.setInformativeText(QStringLiteral("この操作は取り消せません。"));
        QTRY_VERIFY(qAbs(scale->geometry().center().y() - actions->geometry().center().y()) <= 2);
        QTest::qWait(30);
        QVERIFY(box.rect().contains(scale->geometry()));
        QVERIFY(scale->geometry().right() < actions->geometry().left());
        for (auto* button : actions->buttons())
            QVERIFY(box.rect().contains(QRect(button->mapTo(&box, QPoint()), button->size())));
        box.reject();
    }

    void colorPickerAndCommunicationLog()
    {
        BoardAppearanceDialog appearance;
        auto* picker = appearance.findChild<QColorDialog*>();
        QVERIFY(picker);
        picker->show();
        QVERIFY(QTest::qWaitForWindowExposed(picker));
        const auto colorButtons = fontButtons(picker);
        QVERIFY(colorButtons[0] && colorButtons[1]);
        const int colorSize = picker->font().pointSize();
        QTest::mouseClick(colorButtons[1], Qt::LeftButton);
        QCOMPARE(picker->font().pointSize(), colorSize + 1);
        snapshot(picker, QStringLiteral("color-picker"));
        picker->reject();

        CsaWaitingDialog waiting(nullptr);
        waiting.show();
        auto* log = waiting.findChild<QDialog*>(QStringLiteral("csaWaitingLogWindow"));
        QVERIFY(log);
        log->show();
        QVERIFY(QTest::qWaitForWindowExposed(log));
        const auto logButtons = fontButtons(log);
        QVERIFY(logButtons[0] && logButtons[1]);
        QTest::mouseClick(logButtons[1], Qt::LeftButton);
        const int logSize = logButtons[1]->font().pointSize();
        QTest::mouseClick(fontButtons(&waiting)[1], Qt::LeftButton);
        QCOMPARE(logButtons[1]->font().pointSize(), logSize);
        snapshot(log, QStringLiteral("csa-log"));
        log->reject();
        waiting.reject();
    }

    void evaluationSettings()
    {
        EvaluationChartSettingsDialog dialog{EvaluationChartSettings{}, EvaluationChartAxes{}};
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        const auto buttons = fontButtons(&dialog);
        QVERIFY(buttons[0] && buttons[1]);
        const int initial = dialog.font().pointSize();
        QTest::mouseClick(buttons[1], Qt::LeftButton);
        QCOMPARE(dialog.font().pointSize(), initial + 1);
        snapshot(&dialog, QStringLiteral("evaluation-settings"));
        dialog.reject();
    }

    /// AppDialog 基底が標準レイアウト・文字サイズ操作を統合提供すること
    void appDialogProvidesStandardChromeAndFontScale()
    {
        AppDialog dialog;
        auto* content = new QLabel(QStringLiteral("本文"), &dialog);
        dialog.contentLayout()->addWidget(content, 1);
        QCOMPARE(dialog.contentLayout()->contentsMargins(), QMargins(16, 16, 16, 16));
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        dialog.contentLayout()->addWidget(buttons);
        DialogFontScale* scale = dialog.setupFontScale(kFooterTestFontSize);
        QVERIFY(scale != nullptr);
        QCOMPARE(dialog.fontScale(), scale);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        const auto controls = fontButtons(&dialog);
        QVERIFY(controls[0] && controls[1]);
        dialog.reject();
    }

    void customPieceMetadataDialogAndAppearanceControls()
    {
        CustomPiecePack::Metadata initial;
        initial.name = QStringLiteral("テスト駒");
        initial.author = QStringLiteral("制作者");
        initial.license = QStringLiteral("CC-BY-4.0");
        initial.description = QStringLiteral("説明テキスト");

        CustomPieceMetadataDialog metaDialog(initial);
        metaDialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&metaDialog));
        QVERIFY2(labelLayoutProblem(&metaDialog).isEmpty(), qPrintable(labelLayoutProblem(&metaDialog)));
        QVERIFY2(narrowWidthProblem(&metaDialog).isEmpty(), qPrintable(narrowWidthProblem(&metaDialog)));

        auto* nameEdit = metaDialog.findChild<QLineEdit*>(QStringLiteral("customPieceNameEdit"));
        auto* box = metaDialog.findChild<QDialogButtonBox*>();
        QVERIFY(nameEdit && box && box->button(QDialogButtonBox::Ok));
        QVERIFY(box->button(QDialogButtonBox::Ok)->isEnabled());
        nameEdit->setText(QStringLiteral("   "));
        QVERIFY(!box->button(QDialogButtonBox::Ok)->isEnabled());
        nameEdit->setText(QStringLiteral("更新後の駒"));
        QVERIFY(box->button(QDialogButtonBox::Ok)->isEnabled());
        QCOMPARE(metaDialog.metadata().name, QStringLiteral("更新後の駒"));
        metaDialog.reject();

        BoardAppearanceDialog appearance;
        appearance.show();
        QVERIFY(QTest::qWaitForWindowExposed(&appearance));
        QVERIFY(appearance.findChild<QPushButton*>(QStringLiteral("createCustomPieceButton")) != nullptr);
        QVERIFY(appearance.findChild<QPushButton*>(QStringLiteral("importCustomPieceButton")) != nullptr);
        QVERIFY(appearance.findChild<QPushButton*>(QStringLiteral("manageCustomPieceButton")) != nullptr);
        QVERIFY2(narrowWidthProblem(&appearance).isEmpty(), qPrintable(narrowWidthProblem(&appearance)));
        appearance.reject();
    }

    void pieceCreatorDialogLayoutAndInteraction()
    {
        PieceCreatorDialog dialog;
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));

        auto* tabs = dialog.findChild<QTabWidget*>(QStringLiteral("pieceCreatorTabs"));
        auto* nameEdit = dialog.findChild<QLineEdit*>(QStringLiteral("pieceCreatorNameEdit"));
        auto* saveButton = dialog.findChild<QPushButton*>(QStringLiteral("savePieceSetButton"));
        auto* warningLabel = dialog.findChild<QLabel*>(QStringLiteral("pieceCreatorFontWarning"));
        auto* fuEdit = dialog.findChild<QLineEdit*>(QStringLiteral("pieceLabel_fu"));
        auto* letteringCombo = dialog.findChild<QComboBox*>(QStringLiteral("pieceCreatorLetteringPresetCombo"));
        auto* surfaceCombo = dialog.findChild<QComboBox*>(QStringLiteral("pieceCreatorSurfacePresetCombo"));
        auto* preview = dialog.findChild<BoardAppearancePreview*>(QStringLiteral("pieceCreatorPreview"));
        QVERIFY(tabs && nameEdit && saveButton && warningLabel && fuEdit && letteringCombo && surfaceCombo && preview);

        // タブ 1・タブ 2 の両方でラベル崩れ・狭幅はみ出しが無いこと
        for (int tabIndex = 0; tabIndex < tabs->count(); ++tabIndex) {
            tabs->setCurrentIndex(tabIndex);
            QApplication::processEvents();
            QVERIFY2(labelLayoutProblem(&dialog).isEmpty(), qPrintable(labelLayoutProblem(&dialog)));
            QVERIFY2(narrowWidthProblem(&dialog).isEmpty(), qPrintable(narrowWidthProblem(&dialog)));
        }
        tabs->setCurrentIndex(0);
        QApplication::processEvents();

        // プレビュー画像が描画されていること
        QVERIFY(!preview->image().isNull());

        // 名前未入力時は保存不可、入力で保存可能になること
        QVERIFY(!saveButton->isEnabled());
        nameEdit->setText(QStringLiteral("UIテスト駒"));
        QVERIFY(saveButton->isEnabled());

        // 未収録グリフ入力時は警告が表示され保存不可になること
        fuEdit->setText(QString(QChar(0xE001)));
        QTRY_VERIFY(warningLabel->isVisible());
        QVERIFY(!saveButton->isEnabled());
        QVERIFY2(labelLayoutProblem(&dialog).isEmpty(), qPrintable(labelLayoutProblem(&dialog)));

        // 2 文字駒プリセットへ戻すと警告が消え、保存可能へ復帰すること
        letteringCombo->setCurrentIndex(static_cast<int>(PieceSetRecipe::LetteringPreset::TwoCharShinjitai));
        QMetaObject::invokeMethod(letteringCombo, "activated", Q_ARG(int, letteringCombo->currentIndex()));
        QTRY_VERIFY(!warningLabel->isVisible());
        QVERIFY(saveButton->isEnabled());
        QCOMPARE(fuEdit->text(), QStringLiteral("歩兵"));

        // 木肌プリセット切替がレシピへ反映されること
        tabs->setCurrentIndex(1);
        surfaceCombo->setCurrentIndex(15); // 黒檀
        QMetaObject::invokeMethod(surfaceCombo, "activated", Q_ARG(int, 15));
        QCOMPARE(dialog.currentRecipe().surfaceTop, QColor(QStringLiteral("#51443a")));

        // 文字サイズ拡大ボタンの動作とレイアウト健全性
        const auto buttons = fontButtons(&dialog);
        QVERIFY(buttons[0] && buttons[1]);
        const int beforeSize = dialog.font().pointSize();
        QTest::mouseClick(buttons[1], Qt::LeftButton);
        QCOMPARE(dialog.font().pointSize(), beforeSize + 1);
        QApplication::processEvents();
        QVERIFY2(labelLayoutProblem(&dialog).isEmpty(), qPrintable(labelLayoutProblem(&dialog)));

        snapshot(&dialog, QStringLiteral("piece-creator"));
        dialog.reject();
    }

    void pieceCreatorTabsAtMinimumWidth_data()
    {
        QTest::addColumn<QString>("language");
        for (const auto* language : {"ja_JP", "en", "zh_CN", "zh_TW"})
            QTest::newRow(language) << QString::fromLatin1(language);
    }

    /// 制作ダイアログを最小の幅まで縮めても、4言語のどのタブでも欄が切れない
    void pieceCreatorTabsAtMinimumWidth()
    {
        QFETCH(QString, language);
        QTranslator translator;
        if (language != QLatin1String("ja_JP")) {
            QVERIFY(translator.load(QStringLiteral(TRANSLATIONS_DIR "/ShogiBoardQ_%1.qm").arg(language)));
            qApp->installTranslator(&translator);
        }
        ApplicationFonts::initialize({}, language);
        PieceCreatorDialog dialog;
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        QTest::qWait(400);
        dialog.resize(1, dialog.height());
        QTest::qWait(100);
        QCOMPARE(dialog.width(), dialog.minimumWidth());
        auto* tabs = dialog.findChild<QTabWidget*>(QStringLiteral("pieceCreatorTabs"));
        QVERIFY(tabs);
        QCOMPARE(tabs->count(), 3);
        for (int tabIndex = 0; tabIndex < tabs->count(); ++tabIndex) {
            tabs->setCurrentIndex(tabIndex);
            QTest::qWait(50);
            const QByteArray where = (language + QStringLiteral(" tab %1: ").arg(tabIndex)).toUtf8();
            QVERIFY2(narrowWidthProblem(&dialog).isEmpty(), where + narrowWidthProblem(&dialog).toUtf8());
            QVERIFY2(labelLayoutProblem(&dialog).isEmpty(), where + labelLayoutProblem(&dialog).toUtf8());
        }
        dialog.reject();
    }

    /// タブ「画像の駒」: 画像を銀に割り当てるとプレビューの銀が変わり、位置・大きさを動かせて、保存できる
    void pieceCreatorImageTab()
    {
        QTemporaryDir customDir;
        QVERIFY(customDir.isValid());
        PieceStyleCatalog::setCustomPiecesDirectoryOverride(customDir.path());
        const auto restore = qScopeGuard([] { PieceStyleCatalog::clearCustomPiecesDirectoryOverride(); });

        // 青一色の試験画像
        QImage source(400, 300, QImage::Format_RGB32);
        source.fill(QColor(20, 90, 200));
        const QString imagePath = customDir.filePath(QStringLiteral("dog.png"));
        QVERIFY(source.save(imagePath));
        const QString notImagePath = customDir.filePath(QStringLiteral("fake.png"));
        {
            QFile fake(notImagePath);
            QVERIFY(fake.open(QIODevice::WriteOnly));
            fake.write("<svg xmlns='http://www.w3.org/2000/svg' width='10' height='10'/>");
        }

        PieceCreatorDialog dialog;
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* tabs = dialog.findChild<QTabWidget*>(QStringLiteral("pieceCreatorTabs"));
        auto* panel = dialog.findChild<PieceImagePanel*>(QStringLiteral("pieceCreatorImagePanel"));
        auto* view = dialog.findChild<PieceImagePlacementView*>(QStringLiteral("pieceImagePlacementView"));
        auto* pieceCombo = dialog.findChild<QComboBox*>(QStringLiteral("pieceImagePieceCombo"));
        auto* removeButton = dialog.findChild<QPushButton*>(QStringLiteral("pieceImageRemoveButton"));
        auto* scaleSpin = dialog.findChild<QSpinBox*>(QStringLiteral("pieceImageScaleSpin"));
        auto* scaleSlider = dialog.findChild<QSlider*>(QStringLiteral("pieceImageScaleSlider"));
        auto* surfaceRadio = dialog.findChild<QRadioButton*>(QStringLiteral("pieceImageFitSurfaceRadio"));
        auto* labelCombo = dialog.findChild<QComboBox*>(QStringLiteral("pieceImageLabelCombo"));
        auto* labelSizeSpin = dialog.findChild<QSpinBox*>(QStringLiteral("pieceImageLabelSizeSpin"));
        auto* uprightCheck = dialog.findChild<QCheckBox*>(QStringLiteral("pieceImageUprightCheck"));
        auto* resetButton = dialog.findChild<QPushButton*>(QStringLiteral("pieceImageResetPlacementButton"));
        auto* fixedNote = dialog.findChild<QLabel*>(QStringLiteral("pieceImageFixedNote"));
        auto* nameEdit = dialog.findChild<QLineEdit*>(QStringLiteral("pieceCreatorNameEdit"));
        auto* saveButton = dialog.findChild<QPushButton*>(QStringLiteral("savePieceSetButton"));
        auto* preview = dialog.findChild<BoardAppearancePreview*>(QStringLiteral("pieceCreatorPreview"));
        QVERIFY(tabs && panel && view && pieceCombo && removeButton && scaleSpin && scaleSlider && surfaceRadio);
        QVERIFY(labelCombo && labelSizeSpin && uprightCheck && resetButton && fixedNote && nameEdit && saveButton && preview);
        QCOMPARE(tabs->count(), 3);
        tabs->setCurrentIndex(2);
        QApplication::processEvents();

        // 画像の無い間は、画像の設定の欄を使えない
        const int gin = PieceSetRecipe::indexOfPieceId(QStringLiteral("gin"));
        QVERIFY(gin >= 0);
        panel->setCurrentPiece(gin);
        QCOMPARE(pieceCombo->currentIndex(), gin);
        QVERIFY(!view->isAdjustable());
        QVERIFY(!removeButton->isEnabled());
        QVERIFY(!scaleSpin->isEnabled());
        QVERIFY(!labelCombo->isEnabled());
        QVERIFY(!fixedNote->isVisible());
        QVERIFY(view->pieceImage(120).isNull());
        QTRY_VERIFY(!preview->image().isNull());
        const QImage textPreview = preview->image();

        // 画像でないファイルは断り、理由を返す。駒は文字の駒のまま
        QString error;
        QVERIFY(!panel->loadImageFile(notImagePath, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!dialog.currentRecipe().hasImageFaces());

        // 銀に画像を割り当てる: 配置の欄とプレビューが変わり、コンボに印が付く
        QSignalSpy changedSpy(panel, &PieceImagePanel::changed);
        QVERIFY2(panel->loadImageFile(imagePath, &error), qPrintable(error));
        QCOMPARE(changedSpy.count(), 1);
        QVERIFY(view->isAdjustable());
        QVERIFY(removeButton->isEnabled());
        QVERIFY(scaleSpin->isEnabled());
        QVERIFY(pieceCombo->itemText(gin) != PieceSetRecipe::pieceDisplayName(gin));
        QCOMPARE(pieceCombo->itemText(gin + 1), PieceSetRecipe::pieceDisplayName(gin + 1));
        const QImage placed = view->pieceImage(120);
        QVERIFY(!placed.isNull());
        const QColor center = placed.pixelColor(60, 50);
        QVERIFY2(center.blue() > 150 && center.red() < 80, qPrintable(center.name()));
        QTRY_VERIFY(preview->image() != textPreview);
        const PieceSetRecipe withImage = dialog.currentRecipe();
        QVERIFY(withImage.hasImageFaces());
        QVERIFY(withImage.imageFaces[static_cast<std::size_t>(gin)].hasImage());
        QVERIFY(!withImage.imageFaces[static_cast<std::size_t>(gin + 1)].hasImage());

        // ドラッグで位置、ホイールで大きさ、矢印キーで位置が変わる
        const QPoint from = view->rect().center();
        QTest::mousePress(view, Qt::LeftButton, Qt::NoModifier, from);
        QTest::mouseMove(view, from + QPoint(30, 12));
        QTest::mouseRelease(view, Qt::LeftButton, Qt::NoModifier, from + QPoint(30, 12));
        const auto& dragged = panel->faces()[static_cast<std::size_t>(gin)];
        QVERIFY2(dragged.offsetXPercent > 0 && dragged.offsetYPercent > 0,
                 qPrintable(QStringLiteral("%1,%2").arg(dragged.offsetXPercent).arg(dragged.offsetYPercent)));
        QVERIFY(view->pieceImage(120) != placed);
        const int offsetX = dragged.offsetXPercent;
        view->setFocus();
        QTest::keyClick(view, Qt::Key_Left);
        QCOMPARE(panel->faces()[static_cast<std::size_t>(gin)].offsetXPercent, offsetX - 1);
        QWheelEvent wheel(QPointF(from), view->mapToGlobal(QPointF(from)), QPoint(), QPoint(0, 120), Qt::NoButton,
                          Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(view, &wheel);
        QVERIFY(scaleSpin->value() > 100);
        QCOMPARE(scaleSlider->value(), scaleSpin->value());
        QCOMPARE(panel->faces()[static_cast<std::size_t>(gin)].scalePercent, scaleSpin->value());

        // 「位置を戻す」
        QTest::mouseClick(resetButton, Qt::LeftButton);
        QCOMPARE(panel->faces()[static_cast<std::size_t>(gin)].offsetXPercent, 0);
        QCOMPARE(panel->faces()[static_cast<std::size_t>(gin)].offsetYPercent, 0);
        QCOMPARE(scaleSpin->value(), 100);

        // 入れ方・文字・後手の向きが設定に入る。文字を重ねないと文字の大きさは使えない
        surfaceRadio->setChecked(true);
        QCOMPARE(panel->faces()[static_cast<std::size_t>(gin)].fit, PieceSetRecipe::ImageFace::Fit::OnSurface);
        QVERIFY(labelSizeSpin->isEnabled());
        labelCombo->setCurrentIndex(0);
        QCOMPARE(panel->faces()[static_cast<std::size_t>(gin)].label, PieceSetRecipe::ImageFace::LabelPlace::None);
        QVERIFY(!labelSizeSpin->isEnabled());
        labelCombo->setCurrentIndex(2);
        QCOMPARE(panel->faces()[static_cast<std::size_t>(gin)].label, PieceSetRecipe::ImageFace::LabelPlace::Top);
        uprightCheck->setChecked(true);
        QVERIFY(panel->faces()[static_cast<std::size_t>(gin)].uprightForGote);

        // 別の駒へ移ると欄はその駒の値になり、戻ると銀の値に戻る
        panel->setCurrentPiece(gin + 1);
        QVERIFY(!view->isAdjustable());
        QVERIFY(!uprightCheck->isChecked());
        QVERIFY(!scaleSpin->isEnabled());
        panel->setCurrentPiece(gin);
        QVERIFY(uprightCheck->isChecked());
        QVERIFY(surfaceRadio->isChecked());
        QCOMPARE(labelCombo->currentIndex(), 2);

        // 狭い幅・ラベルの崩れが無い
        QVERIFY2(labelLayoutProblem(&dialog).isEmpty(), qPrintable(labelLayoutProblem(&dialog)));
        QVERIFY2(narrowWidthProblem(&dialog).isEmpty(), qPrintable(narrowWidthProblem(&dialog)));
        if (qEnvironmentVariableIsSet("SHOGIBOARDQ_DIALOG_SCREENSHOTS")) {
            // 撮るときは、スタイルの切り替えの動きとプレビューの作り直しを待つ
            if (auto* scroll = dialog.findChild<QScrollArea*>(QStringLiteral("pieceCreatorImageScroll")))
                scroll->verticalScrollBar()->setValue(0);
            QTest::qWait(400);
        }
        snapshot(&dialog, QStringLiteral("piece-creator-image"));

        // 「初期値に戻す」は画像を残す
        auto* resetAll = dialog.findChild<QPushButton*>(QStringLiteral("resetPieceCreatorButton"));
        QVERIFY(resetAll);
        QTest::mouseClick(resetAll, Qt::LeftButton);
        QVERIFY(dialog.currentRecipe().imageFaces[static_cast<std::size_t>(gin)].hasImage());

        // 保存すると、銀は PNG、ほかの駒は SVG の駒セットになる
        nameEdit->setText(QStringLiteral("画像の駒テスト"));
        QTRY_VERIFY(saveButton->isEnabled());
        QTest::mouseClick(saveButton, Qt::LeftButton);
        QCOMPARE(dialog.result(), static_cast<int>(QDialog::Accepted));
        const QString styleId = dialog.savedStyleId();
        QVERIFY(!styleId.isEmpty());
        const QDir packDir(QDir(customDir.path()).filePath(CustomPiecePack::extractPackId(styleId)));
        QVERIFY2(packDir.exists(QStringLiteral("sente_gin.png")), qPrintable(packDir.entryList().join(QLatin1Char(' '))));
        QVERIFY(packDir.exists(QStringLiteral("gote_gin.png")));
        QVERIFY(!packDir.exists(QStringLiteral("sente_gin.svg")));
        QVERIFY(packDir.exists(QStringLiteral("sente_kin.svg")));

        // 画像ファイルのドロップでも割り当てられ、「画像を外す」で文字の駒に戻る
        PieceCreatorDialog second;
        auto* secondPanel = second.findChild<PieceImagePanel*>(QStringLiteral("pieceCreatorImagePanel"));
        QVERIFY(secondPanel);
        secondPanel->setCurrentPiece(gin);
        QMimeData dropped;
        dropped.setUrls({QUrl::fromLocalFile(imagePath)});
        // Qt はドロップを、DragEnter を受け入れた部品に届ける
        QDragEnterEvent enter(QPointF(10, 10), Qt::CopyAction, &dropped, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(secondPanel, &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop(QPointF(10, 10), Qt::CopyAction, &dropped, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(secondPanel, &drop);
        QVERIFY(second.currentRecipe().imageFaces[static_cast<std::size_t>(gin)].hasImage());
        QVERIFY(second.currentRecipe().hasImageFaces());
        QTest::mouseClick(second.findChild<QPushButton*>(QStringLiteral("pieceImageRemoveButton")), Qt::LeftButton);
        QVERIFY(!second.currentRecipe().hasImageFaces());
    }
};

int main(int argc, char** argv)
{
    QTemporaryDir data;
    qputenv("XDG_CONFIG_HOME", data.path().toUtf8());
    qputenv("SHOGIBOARDQ_CONFIG_HOME", data.path().toUtf8());
    qputenv("XDG_DATA_HOME", data.path().toUtf8());
    qputenv("XDG_CACHE_HOME", data.path().toUtf8());
    qputenv("SHOGIBOARDQ_DATA_HOME", data.path().toUtf8());
    qputenv("SHOGIBOARDQ_CACHE_HOME", data.path().toUtf8());
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("DialogAppearanceTest"));
    ApplicationFonts::initialize();
    TestDialogAppearance test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_dialog_appearance.moc"
