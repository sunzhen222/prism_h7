# STM32H723 管脚定义

这是从 `stm32h723vg.pdf` 转换得到的 STM32H723xE/G 管脚表，格式适合 AI 检索和程序解析。

## 文件

- `stm32h723xeg_pin_definitions.json`：Table 7 的完整结构化数据，包含 TFBGA100、LQFP100、LQFP144 和 UFBGA144。
- `stm32h723zgt6_lqfp144_pins.csv`：针对本工程 STM32H723ZGT6 的 LQFP144 扁平化管脚表，按 1-144 排序。
- `stm32h723vg.pdf`：权威源数据手册。

## 来源和范围

- 数据手册：STM32H723xE/G，DS13313 Rev 5，2025-05。
- 管脚定义：Table 7，PDF 第 57-71 页。
- 缩写说明：PDF 第 56-57 页。
- 订货编码：PDF 第 231 页（页脚编号 230/236）。
- 共提取 168 个逻辑记录。
- 完整性检查：TFBGA100、LQFP100、LQFP144、UFBGA144 分别包含 100、100、144、144 个唯一位置。

PDF 文件名并不表示表格只适用于一种封装。订货编码中，`V` 表示 100 个管脚，`Z` 表示 144 个管脚；后续封装码 `T`、`I`、`H` 分别表示 LQFP、UFBGA、TFBGA。本工程目标芯片是 `STM32H723ZGT6`，板级查询通常应使用 `packages.lqfp144` 或扁平化 CSV。

## JSON 数据模型

`pins` 中每个对象对应 Table 7 的一个逻辑行：

- `packages`：各种封装中的物理管脚或球位；`null` 表示该封装没有此项。
- `pin_name`：数据手册中的管脚名，保留括号内的复位后功能。
- `gpio`：可作为 GPIO 时的标准端口管脚名，否则为 `null`。
- `pin_type`：`S`、`I`、`I/O` 或 `ANA`。
- `io_structure`：I/O 基本类型及选项后缀，例如 `FT_fh`。
- `alternate_functions`：通过 GPIO 复用功能寄存器选择的功能数组。
- `additional_functions`：通过外设寄存器直接选择或使能的功能数组。
- `footnotes`：对顶层 `footnotes` 对象的引用。
- `source_pdf_page`：用于逐行回查的 PDF 页码。

`alternate_functions` 和 `additional_functions` 的选择机制不同，不能混用。

## 电气缩写

| 代码 | 含义 |
| --- | --- |
| `S` | 电源管脚 |
| `I` | 仅输入管脚 |
| `I/O` | 输入/输出管脚 |
| `ANA` | 仅模拟输入 |
| `FT` | 5 V 容忍 I/O |
| `TT` | 3.3 V 容忍 I/O |
| `B` | 专用 BOOT0 管脚 |
| `RST` | 带内部弱上拉的双向复位管脚 |
| `_f` | I2C FM+ 选项 |
| `_a` | 由 VDDA 供电的模拟选项 |
| `_u` | 由 VDD33USB 供电的 USB 选项 |
| `_h` | 高速低压 I/O |

除非行内另有说明，所有 I/O 在复位期间和复位后均为浮空输入。

## 使用说明

- 在本工程中核对原理图或固件时，先匹配 LQFP144 管脚号，再核对 `pin_name`，最后根据外设配置方式从复用功能或附加功能中选择。
- `PC2_C` 和 `PC3_C` 需要特殊处理：其复用连接依赖 SYSCFG 控制的模拟开关，并且存在额外的电气限制。
- 电气极限和时序仍以 PDF 为准；本文件只替代管脚表的人工查找，不替代数据手册第 6 节。
