# ShogiBoardQ の RPM。Fedora と RHEL 10 系（RHEL・AlmaLinux・Rocky Linux など）で同じ spec を使う。
# ビルドは build-rpm.sh がコンテナの中で行う（手順は README.md）。
#
# Fedora 用と RHEL 10 系用は別々にビルドする。RHEL 10 系は基準の CPU が x86-64-v3 で、Qt の版も違う。
# RHEL 10 系では libsodium と QtKeychain が EPEL にあるので、作るときも入れるときも EPEL が要る。
#
# 配置（Arch・Ubuntu のパッケージと同じ考え方）:
#   /usr/lib64/shogiboardq/          ShogiBoardQ・shogiboardq-cli の本体と翻訳（.qm）、P2P対局の通信プロセス
#                                    shogiboardq-peer。アプリは実行ファイルと同じフォルダの .qm と通信プロセスを
#                                    使うため、ここにまとめる
#   /usr/bin/ShogiBoardQ             本体へのリンク（shogiboardq-cli も同じ）
#   /usr/lib64/shogiboardq/Shidare/  通常対局用の USI エンジン Shidare と定跡（book/）・評価関数（eval/）
#   /usr/share/shogiboardq/pieces/      同梱の追加駒画像（標準の駒は実行ファイルに内蔵）
#   /usr/share/shogiboardq/courses/     定跡学習のコース
#   /usr/share/shogiboardq/tsumeshogi/  詰将棋問題集（3〜69手詰、各1,000題）
#   /usr/share/licenses/shogiboardq/    「バージョン情報」で表示するライセンス文書

%global shidare_version 1.0.10
%global appdir %{_libdir}/%{name}
# デバッグ情報のパッケージ（数百 MB）は作らない。/usr/lib/.build-id のリンクも入れない
%global debug_package %{nil}
%global _build_id_links none
# 既定では changelog の日付がビルドの日時になる。P2P対局の使用期限（ビルドから180日）と「バージョン情報」の
# ビルド日時はビルドした時刻から決めるので、実際の時刻を使う（後から作り直したものが、初めから期限切れにならない）
%global source_date_epoch_from_changelog 0

Name:           shogiboardq
Version:        2027.01.01.1
Release:        1%{?dist}
Summary:        Shogi board GUI for playing, kifu management and analysis
License:        GPL-3.0-only
URL:            https://hnakada123.github.io/ShogiBoardQ/
Source0:        https://github.com/hnakada123/ShogiBoardQ/archive/refs/tags/%{version}/ShogiBoardQ-%{version}.tar.gz
Source1:        https://github.com/hnakada123/Shidare/archive/refs/tags/v%{shidare_version}/Shidare-%{shidare_version}.tar.gz
ExclusiveArch:  x86_64

BuildRequires:  cmake >= 3.16
BuildRequires:  ninja-build
BuildRequires:  gcc-c++
BuildRequires:  binutils
# P2P対局の通信プロセス shogiboardq-peer。依存のクレートは cargo がビルド中に crates.io から取得する
# （版とハッシュは Cargo.lock で固定）ので、ビルドにはネットワークが要る。Shidare の評価関数（NNUE のモデル。
# 約 105 MB）も、cmake が構成のときに Shidare のモデル用リリースから取得し、Shidare が記録する SHA-256 を確かめる
BuildRequires:  cargo >= 1.85
BuildRequires:  desktop-file-utils
BuildRequires:  pkgconf-pkg-config
BuildRequires:  qt6-qtbase-devel >= 6.7
BuildRequires:  qt6-qtmultimedia-devel
BuildRequires:  qt6-qtsvg-devel
BuildRequires:  qt6-qttools-devel
BuildRequires:  qt6-qttranslations
# CVE-2025-69277 を直した版
BuildRequires:  pkgconfig(libsodium) >= 1.0.21
BuildRequires:  qtkeychain-qt6-devel

# 駒の SVG はプラグインで読むので、リンクからは依存が決まらない
Requires:       qt6-qtsvg%{?_isa}
Requires:       hicolor-icon-theme
Recommends:     (google-noto-sans-cjk-vf-fonts or google-noto-sans-cjk-fonts)
Provides:       bundled(shidare) = %{shidare_version}

%description
ShogiBoardQ plays shogi (Japanese chess) against USI engines and over the
CSA protocol, reads and writes game records, and analyzes positions and
whole games with USI engines.

The package also contains the command line tool shogiboardq-cli, the USI
engine Shidare with its opening book and NNUE model, and tsume-shogi problem
collections.
Games can also be played peer to peer with people you invite.

%prep
%autosetup -p1 -n ShogiBoardQ-%{version} -a 1
rm -rf Shidare
mv Shidare-%{shidare_version} Shidare
grep -q '"%{shidare_version}"' Shidare/src/version.h

%build
# %%cmake は BUILD_SHARED_LIBS=ON を付け、内部のライブラリまで共有ライブラリにするので使わない
cmake -B build -S . -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=%{_prefix} \
  -DCMAKE_INSTALL_BINDIR=%{_lib}/%{name} \
  -DBUILD_TESTING=OFF \
  -DENABLE_P2P_DOCS_AUTOMATION=OFF \
  -DENABLE_P2P_PEER_OVERRIDE=OFF \
  -DFETCH_SHIDARE_NNUE=ON \
  -Wno-dev
cmake --build build %{?_smp_mflags}

%install
DESTDIR=%{buildroot} cmake --install build
install -d %{buildroot}%{_bindir}
ln -s ../%{_lib}/%{name}/ShogiBoardQ %{buildroot}%{_bindir}/ShogiBoardQ
ln -s ../%{_lib}/%{name}/shogiboardq-cli %{buildroot}%{_bindir}/shogiboardq-cli

# ライセンス文書はパッケージ名のフォルダに置き、「バージョン情報」が探す licenses/ からリンクする
mv %{buildroot}%{_datadir}/licenses/ShogiBoardQ %{buildroot}%{_datadir}/licenses/%{name}
ln -s ../../share/licenses/%{name} %{buildroot}%{appdir}/licenses
install -Dpm644 LICENSE %{buildroot}%{_datadir}/licenses/%{name}/LICENSE

install -Dpm644 Shidare/README.md %{buildroot}%{appdir}/Shidare/README.md
# タグが追跡している問題集をすべて入れる（各手数1ファイル）
install -Dpm644 -t %{buildroot}%{_datadir}/%{name}/tsumeshogi \
  data/tsumeshogi/tsume_*ply_1000_*.txt data/tsumeshogi/README.md

# デバッグ用のパッケージを作らないので、動作に要らないシンボルはここで除く
strip --strip-unneeded %{buildroot}%{appdir}/{ShogiBoardQ,shogiboardq-cli,shogiboardq-peer,Shidare/shidare}

%check
# Qt の翻訳（「閉じる」など）は、ビルドする環境に無いと黙って省かれる
for l in ja zh_CN zh_TW; do grep -q "qtbase_$l.qm" build/.qt/rcc/qt_dialog_translations.qrc; done
desktop-file-validate %{buildroot}%{_datadir}/applications/shogiboardq.desktop
# P2P対局の通信プロセス・定跡・評価関数・追加の駒・定跡学習のコースが入っていないパッケージを作らない
test -x %{buildroot}%{appdir}/shogiboardq-peer
test -f %{buildroot}%{appdir}/Shidare/book/shidare_book.db
test -f %{buildroot}%{appdir}/Shidare/eval/shidare.nnue
test -f %{buildroot}%{_datadir}/%{name}/pieces/deep_ebony/Sente_fu45.svg
test -f %{buildroot}%{_datadir}/%{name}/pieces/picture_sushi/sente_fu.png
test -f %{buildroot}%{_datadir}/%{name}/pieces/fonts/YujiSyuku-Regular.ttf
test -f %{buildroot}%{_datadir}/%{name}/pieces/fonts/YujiSyuku-OFL.txt
test -f %{buildroot}%{_datadir}/%{name}/courses/castle_mino/course.json
test -f %{buildroot}%{_datadir}/%{name}/courses/castle_mino/i18n/ja.json
%{buildroot}%{appdir}/shogiboardq-cli version | grep -F '"%{version}"'
%{buildroot}%{appdir}/Shidare/shidare --version | grep -F '%{shidare_version}'
# Qt の非公開 API を使うと、Qt の更新で動かなくなる
if objdump -T %{buildroot}%{appdir}/ShogiBoardQ %{buildroot}%{appdir}/shogiboardq-cli | grep PRIVATE_API; then exit 1; fi

%files
%{_bindir}/ShogiBoardQ
%{_bindir}/shogiboardq-cli
%{appdir}/
%{_datadir}/%{name}/
%{_datadir}/applications/shogiboardq.desktop
%{_datadir}/icons/hicolor/512x512/apps/shogiboardq.png
%license %{_datadir}/licenses/%{name}/

%changelog
* Fri Jan 01 2027 hnakada123 <hnakada123@gmail.com> - 2027.01.01.1-1
- Built from the release tag 2027.01.01.1
- Update the bundled Shidare to 1.0.10: the NNUE evaluation runs at full speed again

* Fri Jan 01 2027 hnakada123 <hnakada123@gmail.com> - 2027.01.01-1
- Built from the release tag 2027.01.01

* Sun Dec 27 2026 hnakada123 <hnakada123@gmail.com> - 2026.12.27-1
- First RPM package, built from the release tag 2026.12.27
