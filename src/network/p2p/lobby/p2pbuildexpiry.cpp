/// @file p2pbuildexpiry.cpp
/// @brief ビルドの使用期限の実装

#include "p2pbuildexpiry.h"

#include <QDateTime>

#include "p2pbuildinfo.h"
#include "p2pschema_generated.h"

namespace P2pBuildExpiry {

qint64 expiresAt()
{
    return kP2pBuildEpochSeconds + P2p::Schema::Network::kBuildLifetimeDays * 24 * 60 * 60;
}

bool isExpiredAt(qint64 nowSeconds)
{
    return nowSeconds > expiresAt();
}

bool isExpired()
{
    return isExpiredAt(QDateTime::currentSecsSinceEpoch());
}

} // namespace P2pBuildExpiry
