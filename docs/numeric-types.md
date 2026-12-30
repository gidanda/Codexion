# 数値型の役割と再検証

設定値と時間の長さをintへ統一し、時刻・期限・要求順は従来の型を維持する。

| 用途 | 型 |
|---|---|
| 人数、必要回数、設定の時間5項目 | int |
| 引数変換のmax・result・出力先・values配列 | int |
| get_action_timing／perform_actionのduration_ms | int |
| シミュレーション開始時刻・最終compile開始時刻・現在時刻 | long long |
| 燃え尽き期限・要求に保存する期限 | long long |
| 要求順の通し番号 | unsigned long long |
| 正確な待機・クールダウン期限 | struct timespec |
| 配列のバイト数 | size_t |

入力許容範囲は0〜INT_MAXのまま。人数は1以上。数値変換は桁を追加する前に上限を確認するため、intで蓄積しても不正な巨大文字列による符号付き桁あふれを起こさない。成功時だけ値を代入する。

時刻を整数msへ直す式は(long long)tv_sec * 1000を維持し、掛け算の前に型を広げる。燃え尽き期限はlong longの基準時刻へintの期間を足すので、long longとして計算される。

get_action_timingは期間を秒と余りのmsへ分けてtimespecへ足す。余りの変換は最大999 * 1000000 = 999000000で、32ビットintに収まる。tv_nsecとの加算も最大1998999999で収まり、1秒の繰り上げを行う。INT_MAX * 1000000をintで計算する方式にはしていない。テスト計測で期間全体をナノ秒へ変える箇所は1000000LLを使い、広い型で計算する。

期間がintの関数へINT_MAXより大きい値を渡す単体テストは撤去し、その上限拒否はCLI／数値変換テストで確認する。関数内部では負の期間を拒否する。固定時計テストではINT_MIN・-1、0〜INT_MAX、秒またぎ、大きい現在時刻、INT_MAXの期間を足した燃え尽き期限を確認する。

## 検証

- Norminette 3.3.60：本体17C＋1ヘッダー、全18ファイルOK。
- ASan／UBSan：解析境界388項目、失敗注入86、通常／停止後回収36、CLI59と固定時計など6単体／結合プログラムを通過。
- TSan：4単体／結合・50全体実行を通過。意図的な競合の検出器自己テストと、ロック順監査30も通過。
- 追加した大きな燃え尽き期限（2147483648000＋INT_MAX）の境界テストも通過。通常30実行、クールダウン776サンプルで行動時間不足・早期取得なし。

```sh
python3 tests/boundary_check.py --output /tmp/codexion-int-duration-boundary --repetitions 1
python3 tests/concurrency_check.py --output /tmp/codexion-int-duration-concurrency --repetitions 1
python3 tests/time_check.py --output /tmp/codexion-int-duration-time --cooldown-only --repetitions 3
```

今回の実測は通常動作と早期終了しない待機の確認。以前から保留している燃え尽きログの10ms精度を解決したと扱わない。
