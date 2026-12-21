/// @file generate_simplified_pieces.cpp
/// @brief 同梱の簡体字の駒（resources/images/pieces/simplified_*）を書き出す開発用の道具（ctest 対象外）
///
/// 「オリジナル駒を制作」と同じ生成器で、木肌のプリセット20種類それぞれの1文字駒（宋体）と2文字駒（楷书）を、
/// 先手・後手各15枚の SVG にする。文字の組み方（PieceLettering）や木肌のプリセットを変えたら書き出し直す。
///
/// 使い方: generate_simplified_pieces <resources/images/pieces> <LXGWWenKai-Medium.ttf> <出力フォルダ>
///   1文字駒の書体 Noto Serif CJK SC は OS の書体から探す。出力フォルダに simplified_<木肌>/ と
///   simplified_twochar_<木肌>/ を作る。

#include "bundled_simplified_pieces.h"
#include "piecesetgenerator.h"
#include "piecestylecatalog.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QTextStream>

namespace {

bool writeSet(const PieceSetRecipe& recipe, const QString& directory, QString& error)
{
    const auto check = PieceSetGenerator::checkFontAndLabels(recipe);
    if (!check.canGenerate()) {
        error = check.errorMessage.isEmpty() ? QStringLiteral("書体に無い字があります") : check.errorMessage;
        return false;
    }
    if (!QDir().mkpath(directory)) {
        error = QStringLiteral("フォルダを作れません: %1").arg(directory);
        return false;
    }
    for (int piece = 0; piece < PieceSetRecipe::kPieceCount; ++piece) {
        for (const bool gote : {false, true}) {
            const QByteArray svg = PieceSetGenerator::generateSvg(recipe, piece, gote, &error);
            if (svg.isEmpty()) return false;
            const QString name = (gote ? QStringLiteral("Gote_") : QStringLiteral("Sente_"))
                + PieceSetRecipe::pieceId(piece) + QStringLiteral("45.svg");
            QFile file(QDir(directory).filePath(name));
            if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(svg) != svg.size()) {
                error = QStringLiteral("書き込めません: %1").arg(file.fileName());
                return false;
            }
        }
    }
    return true;
}

QByteArray sha256Of(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file)) return {};
    return hash.result().toHex();
}

} // namespace

int main(int argc, char* argv[])
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    QTextStream out(stdout);
    QTextStream err(stderr);

    const QStringList args = app.arguments();
    if (args.size() != 4) {
        err << "usage: generate_simplified_pieces <resources/images/pieces> <LXGWWenKai-Medium.ttf> <output directory>\n";
        return 2;
    }
    PieceStyleCatalog::setBundledPiecesDirectoryOverride(args.at(1));

    // OS の書体が見つからないと Qt は別の書体で描くので、書き出す前に確かめる
    if (!QFontDatabase::families().contains(BundledSimplifiedPieces::oneCharFontFamily())) {
        err << "書体がありません: " << BundledSimplifiedPieces::oneCharFontFamily() << "\n";
        return 1;
    }
    const QString& twoCharFont = args.at(2);
    if (sha256Of(twoCharFont) != BundledSimplifiedPieces::twoCharFontSha256()) {
        err << "LXGW WenKai Medium 1.520 の LXGWWenKai-Medium.ttf ではありません: " << twoCharFont << "\n";
        return 1;
    }

    const auto surfaces = BundledSimplifiedPieces::surfaces();
    for (const auto& surface : surfaces) {
        const struct {
            QString id;
            PieceSetRecipe recipe;
        } sets[] = {
            {BundledSimplifiedPieces::oneCharStyleId(surface), BundledSimplifiedPieces::oneCharRecipe(surface)},
            {BundledSimplifiedPieces::twoCharStyleId(surface),
             BundledSimplifiedPieces::twoCharRecipe(surface, twoCharFont)},
        };
        for (const auto& set : sets) {
            QString error;
            if (!writeSet(set.recipe, QDir(args.at(3)).filePath(set.id), error)) {
                err << set.id << ": " << error << "\n";
                return 1;
            }
        }
    }
    out << surfaces.size() * 2 << " sets, " << surfaces.size() * 2 * PieceSetRecipe::kPieceCount * 2
        << " files: " << args.at(3) << "\n";
    return 0;
}
