[English](README.md) | **日本語** | [简体中文](README.zh-CN.md)

> [README.md](README.md)（英語版が原文）の翻訳です。

# jww-tools

`jww2dxf` は [Jw_cad](https://www.jwcad.net/) の図面（`.jww`、図形登録の `.jws`）を DXF に変換します。
FreeCAD・LibreCAD・QCAD などの無料の CAD で Jw_cad の図面を開けるようにするためのものです。
Jw_cad は日本で広く使われている無料の 2D CAD で、会社の図面の多くが `.jww` ですが、ほかのソフトでは開けません。
逆向き（DXF から `.jww`）は `dxf2jww` です。

依存ライブラリの無い小さな C++17 のプログラムです（Windows・Linux とも実行ファイル 1 つ）。
読み取り部分は、Jw_cad の作者が公開している「Jw_cadのデータ形式」と MFC の `CArchive` の保存形式から書きました。
Jw_cad 自身の DXF 出力と、図形ごとに突き合わせて確かめています。

[freecad-ja-unified](https://github.com/monyuonyu/freecad-ja-unified)（日本語化した FreeCAD）に同梱していて、`.jww` をそのまま開けます。

## ダウンロード

**最新版: [Releases の Latest](https://github.com/monyuonyu/jww-tools/releases/latest)**（前の版は [Releases](https://github.com/monyuonyu/jww-tools/releases) の一覧に）。Windows 用と Linux 用の実行ファイルがあります
（どちらもファイル 1 つ。Windows 版は署名していないので、SmartScreen の警告が出ることがあります）。

## 使い方

```
jww2dxf 図面.jww                 # 図面.dxf を書く（DXF R2000、文字は Shift_JIS）
jww2dxf 図面.jww 出力.dxf --utf8  # DXF R2007、文字は UTF-8
jww2dxf --json 図面.jww          # 読んだ内容を全部 JSON で出す
jww2dxf --rewrite 図面.jww 写し.jww   # 読んで書き戻す（1 バイトも違わない）
dxf2jww 図面.dxf                 # 図面.jww を書く（下の「DXF から Jw_cad へ」）
```

| オプション | |
|---|---|
| `--r12` / `--r2000` / `--utf8` | DXF R12（AC1009）／R2000（AC1015、既定）／R2007（AC1021、UTF-8） |
| `--explode` | ブロックを分解して書く（`INSERT` を使わない） |
| `--explode-dims` | 寸法図形を `DIMENSION` でなく線と文字で書く（Jw_cad 自身の書き出しと同じ） |
| `--hatch` | ソリッドを `SOLID` の小片でなく `HATCH` で書く |
| `--group-scale` | レイヤグループごとに、それぞれの縮尺で実寸にする（既定は Jw_cad と同じく、全部を書込レイヤグループの縮尺で） |
| `--center` | Jw_cad の原点（用紙の中心）のままにする（既定は Jw_cad と同じく、用紙の左下が (0,0)） |
| `--paper` | 用紙上の mm のまま（縮尺をかけない） |
| `--text-factor F` | DXF の文字の高さ = Jw_cad の文字の高さ × F（既定 1。Jw_cad 自身の出力は 0.83） |
| `--no-temp` | 仮点を書かない |
| `--no-images` | 画像（`IMAGE`）を書かない |
| `--check`（`--warn-overlaps` でも可） | 重なった線・二重の線などを標準エラーに出す（下を参照） |
| `--strict` | `--check` と一緒に使い、見つかったら終了コード 4 |
| `--tol MM` | `--check` と `--merge-collinear` の許容差。DXF 上の mm（既定は図面の大きさの 100 万分の 1、最小 0.0001） |
| `--merge-collinear` | 一直線上で重なる・つながる線を 1 本にして書く（下を参照） |
| `--json-full` | `--json` に加えて、ヘッダの全部の値・クラスのスキーマなど、書き戻しのために持っているものも出す |
| `--rewrite 入力 出力` | DXF でなく `.jww`／`.jws` として書き戻す。手元の図面はすべて 1 バイトも違わずに戻る |
| `-q` | 警告を出さない |

終了コード：0 = 変換できた、1 = 読めない、3 = 図形の並びを最後まで読めなかった（読めたところまでは DXF にある）、
4 = `--strict` で、二重の線や重なりが見つかった（DXF は普通に書く）。

### 二重の線・重なった線

Jw_cad の図面では、外形線が細切れになっていたり、二重に引かれていたりすることがよくあり、変換した図面を編集するときに邪魔になります。
`--check` を付けると、それを標準エラーに出します（DXF は変わりません）：

```
$ jww2dxf --check 平面図.jww
jww2dxf: 平面図.jww: check: 10948 lines, 23 circles/arcs; tolerance 0.0142547 mm (coordinates as in the DXF)
jww2dxf: 平面図.jww: duplicate lines: 83 groups (47 on one layer, 36 across layers)
    #13 #34 [01_平面図_柱・壁][06_平面図_ハッチ] (2330, 2009.848481)-(2430, 2009.848481)
    ...
jww2dxf: 平面図.jww: overlapping collinear lines: 250 pairs (36 on one layer, 214 across layers)
    #35 #67 [06_平面図_ハッチ][01_平面図_柱・壁] overlap (3240, 2009.848481)-(4250, 2009.848481)
    ...
jww2dxf: 平面図.jww: collinear lines touching end to end (info: could be one line): 176 pairs (64 on one layer, 112 across layers)
jww2dxf: 平面図.jww: check total: duplicate-lines 83, overlapping-lines 250, duplicate-circles 0, duplicate-arcs 0, touching-lines 176
```

- **duplicate lines（二重の線）**：両端が（許容差の中で）同じ。向きが逆でも
- **overlapping collinear lines（重なった線）**：一直線上にあって、許容差より長く重なっている（片方がもう片方に含まれる場合も）
- **duplicate circles/ellipses・duplicate arcs（二重の円・円弧）**：中心・半径・形と、円弧なら両端も同じ
- **check total**：最後の 1 行に、種類ごとの数をいつも同じ並びで出す（`grep "check total"` で複数の図面を並べて比べられる）
- **touching（つながった線、参考）**：一直線上で端と端がつながっていて、1 本にできる。Jw_cad の曲線（曲線属性）のつなぎ目は出しません

種類ごとに、同じレイヤの中のものとレイヤをまたぐものを数え、はじめの 10 件を図形の番号（`#n`、`--json` の `entities` の順番）、
DXF の画層名、DXF 上の座標で示します。`--json` には常に `check`（許容差・図面の大きさ）と、全件の `issues` が入ります
（`type`・`severity`・`same_layer`・`entities`・`layers`・`lines` / `overlap` / `at` か `center` / `r`）。
調べるのは図面に直接ある線と円・円弧だけです（ブロックや寸法図形の中は見ません）。
許容差は DXF 上の mm での絶対値で、既定は図面の大きさの 100 万分の 1（最小 0.0001 mm）です。

`--merge-collinear` は、一直線上で重なる・つながる線を 1 本にして DXF に書きます。まとめるのは、同じレイヤで線種・線色・線幅が同じもの
だけです（曲線の部品はまとめません）。いちばん先の線を両端いっぱいに伸ばし、残りは書きません。許容差より曲がっている並びはそのままにします。
既定では使いません。付けなければ、DXF は 0.1.0 とバイト単位で同じです。

## DXF から Jw_cad へ（dxf2jww）

```
dxf2jww 平面図.dxf                    # 平面図.jww を書く。A3、図面が用紙に収まるいちばん小さい普通の縮尺
dxf2jww 平面図.dxf -o 平面図.jww --scale 1/50 --paper A2
dxf2jww 部品.dxf 部品.jws --scale 1   # 図形登録のファイル
```

ASCII の DXF R12 と R2000〜R2018（AC1009〜AC1032。バイナリ DXF は読みません）。文字は R2007（AC1021）以降は
UTF-8、それより前は `$DWGCODEPAGE` に従います（Shift_JIS か Windows-1252）。`\U+XXXX` も戻します。
できるのはバージョン 700（Jw_cad 10）の図面で、設定は Jw_cad 10 の既定値です。Jw_cad 10 が自分で書く
設定の文字（`Printer_Orientation = 0` など、(0, −1000) の 6 行）も、Jw_cad と同じく末尾に足します。

| オプション | |
|---|---|
| `-o ファイル` | 出力先（既定は入力の拡張子を `.jww` にしたもの。`.jws` なら図形登録のファイル） |
| `--scale N`（`1/N` も可） | レイヤグループの縮尺 1/N（既定は 1, 2, 2.5, 5, 10, 20, 25, 30, 40, 50, 60, 100, … のうち、図面が用紙に収まるいちばん小さいもの） |
| `--paper サイズ` | A0〜A4、2A〜5A（既定 A3） |
| `--center` | DXF の原点を用紙の中心にする（`jww2dxf --center` の逆）。既定は用紙の左下（`jww2dxf` の逆） |
| `--fit` | 図面を用紙の中央へ動かす |
| `--explode` | ブロックを作らず、分解して書く |
| `--explode-dims` | 長さの寸法を寸法図形でなく線と文字にする |
| `--text-factor F` | Jw_cad の文字の高さ = DXF の文字の高さ ÷ F（既定 1。0.83 で Jw_cad 自身の DXF 出力を戻せる） |
| `--spline-tol MM` | スプラインと曲線のハッチ境界を線分にするときの、用紙上の最大の誤差（既定 0.01 mm） |
| `--sxf-colors` | ACI 1〜9 以外の色を、近い線色 1〜9 でなく SXF の色（RGB そのまま）にする |
| `--layers 方式` | `auto`（既定）、`order`（DXF の画層を最初に使われた順に）、`jw`（`jww2dxf` の `0A_…` という名前を元のグループとレイヤへ） |
| `--encoding E` | DXF の指定でなく `utf8`・`cp932`・`cp1252` で読む |
| `--unit MM` | 図面の 1 単位が何 mm か（既定は `$INSUNITS`、無ければ 1） |
| `--no-settings` | 設定の文字を足さない |
| `-q` | 標準エラーに結果の要約を出さない |

| DXF | Jw_cad |
|---|---|
| `LINE`、`LEADER` | 線 |
| `CIRCLE`、`ARC`、`ELLIPSE`（傾いた面の円は楕円に） | 円・円弧（傾き・扁平も） |
| `POINT` | 点 |
| `LWPOLYLINE`、`POLYLINE` | 線。ふくらみ（bulge）は円弧に（幅は持ちません） |
| `SPLINE`（制御点・通過点） | `--spline-tol` 以内の線分 |
| `TEXT`、`MTEXT`（1 行ずつ別の文字に。書式の記号は取る）、見える `ATTRIB` | 文字。位置合わせで決まる場所に、高さ・幅の比・角度・斜体。`%%c` `%%d` `%%p` は φ ° ± |
| `SOLID`、`TRACE`、`3DFACE`、塗りつぶしの `HATCH`（穴・円弧・楕円の境界も） | ソリッド（円・円環は Jw_cad の円ソリッド）。RGB の色はそのまま |
| `INSERT`（入れ子・拡大縮小・回転・鏡像・配列） | ブロック。せん断になるもの、`--explode` のときは分解した図形 |
| `DIMENSION` | 長さの寸法（水平・垂直・平行）は寸法図形（寸法線と文字）、ブロックの補助線と矢印は図形。ほかはそのブロックの図形 |
| 画層 | 16 × 16 のレイヤに、最初に使われた順（グループ 0 のレイヤ 0, 1, …、次にグループ 1, …）。名前は DXF の画層名。非表示・フリーズは非表示に。`jww2dxf` の `0A_…` は元のグループとレイヤへ。256 を超えた分はグループ F のレイヤ F にまとめる（標準エラーに出す） |
| 色（ACI、BYLAYER、BYBLOCK） | 線色: ACI 1 赤→8、2 黄→4、3 緑→3、4 シアン→1、5 青→6、6 マゼンタ→5、7・0→2、8・9 灰→9、ほかは色の近い線色（または SXF の色） |
| 線種 | 名前（`jww2dxf` の名前）で Jw_cad の線種に。無ければ破線のパターン（点線・破線・一点鎖・二点鎖）で |
| 線の太さ | 図形ごとの線幅、1/100 mm 単位（Jw_cad の「線幅を1/100mm単位とする」） |

`IMAGE` は、同じファイルを指す Jw_cad の画像（`^@BM` の文字）になります。そのほか（`XLINE`、`RAY`、`MLINE`、
`WIPEOUT`、`TOLERANCE`、3D の立体など）、模様のハッチ（境界も描きません）、見えない属性、ペーパー空間は
書かず、要約に数を出します。

## 変換するもの

| Jw_cad | DXF |
|---|---|
| 線 | `LINE` |
| 円・円弧（傾き・扁平も） | `CIRCLE`・`ARC`・`ELLIPSE` |
| 点・仮点 | `POINT` |
| 文字（フォント・大きさ・角度・斜体・縦字・`^`） | `TEXT`（Shift_JIS か UTF-8。CP932 に無い文字は `\U+XXXX`） |
| 末尾を「・」で埋めた文字（均等割付） | Jw_cad と同じく、両端揃え（Fit）の `TEXT` |
| 寸法図形 | `DIMENSION`（回転寸法）。線と文字は無名ブロック `*D` に入れ、文字を寸法値にする |
| ソリッド（四角形、円・扇形・弓形・円環のソリッド、任意色） | `SOLID` の小片、`--hatch` なら `HATCH`。任意色は RGB で |
| ブロック（入れ子・倍率・回転・反転） | `BLOCK` と `INSERT`（文字を含む反転ブロックは分解する。Jw_cad は文字を裏返さないため） |
| 画像（`^@BM…`）、リンクも同梱（Ver.7）も | `IMAGE`。同梱の画像は `<出力名>_images/` に取り出す |
| レイヤグループ×レイヤ（16×16）、名前、非表示 | 画層名 `<グループ><レイヤ>_<グループ名>_<レイヤ名>`（例：`0A_1F_通り芯`） |
| 線種 1〜9、ランダム線、倍長線種 | Jw_cad の模様の `LTYPE` |
| 線色 1〜9 と SXF の色、線の太さ | ACI の色（1 水色→4、2 黒→7、3 緑→3、4 黄→2、5 ピンク→6、6 青→5、7→4、8 赤→1、9 灰→9。Jw_cad の書き出しと同じ）、RGB、線の太さ |

ファイルの版：実際に出回っているデータの版をすべて読みます — 220、230、300、351、420、600、700
（Jw_cad for Windows 2.x から、今も 700 で保存する現在の 10.x まで）。文字列は ANSI（Shift_JIS）と Unicode の両方。
形式の説明が無い古い版（たとえば 65）はできる範囲で読みます。DOS 版 Jw_cad の `.jwc` には対応していません。

## 確かめたこと

Jw_cad 10.03.7 は `JWW2DXFConv.dll` で DXF を書き出します。この DLL を Windows で直接呼んで（`ExecDxfExport(hwnd, jww, dxf)`）
基準の DXF を作り、こちらの出力の図形を一つずつ突き合わせました（種類、レイヤグループとレイヤ、座標（図面の大きさの 1e-6 以内）、
文字列と角度、塗りの面積）。照合の道具は `tools/oracle/` にあります。

307 図面（公開されている見本図面、昔の Jw_cad の配布物、ezjww の試験図面）。版は 220（13）、230（14）、300（1）、351（23）、
420（25）、600（19）、700（212）：

| | Jw_cad | jww2dxf | 一致 |
|---|---:|---:|---:|
| LINE | 152,625 | 152,625 | 100 % |
| ARC / CIRCLE / ELLIPSE | 10,001 | 10,001 | 100 % |
| POINT | 2,313 | 2,313 | 100 % |
| TEXT | 22,116 | 22,116 | 100 % |
| ソリッド（面積） | 1,085 | 1,085 | 100 % |
| 画像 | 16 | 16 | 100 % |

ブロックを残す出力も、`INSERT` を ezdxf で分解して比べました（ブロックのある 20 図面、すべて一致）。
出力はすべての DXF の版で ezdxf の検査を通ります。Windows 版と Linux 版の出力は同じです。

Jw_cad の出力と、わざと変えているところ：色は普通の ACI の番号（Jw_cad は黒を 0 で書く）、
文字の高さは Jw_cad の文字の高さのまま（Jw_cad は 0.83 倍する。同じにするなら `--text-factor 0.83`）、
文字の幅は幅の係数で残す、画層名にレイヤグループ名も入れる、画像は `^@BM` の文字でなく `IMAGE` にする。

### .jww の書き出しと dxf2jww

- **書き戻し。** 1,167 個の図面（`.jww` 479、`.jws` 688。バージョン 65, 220, 230, 300, 351, 420, 600, 700）を
  `--rewrite` で読んで書いて、1,167 個とも 1 バイトも違いませんでした（`tests/rewrite.cmake` が `tests/data` で同じことをします）。
- **新しい図面**の設定は、Jw_cad 10.02 が保存した 80 個の図面から取りました（ヘッダの値ごとにいちばん多い値。
  `tools/defaults/gen_defaults.py`）。設定の文字を足した新しい図面を、Jw_cad 10 が保存した空の図面と比べると、
  違うのはレイヤ名（"0"、"Defpoints"）、編集時間、SXF の線種 1 つの単位とピッチだけです。
- **dxf2jww、作った DXF で**（`tools/roundtrip/synth.py`: すべての種類、入れ子・拡大縮小・回転・鏡像のブロック、
  BYBLOCK／BYLAYER、日本語、R12／R2000／R2018）: 変換して `jww2dxf` で DXF に戻し、`tools/roundtrip/dxfcompare.py`
  （ezdxf）で元と比べました。線・円弧・点・文字は全部、同じ場所に同じ画層と色で見つかり、スプラインは許容差の内、
  塗りの面積は同じです（円弧を多角形にしたところで 0.03 % 以内）。`%%c` は φ にします（ezdxf は Ø と表示）。
- **dxf2jww、手元の図面で**（`tools/roundtrip/corpus.py`）: 1,167 個それぞれを `jww2dxf` → `dxf2jww`（同じ縮尺と用紙）
  → 元の図面と図形ごとに比べました。272,817 個の図形のうち 99.82 % が同じ種類で同じ場所（用紙上 1e-4 mm）に戻り、
  95.6 %（`--sxf-colors` のとき。無しでは 94.7 %）はレイヤグループ・レイヤ・線色・線種も同じでした。
  戻らないのは `jww2dxf` の DXF に入っていないものです: 文字の基点（10,695 個）、線色 7（ACI 4 は線色 1 と同じ。568 個）、
  SXF の線種（89 個）、寸法の補助線などの部分、`・` で埋めた文字（"Fit" の文字になる）、文字を含む鏡像のブロック（分解される）、
  円ソリッド（四角形の集まりになる）。失敗した図面はありません。

## ビルド

```
cmake -S . -B build && cmake --build build && (cd build && ctest)
```

`-DJWW_STATIC=ON` で両方のプログラムを静的にリンクします。Windows 版は MinGW-w64 で作ります（`.github/workflows/build.yml`）。

## ライセンス

MIT（`LICENSE`）。`tests/data` の試験図面は [ezjww](https://github.com/monozukuri-ai/ezjww)（MIT）のものです。
Jw_cad のコードは使っていません。Jw_cad の著作権は清水治郎・田中善文の両氏にあります。
