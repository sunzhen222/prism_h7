# prism_h7 APP 外部 NOR XIP 调试记录

> 记录日期：2026-07-19  
> 目标芯片：STM32H723ZG  
> 外部 NOR Flash：W25Q128JV（16 MiB）  
> APP XIP 起始地址：`0x90000000`

## 1. 文档目的

本文档记录 prism_h7 将 APP 从片内 Flash 迁移到片外 NOR Flash 执行后，出现的黑屏、异常跳转和严重帧率下降问题，以及已实施的修改、验证结果和后续优化方向。

当前状态为：

- Bootloader 可完成外部 NOR 固件升级，并跳转到 `0x90000000` 执行 APP。
- APP 已能正常启动，黑屏及 UsageFault 问题已解决。
- 帧率问题尚未解决：静态画面仅 **8～9 FPS**，动态滑动时仅 **约 1 FPS**，当前基本不可用。

## 2. 存储器布局与运行方式

| 区域 | 地址/大小 | 用途 |
| --- | --- | --- |
| 片内 Flash | `0x08000000`，Bootloader 当前限制在 128 KiB 内 | Bootloader |
| 外部 NOR 前 8 MiB | `0x90000000` 开始 | APP 代码、常量和中断向量表，XIP 执行 |
| 外部 NOR 后半区 | NOR 偏移 `0x00800000` 开始 | FatFs 及后续数据分区 |
| 外部 PSRAM | `0x70000000` 区域 | LVGL 绘制缓冲和大块数据 |

APP 链接脚本已将 `FLASH` 起始地址由片内 APP 地址改为 `0x90000000`，长度为 8 MiB；中断向量表 `VTOR` 也改为 `0x90000000`。Bootloader 的 APP 向量校验、固件擦除、写入和跳转目标同步改为外部 NOR。

## 3. APP 跳转后黑屏问题

### 3.1 现象

COM11 最初只能看到 Bootloader 打印：

```text
prism_h7 bootloader
reset rsr:0x01420000 soft pin
jump to app at 0x90000000
```

随后屏幕黑屏，没有 APP 串口输出。问题不是单一原因，而是外部 XIP 对跳转环境、OSPI 状态、访存属性和代码访问方式提出了新要求。

### 3.2 原因一：Bootloader 跳转前破坏了 XIP 环境

Bootloader 原跳转流程在进入 APP 前调用了全局 `HAL_DeInit()`。该调用会进入 MSP 反初始化流程，关闭或重置 OSPI 所依赖的外设、GPIO 或时钟状态。

对片内 Flash APP，跳转前将外设全部恢复默认通常没有问题；对从 `0x90000000` 执行的 APP，CPU 的下一条指令就需要 OSPI memory-mapped 模式，因此不能在跳转前破坏 OSPI1 映射链路。

解决方式：

- 删除 Bootloader 跳转前的全局 `HAL_DeInit()`。
- 只对明确需要清理的外设做定向处理，当前对 TIM2 执行 force reset/release reset。
- 关闭 SysTick 和全局中断，清除 NVIC enable/pending 状态。
- 设置 `VTOR = 0x90000000`，加入 `DSB`/`ISB`，恢复 MSP 后跳转。
- 保持 OSPI1 为 enable 且 memory-mapped 状态。

### 3.3 原因二：APP 不能重新初始化正在取指的 OSPI1

APP 运行时如果按普通外设启动流程重置、禁用或重新配置 OSPI1，会在执行当前代码时切断后续取指，直接导致跑飞或锁死。

解决方式：

- APP 的 Flash 初始化改为“接管”Bootloader 已建立的 OSPI1 memory-mapped 状态，不再重置 Flash 和控制器。
- 接管时检查 OSPI1 `EN` 位和 `FMODE` 是否为 memory-mapped，然后恢复 HAL handle 的必要软件状态。
- QSPI/OSPI 管理器发现 OSPI1 已是 memory-mapped 时直接返回，避免再次关闭当前 XIP 通道。
- OSPI1 的 XIP 读参数必须由 Bootloader 建立并保持，APP 只接管使用。

### 3.4 原因三：Bootloader 和 APP 共用 TIM2 HAL Tick 的遗留状态

Bootloader 和 APP 都使用 TIM2 作为 HAL tick。APP 的 `HAL_Init()` 会在 `SystemClockConfig()` 之前调用 `HAL_InitTick()`。如果 TIM2 继承了 Bootloader 的运行、更新标志或 pending IRQ 状态，APP 早期启动可能进入异常或表现不稳定。

解决方式：

- Bootloader 跳转前对 TIM2 定向复位。
- APP `HAL_InitTick()` 先禁用 TIM2 IRQ，使能时钟并 force reset/release reset TIM2。
- 根据 APP 当前 APB 时钟重新计算分频和初始化定时器。
- 启动前清除 update flag 和 NVIC pending IRQ，再设置优先级并开启中断。

### 3.5 原因四：非对齐 `memcpy` 引发 UsageFault

APP 能进入后，J-Link 抓到 `UsageFault/UNALIGNED`。根因是 newlib 默认 `memcpy` 在某些长度下使用字访问，而源地址可能是外部 NOR 中的非 4 字节对齐常量、字体或 LVGL 数据。当前 OSPI/MPU 访问路径不能安全完成这类非对齐字读取。

解决方式：

- 增加 `src/utils/xip_memcpy.c`，覆盖库中默认 `memcpy`。
- 只有当源和目的地址都按 4 字节对齐时才使用 32 位复制，否则全程使用字节复制。
- 使用 `no-tree-loop-distribute-patterns` 防止编译器将该实现再次优化回 `memcpy` 调用。

### 3.6 必要的 XIP 配套修改

除上述直接故障点外，为保证 XIP 稳定运行还实施了以下修改：

1. APP 向量表基地址改为 `0x90000000`。
2. MPU 将外部 NOR 配置为可读区域，并用更高优先级的重叠 MPU region 将前 8 MiB 设为可执行、可缓存。
3. 开启 I-Cache，后续性能试验中同时开启 D-Cache。
4. 外部 NOR 擦除和编程时必须退出 memory-mapped 模式，因此整条 Flash 操作路径不能在外部 NOR 上取指。
5. 链接脚本增加 `.ramfunc`，将 Flash 驱动、HAL OSPI 关键代码和 tick 路径放入 ITCM；启动汇编在进入 C 环境前将 `.ramfunc` 从 NOR 拷贝到 ITCM。
6. Flash 擦写过程关中断，退出映射前执行 `DSB`，完成后恢复 memory-mapped 并执行 `DSB`/`ISB`。若映射恢复失败，则复位系统，避免继续从无效 XIP 窗口取指。
7. APP 保护前 8 MiB 代码分区，并拒绝将位于外部 NOR 的缓冲作为 Flash 编程源数据。

### 3.7 黑屏问题最终验证

修改后完成了以下验证：

- COM11 可看到 APP 完整启动打印，包括 build time 和 `touch pad chip: ft6336`。
- J-Link 观察到 PC 持续在 `0x900xxxxx` 的 LVGL/APP 代码中运行。
- `VTOR = 0x90000000`。
- `CFSR = 0`，`HFSR = 0`，观察期间无新的 HardFault/UsageFault。
- OSPI1 保持 memory-mapped 状态，系统无异常复位。
- 升级文件已成功解密、校验、写入外部 NOR，Bootloader 打印 `update installed successfully` 后可跳转运行。

因此，本次“跳转后立即黑屏”的功能性问题已解决。

## 4. 帧率问题

### 4.1 当前实测状态

| 场景 | 当前帧率 | 可用性 |
| --- | --- | --- |
| 画面静止 | 8～9 FPS | 明显偏低 |
| 动态滑动 | 约 1 FPS | 严重卡顿，基本不可用 |

其中，静态 8～9 FPS 通过 LVGL 性能显示和 J-Link 观察确认；滑动约 1 FPS 为当前人工操作观察结果。

### 4.2 当前显示链路

- 分辨率：320 × 480。
- 像素格式：RGB565，每像素 2 字节。
- 使用两个完整屏幕大小的绘制缓冲，每个 307,200 字节，合计 614,400 字节。
- 两个绘制缓冲都由 `EXT_MALLOC()` 放置在外部 PSRAM。
- LVGL 使用 `LV_DISPLAY_RENDER_MODE_PARTIAL`。
- flush 通过 MDMA 将 RGB565 数据写入 FMC 16 位 LCD 接口。
- LVGL 开启 DMA2D 绘制加速，但 DMA2D 中断模式未开启。
- `LV_DEF_REFR_PERIOD = 33 ms`，理论上限约为 30 FPS；当前连 10 FPS 都未达到，因此刷新周期不是当前主要限制。

注意：将绘制缓冲放在外部 PSRAM 是原有设计。APP 从片内 Flash 执行时，相同设计没有出现当前的严重帧率问题，因此“缓冲位于 PSRAM”不能解释本次 XIP 迁移后的性能回退，不将其定为本次回退的根因。

### 4.3 已完成的定位与试验

#### 4.3.1 PC 采样

J-Link 对运行 PC 进行多次采样时，约 82%～84% 样本位于非 idle 代码。频繁出现的热点包括：

- LVGL 样式属性查找：`get_prop_core`、`get_selector_style_prop`。
- 字体和字形查找：`get_glyph_dsc_id`、`get_kern_value`。
- RGB565 软件混合：`lv_draw_sw_blend_color_to_rgb565`。
- 布局、样式和无效区处理相关代码。

采样中没有看到 LCD MDMA 等待或 flush 路径长时间占据绝对主导，所以当前更像是 CPU 渲染及 XIP 取指吞吐受限，而不是单纯等待 LCD 传输完成。

#### 4.3.2 PSRAM MPU 属性修改

已将 PSRAM MPU 从不合适的 TEX=0/C=0/B=0、Shareable 类属性，调整为 Normal memory、non-cacheable、non-shareable。运行时 MPU region 2 的 `RASR = 0x1308002d`。

结果：访存属性更合理，系统无新的 fault，但静态帧率仍为 8～9 FPS，没有可观测提升。

#### 4.3.3 开启 D-Cache

APP 已在启动时同时开启 D-Cache 和 I-Cache。运行时：

- `SCB_CCR = 0x00070200`，I-Cache 和 D-Cache 均已开启。
- NOR 可执行重叠区域的 MPU region 4 `RASR = 0x060a002d`。
- `CFSR = 0`，`HFSR = 0`。

结果：静态帧率仍为 8～9 FPS，没有可观测提升。

因此，PSRAM MPU 属性错误和 D-Cache 未开启虽然都需要修正，但它们不是当前 8～9 FPS/1 FPS 的决定性瓶颈。

### 4.4 当前最可能的主要瓶颈

当前结论是“高概率，仍需 A/B 实验定论”：**LVGL 大量热代码从外部 NOR XIP 取指，I-Cache miss 代价太高，是本次迁移后性能严重回退的主要嫌疑点。**

依据如下：

1. 在绘制缓冲同样位于 PSRAM 的前提下，片内 Flash 执行时没有该级别的帧率问题，回退与 XIP 迁移高度相关。
2. STM32H723 I-Cache 容量远小于 APP 和 LVGL 代码工作集。样式查找、字体、布局、无效区计算和软件混合会在较大代码范围内频繁跳转，容易造成 I-Cache 抖动。
3. 静态时已只有 8～9 FPS；滑动时由于无效区扩大、布局/样式计算增多和软件混合量上升，帧率进一步降到约 1 FPS，符合 XIP 取指延迟被放大的特征。
4. 开启 D-Cache 主要影响数据访问，不能直接消除 I-Cache miss 时从外部 NOR 取指的延迟，因此 D-Cache 实验无明显收益与该推断并不矛盾。
5. PC 采样中 CPU 主要活跃于 LVGL 样式、字体和软件混合代码，而非长时间停在 MDMA flush 等待中。

### 4.5 当前 NOR XIP 读参数

Bootloader 当前使用以下配置建立 OSPI1 memory-mapped 模式：

- 读指令：`0x6b` Quad Output Fast Read。
- 阶段模式：1-1-4，即指令和地址使用单线，数据使用四线。
- Dummy cycle：8。
- SIOO：每次命令都发送指令。
- OSPI 分频：2；当前时钟树下实际 OSPI 时钟约为 100 MHz。

该配置保证了当前稳定取指，但未针对 STM32H723 I-Cache line fill 和随机取指效率做性能优化。`0x6b` 的地址阶段仍为单线，每次取数都发指令，在频繁 I-Cache miss 时会带来较大固定开销。

### 4.6 其他可能因素

以下项目可能影响绝对帧率，但根据当前证据，不优先认定为本次从片内 Flash 迁移到 XIP 后严重回退的根因：

- FMC LCD 写时序偏保守。
- PSRAM 带宽或等待周期。
- DMA2D 只加速受支持的 fill/blit/blend，不能加速 LVGL 样式查找、布局、字体解析和全部软件路径。
- 滑动时无效区过大或对象树/样式复杂度过高。
- LVGL 当前性能监视中 CPU 和 render time 统计不完整，显示的 `0% cpu` 或 `0 ms` 不能作为 CPU 空闲的证据。

## 5. 后续帧率优化计划

建议按以下优先级执行，每次修改都保留静态和滑动场景的 A/B 数据。

### 优先级 1：将 LVGL 热代码放入 ITCM 做 A/B 实验

先不进行大规模重构，选择 PC 采样中的热点模块放入 ITCM，对比静态和滑动帧率：

- LVGL 样式查找。
- 字体 `fmt_txt`/字形/字距查找。
- RGB565 软件混合。
- 布局、刷新和无效区核心路径。

如果帧率显著上升，即可定量证明外部 NOR 取指是主要瓶颈。由于 ITCM 容量有限，需结合 map 文件精选高收益函数，并扣除现有 `.ramfunc` 的占用。

### 优先级 2：优化 NOR XIP 读模式

结合 W25Q128JV 数据手册和实际板级时序验证，评估：

- 将 `0x6b` 1-1-4 Quad Output Read 改为 `0xeb` 1-4-4 Quad I/O Read。
- 启用合适的 SIOO/连续读取方式，减少每次 cache line fill 的指令和地址阶段开销。
- 评估 wrap/burst 长度与 Cortex-M7 I-Cache line fill 的匹配。
- 在 100 MHz 下校准 dummy cycle、sample shifting 和 DLYB，并做高低温/供电波动下的稳定性验证。

因为 APP 只接管 Bootloader 留下的 memory-mapped 配置，上述 XIP 读参数应首先在 Bootloader 中修改。

### 优先级 3：建立可重复的时间分解

使用 DWT cycle counter 记录以下时间，分别采集静态和连续滑动场景：

- `lv_timer_handler()` 总耗时。
- 布局/无效区处理耗时。
- 软件渲染耗时。
- DMA2D 同步等待耗时。
- LCD MDMA flush 启动、等待和完成耗时。
- 每帧无效区数量、总像素数和实际传输字节数。

同时修正 LVGL sysmon CPU/render time 统计，使屏上数据可以用于回归对比。

### 优先级 4：在确认 XIP 收益后再优化显示与 PSRAM 链路

- 测量并逐步收紧 FMC LCD 写时序。
- 评估 DMA2D 异步中断模式，减少 CPU 同步等待。
- 检查 DMA2D、MDMA 和 CPU 之间的 cache coherency 和对齐要求。
- 检查滑动时是否导致过大无效区，减少不必要的全屏重绘。
- 根据测量结果再评估 partial buffer 高度、双缓冲与刷新流水线，不将“PSRAM 缓冲”本身作为优先改动项。

## 6. 调试与升级注意事项

- APP UART1 日志使用 **COM11**。
- J-Link 目标器件使用 STM32H723ZG。
- 调试 XIP 时需同时检查 `PC`、`VTOR`、`CFSR`、`HFSR`、OSPI1 `CR/FMODE` 和 MPU 属性。
- 如 APP MSC 在复制 `update.bin` 时中断，优先进入 Bootloader Recovery MSC 完成升级；本次已通过 Recovery 通道完成升级和自动安装验证。
- 修改 Bootloader OSPI 参数时，必须确保从 Bootloader 跳转到 APP 的整个过程不关闭 OSPI1 memory-mapped 模式。
- 任何需要退出 OSPI memory-mapped 的函数及其完整调用链都必须位于 ITCM/片内 RAM，且期间不能进入位于外部 NOR 的中断处理函数。

## 7. 主要修改文件索引

APP 主要涉及：

- APP 链接脚本：FLASH 地址、XIP 长度、`.ramfunc` 与 ITCM 配置。
- `src/core/system_stm32h7xx.c`：中断向量表基地址。
- `src/core/stm32h7xx_hal_timebase_tim.c`：TIM2 tick 清理和重新初始化。
- `src/core/main.c`：I-Cache/D-Cache 开启。
- `src/driver/drv_flash.c`：接管 OSPI memory-mapped 状态、安全擦写和映射恢复。
- `src/driver/drv_qspi.c`：XIP 运行时避免重置 OSPI1。
- `src/driver/drv_sys.c`：PSRAM/NOR MPU 属性。
- `src/utils/xip_memcpy.c`：外部 NOR 非对齐访问安全的 `memcpy`。
- APP startup 汇编：启动时拷贝 `.ramfunc`。
- `src/porting/lv_port_disp.c`、`src/porting/lv_conf.h`：LVGL 缓冲、刷新和 DMA2D 配置。

Bootloader 主要涉及：

- Bootloader 链接脚本：片内 Flash 空间限制。
- `src/core/main.c`：APP 向量校验、跳转流程和 TIM2 定向复位。
- `src/driver/drv_flash.c`：W25Q128JV 初始化、擦写和 memory-mapped XIP 读配置。
- `src/core/flash_map.h` 及升级模块：外部 NOR 代码/FatFs 分区、APP 写入和校验。
- MPU 配置：将 `0x90000000` 的 APP 区域设为可执行。

## 8. 结论

外部 NOR 中的 APP 已能稳定启动和执行。黑屏问题的根因包括 Bootloader 跳转前破坏 OSPI XIP 环境、APP 重复初始化取指控制器、TIM2 tick 遗留状态，以及外部 NOR 非对齐字访问引发的 UsageFault。通过保留 OSPI memory-mapped 环境、APP 接管控制器、定向清理 TIM2、增加安全 `memcpy`、配置 MPU/cache 和将 Flash 擦写路径放入 ITCM，已解决启动和黑屏故障。

当前剩余的核心问题是性能：静态仅 8～9 FPS，滑动约 1 FPS。PSRAM MPU 属性和 D-Cache 已修正，但帧率无明显改善。结合迁移前后差异和 PC 采样，后续应首先用“LVGL 热代码迁入 ITCM”做定量 A/B 验证，随后优化 Bootloader 中的 NOR XIP 读模式和时序。
