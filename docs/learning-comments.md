# Norm対応前の学習コメント

Norm対応前のコメントを保存した記録。関数内から外へ移した学習用コメントは、その後ユーザーの指示でソースから削除した。この文書は当時の控えとして保持する。

## src/action_time.c

```c
//限界値チェック
//現在時刻をまずdeadlineへ保存
//現在時刻をmsに変換して保存
//行動時間を足して行動終了予定時刻を取得
//くりあがり処理
/* Caller must hold sim->mutex; cond_wait releases it while sleeping. */
//ETIMEOUTなら期限まで待った、0なら通知で起きた、それ以外はエラー
//0の場合returnしないでループする
/* Caller holds sim->mutex and no dongle mutex. Recheck after each wake. */
/* Caller holds sim->mutex; return with it held after global stop. */
```

## src/actions.c

```c
//要求コンパイル回数より少ない場合、コンパイル回数を増やす
//要求コンパイル回数を満たした場合、達成人数を増やす
//要求コンパイル済み人数を満たした場合、停止
//続行できるかを確認し、ロック解除
//コーダーの行動ループ
//ループの中断、再開を組み合わせてコーダーの交代
```

## src/coders.c

```c
//(size_t)-1はその型の最大値
//それを'構造体1個のサイズ × 人数'が超えないか確認
//idを各コーダーに付与
//人数分のスレッドを立ち上げ
//人数分のスレッドをjoin
//配列確保
//コーダースレッド立ち上げ、成功人数を返す
//コーダー人数分のjoin実行。失敗したら0を返す
```

## src/config.c

```c
//不正入力を検知
//ゼロ検知
//文字列を数値に変換
//上限値を超えないか検知
//保存先に結果を保存
//数値引数処理をまとめて実行
//不正入力検知
//数値引数処理をし、コーダー人数の下限をチェック
//スケジューラーチェック
//保存先に保存
```

## src/dongle_access.c

```c
/* Caller holds sim->mutex. No ownership is changed unless both are ready. */
//利用可能時刻取得
//時刻条件満たしてたら保持者id更新
//taken=0:まだ取得できない、1:両方取得できた、-1:エラー
/* Caller holds sim->mutex; only adjacent coders share these dongles. */
```

## src/dongles.c

```c
//ドングルの各値の初期化、採番
/* Caller holds sim->mutex; the two dongles must be distinct. */
/* Release in reverse ID order, before sleeping on sim->condition. */
```

## src/heap.c

```c
/* Stored requests must remain alive and their keys unchanged until removed. */
/* Caller provides synchronization and uses one policy for the heap lifetime. */
/* At capacity two, removal leaves at most one item, so no sift is needed. */
```

## src/initial_requests.c

```c
/* Odd rings leave the last coder until both non-adjacent groups register. */
/* The comment above records the earlier trial; all odds now precede evens. */
/* Caller holds sim->mutex and no dongle mutex while waiting. */
```

## src/monitor.c

```c
/* All deadline helpers are called with sim->mutex held. */
```

## src/perform_action.c

```c
//stateが既定のものに含まれるか確認
//停止していなければ現在時刻と終了時刻を計算
//失敗した場合停止
//state、時刻更新
//ログ出力
//durationが0なら何もしない。0以外なら実際に待つ
```

## src/requests.c

```c
/* Check before changing keys that may already be referenced by either heap. */
/* Caller holds sim->mutex and both distinct dongle mutexes. */
/* Caller holds sim->mutex. This function neither stops nor acquires dongles. */
/* Caller holds sim->mutex and the relevant dongle mutexes. */
/* Caller holds sim->mutex and both distinct dongle mutexes. */
```

## src/simulation.c

```c
//起こされた時に条件が変わっていないか確認するためのループ
//開始も停止もされてない（まだ始まってないだけ）の時
/* Caller must hold sim->mutex. */
```
