/// @file tablestyles.h
/// @brief 棋譜・エンジン情報・思考一覧で共有する表の配色

#ifndef TABLESTYLES_H
#define TABLESTYLES_H

#include <QColor>
#include <QString>

namespace TableStyles {

inline QColor selectionBackground() { return QColor(0xe7, 0xf0, 0xf8); }
inline QColor selectionText() { return QColor(0x24, 0x3b, 0x53); }
inline QColor selectionAccent() { return QColor(0x52, 0x79, 0x9c); }

/// 表の枠の線の色
inline QColor frameLine() { return QColor(0xd8, 0xde, 0xe5); }

/// 思考・検討・解析表のセル背景・文字・行区切り線
inline QColor cellBackground() { return QColor(0xff, 0xff, 0xff); }
inline QColor cellText() { return QColor(0x30, 0x38, 0x41); }
inline QColor rowSeparator() { return QColor(0xe6, 0xea, 0xee); }

// 思考の表の上に置くエンジン情報の帯
inline QColor engineBandBackground() { return selectionBackground(); }
inline QColor engineBandText() { return selectionText(); }
inline QColor engineBandHeading() { return QColor(0x46, 0x59, 0x6c); }
inline QColor engineBandLine() { return QColor(0xc9, 0xd8, 0xe6); }

inline QString header(int fontSize = 0)
{
    const QString viewFontRule = fontSize > 0
        ? QStringLiteral("QHeaderView { font-size: %1pt; }").arg(fontSize) : QString();
    const QString sectionFontRule = fontSize > 0
        ? QStringLiteral("font-size: %1pt;").arg(fontSize) : QString();
    return viewFontRule + QStringLiteral(
        "QHeaderView::section {"
        "  background-color: #f1f3f5; color: #46515c;"
        "  font-weight: normal; %1"
        "  padding: 2px 6px; border: none;"
        "  border-bottom: 1px solid #d8dee5;"
        "}").arg(sectionFontRule);
}

inline QString selection()
{
    return QStringLiteral(
        "QTableView { selection-background-color: %1; selection-color: %2; }"
        "QTableView::item:selected:active, QTableView::item:selected:!active {"
        "  background-color: %1; color: %2;"
        "}").arg(selectionBackground().name(), selectionText().name());
}

inline QString thinking(int fontSize = 0)
{
    return header(fontSize) + selection() + QStringLiteral(
        "QTableView { background-color: #ffffff; color: #303841;"
        "  border: 1px solid #d8dee5; }"
        "QTableView::item { border: none; border-bottom: 1px solid #e6eaee; }");
}

} // namespace TableStyles

#endif // TABLESTYLES_H
