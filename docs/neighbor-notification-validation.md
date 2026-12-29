# 隣人通知の本実装と再検証

競合対策①「ドングルを解放したら隣人だけを起こす」を本実装へ反映した。②の取得→compile開始を連続ロックにする変更は採用していない。既存の製品コメントはすべて維持した。

## 実装した変更

| 場所 | 変更 |
|---|---|
| includes/codexion.h | 各coderにresource_condition、simにinitial_conditionと初期化成功数を追加 |
| src/coders.c | 全員分の個別条件変数をスレッド作成前に初期化。途中失敗で成功分を破棄 |
| src/simulation.c | 初回登録用条件変数の初期化・破棄、全join後の個別条件変数の破棄、停止時の全待機先への通知 |
| src/initial_requests.c | 初回登録順・初回登録完了待ちをinitial_conditionへ変更 |
| src/action_time.c | wait_dongle_change_lockedをwait_condition_lockedへ改名し、待機先の条件変数を引数に追加 |
| src/dongle_access.c | 取得待ちは本人のresource_condition。解放時は左右の隣人へsignalし、2人なら1回にする |
| src/monitor.c | 待機ヘルパーの呼び出しを変更。モニターは引き続きsim->conditionで待つ |
| src/requests.c / src/perform_action.c | 取得成功時の要求削除と、compile開始時の不要なbroadcastを省く |

sim->conditionは開始・停止・行動時間・監視・停止待ちに使用する。条件変数はN＋2個、mutexは従来どおりN＋2個。待機する条件変数が違っても、共有状態の確認にはすべて同じsim->mutexを使う。FIFO/EDFの比較規則、要求の登録順、左右両方を取得する条件、クールダウン期限、燃え尽き境界、printfは維持する。

隣人がまだ待機に入っていなくても、共有mutex下で最新状態を確認してから待つため、状態の変化を見ずに眠る窓を作らない。通知で起きても取得できるとは限らず、従来のwhileで再確認する。クールダウン待ちは通知だけに依存せず、本人の絶対期限で起きる。

取得時の要求削除は直後にドングルを保持するため、次の人をその時点で起こす必要がない。停止時の取り消しは、停止処理が全待機先へ通知する。compile開始で燃え尽き期限が延びても、モニターは以前の期限に起きて全員を再確認できるため、compile開始ごとの通知を省く。

## 検証方法

時間測定を含むスイートは順番に実行し、他の検証を同時に走らせない。監査やSanitizerを付けた実行と通常実行の結果は区別する。

```sh
make
python3 tests/neighbor_condition_check.py
python3 tests/boundary_check.py --output /tmp/codexion-neighbor-boundary-final --repetitions 1
python3 tests/concurrency_check.py --output /tmp/codexion-neighbor-concurrency --repetitions 1
python3 tests/edf_progress_check.py --output /tmp/codexion-neighbor-edf
python3 tests/edf_progress_check.py --output /tmp/codexion-neighbor-edf-critical --case matrix-128-compile --mode plain --repetitions 70
python3 tests/edf_progress_check.py --output /tmp/codexion-neighbor-edf-mixed --case matrix-127-mixed --case matrix-128-mixed --mode plain --repetitions 20
python3 tests/time_check.py --output /tmp/codexion-neighbor-time --repetitions 3
```

既存の単体テストで手動作成していたcoderには個別条件変数の初期化・破棄を追加し、人工的にドングルを解放するテストも個別待機先へ通知するよう変更した。固定時計テストは待機先も検査する。過去のcondition_compare／contention_alternativesなどは採用前のソース構造を前提とした比較実験であり、現構成の再検証には上記を用いる。

## 通知・停止・後始末

- 通知先と実際の復帰を、1人・2人・3人・5人・円の両端で確認。2人の場合は同じ相手へのsignalが1回だけであることを検査する。
- 個別取得待ち、初回登録待ち、モニター相当の期限待ち、行動時間待ちを同時に置き、全体停止で全員が戻ってjoinできることを確認する。
- 専用5シナリオをASan／UBSanとTSanで各1回、計10シナリオ通過。各実行は15秒の外部タイムアウト付きで、停止通知が欠けた待機は正常通過できない。
- ASan／UBSan付き境界検証は失敗注入86実行、正常／停止36実行、CLI59件を通過。全10か所のcond_init失敗（共有2＋8人分）とsignalの1回目・2回目の失敗も含む。
- 引数388項目、固定時計など6つの単体／結合プログラムも通過。確保／解放台帳、条件変数・mutexの初期化／破棄、全join、終了時の保持者・要求の回収を監査する。
- TSanは意図的な競合を検出する自己テスト後、4単体／結合・50全体実行を通過。データ競合・タイムアウトを検出しなかった。
- cond_signalも含めたロック順監査30実行を通過。意図的な逆順取得の自己テストも検出した。初回の30監査後にsignal監査を追加して再実行しており、上記コマンドは追加後の構成を使用する。

生の結果は/tmp/codexion-neighbor-channels、/tmp/codexion-neighbor-boundary-final、/tmp/codexion-neighbor-concurrency、/tmp/codexion-neighbor-signal-lockのreport.jsonに保存した。

## 進行性・時間精度

EDFは基本160実行が全員達成（通常76、順位監査76、監査＋ASan／UBSan8）。2〜128人、4種類の時間配分、全時間0、100回の長時間動作、以前の4人・奇数人数の反例を含む。左右の競合要求を独立に比較する監査で、順位違反・未回収要求は検出しなかった。

以前失敗が出た条件を通常ビルドで追加反復した結果も、次の110実行すべてが達成した。初回の基本検証と合わせてEDF計270実行、燃え尽き0・検査エラー0。

| 引数（末尾はedf） | 反復 | 達成 | 燃え尽き |
|---|---:|---:|---:|
| 128 100 2 0 0 12 0 | 70 | 70 | 0 |
| 127 102 10 7 11 10 4 | 20 | 20 | 0 |
| 128 100 10 7 11 10 4 | 20 | 20 | 0 |

基本160実行は採用前に150達成・10燃え尽きだった組と同じ。追加110実行は以前の比較と条件・回数をそろえた採用後の確認であり、今回は旧版との交互実行ではない。

時間精度は通常達成30＋意図的な燃え尽き54の84実行を通過。行動時間の不足、クールダウン794サンプルの早期再取得、停止後の追加状態ログは検出しなかった。固定時計では従来の1ns境界・秒またぎなども通過した。

| 燃え尽き54実行の測定 | 最大遅延 | 10ms超過 |
|---|---:|---:|
| ログ内の整数ms時刻 | 5ms | 0 |
| printf終了直後 | 5.071ms | 0 |
| 親プロセスで受信 | 6.734ms | 0 |

遅延は既存の境界規則「期限ちょうどは許可」に従い、最後の開始＋burnout＋1msから測る。printfは従来のまま。標準出力の受信時刻は本体の出力時刻と区別する。

生の結果は/tmp/codexion-neighbor-edf、/tmp/codexion-neighbor-edf-critical、/tmp/codexion-neighbor-edf-mixed、/tmp/codexion-neighbor-timeのreport.jsonに保存した。ビルドと不要な再リンクがないこと、git diff --check、既存コメントがすべて残ることも確認した。

有限回の動作検証であり、全入力・全OS実行順の進行性や10ms精度を証明したものではない。Norm、英語README、最終構成の提出規則確認、最後のPDF照合は別の残作業として扱う。
