# writeによるログ出力と遅延の再検証

**この方式は現在採用していない。** ユーザーの指示により、説明・保守のしやすさを優先してprintfへ戻した。src/log.cとwrite専用テストも削除済み。以下は試行時点の実装・検証記録であり、現在の構成やそのまま実行可能な手順を示すものではない。現方針は[設計判断ログ第17節](design-decisions.md#17-説明保守のしやすさを優先してprintfへ戻す)を参照。

## 結果

ユーザーの指示により、全5種類のシミュレーションログをprintfからwriteへ統一した。既存コメントはすべて維持した。

変更後の燃え尽き900実行では、ログ内時刻・stdout受信時刻とも10ms超過はなかった。うち360実行で直接測ったログ出力処理の完了は最大5.075ms遅延、最小限の計測での540実行ではstdout受信の最大遅延は6.239msだった。

通常達成30実行、ログのASan／UBSan付き単体検証、TSan付き50全体実行・4単体／結合テスト、独立したロック順監査30実行も通過した。モニターの待機方式は今回変更していない。

## 実装

src/log.cのlog_message_lockedに行の整形と出力をまとめた。呼び出し元はsim->mutexを取得済みとし、時刻・ID・メッセージ・改行をローカルな96バイトの配列へ組み立てる。整数は自前で10進文字列へ変換する。動的なメモリ確保や許可関数にない整形関数は使用しない。

1行の全書き込みが終わるまでlog_mutexを保持する。通常はwriteが1回で完了し、部分書き込みなら残りだけを続けて書く。EINTRは再試行し、その他の失敗または0バイトの書き込みはエラー停止する。行が長すぎる場合は書き込み前にエラー停止する。log_mutexを解放してからstop_sim_lockedを呼ぶ。

perform_action.cの3行動、dongle_access.cの取得ログ2行、monitor.cの燃え尽きログがこの関数を使う。各取得ログの間もsim->mutexは保持されているため、正常時に別コーダーのログが割り込むことはない。取得後のログが失敗した場合も、取得成功の戻り値を維持し、compile_codeが保持したドングルを解放する経路を通る。

printfのユーザー空間のバッファを経由せず、各行をwriteへ渡す。write自体の所要時間や、親側のスケジューリング・読み取りの遅れは残るため、受信時刻をモニターの起床時刻とは同一視しない。

## 遅延の比較

変更前は[追加1380実行の記録](monitor-wait-validation.md)、変更後は今回の結果。前後で同じ引数・反復数を使った。時間計測はSanitizerなしで、バッチは並行実行せず順番に実行した。

遅延の基準は従来どおり、最終コンパイル開始時刻（初回はシミュレーション開始時刻）＋燃え尽き時間＋1ms。表示時刻の定義・期限ちょうどを許可する規則は変更していない。

| 観測内容 | 変更前printf | 変更後write |
|---|---:|---:|
| 最小観測540実行：ログ内時刻の最大遅延 | 9ms | 5ms |
| 最小観測540実行：stdout受信の最大遅延 | 58.197ms | 6.239ms |
| 最小観測540実行：stdout受信の10ms超過 | 2回 | 0回 |
| 詳細観測360実行：ログ内時刻の最大遅延 | 6ms | 5ms |
| 詳細観測360実行：出力処理完了の最大遅延 | 8.618ms | 5.075ms |
| 詳細観測360実行：stdout受信の最大遅延 | 8.993ms | 5.289ms |
| 詳細観測360実行：出力完了／受信の10ms超過 | 0回／0回 | 0回／0回 |

9種類の燃え尽き設定をFIFO／EDFで、最小観測は各30回、詳細観測は各20回実行した。1人、compile/debug/refactor/クールダウン中、燃え尽き時間0、16・64・128人を含む。

出力計測は、以前のmonitor内printfへのラッパーから、monitorが呼ぶlog_message_lockedへのラッパーへ変更した。今回の「出力処理完了」は整形・log_mutex取得・全write・unlockが終わって関数が戻った直後であり、以前のprintf終了直後とは観測位置に小さな違いがある。report.jsonのprint_delay_ms・print_samplesなどの既存キーは比較用に維持し、今回の詳細レポートにはlog_output: writeを記録した。最小観測では出力完了時刻を直接測らない。

今回の範囲では改善が見えるが、OSの実行タイミングも変動するため、最大値の差をすべてバッファリング解消の効果とは断定しない。以前の13msのログ内遅延を完全に防止したという保証ではない。

## 回帰検証

- tests/log_test.c：全5形式、時刻0、LLONG_MAX／LLONG_MIN、IDのINT_MAX、部分書き込み、部分書き込み中のEINTR、0バイト書き込み、EIO、途中失敗、長すぎる行をASan／UBSan付きで検証。全書き込み中のsim／log両mutexの保持と、終了時のlog_mutex解放も確認した。
- tests/time_check.py：固定時計の期限計算・境界・クールダウンを確認。通常達成30実行では完了行動1079件・ドングル再利用696件を観測し、形式・行動順・回数達成・早期取得なしを確認した。
- tests/monitor_wait_check.py：計測先変更後の24実行を確認。nativeの待機復帰は最大5.027ms、比較版の待機復帰は最大5.024ms。比較版の共有mutex取得は中央値0.001ms、最大0.513ms。数msの待機復帰遅延そのものは残っている。
- tests/concurrency_check.py：TSan付き4単体／結合テスト、50全体実行、独立ロック順監査30実行を通過。意図的な競合・ロック逆順の自己テストも通過した。
- makeによるビルドと、変更なしでの再リンク不要を確認。変更前に保存したソースと照合し、既存のC／ヘッダー内コメントがすべて残ることを確認した。

## 再実行

```sh
python3 tests/log_check.py
python3 tests/time_check.py --metadata-only --repetitions 30 \
    --output /tmp/codexion-write-metadata30
python3 tests/time_check.py --burnout-only --repetitions 20 \
    --output /tmp/codexion-write-burnout20
python3 tests/time_check.py --cooldown-only --repetitions 3 \
    --output /tmp/codexion-write-normal3
python3 tests/monitor_wait_check.py --repetitions 1 \
    --output /tmp/codexion-write-monitor-smoke
python3 tests/concurrency_check.py --repetitions 1 \
    --output /tmp/codexion-write-concurrency
```

時間計測とSanitizerの負荷試験を同時に走らせない。各出力先のreport.jsonと個別ログに観測値を保存する。

今回のwriteへの統一・検証は完了。待機方法の追加変更は未採用とし、さらに対策するかは今回の検証範囲と残る要件確認を踏まえて判断する。
