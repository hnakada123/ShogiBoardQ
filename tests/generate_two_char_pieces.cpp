/// @file generate_two_char_pieces.cpp
/// @brief 同梱の2文字駒（resources/images/pieces/twochar_*）を書き出す開発用の道具（ctest 対象外）
///
/// 「オリジナル駒を制作」と同じ生成器で、木肌のプリセット20種類それぞれの2文字駒（表は2文字・成駒は1文字、
/// 同梱の楷書体）を、先手・後手各15枚の SVG にする。文字の組み方（PieceLettering）や木肌のプリセットを
/// 変えたら書き出し直す。
///
/// 使い方: generate_two_char_pieces <resources/images/pieces> <出力フォルダ>
///   1つ目は同梱の楷書体（fonts/）を読むフォルダ。出力フォルダに twochar_<木肌>/ を作る。

#include "bundled_two_char_pieces.h"
#include "piecesetgenerator.h"
#include "piecestylecatalog.h"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QTextStream>

namespace {

bool writeSet(const PieceSetRecipe& recipe, const QString& directory, QString& error)
{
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

} // namespace

int main(int argc, char* argv[])
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    QTextStream out(stdout);
    QTextStream err(stderr);

    const QStringList args = app.arguments();
    if (args.size() != 3) {
        err << "usage: generate_two_char_pieces <resources/images/pieces> <output directory>\n";
        return 2;
    }
    PieceStyleCatalog::setBundledPiecesDirectoryOverride(args.at(1));

    const auto surfaces = BundledTwoCharPieces::surfaces();
    for (const auto& surface : surfaces) {
        const PieceSetRecipe recipe = BundledTwoCharPieces::recipeFor(surface);
        if (recipe.fontSource != PieceSetRecipe::FontSource::Bundled) {
            err << "同梱の楷書体を読めません: " << args.at(1) << "/fonts\n";
            return 1;
        }
        const QString directory = QDir(args.at(2)).filePath(BundledTwoCharPieces::styleId(surface));
        QString error;
        if (!writeSet(recipe, directory, error)) {
            err << BundledTwoCharPieces::styleId(surface) << ": " << error << "\n";
            return 1;
        }
    }
    out << surfaces.size() << " sets, " << surfaces.size() * PieceSetRecipe::kPieceCount * 2
        << " files: " << args.at(2) << "\n";
    return 0;
}
