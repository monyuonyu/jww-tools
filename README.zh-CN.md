[English](README.md) | [日本語](README.ja.md) | **简体中文**

> 本文译自 [README.md](README.md)（英文版为原文）。

# jww-tools

`jww2dxf` 把 [Jw_cad](https://www.jwcad.net/) 图纸（`.jww`，以及图形登录文件 `.jws`）转换为 DXF，
让 FreeCAD、LibreCAD、QCAD 等免费 CAD 能够打开。Jw_cad 是日本广泛使用的免费 2D CAD，
日本企业之间交换的很多图纸都是 `.jww`，而其他软件无法读取。
反方向（DXF 转 `.jww`）由 `dxf2jww` 完成。

这是一个没有外部依赖的小型 C++17 程序（Windows 和 Linux 各一个静态可执行文件）。
读取部分依据 Jw_cad 作者公开的格式说明（「Jw_cadのデータ形式」）和 MFC `CArchive` 的序列化规则编写，
并与 Jw_cad 自身的 DXF 导出逐个图形进行了比对。

它随 [freecad-ja-unified](https://github.com/monyuonyu/freecad-ja-unified) 一起发布，可以直接打开 `.jww`。

## 下载

**最新版：[Releases 的 Latest](https://github.com/monyuonyu/jww-tools/releases/latest)**（以前的版本见 [Releases](https://github.com/monyuonyu/jww-tools/releases) 列表）。提供 Windows 和 Linux 的可执行文件
（各一个文件；Windows 版未签名，SmartScreen 可能会提示警告）。

## 用法

```
jww2dxf drawing.jww                 # 生成 drawing.dxf（DXF R2000，文字为 Shift_JIS）
jww2dxf drawing.jww out.dxf --utf8  # DXF R2007，文字为 UTF-8
jww2dxf --json drawing.jww          # 以 JSON 输出读取到的全部内容
jww2dxf --rewrite drawing.jww copy.jww   # 读取后写回（逐字节相同）
dxf2jww drawing.dxf                 # 生成 drawing.jww（见下文「DXF 转 Jw_cad」）
```

| 选项 | |
|---|---|
| `--r12` / `--r2000` / `--utf8` | DXF R12（AC1009）/ R2000（AC1015，默认）/ R2007（AC1021，UTF-8） |
| `--explode` | 分解图块，不写 `INSERT` |
| `--explode-dims` | 尺寸图形写成直线和文字而不是 `DIMENSION`（与 Jw_cad 自身的导出相同） |
| `--hatch` | 实心填充（ソリッド）写成 `HATCH`，而不是 `SOLID` 小块 |
| `--group-scale` | 每个图层组按各自的比例换算（默认与 Jw_cad 相同：全部按当前写入图层组的比例） |
| `--center` | 保留 Jw_cad 的原点（图纸中心）；默认与 Jw_cad 相同，图纸左下角为 (0,0) |
| `--paper` | 保持图纸上的毫米（不乘比例） |
| `--text-factor F` | DXF 文字高度 = Jw_cad 文字高度 × F（默认 1；Jw_cad 自身导出为 0.83） |
| `--no-temp` | 不输出临时点（仮点） |
| `--no-images` | 不输出 `IMAGE` |
| `--check`（也可写作 `--warn-overlaps`） | 在标准错误输出中报告重复和重叠的图形（见下文） |
| `--strict` | 与 `--check` 一起使用：发现重复或重叠时退出码为 4 |
| `--tol MM` | `--check` 和 `--merge-collinear` 的容差，单位为 DXF 中的毫米（默认：图面尺寸的百万分之一，最小 0.0001） |
| `--merge-collinear` | 将共线且重叠或相接的直线合并为一条写出（见下文） |
| `--json-full` | 在 `--json` 的基础上，另外输出全部文件头数值、类的版本号等为写回而保留的内容 |
| `--rewrite 输入 输出` | 不生成 DXF，而是写回 `.jww`/`.jws`；手头的所有图纸都能逐字节相同地写回 |
| `-q` | 不显示警告 |

退出码：0 = 转换成功，1 = 无法读取，3 = 图形列表未能读到最后（DXF 中包含已读取的部分），
4 = 使用 `--strict` 且发现了重复或重叠（DXF 照常写出）。

### 重复和重叠的直线

Jw_cad 图面中的轮廓线经常被分成多段或画了两遍，编辑转换后的图面时会造成麻烦。`--check` 会把它们列在标准错误输出中（DXF 不变）：

```
$ jww2dxf --check plan.jww
jww2dxf: plan.jww: check: 10948 lines, 23 circles/arcs; tolerance 0.0142547 mm (coordinates as in the DXF)
jww2dxf: plan.jww: duplicate lines: 83 groups (47 on one layer, 36 across layers)
    #13 #34 [01_平面図_柱・壁][06_平面図_ハッチ] (2330, 2009.848481)-(2430, 2009.848481)
    ...
jww2dxf: plan.jww: overlapping collinear lines: 250 pairs (36 on one layer, 214 across layers)
    #35 #67 [06_平面図_ハッチ][01_平面図_柱・壁] overlap (3240, 2009.848481)-(4250, 2009.848481)
    ...
jww2dxf: plan.jww: collinear lines touching end to end (info: could be one line): 176 pairs (64 on one layer, 112 across layers)
jww2dxf: 平面図.jww: check total: duplicate-lines 83, overlapping-lines 250, duplicate-circles 0, duplicate-arcs 0, touching-lines 176
```

- **duplicate lines（重复直线）**：两端点（在容差内）相同，方向相反也算
- **overlapping collinear lines（重叠直线）**：位于同一直线上，且重叠部分长于容差（包括一条包含另一条的情况）
- **duplicate circles/ellipses、duplicate arcs（重复的圆、圆弧）**：圆心、半径、形状以及（圆弧的）两端点相同
- **check total**：最后一行总是以相同的顺序列出各类的数量（用 `grep "check total"` 可以并排比较多张图纸）
- **touching（相接，仅供参考）**：位于同一直线上且首尾相接，可以合并为一条。Jw_cad 曲线（曲線属性）的各段之间不报告

每一类分别统计同一图层内和跨图层的数量，并显示前 10 个，附图形编号（`#n`，即 `--json` 中 `entities` 的序号）、DXF 图层名和 DXF 坐标。
`--json` 总是包含 `check`（容差、图面尺寸）和列出全部问题的 `issues`
（`type`、`severity`、`same_layer`、`entities`、`layers`、`lines` / `overlap` / `at` 或 `center` / `r`）。
只检查图面中直接存在的直线和圆、圆弧（不检查图块和尺寸图形的内部）。
容差是 DXF 中以毫米为单位的绝对值，默认为图面尺寸的百万分之一，最小 0.0001 mm。

`--merge-collinear` 将共线且重叠或相接的一组直线作为一条写入 DXF，仅合并位于同一图层、线型、颜色和线宽都相同的直线（不合并曲线的各段）。
合并后的直线取代其中最前面的一条，取最外侧的端点，其余的不再写出。弯曲超过容差的一组保持原样。
默认不启用；不使用时，DXF 与 0.1.0 逐字节相同。

## DXF 转 Jw_cad（dxf2jww）

```
dxf2jww plan.dxf                    # 生成 plan.jww：A3，选用能放进图纸的最小常用比例
dxf2jww plan.dxf -o plan.jww --scale 1/50 --paper A2
dxf2jww part.dxf part.jws --scale 1 # 图形登录文件
```

读取 ASCII DXF R12 和 R2000–R2018（AC1009–AC1032；不读二进制 DXF）。R2007（AC1021）起文字为 UTF-8，
更早的版本按 `$DWGCODEPAGE`（Shift_JIS 或 Windows-1252）；`\U+XXXX` 也会还原。生成的是版本 700（Jw_cad 10）的图纸，
设置为 Jw_cad 10 的默认值；并像 Jw_cad 10 一样在末尾追加它自己的设置文字（`Printer_Orientation = 0` 等，位于 (0, −1000) 的 6 行）。

| 选项 | |
|---|---|
| `-o 文件` | 输出文件（默认：输入文件改为 `.jww`；文件名为 `.jws` 时生成图形登录文件） |
| `--scale N`（或 `1/N`） | 图层组比例 1/N（默认：1, 2, 2.5, 5, 10, 20, 25, 30, 40, 50, 60, 100, … 中能放进图纸的最小值） |
| `--paper 尺寸` | A0–A4、2A–5A（默认 A3） |
| `--center` | DXF 原点为图纸中心（`jww2dxf --center` 的逆变换）；默认为图纸左下角（`jww2dxf` 的逆变换） |
| `--fit` | 把图形移到图纸中央 |
| `--explode` | 不生成 Jw_cad 图块，而是分解写出 |
| `--explode-dims` | 线性尺寸写成直线和文字，而不是 Jw_cad 尺寸图形 |
| `--text-factor F` | Jw_cad 文字高度 = DXF 文字高度 ÷ F（默认 1；0.83 可还原 Jw_cad 自身的 DXF 导出） |
| `--spline-tol MM` | 样条曲线和曲线填充边界转为线段时，图纸上的最大误差（默认 0.01 mm） |
| `--sxf-colors` | ACI 1–9 以外的颜色写成 SXF 颜色（精确 RGB），而不是最接近的线色 1–9 |
| `--layers 方式` | `auto`（默认）、`order`（DXF 图层按首次使用顺序）、`jw`（把 `jww2dxf` 的 `0A_…` 名称还原到原来的组和图层） |
| `--encoding E` | 用 `utf8`、`cp932` 或 `cp1252` 读取，而不按 DXF 的指定 |
| `--unit MM` | 每个图形单位对应的毫米数（默认取自 `$INSUNITS`，没有时为 1） |
| `--no-settings` | 不追加设置文字 |
| `-q` | 不在标准错误输出中显示摘要 |

| DXF | Jw_cad |
|---|---|
| `LINE`、`LEADER` | 直线 |
| `CIRCLE`、`ARC`、`ELLIPSE`（倾斜平面上的圆成为椭圆） | 圆・圆弧（包括倾斜和扁平的） |
| `POINT` | 点 |
| `LWPOLYLINE`、`POLYLINE` | 直线；凸度（bulge）成为圆弧（不保留宽度） |
| `SPLINE`（控制点或拟合点） | 误差在 `--spline-tol` 以内的线段 |
| `TEXT`、`MTEXT`（每行一个 Jw_cad 文字；去掉格式代码）、可见的 `ATTRIB` | 文字：放在对齐方式确定的位置，保留高度、宽度比、角度、斜体；`%%c` `%%d` `%%p` 成为 φ ° ± |
| `SOLID`、`TRACE`、`3DFACE`、实心填充的 `HATCH`（含孔、圆弧和椭圆边界） | 实心填充（圆和圆环为 Jw_cad 的圆实心）；RGB 颜色原样保留 |
| `INSERT`（嵌套、缩放、旋转、镜像、阵列） | 图块；有剪切或使用 `--explode` 时为分解后的图形 |
| `DIMENSION` | 线性尺寸（水平、垂直、对齐）为尺寸图形（尺寸线和文字），图块的尺寸界线和箭头为图形；其他为其图块中的图形 |
| 图层 | 按首次使用顺序放入 16 × 16 的图层（组 0 的图层 0, 1, …，然后组 1, …），名称为 DXF 图层名；关闭/冻结的图层设为隐藏；`jww2dxf` 的 `0A_…` 还原到原来的组和图层；超过 256 个时其余的合并到组 F 图层 F（在标准错误输出中说明） |
| 颜色（ACI、随层、随块） | 线色：ACI 1 红→8、2 黄→4、3 绿→3、4 青→1、5 蓝→6、6 品红→5、7・0→2、8・9 灰→9，其余为最接近的线色（或 SXF 颜色） |
| 线型 | 按名称（`jww2dxf` 的名称）对应 Jw_cad 线型，否则按虚线图案（点线、虚线、点划线、双点划线） |
| 线宽 | 每个图形的线宽，单位 1/100 mm（Jw_cad 的「線幅を1/100mm単位とする」） |

`IMAGE` 成为指向同一文件的 Jw_cad 图像（`^@BM` 文字）。其他实体（`XLINE`、`RAY`、`MLINE`、`WIPEOUT`、`TOLERANCE`、
三维实体等）、图案填充（也不画边界）、不可见属性和图纸空间不写出，只在摘要中计数。

## 转换内容

| Jw_cad | DXF |
|---|---|
| 线 | `LINE` |
| 圆、圆弧（包括倾斜和扁平） | `CIRCLE`、`ARC`、`ELLIPSE` |
| 点、临时点 | `POINT` |
| 文字（字体、大小、角度、斜体、竖排、`^`） | `TEXT`（Shift_JIS 或 UTF-8；CP932 中没有的字符写成 `\U+XXXX`） |
| 末尾用「・」填充的文字（均等分布） | 与 Jw_cad 相同，写成 Fit 对齐的 `TEXT` |
| 尺寸标注 | `DIMENSION`（旋转尺寸）。线和文字放入匿名图块 `*D`，文字作为尺寸值 |
| 实心填充（四边形，圆、扇形、弓形、圆环填充，任意颜色） | `SOLID` 小块，或 `--hatch` 时的 `HATCH`；任意颜色写成真彩色 |
| 图块（嵌套、缩放、旋转、镜像） | `BLOCK` 和 `INSERT`（含文字的镜像图块会被分解，因为 Jw_cad 不镜像文字） |
| 图像（`^@BM…`），链接或内嵌（Ver.7） | `IMAGE`；内嵌图像提取到 `<输出名>_images/` |
| 图层组 × 图层（16 × 16）、名称、隐藏状态 | 图层名 `<组><层>_<组名>_<层名>`，例如 `0A_1F_通り芯` |
| 线型 1–9、随机线、倍长线型 | 采用 Jw_cad 图案的 `LTYPE` |
| 线色 1–9 和 SXF 颜色、线宽 | ACI 颜色（1 青→4，2 黑→7，3 绿→3，4 黄→2，5 品红→6，6 蓝→5，7→4，8 红→1，9 灰→9，与 Jw_cad 的导出相同）、真彩色、线宽 |

文件版本：支持实际流通的所有数据版本 —— 220、230、300、351、420、600、700
（从 Jw_cad for Windows 2.x 到现在仍以 700 保存的 10.x），字符串为 ANSI（Shift_JIS）或 Unicode。
没有格式说明的更早版本（例如 65）尽力读取。不支持 DOS 版 Jw_cad 的 `.jwc`。

## 验证方法

Jw_cad 10.03.7 通过 `JWW2DXFConv.dll` 导出 DXF。我们在 Windows 上直接调用该 DLL（`ExecDxfExport(hwnd, jww, dxf)`）
生成参考 DXF，并把本程序输出的每个图形与之比对（类型、图层组和图层、坐标（图纸尺寸的 1e-6 以内）、文字内容和角度、填充面积）。
比对脚本位于 `tools/oracle/`。

307 张图纸（公开的示例图纸、旧版 Jw_cad 附带的图纸和 ezjww 的测试图纸），版本 220（13）、230（14）、300（1）、
351（23）、420（25）、600（19）、700（212）：

| | Jw_cad | jww2dxf | 一致 |
|---|---:|---:|---:|
| LINE | 152,625 | 152,625 | 100 % |
| ARC / CIRCLE / ELLIPSE | 10,001 | 10,001 | 100 % |
| POINT | 2,313 | 2,313 | 100 % |
| TEXT | 22,116 | 22,116 | 100 % |
| 实心填充（面积） | 1,085 | 1,085 | 100 % |
| 图像 | 16 | 16 | 100 % |

保留图块的输出也用 ezdxf 分解 `INSERT` 后进行了比对（20 张含图块的图纸，全部一致）；
所有输出在各个 DXF 版本下都通过 ezdxf 的检查。Windows 版与 Linux 版输出完全相同。

与 Jw_cad 导出有意不同之处：颜色使用常规 ACI 编号（Jw_cad 把黑色写成 0）；文字高度保持 Jw_cad 的文字高度
（Jw_cad 乘以 0.83，可用 `--text-factor 0.83` 得到相同结果）；文字宽度保留为宽度系数；图层名中也包含图层组名；
图像写成 `IMAGE`，而不是 `^@BM` 文字。

### .jww 的写出与 dxf2jww

- **写回。** 1,167 个图纸（`.jww` 479 个、`.jws` 688 个；版本 65、220、230、300、351、420、600、700）用 `--rewrite`
  读取并写回，1,167 个全部逐字节相同（`tests/rewrite.cmake` 对 `tests/data` 做同样的检查）。
- **新图纸**的设置取自 Jw_cad 10.02 保存的 80 个图纸（每个文件头数值取出现最多的值；`tools/defaults/gen_defaults.py`）。
  追加了设置文字的新图纸与 Jw_cad 10 保存的空图纸相比，只有图层名（"0"、"Defpoints"）、编辑时间和一个 SXF 线型的单位与间距不同。
- **dxf2jww，合成的 DXF**（`tools/roundtrip/synth.py`：所有实体类型，嵌套、缩放、旋转、镜像的图块，BYBLOCK/BYLAYER，日文，
  R12/R2000/R2018）：转换后用 `jww2dxf` 转回 DXF，再用 `tools/roundtrip/dxfcompare.py`（ezdxf）与输入比较。所有直线、圆弧、
  点和文字都在原位置找到，图层和颜色相同；样条采样在容差以内；填充面积相同（圆弧转为多边形处误差在 0.03 % 以内）。
  `%%c` 写成 φ（ezdxf 显示为 Ø）。
- **dxf2jww，实际图纸**（`tools/roundtrip/corpus.py`）：1,167 个图纸各自经 `jww2dxf` → `dxf2jww`（相同比例和图纸）后与原图逐个图形比较。
  272,817 个图形中 99.82 % 以相同类型回到相同位置（图纸上 1e-4 mm），95.6 %（使用 `--sxf-colors`；不使用时 94.7 %）
  的图层组、图层、线色和线型也相同。回不来的是 `jww2dxf` 的 DXF 中没有的信息：文字的基点（10,695 个）、线色 7
  （ACI 4 也是线色 1；568 个）、SXF 线型（89 个）、尺寸的辅助部分、用 `・` 填充的文字（成为 "Fit" 文字）、含文字的镜像图块（被分解）、
  圆实心（成为四边形）。没有转换失败的图纸。

## 构建

```
cmake -S . -B build && cmake --build build && (cd build && ctest)
```

`-DJWW_STATIC=ON` 使两个程序都静态链接。Windows 版用 MinGW-w64 构建（见 `.github/workflows/build.yml`）。

## 许可证

MIT（见 `LICENSE`）。`tests/data` 中的测试图纸来自 [ezjww](https://github.com/monozukuri-ai/ezjww)（MIT）。
未使用 Jw_cad 的任何代码；Jw_cad 的著作权属于清水治郎和田中善文。
