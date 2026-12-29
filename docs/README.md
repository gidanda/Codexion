# Codexion ドキュメント案内

日常の仕様確認には、PDFから作成したMarkdownを参照する。実際のPDFとの照合は、提出前の最終確認で行う。

## 最初に読むもの

| 確認したいこと | 文書 |
|---|---|
| プロジェクト概要・ビルド・実行方法・同期設計 | [提出用の英語README](../README.md) |
| 現在の進捗と残作業 | [tasks.md](tasks.md) |
| 課題の要件 | [requirements-ja.md](requirements-ja.md) |
| 課題本文の原文・翻訳 | [英語原文](subject-en.md) / [日本語訳](subject-ja.md) |
| 採用した設計とその理由 | [design-decisions.md](design-decisions.md) |
| 隣人通知を採用した現在の構成と再検証 | [neighbor-notification-validation.md](neighbor-notification-validation.md) |

## 現在の状態

隣人通知①を本実装へ反映済み。条件変数は状態用・初回登録用・各coderの資源用に分け、ドングル解放時は隣人だけにsignalし、全体停止時はすべての待機先を起こす。取得からcompile開始までの連続ロック②は採用していない。

採用後のEDF270実行は全員達成。時間精度84実行では早期取得・10ms超過なし。競合、ロック順、停止、途中失敗時の回収も検証済み。有限回の結果であり、全環境での保証とは区別する。測定条件・生の結果の保存先・再現コマンドは上記の採用後検証報告にまとめてある。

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
