# Codexion 課題要件の照合結果

> この文書はNorm対応前の要件照合記録。後に本体20ファイルはNorminette 3.3.60で全件OKとなった。対応後の構成・検証は[norm-validation.md](norm-validation.md)を参照する。以下の未適合箇所・行番号は確認時点のものとして保持する。

## 判定

**基本機能は今回の検証範囲で通過したが、現状のまま提出要件をすべて満たすとは判定しない。** 主な未完了はNorm対応と提出物の整理。時間精度は最小観測版で通過した一方、詳細観測版で厳密な10msをわずかに超えたため、測定条件を区別する。

引数エラー詳細化後の現コードを対象に、要件Markdownを参照し、最後に実際の課題PDF Version 1.5の本文・必須要件・README要件も照合した。今回、実装や既存コメントを修正してはいない。文書の追記と検証を行った。

## 要件ごとの状態

| 要件 | 判定・根拠 |
|---|---|
| C、codexion、指定コンパイルフラグ | 通過。全13ソースを指定フラグでビルド |
| Makefileの必須ターゲット、不要な再リンクなし | 隔離コピーでall・clean・fclean・re・2回目のmake・ヘッダー更新による全13オブジェクト再生成を確認 |
| グローバル変数禁止・Libft禁止 | 本体src／includesではグローバル定義なし、Libft依存なし。Clang ASTとコードを照合 |
| 外部関数の許可リスト | 本体の明示的な外部関数呼び出しはすべて許可内。補足は後述 |
| 引数の個数・負数・非整数・schedulerの拒否 | ASan／UBSanで境界388項目、CLI不正53＋正常6件を再検証。詳細表示73件は直前の実装時の通過記録も参照 |
| 人数・円形配置・1人の場合 | 1〜128人の起動・停止と1人の燃え尽きを確認。1人は同じドングル参照となり2本取得を拒否 |
| コーダーごとのスレッド・独立モニター | コードと生成／join監査で確認 |
| 各ドングルのmutex・左右2本の排他取得 | コード・取得順単体テスト・ロック監査で確認 |
| FIFO／EDF・決定的な同順位・自作ヒープ | 比較規則と固定長2のヒープを確認。FIFO／EDFの通常・ASan付き計32実行も全達成、順位違反なし。取得時は左右それぞれの全競合キーを独立に監査 |
| EDFの進行性 | 基本160実行すべて全員達成、燃え尽き・検査エラー0。以前の採用後270実行も通過。全入力・全実行順の証明とは区別 |
| compile→debug→refactor、必要回数達成で停止 | 指定ログの順序・各人の開始回数と、内部の完了回数・達成人数の監査を通過 |
| クールダウン・各行動の待機時間 | 固定時計と実測で早期取得・行動時間不足を検出せず。詳細観測版でクールダウン856サンプル |
| 燃え尽き判定・全体停止 | 初回／最後の開始基準と期限ちょうど許可の採用方針を確認。意図的な燃え尽き・待機中停止を通過 |
| 燃え尽きログ10ms精度 | 最小観測54回は通過。詳細観測では30／54回が10msを最大0.044ms超過。下記参照 |
| 5種類のログ、2回の取得ログ、行の直列化 | 形式・状態順・停止後ログを検査し通過。printfはlog_mutexとsim->mutexで保護 |
| 競合・デッドロック・回収 | TSan50全体＋4単体／結合、ロック監査30、失敗注入86、通常／停止回収36を通過 |
| 英語README | ルート配置、hgodaの指定先頭行、必須5セクション、AI利用、同期例、参考資料とローカルリンクを確認 |
| Norm | **未適合。** 正式なNorminetteは未導入のため未実行。静的な確認でもヘッダー欠落・長い関数・1ファイルの関数数・コメント配置などが残る |
| 提出対象の整理 | **未完了。** tests／trialのC・ヘッダー23ファイルがGit管理されている。アプリのMakefile対象とは分けて考える必要がある |
| 説明・Recodeへの準備 | 会話上の差分理解は進行中。実行テストから本人の理解完了までは判定できない |

## 残る問題と優先順位

### 1. Norm対応

本体13個の.cとincludes/codexion.hに42ヘッダーがない。関数本体の物理行をASTの波括弧間で数えると、例えば次が長い。

| 場所 | 開始行 | 本体の物理行数 |
|---|---:|---:|
| src/coders.c: init_coders | 27 | 42 |
| src/config.c: parse_config_with_issue | 73 | 33 |
| src/dongle_access.c: try_take_dongles | 15 | 43 |
| src/dongle_access.c: take_dongles | 61 | 50 |
| src/simulation.c: init_sim | 5 | 49 |

src/coders.cとsrc/dongle_access.cにはそれぞれ6関数ある。関数内の学習用コメント、長い行、構造体フィールドの整列なども整理対象。

これは正式なNorminetteのエラー一覧ではない。コメントを含む物理行の集計であり、正式な行数判定や全規則の検査とは区別する。最終的には公式Norminetteを使って全提出ファイルを通す必要がある。既存コメントの維持指示があるため、今回は削除・移動・分割を行っていない。

### 2. tests／trialと提出物の分離

Git管理中のtests／trialには、テスト用グローバル変数、assert、pthread_mutex_trylockなど本体とは別の関数・書式が存在する。意図的に競合するtrial/broken.cも含む。これらはアプリのビルド対象ではないが、提出リポジトリ内のCファイルとして残っている。

「本体が許可関数とNormを守る」と「提出リポジトリ全体が評価対象として適切」は別の確認になる。開発用テストは保存しつつ、提出用のブランチ／構成で含めるファイルを整理する必要がある。今回ファイル削除やGit操作はしていない。

### 3. 時間精度の判定

| 測定 | 実行数 | ログ内最大遅延 | printf完了最大遅延 | 親での受信最大遅延 |
|---|---:|---:|---:|---:|
| 詳細観測（通常30＋燃え尽き54） | 84 | 10ms | 10.044ms | 11.516ms |
| 最小観測（意図的な燃え尽きのみ） | 54 | 5ms | 未計測 | 6.338ms |

詳細観測版は行動・取得・解放・printf周辺にも計測を加える。最小観測版は開始／終了時のメタデータのみを取得し、通常の待機・ログ処理への置換はしない。printf完了時刻を測っていない版の値を0msと解釈しない。

詳細版では厳密な10ms判定でprintf・受信とも30件が超過。最小版ではログ内・受信とも超過0。課題はOS／ハードウェアによる最小限の許容を認めるが、具体的な許容幅は指定していない。したがって、今回の観測から本体が必ず要件違反だとは断定せず、常に10ms以内を保証できたとも判定しない。前回の「超過なし」は以前の測定結果として保持する。

遅延は採用している整数msの境界規則に従い、最後のcompile開始＋burnout＋1msから測っている。受信遅延は本体の出力処理とは別に扱う。今回、printfやモニターの実装は変更していない。

## 静的確認の補足

Clang ASTで本体の関数定義・グローバル変数・外部呼び出しを確認した。ソースで明示的に呼んでいる外部関数は課題の許可内だった。nmには_memcpyも現れたが、configとsimulationの構造体代入からコンパイラが生成した呼び出しであり、ソースに独自のmemcpy呼び出しはない。スタック保護やstderr参照などのランタイムシンボルも、ユーザー定義グローバルとは区別した。

共有資源を介した通知として、ドングル解放時に隣人の条件変数を起こす。相手の行動関数を呼んだり、相手の燃え尽きを見て自分の行動を変える仕組みではない。PDFの「コーダー同士は通信しない」というモデルは、共有ドングルの状態通知と区別して説明する。

Makefile検証のヘッダー更新は、macOSのMake 3.81の秒単位比較を考慮して1秒以上空けた。最初の短い間隔での試験が再ビルドされなかったことを、依存関係の不具合と扱ってはいない。

## 再現方法と結果保存先

```sh
python3 tests/boundary_check.py --output /tmp/codexion-requirements-boundary --repetitions 1
python3 tests/concurrency_check.py --output /tmp/codexion-requirements-concurrency --repetitions 1
python3 tests/edf_progress_check.py --output /tmp/codexion-requirements-edf
python3 tests/time_check.py --output /tmp/codexion-requirements-time --repetitions 3
python3 tests/time_check.py --output /tmp/codexion-requirements-time-minimal --metadata-only --repetitions 3
python3 tests/scheduler_check.py --output /tmp/codexion-requirements-scheduler --repetitions 1
```

時間測定を含むスイートは並行実行しない。今回、境界検証とTSanは並行実行し、その終了後にEDF・時間・最小観測を順番に実行した。

- 各スイートの詳細は対応する/tmpディレクトリのreport.json。
- 静的監査は/tmp/codexion-requirements-static/source-audit.jsonとreadme-submission.json。
- 隔離コピーのMakefile検証は/tmp/codexion-requirements-build/report.json。本体ソースや実行環境へのNorminette導入は行っていない。
- 実際のPDFはsubjects/Codexion/en.subject (1).pdf。テキストと必須／READMEページの画像を確認した。抽出・確認用画像は/tmpへ保存した。

PDFとの今回の照合後も、Norm対応などでコード構成を変えたら、提出直前に最終構成と要件を再確認する。
