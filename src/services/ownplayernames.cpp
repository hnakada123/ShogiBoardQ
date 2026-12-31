/// @file ownplayernames.cpp
/// @brief 自分の対局者名の規則の実装

#include "ownplayernames.h"

#include <QCoreApplication>

OwnPlayerNames::OwnPlayerNames(const QStringList& names)
{
    for (const QString& name : names) {
        const QString clean = name.trimmed();
        if (!clean.isEmpty() && !contains(clean)) m_names.append(clean);
    }
}

QString OwnPlayerNames::defaultName()
{
    return QCoreApplication::translate("PlayerSetupWidget", "You");
}

bool OwnPlayerNames::isDefaultName(const QString& name)
{
    // 一覧は翻訳ファイルの "You" の訳（英語 You・日本語 あなた・中国語 您）と同じにする
    // （tst_i18n_workflows が翻訳ファイルと照らす）
    return name == defaultName() || name == QLatin1String("You") || name == QStringLiteral("あなた")
        || name == QStringLiteral("您");
}

QString OwnPlayerNames::savedName(const GameSettings::StartGame::Player& player)
{
    const QString name = player.humanName.valueOr(defaultName());
    return isDefaultName(name) ? defaultName() : name;
}

QString OwnPlayerNames::startGameName()
{
    namespace Saved = GameSettings::StartGame;
    return savedName(!Saved::player1.isHuman() && Saved::player2.isHuman() ? Saved::player2 : Saved::player1);
}

QStringList OwnPlayerNames::split(const QString& text)
{
    return OwnPlayerNames(text.split(QLatin1Char(','), Qt::SkipEmptyParts)).list();
}

OwnPlayerNames OwnPlayerNames::current()
{
    return OwnPlayerNames(QStringList{startGameName()} + split(GameSettings::kifuLibraryPlayerNames()));
}

bool OwnPlayerNames::contains(const QString& name) const
{
    return m_names.contains(name.trimmed(), Qt::CaseInsensitive);
}

QList<Turn> OwnPlayerNames::sides(const QString& black, const QString& white) const
{
    QList<Turn> result;
    if (contains(black)) result.append(Turn::Black);
    if (contains(white)) result.append(Turn::White);
    return result;
}

std::optional<Turn> OwnPlayerNames::soleSide(const QString& black, const QString& white) const
{
    const QList<Turn> own = sides(black, white);
    return own.size() == 1 ? std::optional<Turn>(own.constFirst()) : std::nullopt;
}
