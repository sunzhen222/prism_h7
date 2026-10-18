---
name: prism-h7
description: prism_h7 工程嵌入式开发专用技能。用于在本仓库中执行 STM32H723 固件编译、完整 OTA 与片外 NOR 字体/图片/声音资源打包、J-Link 烧录、代码格式化、HAL 外设驱动开发、FreeRTOS/CMSIS-RTOS V2 任务开发、USB CDC 与串口测试命令开发，以及结合网表和芯片手册核对硬件信息。
---

# prism-h7 项目技能

## 通用开发与交付规定

- 实现前按任务核对本仓库当前的构建脚本、源文件集合、启动流程、链接脚本、资源分区及对应驱动；硬件信息按下文的本项目网表和芯片手册复核。
- 常规构建优先使用工程根目录的 `build.bat`，不要为了增量编译、复用构建目录或缩短步骤改用 `cmake`、`ninja` 等底层命令。普通固件逻辑和共用 UI 修改默认用 `.\build.bat` 验证；片外字体、图片或声音资源修改使用 `.\build.bat full`。
- 需要构建并启动模拟器时使用 `.\build.bat simulator`。仅在修改模拟器专属代码、用户明确要求只编译不启动，或确实需要模拟器目标验证时，才直接调用 CMake 完成不启动的模拟器构建；固件构建通过后不要惯性追加模拟器构建。
- 只有 `build.bat` 不支持所需操作时才使用底层构建命令，例如排查配置/生成问题、只配置不编译或构建特定内部目标；调用前说明特殊需要及脚本无法满足的原因。处理后，只要常规交付验证仍适用，最终仍通过对应的 `build.bat` 命令验证。
- 默认通过代码检查和命令行构建验证 UI。只有用户明确要求操作电脑、查看模拟器画面、截图或视觉对比时，才启动并操作模拟器窗口，不自行使用 Computer Use 或桌面自动化验收。
- 遵循当前会话和仓库适用的 `AGENTS.md` 代码约定；未明确要求时，不擅自加入测试、自检、诊断、基准测试或演示代码。
- 新写或修改代码时，整数常量不添加 `U`/`u` 后缀。判断条件中不直接调用函数，先分别执行并按需保存返回值，再使用结果变量判断；不依赖 `&&` 或 `||` 的短路行为触发操作。忽略返回值时直接调用函数，不写 `(void)Function();`。
- 新增或实际修改连续的 `#define` 时，替换值使用空格对齐到最长宏名后的下一个 4 列边界，宏名和值之间至少保留一个空格；不为对齐批量修改已有宏。
- 每次完成程序代码修改后，在最终回复中给出一句简要、可直接用作 Git commit message 的英文总结；整句必须全小写，且不得添加 `fix:`、`feat:` 等类型前缀。
- 纯文档和技能说明修改不要求运行源码格式化或固件构建。

## 项目概述

- 目标芯片：STM32H723ZGTx（Cortex-M7，硬件双精度 FPU），具体料号为 STM32H723ZGT6。
- 构建系统：CMake + Ninja，工具链为 `arm-none-eabi-gcc`。
- RTOS：FreeRTOS Kernel，使用 CMSIS-RTOS V2 API。
- USB：USB Device CDC，配置为 USB OTG HS 控制器的 FS PHY 模式。
- 固件升级：普通构建将 `prism_h7.bin` 通过 AES 打包为 `update.bin`；`full` 构建还会生成字体、图片和声音片外 NOR 资源，并合成为完整的多段 `update.bin`。

## 编译、打包与烧录

始终在工程根目录执行命令。

| 操作 | 命令 |
|------|------|
| 增量编译 | `.\build.bat` |
| 清除后重新编译 | `.\build.bat rebuild` |
| 编译固件及全部片外 NOR 资源 | `.\build.bat full` |
| 清除后编译固件及全部片外 NOR 资源 | `.\build.bat rebuild full` |
| 编译并复制 OTA 包到匹配磁盘 | `.\build.bat copy` |
| 编译完整 OTA 并复制到匹配磁盘 | `.\build.bat full copy` |
| 编译并通过 J-Link 烧录 | `.\build.bat flash` |
| 清除、编译并烧录 | `.\build.bat rebuild flash` |
| 编译并启动模拟器 | `.\build.bat simulator` |
| 启动中文字体音乐页验证 | `.\build.bat simulator fonttest` |
| 编译 LVGL widgets demo 版固件 | `.\build.bat demo` |
| 编译并启动 widgets demo 模拟器 | `.\build.bat simulator demo` |
| 仅格式化源码 | `.\astyle.bat` |

`build.bat` 会组合识别 `rebuild`、`full`、`copy`、`flash`、`simulator`、`fonttest` 和 `demo` 参数。固件使用工程根目录的 `build/` 作为输出目录，模拟器使用 `simulator_build/`。

- 不带 `full` 时，`update.bin` 只包含写入片内 Flash `0x08020000` 的固件段，不更新片外 NOR 资源。
- 带 `full` 时，依次生成固件、字体、图片和声音 OTA 段，并严格按 `firmware.ota + font.ota + images.ota + sounds.ota` 合成为 `update.bin`。
- `copy` 按容量 `768000` 到 `819200` 字节扫描可移动盘或本地盘，并复制为目标盘根目录的 `update.bin`。
- `flash` 调用 `JLink -CommanderScript "../program.jlink"`，只烧录包含片内固件的 `build/prism_h7.hex`，不会写入字体、图片或声音所在的片外 NOR 分区。片外资源必须使用 `full` 生成的 OTA 包安装。
- `simulator` 使用 SDL2 构建并启动 PC 模拟器；`fonttest` 与其组合时直接进入带中文歌曲信息的音乐页。
- `demo` 通过 `-DPRISM_LV_DEMO=ON` 启用 LVGL widgets demo UI（改用 LVGL 默认主题，跳过状态栏/页面框架）；不带 `demo` 时保持原有正常 UI。该开关由 `CMakeLists.txt` / `simulator.cmake` 的 `PRISM_LV_DEMO` 选项和 `lv_conf.h` 的 `LV_USE_DEMO_WIDGETS` 共同驱动，可与 `simulator`、`full`、`flash` 等参数组合。
- `tools/ota_file_maker/key.json` 是 OTA 打包输入，不要随意改动或泄露其内容。

构建依赖包括 CMake、Ninja、Arm GNU Toolchain、Python、Node.js 和 `npx`；其中 Python 与 `npx` 用于生成独立字体包。烧录还要求 `JLink` 可从 `PATH` 调用。

### OTA 单段打包与多段合成

新版 `OTA_File_Maker_Console.exe` 每次只生成一个独立 OTA 段。命令格式为：

```bat
OTA_File_Maker_Console.exe mcu <源文件> <输出段> <目标地址> <aes|none>
OTA_File_Maker_Console.exe file <源文件> <输出段> <目标路径> <aes|none>
```

- `mcu` 的 `mark` 为 `~update!`，适用于 MCU 可寻址存储，JSON 头包含数值型 `targetAddress`；地址接受十进制或带 `0x` 前缀的十六进制。
- `file` 的 `mark` 为 `~file!`，用于把解压数据写入指定文件，JSON 头包含字符串型 `targetPath`。
- 每个输出段均保持独立格式：`uint32_t JSON长度 + UTF-8 JSON + '\0' + payload`。不要在段之间添加额外头、分隔符或填充。
- AES 打包依赖当前工作目录下的 `key.json`。

示例：

```bat
OTA_File_Maker_Console.exe mcu prism_h7.bin firmware.ota 0x08020000 aes
OTA_File_Maker_Console.exe mcu font.bin font.ota 0x90000000 aes
OTA_File_Maker_Console.exe file resource.bin resource.ota "/fs/system/resource.bin" aes
```

使用 Windows 自带的二进制复制命令按顺序首尾合成多段 `update.bin`：

```bat
copy /b /y "firmware.ota"+"font.ota"+"resource.ota" "update.bin"
if errorlevel 1 exit /b 1
```

文件顺序就是 bootloader 的解析和安装顺序。本项目固定先放固件段，再放字体及其他资源段。纯固件升级不需要合成，可直接把单个 `mcu` 段输出为 `update.bin`。合成前删除或覆盖旧的 `update.bin`，并在每次打包及合成后检查错误码；不要使用文本拼接命令处理 OTA 段。

### 片外 NOR 资源分区与完整构建

板载 W25Q128JV 容量为 16 MiB，通过 OCTOSPI1 memory-mapped 到 `0x90000000`。分区定义以 `src/core/flash_map.h` 为唯一依据，当前布局如下：

| 分区 | NOR 偏移 | MCU 地址 | 容量 | 用途 |
|------|----------|----------|------|------|
| FONT | `0x000000` | `0x90000000` | 4 MiB | GB2312 中文字体包 |
| IMAGES | `0x400000` | `0x90400000` | 3 MiB | UI 大图资源包 |
| SOUNDS | `0x700000` | `0x90700000` | 1 MiB | 内置音频资源包 |
| FATFS | `0x800000` | `0x90800000` | 2000 × 4 KiB | 照片和用户文件系统 |

- 固定资源分区不能侵入 FATFS。调整字体、图片或声音容量时，必须同步修改 `src/core/flash_map.h`、对应生成工具的最大包大小以及 `build.bat` 中的 OTA 目标地址，并确认 `FLASH_ADDR_FATFS` 仍为预期地址。
- 字体、图片和声音均为独立 BIN，不链接进 `prism_h7.bin`。固件只保存格式版本、资源偏移、大小和 memory-mapped 访问逻辑。
- 图片包和声音包使用 5 个 `uint32_t` 字段的头部：magic、格式版本、总大小、资源数量、payload CRC32。启动时分别由 `UiImageInit()` 和 `SoundsInit()` 校验；校验失败时不得使用对应的 NOR 地址。
- `full` 构建的固定流程为：生成 `prism_h7.bin`、生成 `font.bin`、打包 `images.bin`、打包 `sounds.bin`、分别 AES OTA 打包，最后按 `firmware.ota + font.ota + images.ota + sounds.ota` 顺序二进制合成 `update.bin`。
- 四个 OTA 段的目标地址固定为：固件 `0x08020000`、字体 `0x90000000`、图片 `0x90400000`、声音 `0x90700000`。修改分区后不得只改其中一处。
- 新增或修改任意片外资源后，交付和验证必须使用 `.\build.bat full`；只运行 `.\build.bat` 会留下旧的片外资源。

#### UI 图片资源

- 原始图片位于 `src/ui/images/resource/RGB565/` 和 `src/ui/images/resource/RBG565A8/`。
- `src/ui/images/generate_img_c.bat` 调用 LVGL 图片转换脚本生成 C 描述符，再由 `src/ui/images/update_images.py externalize` 将宽或高超过 64 像素的图片数据改为片外 NOR 地址；小图仍保留为固件内 C 数组。
- `src/ui/images/update_images.py pack build/images.bin` 按 `image_offsets.h` 中的偏移生成图片包并计算 CRC。当前最大包大小为 3 MiB，必须与 `FLASH_SIZE_IMAGES` 一致。
- 固件中的图片描述符通过 `FLASH_BASE_ADDRESS + FLASH_ADDR_IMAGES + UI_IMAGE_OFFSET_*` 直接访问 memory-mapped 数据；使用前检查 `UiImageIsReady()`。
- 图片源或生成描述符发生变化后，先运行 `src/ui/images/generate_img_c.bat` 更新 C 文件、声明和偏移，再执行 `.\build.bat full`。

#### 声音资源

- `tools/sounds/generate_sounds.py` 会按文件名排序扫描 `resource/sounds/` 下的所有普通文件，以 4 字节对齐写入 `sounds.bin`，并自动生成 `src/application/sounds.h`。
- `sounds.h` 保存每个声音的 `SOUND_OFFSET_*`、`SOUND_SIZE_*` 和 `SOUND_ADDRESS_*`；该文件是生成物，不要手工维护资源偏移。
- `SoundsInit()` 在启动时校验声音包头和 payload CRC，使用声音地址前先检查 `SoundsIsReady()`。
- MP3 文件可以通过 `AudioTaskPlayFlash(SOUND_ADDRESS_*, SOUND_SIZE_*)` 从 NOR 播放；AudioTask 会把 memory-mapped 数据分块复制到内部 MP3 输入缓冲，再复用 minimp3 和 I2S DMA 解码播放链路。
- 新增声音文件后直接放入 `resource/sounds/`，执行 `.\build.bat full`。构建脚本会在编译固件前重新生成 `sounds.h` 和 `sounds.bin`，再把 `sounds.ota` 写往 `0x90700000`。

### 中文字体生成与打包

- 字体源文件为 `src/ui/fonts/SourceHanSansSC-Normal.otf`。
- `tools/font/generate_font.py` 调用固定版本 `lv_font_conv@1.5.3`，生成 14 px、4 bpp、无压缩点阵的 GB2312 字体，共 7540 个字符。
- 生成物 `build/font.bin` 是独立 NOR 字体包，不参与 MCU 固件编译；包内包含字体头、字形描述符和点阵，目标地址固定为 `0x90000000`。
- 字体只在 `full` 构建中生成和更新，并作为完整 OTA 的第二段写入 `0x90000000`。
- 固件通过 LVGL fallback 保持 Montserrat 英文字体不变，仅在主字体缺少字形时从 memory-mapped NOR 读取字体。
- 模拟器从 `simulator_build/font.bin` 加载同一格式资源，共用头部校验、CRC、二分查字和 A4 点阵回调；启动时还会校验中文 glyph，不能用 PC 系统字体代替该验证。
- 字体 BIN 同时携带 GB2312 双字节编码到 Unicode 的常量时间查找表，音乐 ID3 编码标记为 `0` 但实际保存 GB2312/GBK 文本时复用该片外映射转换为 UTF-8，不在固件中重复保存转换表。
- 当前 NOR 字体格式版本为 2；固件和字体 BIN 必须来自同一次构建，版本不匹配时固件会拒绝启用中文 fallback。
- 自定义主题必须把 `UiFontGetDefault()` 写入实际的 screen、label 和 button 文本样式；只设置 `lv_theme_t` 的 `font_normal` 等字段不会自动改变对象的字体属性。
- 修改字体包格式时，同步修改 `tools/font/generate_font.py` 与 `src/ui/fonts/ui_font.c` 中的头部结构、格式版本和校验逻辑。

## 编译输出

构建成功后，`build/` 中的主要产物为：

| 文件 | 说明 |
|------|------|
| `prism_h7.elf` | 含调试信息的 ELF 固件 |
| `prism_h7.bin` | 裸二进制固件 |
| `font.bin` | 写入 `0x90000000` 的独立 GB2312 NOR 字体包 |
| `images.bin` | 写入 `0x90400000` 的独立 UI 图片资源包 |
| `sounds.bin` | 写入 `0x90700000` 的独立声音资源包 |
| `firmware.ota` | 固件 OTA 单段 |
| `font.ota` / `images.ota` / `sounds.ota` | `full` 构建生成的片外资源 OTA 单段 |
| `prism_h7.hex` | J-Link 使用的 Intel HEX 固件 |
| `prism_h7.map` | 链接映射和内存分布 |
| `update.bin` | AES 打包后的 OTA 文件 |
| `compile_commands.json` | 编译数据库 |

排查链接或容量问题时，结合 `prism_h7.map`、构建输出中的 `size`/memory usage，以及 `src/STM32H723ZGTx_FLASH.ld` 检查。当前链接脚本定义 1024 KiB Flash、128 KiB DTCM、128 KiB AXI RAM、32 KiB D2 RAM、16 KiB D3 RAM和 64 KiB ITCM。

## 内存布局与分配约定

以内存脚本和最新 `build/prism_h7.map` 为准；修改全局变量、任务栈、heap 或自定义段后重新编译并核对占用。当前基线如下：

| 区域 | 地址与容量 | 当前用途 |
|------|------------|----------|
| ITCMRAM | `0x00000000`，64 KiB | 前 32 字节保留；`0x00000020` 起的 65504 字节全部作为 LVGL TLSF 内存池 |
| DTCMRAM | `0x20000000`，128 KiB | `.data`、`.bss`、FreeRTOS heap、MSP 和任务栈；当前链接占用 98824 字节（75.40%） |
| AXI RAM | `0x24000000`，128 KiB | 当前空闲；自定义 `NOLOAD` 段为 `.axi_ram` |
| D2 RAM | `0x30000000`，32 KiB | 当前空闲；自定义 `NOLOAD` 段为 `.d2_ram` |
| D3 RAM | `0x38000000`，16 KiB | 当前空闲；自定义 `NOLOAD` 段为 `.d3_ram` |
| PSRAM | `0x70000000`，8 MiB | `EXT_MALLOC` 外部 heap、LVGL 双绘制缓冲区和按需相机帧缓冲区 |

### 动态内存和栈

- `SRAM_MALLOC`/`SRAM_FREE`/`SRAM_REALLOC` 使用 DTCM 中的 FreeRTOS `heap_4`；`configTOTAL_HEAP_SIZE` 为 64 KiB。CMSIS-RTOS 动态任务栈和内核对象也从该 heap 分配。使用 `#heap info` 检查当前剩余量和历史最低剩余量。
- LVGL `lv_malloc` 使用 ITCM 中 `0x00000020` 到 `0x0000FFFF` 的 65504 字节 TLSF 池。不得把池首地址改为 `0x00000000`；TLSF 会把地址零判作空链表指针并在初始化时卡死。ITCM 已由该池占满，不再向其中放代码或其他数据。
- `EXT_MALLOC`/`EXT_FREE`/`EXT_REALLOC` 使用 8 MiB PSRAM heap。UI 初始化固定分配两个 `320 * 480 * 2` 字节的 LVGL 全屏绘制缓冲区，共 614400 字节；启动相机时再分配一个 307200 字节帧缓冲区。
- MSP 初值为 DTCMRAM 顶端 `0x20020000`，向低地址增长。复位阶段和中断处理函数使用 MSP；FreeRTOS 任务使用各自的 PSP。中断打断任务时，硬件先把任务现场压入该任务 PSP，ISR 自身及嵌套中断使用 MSP。
- `_Min_Stack_Size` 仅提供链接时最小预留，不是运行时边界保护。评估 DTCM 余量时同时检查主栈、FreeRTOS heap 和各任务栈，不要把链接器显示的剩余空间全部视为可分配内存。

### 指定内部 RAM 段

大块未初始化全局缓冲区可显式放入链接脚本已定义的段：

```c
__attribute__((section(".axi_ram"), aligned(32)))
uint8_t g_axiBuffer[4096];

__attribute__((section(".d2_ram"), aligned(32)))
uint8_t g_dmaBuffer[2048];

__attribute__((section(".d3_ram"), aligned(32)))
uint8_t g_bdmaBuffer[1024];
```

- 段名同时接受 `.axi_ram.*`、`.d2_ram.*` 和 `.d3_ram.*` 子段。
- 这些段为 `NOLOAD`，不占用 Flash，不由启动代码自动清零，也不能依赖 C 初始值；使用前主动初始化。
- DMA 或 Cache 共享缓冲区保持 32 字节对齐。DTCM 不作为普通 DMA 缓冲区；普通 DMA 优先使用 D2 RAM，通用大缓冲区使用 AXI RAM，BDMA/D3 域数据使用 D3 RAM。
- AXI、D2 和 D3 RAM 与 DMA 共享时，根据 MPU 属性配置 non-cacheable，或在 DMA 前后正确执行 D-Cache clean/invalidate；仅指定链接段不会自动解决 Cache 一致性。

## 目录结构

```text
src/
  application/   相机、音乐、图库、声音资源地址和业务逻辑
  core/          主函数、启动流程、中断、HAL 配置和系统文件
  driver/        DCMI、DFSDM、FMC、GPIO、I2C、I2S、LCD、QSPI、Touch、UART 等驱动
  tasks/         CMSIS-RTOS V2 任务：启动、命令、测试和触摸任务
  test/          可注册的串口测试命令框架
  utils/         内存、断言、延时、环形缓冲区等工具
  FreeRTOS/      FreeRTOS Kernel、CMSIS-RTOS V2 封装和扩展
  usb_device/    USB Device CDC 应用、Target 适配层及 ST USB Device Library
  st_libs/       STM32H7 HAL 和 CMSIS
  ui/            LVGL 页面、组件、字体、图片和主题
cmake/           Arm GCC 工具链配置
hardware/        当前硬件网表和芯片数据手册
resource/sounds/ 内置声音源文件
tools/           AStyle、字体、声音和 OTA 打包工具
build/           CMake/Ninja 构建产物
```

## 硬件信息来源

- 底层开发需要查询 MCU 管脚定义时，先查阅工程根目录下的 `hardware/mcu_pin.md`，确认端口名、物理脚号、外设复用和板级连接。
- 需要进一步核对板级网络、引脚和器件连接时，使用 `hardware/mcu_pin.md` 标注的对应版本网表。
- 使用 `hardware/stm32h723vg.pdf` 查询 STM32H723 系列的电气、封装、复用功能和时序信息。
- 涉及硬件行为时，交叉核对网表与实际驱动代码；发现二者不一致时明确指出，不凭文件名或历史结论猜测。

## PSRAM 使用约束

- 板载 PSRAM 为 OCTOSPI2 映射的 APS6404L-SQN-SN，地址范围从 `0x70000000` 开始，容量为 8 MiB。
- PSRAM 存在非对齐访问限制。直接进行半字、字或更宽的数据访问时，地址必须满足对应的自然对齐要求；不得把可能由编译器、C 库或第三方库产生非对齐访问的对象放入 PSRAM。
- 不得把 FreeRTOS 任务栈、第三方库的上下文/状态对象或其他会被当作结构体、半字、字访问的工作区放入 PSRAM。大块纯字节缓冲区确需使用 PSRAM 时，应保证所有直接标量访问均已对齐，并优先使用工程中已适配 PSRAM 的 `memcpy`、`memmove` 和 `memset` 封装。
- `src/driver/drv_sys.c` 中 PSRAM MPU 区域必须保持当前配置：shareable、non-cacheable、non-bufferable，并禁止取指。不得为了规避性能或非对齐访问问题而修改该区域的 TEX、cacheable 或 bufferable 属性；PSRAM 作为显示缓存时，更改当前配置会导致花屏。
- 内部 SRAM 空间不足时，应通过链接段把任务栈、解码器状态或工作区放入 AXI SRAM、D2 SRAM 或 D3 SRAM，不得通过改变 PSRAM 的 MPU/缓存策略解决。
- 如需求确实涉及修改 PSRAM MPU 或缓存策略，必须先停止实施并向用户确认，同时明确提示可能出现显示花屏。

## 代码格式化

使用 K&R（KR）代码风格。`astyle.bat` 使用 AStyle 的 `-A3` K&R 风格，并递归格式化 `src/` 下的 C/H 文件。

- 每次修改 C/H 后，必须在工程根目录执行一次 `.\astyle.bat`。
- 格式化后检查差异，避免第三方库或自动生成代码产生大面积无关改动。

## 命名与打印规范

- 函数名使用大驼峰命名，例如 `UartInit()`、`CreateCmdTask()`。
- 临时变量和结构体成员使用小驼峰命名，例如 `retryCount`、`bufferSize`。
- 全局变量使用 `g_` 前缀加小驼峰命名，例如 `g_cmdTaskId`、`g_systemState`。
- 结构体类型使用大驼峰加 `_t` 后缀命名，例如 `DeviceConfig_t`、`UartState_t`。
- 打印信息中的英文字母全部使用小写。

## 驱动开发约定

- 将板级驱动放在 `src/driver/`，文件名沿用 `drv_<外设>.c/.h`。
- 沿用现有公开初始化接口的 CamelCase 形式，例如 `UartInit()`、`GpioInit()`、`LcdInit()`；不要机械改成参考工程的其他命名风格。
- 在 `src/core/startup.c` 的 `Startup()` 中按硬件依赖顺序初始化驱动、USB 和任务。
- 对外接口放在头文件中，模块内部函数和状态使用 `static`。
- 动态内存优先使用 `SRAM_MALLOC`、`SRAM_FREE` 和 `SRAM_REALLOC`；跟踪分配函数在内部用 `ASSERT` 保证分配成功，因此调用处通常不重复检查 NULL。
- 新增 HAL 模块源文件时同步加入 `CMakeLists.txt` 的 `HAL_DRIVER_FILES`；普通 `src/driver/*.c` 会由 `CONFIGURE_DEPENDS` 自动收集。

## FreeRTOS 任务约定

- 将任务放在 `src/tasks/`，沿用 `<功能>_task.c/.h` 文件名。
- 使用 CMSIS-RTOS V2 创建线程、消息队列和信号量，例如 `osThreadNew`、`osMessageQueueNew`、`osSemaphoreNew`。
- 沿用 `CreateXxxTask()` 公开创建函数、`static void XxxTask(void *argument)` 任务入口和 `g_xxxTaskId` 句柄命名。
- 创建 RTOS 对象后使用 `ASSERT` 检查句柄。
- 在无限循环中使用阻塞式 RTOS 等待，避免无延时忙循环；中断回调只做轻量处理并通过队列或信号量通知任务。
- 在 `Startup()` 中创建新任务，并核对任务优先级和栈大小对系统的影响。

## test_cmd 命令通道

- 命令从 USART1 中断回调 `HAL_UART_RxCpltCallback()` 逐字节送入 `TestCmdRcvByte()`。
- 帧以 `#` 开始，以换行或下一个 `#` 结束；同一帧字节间隔超过 200 ms 时丢弃未完成帧。
- `CmdTask` 去掉开头的 `#` 后调用 `CompareAndRunTestCmd()`；未知命令会打印提示。
- 无冒号命令使用完整字符串精确匹配；带冒号命令使用包含冒号的前缀匹配，并按空格或制表符拆分参数。
- 参数上限为 16 个，命令/参数缓冲区为 256 字节。
- 使用 `RegisterTestCmd(const char *cmdString, TestCmdFunc_t func)` 注册模块命令，回调签名为 `static void XxxFunc(int argc, char *argv[])`。
- 无参数示例：注册 `"status"`，发送 `#status\n`。有参数示例：注册 `"i2c:"`，发送 `#i2c: 2 scan\n`。
- 内置命令包括 `help`、`test`、`all task info`、`heap info`、`get tick` 和 `reboot`。

## CMake 注意事项

- 普通的 `core/`、`driver/`、`tasks/`、`test/`、`utils/`、USB App/Target 源文件由 CMake glob 自动收集；新增目录、HAL 文件或 FreeRTOS 文件仍需显式更新 `CMakeLists.txt`。
- `src/utils/user_fs.c` 当前被明确排除，因为依赖的 FatFs、MD5 和块设备模块尚未移入本项目；不要在依赖未补齐时启用它。
- `CMakePresets.json` 的 preset 输出位于 `build/<Preset>`，而 `build.bat` 直接使用 `build/`。描述或排查产物时先确认使用的是哪种构建入口。
- 修改芯片型号、浮点 ABI、启动文件或内存布局时，同时核对工具链文件、编译定义、启动汇编、链接脚本和 J-Link 配置，避免配置互相矛盾。

## 常见问题

- CMake 缓存或生成文件异常：运行 `.\build.bat rebuild`。
- `copy` 未复制：确认目标盘已挂载且容量落在脚本指定区间；脚本找不到匹配盘时只警告并跳过复制。
- J-Link 烧录失败：确认设备为 STM32H723ZG、SWD 连接正常、`JLink` 在 `PATH` 中，且 `build/prism_h7.hex` 已生成。
- 片外图片、字体或声音未更新：确认使用的是 `.\build.bat full` 生成的完整 `update.bin` 并通过 bootloader 安装；`.\build.bat flash` 不写片外 NOR。
- 声音资源不可用：核对启动时 `SoundsInit()` 校验结果、`sounds.h` 地址和大小、`sounds.bin` 包头，以及 OTA 目标地址是否为 `0x90700000`。
- 图片资源不可用：核对 `UiImageInit()` 校验结果、`image_offsets.h`、`images.bin` 大小是否小于 3 MiB，以及 OTA 目标地址是否为 `0x90400000`。
- 新源码未参与编译：先确认文件位于被 glob 的目录；若为 HAL、FreeRTOS、新目录或特殊模块，显式更新 `CMakeLists.txt` 后重新配置。
- RAM 或任务栈不足：结合 `prism_h7.map`、FreeRTOS heap 统计以及各任务 `stack_size` 定位，不要仅凭总 RAM 数值判断。
