#ifndef THEMEICONS_H
#define THEMEICONS_H

/// @file themeicons.h
/// @brief 線画のアイコン（:/images/actions/）を今の配色の色で描くアイコン

#include <QIcon>
#include <QString>

class QObject;

namespace AppTheme {

/// 線画のアイコン。暗い配色では、色合いを保って明るい線にする（明るい配色ではそのまま）
QIcon icon(const QString& path);
/// source を今の配色の色で描くアイコン（一度だけ通す。明るい配色では source のまま）
QIcon shadedIcon(const QIcon& source);
/// root の下の QAction（.ui で付けたアイコン）を今の配色の色にする。.ui を展開した直後に1度だけ呼ぶ
void shadeActionIcons(const QObject* root);

} // namespace AppTheme

#endif // THEMEICONS_H
