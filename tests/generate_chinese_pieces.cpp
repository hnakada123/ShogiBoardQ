/// @file generate_chinese_pieces.cpp
/// @brief 同梱の中国語の字の駒（resources/images/pieces/simplified_*・traditional_twochar_*）を書き出す開発用の道具
///        （ctest 対象外）
///
/// 「オリジナル駒を制作」と同じ生成器で、木肌のプリセット20種類それぞれの簡体字の1文字駒（宋体）・2文字駒（楷书）と
/// 繁体字の2文字駒（楷書）を、先手・後手各15枚の SVG にする。文字の組み方（PieceLettering）や木肌のプリセットを
/// 変えたら書き出し直す。
///
/// 使い方: generate_chinese_pieces <resources/images/pieces> <LXGWWenKai-Medium.ttf> <LXGWWenKaiTC-Medium.ttf> <出力フォルダ>
///   簡体字の1文字駒の書体 Noto Serif CJK SC は OS の書体から探す。出力フォルダに simplified_<木肌>/・
///   simplified_twochar_<木肌>/・traditional_twochar_<木肌>/ を作る。

#include "bundled_chinese_pieces.h"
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
    if (args.size() != 5) {
        err << "usage: generate_chinese_pieces <resources/images/pieces> <LXGWWenKai-Medium.ttf> "
               "<LXGWWenKaiTC-Medium.ttf> <output directory>\n";
        return 2;
    }
    PieceStyleCatalog::setBundledPiecesDirectoryOverride(args.at(1));

    using BundledChinesePieces::Kind;
    // OS の書体が見つからないと Qt は別の書体で描くので、書き出す前に確かめる
    if (!QFontDatabase::families().contains(BundledChinesePieces::systemFontFamily())) {
        err << "書体がありません: " << BundledChinesePieces::systemFontFamily() << "\n";
        return 1;
    }
    const auto fontPathOf = [&args](Kind kind) {
        return kind == Kind::SimplifiedTwoChar ? args.at(2) : kind == Kind::TraditionalTwoChar ? args.at(3) : QString();
    };
    for (const Kind kind : BundledChinesePieces::kKinds) {
        const auto font = BundledChinesePieces::fontFile(kind);
        if (font && sha256Of(fontPathOf(kind)) != font->sha256) {
            err << font->description << " ではありません: " << fontPathOf(kind) << "\n";
            return 1;
        }
    }

    const auto surfaces = BundledChinesePieces::surfaces();
    qsizetype sets = 0;
    for (const Kind kind : BundledChinesePieces::kKinds) {
        for (const auto& surface : surfaces) {
            const QString id = BundledChinesePieces::styleId(kind, surface);
            QString error;
            if (!writeSet(BundledChinesePieces::recipe(kind, surface, fontPathOf(kind)), QDir(args.at(4)).filePath(id),
                          error)) {
                err << id << ": " << error << "\n";
                return 1;
            }
            ++sets;
        }
    }
    out << sets << " sets, " << sets * PieceSetRecipe::kPieceCount * 2 << " files: " << args.at(4) << "\n";
    return 0;
}
