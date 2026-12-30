# Codexion ドキュメント案内

日常の仕様確認には、PDFから作成したMarkdownを参照する。実際のPDFとの照合は、提出前の最終確認で行う。

## 最初に読むもの

| 確認したいこと | 文書 |
|---|---|
| プロジェクト概要・ビルド・実行方法・同期設計 | [提出用の英語README](../README.md) |
| Norm対応後の構成・検証 | [norm-validation.md](norm-validation.md) |
| 数値型の役割と検証 | [numeric-types.md](numeric-types.md) |
| 元の学習コメント | [learning-comments.md](learning-comments.md) |
| Norm対応前のPDF要件チェック | [requirements-audit.md](requirements-audit.md) |
| 現在の進捗と残作業 | [tasks.md](tasks.md) |
| 課題の要件 | [requirements-ja.md](requirements-ja.md) |
| 課題本文の原文・翻訳 | [英語原文](subject-en.md) / [日本語訳](subject-ja.md) |
| 採用した設計とその理由 | [design-decisions.md](design-decisions.md) |
| 隣人通知を採用した現在の構成と再検証 | [neighbor-notification-validation.md](neighbor-notification-validation.md) |

## 現在の状態

隣人通知①を本実装へ反映済み。条件変数は状態用・初回登録用・各coderの資源用に分け、ドングル解放時は隣人だけにsignalし、全体停止時はすべての待機先を起こす。取得からcompile開始までの連続ロック②は採用していない。

採用直後のEDF270実行は全員達成。その後の要件照合でもEDF160・FIFO／EDF32・TSan50全体実行などが通過した。一方、最新の詳細観測版ではprintf完了最大10.044ms、最小観測版では受信最大6.338msとなった。その後、本体18ファイルはNorminette 3.3.60で全件OKとなった。tests／trialの提出上の整理は未完了。Norm対応後の状態は[norm-validation.md](norm-validation.md)、時間測定の経緯は[requirements-audit.md](requirements-audit.md)を参照する。

英語READMEは現在の実装に合わせて作成済み。残る主な作業は差分の理解確認、Norm・提出規則、最終構成の確認とPDF照合。進捗はtasks.mdを更新する。

## 検証の経緯を調べるもの

以下は以前の構成の検証や比較実験も含む。各文書の対象時点を確認し、現在の状態は採用後の報告を優先する。採用前の比較用フックは旧ソース構造を前提とするため、現ソースに対する回帰検証には採用後報告のコマンドを使う。

| 話題 | 文書 |
|---|---|
| FIFO／EDFの順位、初回登録順の改善 | [scheduler-validation.md](scheduler-validation.md) |
| 大人数のEDFで見つかった進行遅延 | [edf-progress-final.md](edf-progress-final.md) |
| 条件変数1個と2個の比較 | [condition-comparison.md](condition-comparison.md) |
| 残る燃え尽きの遅延箇所の調査 | [condition-delay-validation.md](condition-delay-validation.md) |
| 隣人通知①と連続ロック②の単独比較 | [contention-alternatives.md](contention-alternatives.md) |
| 競合・ロック順・停止の検証 | [concurrency-validation.md](concurrency-validation.md) |
| 入力境界・失敗注入・後始末 | [boundary-validation.md](boundary-validation.md) |
| 時間精度・クールダウンの修正 | [timing-validation.md](timing-validation.md) |
| モニターの待機復帰とmutex取得の切り分け | [monitor-wait-validation.md](monitor-wait-validation.md) |
| 撤回したwrite出力の試行 | [write-log-validation.md](write-log-validation.md) |

## 更新する場所

- 設計判断が変わったら、design-decisions.mdと英語READMEの該当説明を更新する。
- 実装・検証・理解確認が進んだら、tasks.mdを更新する。実装完了と理解確認は分けて扱う。
- 検証記録には、対象の構成・条件・結果・限界を記す。以前の失敗や撤回した試行を、現在の結果と混ぜない。

引数エラーの詳細表示は後に撤回し、現在は共通のエラーとUsage・入力ルールを表示する。関連する型・API・専用テストとconfig_numbers.cは削除し、解析をconfig.cへ統合した。
