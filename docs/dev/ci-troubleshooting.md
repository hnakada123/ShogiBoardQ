# CI トラブルシューティング

## Sanitizer ジョブの失敗

### AddressSanitizer (ASan)
- **heap-buffer-overflow**: 配列の境界外アクセス
- **use-after-free**: 解放済みメモリへのアクセス
- **stack-buffer-overflow**: スタック変数の境界外アクセス

### UndefinedBehaviorSanitizer (UBSan)
- **signed-integer-overflow**: 符号付き整数のオーバーフロー
- **null**: NULL ポインタのデリファレンス
- **alignment**: アラインメント違反

### 対処方法
1. ローカルで再現する（CI の `sanitize` と同じ設定。ビルドの出力は約 40 GB）:
   ```bash
   cmake -B build-sanitize -S . -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo -DENABLE_SANITIZERS=ON \
     -DCMAKE_CXX_FLAGS_RELWITHDEBINFO="-O2 -g1 -DNDEBUG" -DCMAKE_EXE_LINKER_FLAGS="-Wl,-z,pack-relative-relocs"
   cmake --build build-sanitize
   cd build-sanitize && ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 ctest --output-on-failure
   ```
2. `ASAN_OPTIONS=detect_leaks=0` でリーク検出を無効化済み（Qt 内部のリークを回避）
3. Qt 内部の vptr 警告は `-fno-sanitize=vptr` で抑制済み

### ディスク不足（`No space left on device`）
テストの実行ファイル（約 180 本）は1本ずつアプリの部品を静的に含み、サニタイザーの検査用のデータとその再配置の表で大きくなる。
2026-12-31 に、テストが増えてランナーのディスクを超えた（既定の設定では GUI のテスト1本が約 1 GB、全部で 80 GB を超える見積もり）。次の2つで半分以下（実測で約 40 GB）にしている。

- `-g1`: デバッグ情報を行番号だけにする。サニタイザーの報告のファイル名と行番号はそのまま出る
- `-Wl,-z,pack-relative-relocs`: 再配置の表（1本で約 200 MB）を詰めた形にする（glibc 2.36 以降で動く）

残りの容量は、`Disk Usage` のステップのログで確かめられる。

## Include カウント監視の失敗

`check-include-counts.sh` が失敗した場合、指定ファイルの `#include` 数がベースラインを超過している。

### 対処方法
1. 不要な include を削除する（前方宣言で代替できないか検討）
2. やむを得ない増加の場合は `resources/include-baseline.txt` のベースラインを更新する

## 翻訳同期チェックの警告

`check-translation-sync.sh` が警告を出す場合、`tr()` 文字列が変更されているが `.ts` ファイルが更新されていない。

### 対処方法
```bash
cmake --build build --target update_translations
```
実行後、`.ts` ファイルの未翻訳エントリに翻訳を追加する。
