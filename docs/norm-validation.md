# Norm対応と回帰検証

## 対応範囲

本体のsrc配下17個のCファイルとincludes/codexion.h、計18ファイルをNorminette 3.3.60で検査し、全件OK。Makefileのビルド対象と一致する範囲を対象とする。開発用tests／trialの提出対象整理は別タスクとして残す。

```sh
norminette src includes
```

未導入の環境では、uvがあれば次のように版を指定して実行できる。

```sh
uv tool run --from norminette==3.3.60 norminette src includes
```

今回の実行環境にはuv経由でNorminetteを取得した。コンパクト化後の検査結果は/tmp/codexion-compact-norm.txt、初回Norm対応後の結果は/tmp/codexion-norm-final.txt、対応前の結果とソースの控えは/tmp/codexion-norm-beforeに保存した。

## 変更

- hgodaの42ヘッダーを追加し、宣言・継続行・構造体フィールド・プロトタイプの整列を修正。
- 関数内の学習コメントを関数外のブロックコメントへ移動。元の説明文は本体内に残し、元のコメント表記も[learning-comments.md](learning-comments.md)へ保存。
- 長い処理を役割別の補助関数へ分け、各関数25行以内・各ファイル5関数以内へ整理。
- Makefileへ分割先を追加。テストのソース一覧はtests/build_support.pyでMakefileから取得するようにした。
- ロック取得順・条件変数の分担・FIFO／EDFの比較規則・初回登録順・入力許容範囲・ログ形式・時間境界規則は維持する。②の連続ロックは追加していない。

| 新規ファイル | 移した役割 |
|---|---|
| src/config_numbers.c（後に統合） | 詳細エラーの撤回後、config.cへ統合 |
| src/coder_init.c | コーダー配列・各要素・個別条件変数の初期化 |
| src/sim_init.c | シミュレーションの初期値・同期資源の初期化と失敗時の巻き戻し |
| src/dongle_wait.c（後に統合） | 資源待機は取得ループ内、要求取消はdongle_release.cへ統合 |
| src/dongle_release.c | 保持者解除・クールダウン設定・隣人通知・停止時の要求取消 |
| src/monitor_state.c | 最短期限の選択、compile開始可否、全員達成時の停止判断 |

既存ファイルでも、設定の保存、単一コーダーの初期値設定、配列確保、スレッドのjoinと終了処理、取得条件成立時の保持者更新、燃え尽きログなどを補助関数へ整理した。

取得ログの時刻は、同じget_action_timing(0)が取得したtimespecから元と同じ式で整数msを取り出す。新しい現在時刻を取得し直す方式にはしていない。malloc・各同期初期化・スレッド生成の順序も維持し、既存の失敗注入位置で回収を再検証する。

## 回帰検証

- ASan／UBSan：解析境界388項目、詳細エラー表示73件、正常CLI6件を通過。
- ASan／UBSan：失敗注入86実行、通常／停止後の回収36実行、不正／正常CLI59件を通過。固定時計など6単体／結合プログラムも通過。
- TSan：意図的な競合の自己テストを検出後、4単体／結合・50全体実行を通過。ロック順監査30実行も通過。
- 隣人通知・2人での重複抑制・全待機先からの停止：5シナリオをASan／UBSanとTSanで各1回通過。
- 学習用コメントの本文が本体内にすべて残ることを機械的に確認。

- FIFO／EDFの順位監査は通常・ASan付き32実行で全達成、順位違反なし。
- EDFは通常版76実行すべて達成。分割先への観測を修正した監査76・ASan／UBSan付き8実行も全達成。計160実行で燃え尽き・検査エラー0。
- 集約結果は/tmp/codexion-norm-summary.json。初回の通常版76件と、修正後の監査84件を集計し、不完全だった初回監査は除外する。

- 19ソースの最終Makefile検証を隔離コピーで実施。all・不要な再リンクなし・ヘッダー依存による19オブジェクト再生成・clean・fclean・reを通過。結果は/tmp/codexion-norm-build/report.json。
- 既存コメント63件の本文を本体内で保持していることを確認。Normの終了コード0・20件のOK、およびgit diff --checkも最終確認した。

### 時間精度（別途保留）

固定時計、行動時間、クールダウンは通過し、詳細観測の780サンプルで早期取得なし。一方、燃え尽きログの厳密な10ms検査は次のとおり未解決。

| 観測 | 実行数 | ログ内最大遅延 | printf完了最大遅延 | 受信最大遅延 | 10ms超過 |
|---|---:|---:|---:|---:|---|
| 詳細観測 | 通常30＋燃え尽き54 | 10ms | 10.050ms | 11.700ms | printf・受信とも34／54 |
| 最小観測 | 燃え尽き54 | 10ms | 未計測 | 11.471ms | 受信37／54 |

最小観測でprintf完了時刻は測定していない。受信時間と本体の出力処理完了時刻を混同しない。

Norm対応前の控えと対応後を、1人・128人の2設定で交互に各12回比較した。対応前もログ内最大10ms・受信最大11.486ms、対応後はログ内最大10ms・受信最大11.622msで、どちらにも遅延が再現した。Norm対応によって初めて発生した問題とは断定できず、この小さな比較から改善／悪化率も判断しない。OSだけが原因と証明したわけでもない。今回、時間精度のための実装変更は加えていない。

結果は/tmp/codexion-norm-time、/tmp/codexion-norm-time-minimal、/tmp/codexion-norm-time-comparisonのreport.json。課題の最小許容差は数値未指定であり、Norm通過と10msの保証を分ける。

分割に伴い、停止時の要求削除がdongle_wait.cへ移動した。最初のEDF監査ではこの分割先への観測設定が不足し、実際の回収済み要求が監査ログ上で残るエラーになった。資源台帳の検査では回収済みを確認し、監査フックを取得側と取り消し側の両方へ適用するよう修正し、監査84件の再検証を通過した。初回の不完全な監査結果を製品の進行性評価や最終通過件数には混ぜず、正常に実行された通常版76件のみ使用する。

## 残る作業

- 今回の分割差分を本人が確認する。
- tests／trialを含む開発用ファイルの提出上の扱いを整理する。
- 提出対象を確定した後、その全C／ヘッダーへNormを実行する。
- 時間精度は観測条件やOS負荷と分けて判断し、Norm通過を時間精度保証と読み替えない。
- 最終提出構成でREADMEと実際のPDFを再照合する。

## 検証コマンド

```sh
python3 tests/boundary_check.py --output /tmp/codexion-norm-boundary --repetitions 1
python3 tests/concurrency_check.py --output /tmp/codexion-norm-concurrency --repetitions 1
python3 tests/neighbor_condition_check.py --output /tmp/codexion-norm-channels
python3 tests/scheduler_check.py --output /tmp/codexion-norm-scheduler --repetitions 1
python3 tests/edf_progress_check.py --output /tmp/codexion-norm-edf-current
python3 tests/time_check.py --output /tmp/codexion-norm-time --repetitions 3
```

各スイートのreport.jsonは対応する/tmpディレクトリに保存する。EDFの今回の修正後監査結果は/tmp/codexion-norm-edf-auditと/tmp/codexion-norm-edf-asanに分かれている。上記の現行コマンドは通常版と修正済み監査をまとめて実行できる。

## 可読性を保ったコンパクト化

Norm対応直後の20ファイルから本体19ファイルへ整理した。allocate_codersをinit_codersへ戻し、短い待機期限の選択をwait_for_dongles内へ戻した。どちらも25行以内で流れをまとめて読める。残るcancel_request_lockedをdongle_release.cへ移し、ドングル／要求の解放としてまとめ、dongle_wait.cを削除した。

補助関数2つ・ヘッダーの公開宣言1つ・Cファイル1つを減らした。元のコメント本文、初期化・ロック順、待機条件と停止時の回収は維持する。Norminette 3.3.60で本体19ファイルすべてOK。

コンパクト化後は、ASan／UBSan付き境界388項目・失敗注入86・回収36・CLI59、TSan4単体／結合＋50全体実行、ロック監査30、FIFO／EDF順序検査32を通過。既存コメントの本文保持、ビルド、不要な再リンクなし、git diff --checkも確認した。結果は/tmp/codexion-compact-boundary、/tmp/codexion-compact-concurrency、/tmp/codexion-compact-schedulerのreport.json。待機条件や時間計算の規則は変えておらず、時間精度の保留判断は引き継ぐ。

## 共通の引数エラー表示へ復元

ユーザーの指示で詳細エラー方式を撤回。enum・issue構造体・詳細API・表示用補助関数と専用テストを削除し、数値変換はconfig.cへ戻した。本体17C＋1ヘッダーの18ファイルがNormを通過する。入力許容規則と既存コメント本文は維持。直前までの詳細エラー検証件数は当時の記録として保持する。

復元後はASan／UBSan付き解析境界388項目、失敗注入86実行、通常／停止後回収36実行、CLI59件と固定時計など6単体／結合プログラムが通過。共通メッセージを検証し、Normは終了コード0・18件OK。既存コメント本文とgit diff --checkも確認。結果は/tmp/codexion-simple-errors-boundary/report.json。
