/// @file automationmethodspecs.cpp
/// @brief 自動化 API のメソッドごとの引数の表

#include "automationmethodspecs.h"
#include "boardcoordinates.h"
#include "kifuformat.h"

#include <stdexcept>

using namespace ParamSpecs;

namespace {

// 対象のウィンドウと部品（多くのメソッドで共通）
ParamSpec target()
{
    return string(QStringLiteral("target"), QStringLiteral("'main', or a dialog object name, selector or title substring."))
        .length(0, 1000).withDefault(QStringLiteral("main"));
}
ParamSpec dialogTarget()
{
    return string(QStringLiteral("target"), QStringLiteral("Dialog object name, selector or title substring."))
        .length(1, 1000).require();
}
ParamSpec widget()
{
    return string(QStringLiteral("widget"), QStringLiteral("Widget object name or selector from widget.text.")).length(1, 1000);
}
ParamSpec discardUnsaved()
{
    return boolean(QStringLiteral("discard_unsaved"), QStringLiteral("Discard unsaved edits of the current record."));
}
ParamSpec coordinate(const QString& name)
{
    return integer(name, QString(), -100000, 100000);
}

/// 駒台・駒箱の筋 file の段と駒（"rank 1=P 2=L …"）。並びは BoardCoordinates::standPieceAt の表から作る
QString standRanks(int file)
{
    QStringList cells;
    for (int rank = 1; rank <= BoardConstants::kBoardSize; ++rank) {
        const Piece piece = BoardCoordinates::standPieceAt(file, rank);
        if (piece != Piece::None) cells.append(QStringLiteral("%1=%2").arg(rank).arg(pieceLetter(toBlack(piece))));
    }
    return QStringLiteral("rank ") + cells.join(QLatin1Char(' '));
}

/// 盤のマスの筋（盤上1〜9・先手と後手の駒台・駒箱）
ParamSpec boardFile()
{
    return integer(QStringLiteral("file"),
                   QStringLiteral("1-9 are the files of the board. %1 is Black's hand (%2), %3 is White's hand (%4) "
                                  "and %5 is the piece box shown while editing a position (%6).")
                       .arg(BoardConstants::kBlackStandFile).arg(standRanks(BoardConstants::kBlackStandFile))
                       .arg(BoardConstants::kWhiteStandFile).arg(standRanks(BoardConstants::kWhiteStandFile))
                       .arg(BoardConstants::kPieceBoxFile).arg(standRanks(BoardConstants::kPieceBoxFile)),
                   1, BoardConstants::kPieceBoxFile)
        .require();
}

QJsonObject queuedOutput(QJsonObject properties, QStringList required)
{
    properties[QStringLiteral("queued")] = outField(QStringLiteral("boolean"));
    properties[QStringLiteral("interaction")] = outField(QStringLiteral("integer"));
    if (!required.contains(QStringLiteral("queued"))) required.append(QStringLiteral("queued"));
    if (!required.contains(QStringLiteral("interaction"))) required.append(QStringLiteral("interaction"));
    return outObject(properties, required);
}

QJsonObject queuedObjectOutput()
{
    return queuedOutput({{QStringLiteral("object_name"), outField(QStringLiteral("string"))}},
                        {QStringLiteral("object_name")});
}

constexpr OperationMeta kReadOnly{true, std::nullopt, std::nullopt};
constexpr OperationMeta kUnrestricted{std::nullopt, std::nullopt, true};
constexpr OperationMeta kUnrestrictedReadOnly{true, std::nullopt, true};
constexpr OperationMeta kUnrestrictedQueued{std::nullopt, true, true};

QList<OperationSpec> buildCoreMethodSpecs()
{
    const QJsonObject appStateOut = outObject(
        {{QStringLiteral("ui_state"), outField(QStringLiteral("string"))},
         {QStringLiteral("play_mode"), outField(QStringLiteral("string"))},
         {QStringLiteral("current_ply"), outField(QStringLiteral("integer"))},
         {QStringLiteral("total_plies"), outField(QStringLiteral("integer"))},
         {QStringLiteral("kifu_file"), outField(QStringLiteral("string"))},
         {QStringLiteral("dirty"), outField(QStringLiteral("boolean"))},
         {QStringLiteral("board_flipped"), outField(QStringLiteral("boolean"))},
         {QStringLiteral("sfen"), outField(QStringLiteral("string"))},
         {QStringLiteral("engines"), outField(QStringLiteral("object"))},
         {QStringLiteral("dialogs"), outArray()},
         {QStringLiteral("csa"), outField(QStringLiteral("object"))}},
        {QStringLiteral("ui_state")});

    const QJsonObject posGetOut = outObject(
        {{QStringLiteral("sfen"), outField(QStringLiteral("string"))},
         {QStringLiteral("start_sfen"), outField(QStringLiteral("string"))},
         {QStringLiteral("ply"), outField(QStringLiteral("integer"))},
         {QStringLiteral("moves"), outArray(QStringLiteral("string"))}},
        {QStringLiteral("sfen")});

    const QJsonObject kifuGetOut = outObject(
        {{QStringLiteral("format"), outField(QStringLiteral("string"))},
         {QStringLiteral("line"), outField(QStringLiteral("integer"))},
         {QStringLiteral("total_plies"), outField(QStringLiteral("integer"))},
         {QStringLiteral("moves"), outArray(QStringLiteral("object"))},
         {QStringLiteral("opening_comment"), outField(QStringLiteral("string"))},
         {QStringLiteral("opening_bookmark"), outField(QStringLiteral("string"))},
         {QStringLiteral("text"), outField(QStringLiteral("string"))},
         {QStringLiteral("truncated"), outField(QStringLiteral("boolean"))}},
        {QStringLiteral("format"), QStringLiteral("total_plies")});

    return {
        {QStringLiteral("app.ping"), QStringLiteral("Check that the application responds."), {}, {}, {}},
        {QStringLiteral("app.version"), QStringLiteral("Application version and method names."), {}, {}, {}},
        {QStringLiteral("app.state"), QStringLiteral("UI state, play mode, plies, file, dialogs, engines and CSA state."),
         {}, appStateOut, kReadOnly},
        {QStringLiteral("app.quit"), QStringLiteral("Quit without the unsaved-changes prompt."), {}, {}, {}},
        {QStringLiteral("position.get"), QStringLiteral("Current position, start position and moves."),
         {}, posGetOut, kReadOnly},
        {QStringLiteral("position.set"),
         QStringLiteral("Replace the position (the record is cleared). Positions are accepted like pasting a position "
                        "in the application: the pieces must fit on the board and in the hands (piece counts, no king in "
                        "hand, at most one king per side); positions without kings or with the side not to move in check "
                        "are accepted."),
         {string(QStringLiteral("sfen"),
                 QStringLiteral("Position in SFEN (board, side to move b/w, hands, move number), or 'startpos' for the "
                                "initial position. A leading 'position sfen ' is accepted."))
              .length(1, 512).require(),
          discardUnsaved()},
         outObject({{QStringLiteral("sfen"), outField(QStringLiteral("string"))}}, {QStringLiteral("sfen")}), {}},
        {QStringLiteral("kifu.load"), QStringLiteral("Load a record from a file or text."),
         {string(QStringLiteral("path"), QStringLiteral("Kifu file (absolute path).")).length(1, 4096),
          string(QStringLiteral("text"), QStringLiteral("Kifu text.")).length(1, 2000000), discardUnsaved()},
         outObject({{QStringLiteral("total_plies"), outField(QStringLiteral("integer"))},
                    {QStringLiteral("start_sfen"), outField(QStringLiteral("string"))},
                    {QStringLiteral("kifu_file"), outField(QStringLiteral("string"))},
                    {QStringLiteral("warnings"), outArray(QStringLiteral("string"))}},
                   {QStringLiteral("total_plies")}),
         {}},
        {QStringLiteral("kifu.save"), QStringLiteral("Save the record (format by extension)."),
         {string(QStringLiteral("path"), QStringLiteral("Destination file (absolute path).")).length(1, 4096).require(),
          boolean(QStringLiteral("overwrite"), QStringLiteral("Allow replacing an existing file.")),
          boolean(QStringLiteral("export_only"),
                  QStringLiteral("Write a copy without changing the document's save target or dirty state."))},
         outObject({{QStringLiteral("path"), outField(QStringLiteral("string"))},
                    {QStringLiteral("format"), outField(QStringLiteral("string"))},
                    {QStringLiteral("lost"), outArray(QStringLiteral("string"))}},
                   {QStringLiteral("path")}),
         {}},
        {QStringLiteral("kifu.get"), QStringLiteral("The record as moves of a line, or as exported text."),
         {choice(QStringLiteral("format"), QString(), QStringList{QStringLiteral("moves")} + KifuFormats::savableNames())
              .withDefault(QStringLiteral("moves")),
          choice(QStringLiteral("line"), QStringLiteral("Line for format=moves."), {QStringLiteral("current"), QStringLiteral("main")})
              .withDefault(QStringLiteral("current")),
          integer(QStringLiteral("from_ply"),
                  QStringLiteral("First ply listed for format=moves (1 = the first move). The start position's comment "
                                 "and bookmark are returned as opening_comment and opening_bookmark."),
                  1, 100000).withDefault(1),
          integer(QStringLiteral("max_moves"), QString(), 1, 100000).withDefault(200)},
         kifuGetOut, kReadOnly},
        {QStringLiteral("kifu.goto"), QStringLiteral("Go to a ply of the current line (0 = start position)."),
         {integer(QStringLiteral("ply"), QString(), 0, 100000).require()},
         outObject({{QStringLiteral("ply"), outField(QStringLiteral("integer"))},
                    {QStringLiteral("sfen"), outField(QStringLiteral("string"))}},
                   {QStringLiteral("ply")}),
         {}},
    };
}

/// 指導対局のメソッド
QList<OperationSpec> buildCoachMethodSpecs()
{
    const QJsonObject coachContextOut = outObject(
        {{QStringLiteral("can_coach"), outField(QStringLiteral("boolean"))},
         {QStringLiteral("open"), outField(QStringLiteral("boolean"))},
         {QStringLiteral("state"),
          outEnum({QStringLiteral("unavailable"), QStringLiteral("closed"), QStringLiteral("waiting"),
                   QStringLiteral("analyzing"), QStringLiteral("ready"), QStringLiteral("hint"),
                   QStringLiteral("explained")})},
         {QStringLiteral("main_sfen"), outField(QStringLiteral("string"))},
         {QStringLiteral("sfen"), outField(QStringLiteral("string"))},
         {QStringLiteral("turn"), outEnum({QStringLiteral("b"), QStringLiteral("w")})},
         {QStringLiteral("mode"), outEnum({QStringLiteral("practice"), QStringLiteral("review")})},
         {QStringLiteral("playing"), outField(QStringLiteral("boolean"))},
         {QStringLiteral("hint_level"), outField(QStringLiteral("integer"))},
         {QStringLiteral("focus"), outArray(QStringLiteral("string"))},
         {QStringLiteral("hint"), outField(QStringLiteral("string"))},
         {QStringLiteral("themes"), outField(QStringLiteral("object"))},
         {QStringLiteral("piece_hint"), outField(QStringLiteral("string"))},
         {QStringLiteral("is_drop"), outField(QStringLiteral("boolean"))},
         {QStringLiteral("piece"), outField(QStringLiteral("string"))},
         {QStringLiteral("from_square"), outField(QStringLiteral("string"))},
         {QStringLiteral("to_square"), outField(QStringLiteral("string"))},
         {QStringLiteral("move"), outField(QStringLiteral("string"))},
         {QStringLiteral("selected"), outEnum({QStringLiteral("candidate"), QStringLiteral("alternative")})},
         {QStringLiteral("candidate"), outField(QStringLiteral("object"))},
         {QStringLiteral("alternative"), outField(QStringLiteral("object"))},
         {QStringLiteral("defense_comparison"), outField(QStringLiteral("string"))},
         {QStringLiteral("score_note"), outField(QStringLiteral("string"))},
         {QStringLiteral("evidence"), outField(QStringLiteral("string"))}},
        {QStringLiteral("can_coach"), QStringLiteral("open"), QStringLiteral("state")});

    return {
        {QStringLiteral("coach.context"),
         QStringLiteral("Current coaching dialog position, revealed hint or verified lesson context (respects in-game hiding policy)."),
         {}, coachContextOut, kReadOnly},
    };
}

QList<OperationSpec> buildUiMethodSpecs()
{
    const QJsonObject queuedOut = queuedObjectOutput();
    return {
        {QStringLiteral("board.click"), QStringLiteral("Click a board square, a piece in hand or a piece in the piece box."),
         {target(), boardFile(),
          integer(QStringLiteral("rank"), QString(), 1, 9).require(),
          choice(QStringLiteral("button"), QString(), {QStringLiteral("left"), QStringLiteral("right")})
              .withDefault(QStringLiteral("left"))},
         queuedOutput({{QStringLiteral("target"), outField(QStringLiteral("string"))},
                       {QStringLiteral("file"), outField(QStringLiteral("integer"))},
                       {QStringLiteral("rank"), outField(QStringLiteral("integer"))}},
                      {QStringLiteral("target"), QStringLiteral("file"), QStringLiteral("rank")}),
         kUnrestrictedQueued},
        {QStringLiteral("dialog.list"), QStringLiteral("Open top-level windows and dialogs."), {},
         outObject({{QStringLiteral("windows"), outArray(QStringLiteral("object"))}}, {QStringLiteral("windows")}),
         kUnrestrictedReadOnly},
        {QStringLiteral("dialog.close"), QStringLiteral("Close (reject) an open dialog."), {dialogTarget()},
         queuedOutput({{QStringLiteral("closed"), outField(QStringLiteral("boolean"))},
                       {QStringLiteral("object_name"), outField(QStringLiteral("string"))},
                       {QStringLiteral("title"), outField(QStringLiteral("string"))}},
                      {QStringLiteral("closed")}),
         kUnrestrictedQueued},
        {QStringLiteral("dialog.clickButton"), QStringLiteral("Click a button of an open dialog by widget or text."),
         {dialogTarget(), widget(), string(QStringLiteral("text"), QStringLiteral("Exact button text.")).length(1, 1000),
          integer(QStringLiteral("index"), QStringLiteral("Zero-based occurrence among matches."), 0, 1000).withDefault(0)},
         queuedOutput({{QStringLiteral("object_name"), outField(QStringLiteral("string"))},
                       {QStringLiteral("text"), outField(QStringLiteral("string"))}},
                      {QStringLiteral("object_name"), QStringLiteral("text")}),
         kUnrestrictedQueued},
        {QStringLiteral("action.list"), QStringLiteral("Menu actions that action.trigger may run."), {},
         outObject({{QStringLiteral("actions"), outArray(QStringLiteral("object"))}}, {QStringLiteral("actions")}),
         kUnrestrictedReadOnly},
        {QStringLiteral("action.trigger"), QStringLiteral("Trigger an allow-listed menu action."),
         {string(QStringLiteral("name"), QStringLiteral("QAction object name (see action.list)."))
              .length(1, 1000).matching(QStringLiteral("^action[A-Za-z0-9_]+$")).require()},
         queuedOutput({{QStringLiteral("name"), outField(QStringLiteral("string"))},
                       {QStringLiteral("triggered"), outField(QStringLiteral("boolean"))}},
                      {QStringLiteral("name"), QStringLiteral("triggered")}),
         kUnrestrictedQueued},
        {QStringLiteral("screenshot.capture"), QStringLiteral("Save a PNG of the main window or a dialog."),
         {target(), string(QStringLiteral("output_dir"), QStringLiteral("Directory for the PNG.")).length(0, 4096)},
         outObject({{QStringLiteral("path"), outField(QStringLiteral("string"))},
                    {QStringLiteral("width"), outField(QStringLiteral("integer"))},
                    {QStringLiteral("height"), outField(QStringLiteral("integer"))},
                    {QStringLiteral("target"), outField(QStringLiteral("string"))}},
                   {QStringLiteral("path")}),
         kUnrestricted},
        {QStringLiteral("widget.text"), QStringLiteral("Describe the widgets of a window."),
         {target(),
          string(QStringLiteral("widget"),
                 QStringLiteral("Object name or selector of a widget to read. Returned selectors also identify unnamed widgets "
                                "in widget.click and widget.setValue; reacquire them after reopening a dialog."))
              .length(1, 1000),
          integer(QStringLiteral("max_rows"), QStringLiteral("Row limit for tables and lists."), 1, 1000).withDefault(50),
          integer(QStringLiteral("max_widgets"), QStringLiteral("Widget limit."), 1, 3000).withDefault(300),
          boolean(QStringLiteral("include_children"),
                  QStringLiteral("Also describe descendants of the selected widget, e.g. a dock panel."))},
         outObject({{QStringLiteral("window"), outField(QStringLiteral("object"))},
                    {QStringLiteral("widgets"), outArray(QStringLiteral("object"))}},
                   {QStringLiteral("widgets")}),
         kUnrestrictedReadOnly},
        {QStringLiteral("widget.click"), QStringLiteral("Click a button."), {target(), widget().require()},
         queuedOut, kUnrestrictedQueued},
        {QStringLiteral("widget.setValue"), QStringLiteral("Change a combo box, spin box, check box, list, tab, color or text field."),
         {target(), widget().require(), any(QStringLiteral("value"), QString()).require(),
          boolean(QStringLiteral("submit"), QStringLiteral("Press Enter on a line edit after the text."))},
         queuedOut, kUnrestrictedQueued},
        {QStringLiteral("widget.clickCell"), QStringLiteral("Click a table cell."),
         {target(), widget().require(), integer(QStringLiteral("row"), QString(), 0, 1000000000).require(),
          integer(QStringLiteral("column"), QString(), 0, 1000000000).require()},
         queuedOut, kUnrestrictedQueued},
        {QStringLiteral("widget.editCell"), QStringLiteral("Edit a table cell through its line editor."),
         {target(), widget().require(), integer(QStringLiteral("row"), QString(), 0, 1000000000).require(),
          integer(QStringLiteral("column"), QString(), 0, 1000000000).require(),
          string(QStringLiteral("text"), QString()).length(0, 32767).require(),
          boolean(QStringLiteral("commit"), QStringLiteral("Press Enter to commit the edit."), true)},
         queuedOut, kUnrestrictedQueued},
        {QStringLiteral("widget.showDock"), QStringLiteral("Show and raise a dock."), {widget().require()},
         queuedOut, kUnrestrictedQueued},
        {QStringLiteral("clipboard.get"), QStringLiteral("Clipboard text and image size."),
         {integer(QStringLiteral("max_chars"), QString(), 1, 1000000).withDefault(30000)},
         outObject({{QStringLiteral("text"), outField(QStringLiteral("string"))},
                    {QStringLiteral("truncated"), outField(QStringLiteral("boolean"))},
                    {QStringLiteral("has_image"), outField(QStringLiteral("boolean"))},
                    {QStringLiteral("image_width"), outField(QStringLiteral("integer"))},
                    {QStringLiteral("image_height"), outField(QStringLiteral("integer"))}},
                   {QStringLiteral("text"), QStringLiteral("truncated"), QStringLiteral("has_image"),
                    QStringLiteral("image_width"), QStringLiteral("image_height")}),
         kUnrestrictedReadOnly},
        {QStringLiteral("dock.list"), QStringLiteral("All main-window docks."), {},
         outObject({{QStringLiteral("docks"), outArray(QStringLiteral("object"))}}, {QStringLiteral("docks")}),
         kUnrestrictedReadOnly},
        {QStringLiteral("dock.configure"), QStringLiteral("Show, hide, float, dock, tabify or drag a dock."),
         {widget().require(),
          choice(QStringLiteral("operation"), QString(), {QStringLiteral("show"), QStringLiteral("hide"), QStringLiteral("float"),
                                                          QStringLiteral("dock"), QStringLiteral("tabify"), QStringLiteral("drag")})
              .require(),
          choice(QStringLiteral("area"), QStringLiteral("For operation=dock."),
                 {QStringLiteral("left"), QStringLiteral("right"), QStringLiteral("top"), QStringLiteral("bottom")}),
          string(QStringLiteral("relative_to"), QStringLiteral("For operation=tabify.")).length(1, 1000),
          coordinate(QStringLiteral("x")), coordinate(QStringLiteral("y")),
          object(QStringLiteral("geometry"), QStringLiteral("For operation=float: global client rectangle."),
                 {coordinate(QStringLiteral("x")).require(), coordinate(QStringLiteral("y")).require(),
                  integer(QStringLiteral("width"), QString(), 1, 4096).require(),
                  integer(QStringLiteral("height"), QString(), 1, 4096).require()})},
         queuedOut, kUnrestrictedQueued},
        {QStringLiteral("menu.items"), QStringLiteral("Items of a menu or menu button."), {target(), widget().require()},
         outObject({{QStringLiteral("items"), outArray(QStringLiteral("object"))}}, {QStringLiteral("items")}),
         kUnrestrictedReadOnly},
        {QStringLiteral("menu.select"), QStringLiteral("Trigger a menu item by a path of indices."),
         {target(), widget().require(),
          integerArray(QStringLiteral("path"), QStringLiteral("Indices from menu.items."), 0).length(1, 10).require()},
         queuedOutput({{QStringLiteral("text"), outField(QStringLiteral("string"))}}, {QStringLiteral("text")}),
         kUnrestrictedQueued},
        {QStringLiteral("menu.favorites"), QStringLiteral("Read, or replace with actions, the menu favorites."),
         {stringArray(QStringLiteral("actions"), QStringLiteral("Ordered favorite action names.")).atMost(200)},
         outObject({{QStringLiteral("actions"), outArray(QStringLiteral("string"))},
                    {QStringLiteral("available_actions"), outArray(QStringLiteral("string"))}},
                   {QStringLiteral("actions"), QStringLiteral("available_actions")}),
         kUnrestricted},
        {QStringLiteral("branch.click"), QStringLiteral("Click a branch tree node."),
         {target(), widget().withDefault(QStringLiteral("branchTreeView")),
          integer(QStringLiteral("id"), QStringLiteral("Node id from widget.text."), 1, 1000000000).require()},
         queuedOutput({{QStringLiteral("id"), outField(QStringLiteral("integer"))}}, {QStringLiteral("id")}),
         kUnrestrictedQueued},
        {QStringLiteral("ui.interaction"),
         QStringLiteral("State of a queued UI operation: pending, running, done, failed (with error) or cancelled."),
         {integer(QStringLiteral("id"), QStringLiteral("The interaction number returned by the queued operation."), 1,
                  2147483647).require()},
         outObject({{QStringLiteral("interaction"), outField(QStringLiteral("integer"))},
                    {QStringLiteral("state"),
                     outEnum({QStringLiteral("pending"), QStringLiteral("running"), QStringLiteral("done"),
                              QStringLiteral("failed"), QStringLiteral("cancelled")})},
                    {QStringLiteral("error"), outField(QStringLiteral("object"))}},
                   {QStringLiteral("interaction"), QStringLiteral("state")}),
         kUnrestrictedReadOnly},
    };
}

} // namespace

const QList<OperationSpec>& AutomationMethodSpecs::all()
{
    static const QList<OperationSpec> table = []() {
        QList<OperationSpec> specs = buildCoreMethodSpecs();
        specs.append(buildCoachMethodSpecs());
        specs.append(buildUiMethodSpecs());
        return specs;
    }();
    return table;
}

const OperationSpec* AutomationMethodSpecs::find(const QString& name)
{
    for (const OperationSpec& spec : all())
        if (spec.name == name) return &spec;
    return nullptr;
}

const OperationSpec& AutomationMethodSpecs::require(const QString& name)
{
    if (const OperationSpec* spec = find(name)) return *spec;
    throw std::logic_error("Unregistered AutomationMethodSpecs entry: " + name.toStdString());
}
