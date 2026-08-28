# UART 屏幕传输功能开发要求

## 1. 文档用途

本文档是供后续 AI 或开发人员直接实施的完整规格。实现范围包括：

- Windows WinForms 程序：选择串口和图像传输波特率，截取 Windows 桌面指定矩形，通过串口持续发送未压缩像素；
- 通信协议：正常命令模式的启动协商、图像模式的二进制帧、停止和异常恢复；
- STM32H723 固件：USART1 DMA 接收、模式切换、帧校验、PSRAM 缓冲和 LCD MDMA 刷新；
- 保留 USART1 现有命令接收和 `printf` 输出能力，图像传输期间允许暂停，退出后必须恢复。

本功能的目标是直观展示不同 UART 波特率下传输一帧原始图像所需的时间，不使用 JPEG、RLE、差分、脏矩形或其他压缩/减量算法。

## 2. 固定约束

- 目标 MCU 为 STM32H723ZGT6。
- 串口转换芯片为 CH343，最高图像传输波特率为 6000000。
- USART1 使用 8 数据位、无校验、1 停止位、无硬件流控，即 8N1。
- 板上 USART1 接口只有 TX、RX、GND，不使用 RTS/CTS。
- LCD 物理分辨率为 320 × 480，像素格式为 RGB565。
- 图像数据必须是未压缩、逐行、无行填充的 RGB565。
- 不缩放图像。Windows 截取宽度不得超过 320，高度不得超过 480。
- 每次图像会话内宽度和高度固定；修改宽度或高度必须结束当前会话后重新开始。
- Windows 起始坐标只影响桌面截取，不发送给 MCU。MCU 始终从 LCD 坐标 `(0, 0)` 开始显示。
- 图像宽度或高度小于 LCD 尺寸时，进入图像模式时先将整个 LCD 清为黑色，随后只更新左上角有效区域。

## 3. 总体状态机

### 3.1 正常模式

- USART1 正常模式和默认波特率固定为 921600。
- USART1 继续接收现有的 `#...\n` 测试命令。
- `printf` 继续通过 USART1 输出。
- USART1 RX 改为 DMA 后，命令格式、200 ms 字节间超时、命令队列和命令行为不得改变。

### 3.2 进入图像模式

1. Windows 程序以正常模式波特率 921600 打开所选串口。
2. Windows 程序发送启动文本命令，携带图像传输波特率、宽度和高度。
3. MCU 校验参数并在 921600 波特率下回复切换确认文本。
4. MCU 暂停 USART1 普通命令输入和普通日志输出，停止当前 USART1 RX DMA。
5. MCU 和 Windows 程序在约定延时内将 USART1 切换到图像传输波特率。
6. MCU 重新启动 RX DMA，并发送二进制 `READY` 包。
7. Windows 收到并校验 `READY` 后开始逐帧传输。

### 3.3 图像模式

- Windows 每次只允许发送一帧，收到对应 `FRAME_ACK` 或 `FRAME_NACK` 后才能发送下一帧。
- MCU 收完整帧并校验 CRC32，校验通过后使用 LCD MDMA 显示。
- MCU 完成 LCD 刷新后发送 `FRAME_ACK`。
- Windows 收到 ACK 后重新截取当前桌面区域并发送下一帧，不缓存历史帧。
- 图像模式期间 USART1 禁止输出普通日志，只有本协议二进制回复可以发送。

### 3.4 退出图像模式

- Windows 的“结束”按钮发送 `STOP` 包。
- MCU 停止接收新帧，等待正在进行的 LCD MDMA 完成，回复 `STOP_ACK`。
- MCU 确认 `STOP_ACK` 已从 UART 发出后，停止图像 RX DMA，恢复 USART1 到 921600 波特率。
- MCU 清空二进制协议解析状态，重新启动正常模式 RX DMA，并恢复测试命令和 `printf`。
- MCU 恢复 LVGL 对 LCD 的刷新权限，并触发一次完整界面刷新。
- Windows 收到 `STOP_ACK` 后停止采集，将本地串口恢复为 921600，然后关闭串口。

### 3.5 异常恢复

- 图像模式中连续 3000 ms 没有收到任何新 UART 字节时，MCU 必须自动退出图像模式并恢复正常模式。
- UART 出现 framing、noise、overrun 或 DMA 错误时，丢弃当前包并尝试恢复 DMA；无法恢复时直接退出图像模式。
- Windows 程序退出、串口消失、串口读写异常或协议连续失败时，应关闭串口并回到空闲状态。
- 即使 Windows 程序异常退出，设备也必须在超时后重新接受原有 `#...\n` 命令。

## 4. Windows WinForms 程序开发要求

### 4.1 技术要求

- 使用 C# Windows Forms，建议使用 .NET 8 Windows。
- 工程启用 Per-Monitor V2 DPI awareness，界面中的起始坐标和截取尺寸按物理像素解释。
- 串口协议处理、桌面截图、RGB565 转换和发送循环必须在后台任务执行，不得阻塞 UI 线程。
- UI 更新通过 `BeginInvoke`、`Invoke` 或同步上下文切回 UI 线程。
- 串口参数固定为 8N1、`Handshake.None`、DTR 关闭、RTS 关闭。

### 4.2 界面控件

窗体至少包含以下控件：

| 控件 | 要求 |
|---|---|
| 串口选择 | `ComboBox`，只允许选择枚举到的串口；列表末尾提供“刷新”项 |
| 图像波特率 | `ComboBox`，允许选择 921600、1000000、2000000、3000000、4000000、6000000，默认选择 921600 |
| 起始 X | `NumericUpDown`，有符号整数，默认 0 |
| 起始 Y | `NumericUpDown`，有符号整数，默认 0 |
| 截取宽度 | `NumericUpDown`，范围 1～320，默认 320 |
| 截取高度 | `NumericUpDown`，范围 1～480，默认 480 |
| 开始按钮 | 开始协商和图像传输 |
| 结束按钮 | 请求停止；仅在开始中或传输中可用 |
| 状态文本 | 显示空闲、切换波特率、等待设备、传输中、停止中和错误信息 |
| 统计文本 | 显示已完成帧数、有效载荷字节数、当前帧耗时、有效载荷速率和实际 FPS |

不要求添加图片预览、压缩质量、缩放方式或虚拟显示器驱动相关控件。

### 4.3 串口枚举和刷新方法

窗体加载时执行一次统一的 `RefreshSerialPorts()`：

1. 调用 `SerialPort.GetPortNames()` 获取当前已经存在的串口。
2. 去重后按照 COM 后面的数字自然排序，例如 COM2 排在 COM10 前面。
3. 更新列表前保存当前选择。
4. 清空列表，加入全部有效串口，最后加入“刷新”项。
5. 当前选择仍存在时保持选择；否则优先选择配置文件保存的串口；仍无匹配时选择第一个有效串口。
6. 没有有效串口时禁用“开始”按钮，不得把“刷新”当作有效端口。
7. 枚举异常只更新状态并保留程序运行，不得导致窗体退出。

用户选择“刷新”项时，不打开串口，而是再次调用 `RefreshSerialPorts()`。刷新过程需要防止 `SelectedIndexChanged` 重入。

窗体还应重写 `WndProc` 监听 Windows 设备变化：

- `WM_DEVICECHANGE = 0x0219`；
- `DBT_DEVICEARRIVAL = 0x8000`；
- `DBT_DEVICEREMOVECOMPLETE = 0x8004`；
- 当 `lParam` 非零且设备类型为端口设备时，通过 `BeginInvoke` 调用 `RefreshSerialPorts()`；
- 不因为出现一个新串口而自动开始传输；
- 当前正在使用的串口消失时，立即取消发送循环、关闭串口、恢复按钮状态并显示断开信息；
- 必须先调用基类 `WndProc`，不能影响窗体的其他系统消息处理。

### 4.4 配置文件

- 配置文件名固定为 `uart_display_config.json`。
- 文件必须位于 EXE 所在目录，路径使用 `AppContext.BaseDirectory` 组合，不使用当前工作目录。
- 文件编码为 UTF-8。
- 保存以下参数：串口名、图像传输波特率、起始 X、起始 Y、截取宽度、截取高度。
- 点击“开始”且参数校验通过时保存一次；正常关闭窗体时再保存一次。
- 文件不存在、字段缺失或 JSON 损坏时使用默认值，不允许程序启动失败。
- 写入失败时显示明确错误，但不能让程序崩溃。

配置文件结构：

```json
{
  "portName": "COM5",
  "baudRate": 921600,
  "startX": 0,
  "startY": 0,
  "width": 320,
  "height": 480
}
```

### 4.5 参数校验

- 端口名必须来自当前串口枚举结果。
- 图像波特率必须来自支持列表。
- 宽度范围为 1～320，高度范围为 1～480。
- 截取矩形必须完全位于 `SystemInformation.VirtualScreen` 内。
- 多显示器位于主屏左侧或上方时，起始 X/Y 可以为负数。
- 参数不合法时禁止打开串口，并在状态区指出具体字段。

### 4.6 截图和 RGB565 转换

- 每收到一帧 ACK 后再截取一次最新桌面画面。
- 使用 Windows 屏幕复制能力截取配置的 `(startX, startY, width, height)` 矩形。
- 中间位图使用 32 位 BGRA 或 ARGB 格式，再逐像素转换为 RGB565。
- 不允许改变图像尺寸，不允许压缩，不允许跳过相同像素。
- 按从上到下、从左到右的顺序生成连续像素数据，不保留位图行 stride 填充。
- RGB565 计算公式为：

```text
rgb565 = ((red & 0xf8) << 8) | ((green & 0xfc) << 3) | (blue >> 3)
```

- 每个 RGB565 像素按小端顺序发送，即低字节在前、高字节在后。
- payload 长度必须严格等于 `width * height * 2`。
- 截图或转换失败时停止发送，不发送不完整帧。

### 4.7 串口线程和发送节奏

- 正常控制命令始终先用 921600 波特率发送；界面选择的是图像模式波特率。
- 串口打开后先清空旧输入，再发送启动文本命令。
- 收到切换确认文本后立即设置本地串口为选择的图像波特率，并等待二进制 `READY`。
- 使用一个专用接收循环解析设备返回的二进制包，不依赖 UI 线程中的 `DataReceived` 事件处理完整协议。
- 任意时刻最多有一帧未确认数据。
- 收到 `FRAME_ACK` 后更新统计并发送下一帧。
- 收到 `FRAME_NACK` 后累计错误数，丢弃旧截图并重新截取一帧；连续 3 次 NACK 时停止会话。
- 单包写超时根据波特率和包长度动态计算，至少为理论发送时间的 2 倍再加 2000 ms。
- 点击“结束”时设置取消请求；如果当前帧正在写串口，允许它完成，然后发送 `STOP`，不得直接把 `STOP` 字节插入图像 payload。
- 关闭窗体时执行与“结束”相同的停止流程；若设备无响应，等待有限超时后强制关闭串口。

### 4.8 速度统计

Windows 程序至少显示：

- 完成帧数；
- 累计 RGB565 payload 字节数；
- MCU 在 `FRAME_ACK` 中报告的本帧接收时间；
- 有效载荷速率：`payloadLength / receiveTime`；
- 实际帧率：相邻有效 ACK 的时间间隔倒数；
- 理论未压缩帧率：`baudRate / (10 * (payloadLength + 32))`。

其中二进制包固定开销为 28 字节头部和 4 字节 payload CRC32。统计值用于展示，不参与流控。

## 5. 正常模式启动命令

### 5.1 启动命令

Windows 在 921600 波特率发送 ASCII：

```text
#uart display: start <baudRate> <width> <height>\n
```

这里的 `\n` 表示实际发送一个 LF 字节 `0x0a`，不是发送反斜杠和字母 n 两个字符。

示例：

```text
#uart display: start 6000000 320 480\n
```

固件通过现有 `RegisterTestCmd()` 注册 `uart display:` 命令。命令回调只负责解析、校验并向图像任务提交进入请求，不在 CmdTask 中执行长时间等待。

### 5.2 成功回复

MCU 在正常波特率发送：

```text
uart display switch <baudRate> <width> <height> 200\n
```

最后一个参数是波特率切换等待时间，单位为 ms。MCU 确认该行已发送完成后暂停普通输出，等待 200 ms，再切换波特率并发送二进制 `READY`。

### 5.3 失败回复

参数或状态不允许时，MCU 保持正常模式并回复：

```text
uart display error <errorCode>\n
```

错误码使用十进制，含义与二进制 NACK 错误码一致。所有设备打印信息中的英文字母保持小写。

## 6. 二进制通信协议

### 6.1 字节序和 CRC

- 所有多字节整数均为小端序。
- CRC 使用标准 CRC-32/ISO-HDLC：反射多项式 `0xedb88320`。
- 固件使用现有 `crc32_ieee(0, data, length)`。
- PC 实现必须用字符串 `123456789` 验证结果为 `0xcbf43926`。

### 6.2 固定包头

每个二进制包由 28 字节包头、`payloadLength` 字节 payload 和 4 字节 payload CRC32 组成。

| 偏移 | 长度 | 字段 | 说明 |
|---:|---:|---|---|
| 0 | 4 | magic | 固定字节 `55 44 53 50`，小端整数为 `0x50534455` |
| 4 | 1 | version | 固定为 1 |
| 5 | 1 | type | 包类型 |
| 6 | 2 | flags | 版本 1 固定为 0 |
| 8 | 4 | sequence | 帧序号；控制包使用当前序号或 0 |
| 12 | 4 | payloadLength | payload 字节数 |
| 16 | 4 | arg0 | 随包类型定义 |
| 20 | 4 | arg1 | 随包类型定义 |
| 24 | 4 | headerCrc32 | 对偏移 0～23 的 24 字节计算 CRC32 |

payload 后始终附加 4 字节 `payloadCrc32`。无 payload 的包，其 `payloadLength` 和 `payloadCrc32` 均为 0。

接收端只有在 magic、version、flags、长度范围和 header CRC32 全部有效后，才允许根据 `payloadLength` 接收 payload。解析失败时逐字节搜索下一处 magic，不能复位设备。

### 6.3 包类型

| type | 名称 | 方向 | payload | arg0 | arg1 |
|---:|---|---|---|---|---|
| `0x01` | FRAME_DATA | PC → MCU | RGB565 原始帧 | 低16位为宽，高16位为高 | 像素格式，固定为1 |
| `0x02` | STOP | PC → MCU | 无 | 0 | 0 |
| `0x80` | READY | MCU → PC | 无 | 低16位为宽，高16位为高 | 当前图像波特率 |
| `0x81` | FRAME_ACK | MCU → PC | 无 | MCU 接收本包耗时，单位 us | 已接收 payload 字节数 |
| `0x82` | FRAME_NACK | MCU → PC | 无 | 错误码 | 0 |
| `0x83` | STOP_ACK | MCU → PC | 无 | 0 | 0 |

宽高打包方式：

```text
dimensions = width | (height << 16)
```

### 6.4 FRAME_DATA 要求

- `sequence` 从 1 开始逐帧递增，32 位回绕允许从 0 继续。
- 宽高必须与本次会话启动参数完全一致。
- `payloadLength` 必须等于 `width * height * 2`，且不得超过 307200。
- payload 是连续 RGB565 小端像素，无行头、无行尾、无 padding。
- MCU 从识别到有效包头并开始接收该帧起计时，在收到并校验 payload CRC 后停止计时。
- CRC 正确时显示完整帧，LCD MDMA 完成后返回同 sequence 的 `FRAME_ACK`。
- CRC 或格式错误时不显示当前帧，返回同 sequence 的 `FRAME_NACK`。

### 6.5 NACK 错误码

| 错误码 | 含义 |
|---:|---|
| 1 | 当前状态不允许 |
| 2 | 不支持的波特率 |
| 3 | 宽度或高度非法 |
| 4 | 包头版本或 flags 非法 |
| 5 | 包头 CRC 错误 |
| 6 | payload 长度错误 |
| 7 | payload CRC 错误 |
| 8 | UART 或 DMA 错误 |
| 9 | LCD 刷新失败 |
| 10 | 内存或内部状态错误 |

## 7. 嵌入式端开发要求

### 7.1 建议模块划分

- `src/driver/drv_uart.c/.h`
  - USART1 时钟、波特率、DMA 和模式切换；
  - UART4 现有行为保持不变；
  - 提供正常模式与图像模式切换接口；
  - DMA/USART 中断中只记录状态并通知任务。
- `src/application/uart_display.c/.h`
  - 协议常量、包头结构、CRC、解析状态机和显示会话状态；
  - 管理 PSRAM framebuffer；
  - 提供进入、停止和异常退出接口。
- `src/tasks/uart_display_task.c/.h`
  - 阻塞等待 DMA 数据和控制请求；
  - 正常模式把收到的字节批量转交现有命令解析；
  - 图像模式执行二进制协议解析、LCD 刷新和回复。

文件名可在实现时按现有工程结构微调，但驱动层、协议层和任务层职责不得混在 USART 中断中。

### 7.2 USART1 时钟和波特率

- USART1 正常模式和默认波特率仍为 921600。
- 建议 USART1 kernel clock 使用工程现有 PLL2Q 的 180 MHz。
- 180 MHz 时 921600 的实际波特率约为 923077，误差约为 0.16%，满足正常通信要求。
- 180 MHz 时 1000000、2000000、3000000、4000000、6000000 均可在 16 倍采样下整除，6000000 使用分频 30。
- 必须保证 PLL2 在 USART1 初始化前已经稳定，并与 ADC、I2S 当前使用的 PLL2 参数统一管理，不能由多个模块以不同参数重复配置。
- 波特率切换必须停止 RX DMA、等待 TX complete、清错误标志，然后调用 HAL 重新初始化 USART1；禁止在 DMA 工作时直接修改 BRR。

### 7.3 USART1 RX DMA

- USART1 RX 不再使用逐字节 `HAL_UART_Receive_IT()`。
- 使用 DMA1 空闲 stream，例如 DMA1 Stream2，并配置 `DMA_REQUEST_USART1_RX`。
- DMA 为 peripheral-to-memory、byte alignment、memory increment、circular mode。
- 使用 16 KiB 环形缓冲，放入 `.d2_ram`，并保持 32 字节对齐。
- DTCM 不得作为 UART DMA 缓冲。
- 必须通过 MPU non-cacheable 属性或正确的 D-Cache invalidate 处理 DMA 与 CPU 的一致性；不得修改 PSRAM 当前 MPU 属性。
- 使用 IDLE、half-transfer 和 transfer-complete 事件推进 DMA 生产位置。
- ISR 和 HAL DMA/UART 回调只保存生产位置、错误状态并通过 thread flag 或信号量唤醒任务，不解析命令、不计算整帧 CRC、不操作 LCD。
- 环形缓冲至少每半缓冲唤醒一次；在 6000000 波特率下必须避免任务超过一个环形周期未处理导致覆盖。

### 7.4 正常命令模式兼容

- DMA 接收到的数据由 UART RX 任务按原始顺序逐字节调用 `TestCmdRcvByte()`，从而保留现有命令语义。
- `UartStart()` 启动 USART1 RX DMA，同时继续启动 UART4 的现有接收方式。
- `HAL_UART_RxCpltCallback()` 中 USART1 的单字节逻辑移除，UART4 逻辑保留。
- 新增清理命令半帧状态的接口，进入和退出图像模式时调用，避免残留 `#` 命令污染下一模式。
- 退出图像模式后必须再次验证 `#help\n`、`#get tick\n` 等现有命令可用。

### 7.5 USART1 TX 和日志隔离

- 正常模式下 `_write()` 行为保持不变。
- 进入图像模式前，等待启动确认文本发送完成。
- 图像模式期间 `_write()` 不得向 USART1 写普通文本；可以直接丢弃并返回原始长度，避免其他任务阻塞。
- 协议回复使用独立的 `Uart1DisplayTransmit()`，不经过 `_write()`。
- 协议 TX 使用互斥或单任务串行化，禁止 ACK、NACK、STOP_ACK 相互穿插。
- 退出图像模式并恢复正常 RX 后再恢复 `_write()`。

### 7.6 framebuffer 和 PSRAM

- 进入图像模式后按 `width * height * 2` 从 PSRAM 分配一个 framebuffer。
- framebuffer 只存原始像素字节，不在 PSRAM 放任务栈、协议结构或解码上下文。
- 写入 RGB565 半字时确保地址自然对齐。
- DMA 环形缓冲的数据由 CPU 顺序复制到 framebuffer，同时增量计算 CRC32。
- 收到 STOP、超时、错误或正常结束时释放 framebuffer，不能造成重复进入后的内存泄漏。
- 当前 PSRAM MPU 必须保持 shareable、non-cacheable、non-bufferable，禁止为了优化此功能改变其缓存策略。

### 7.7 LCD 所有权

- 图像模式开始前必须阻止 LVGL 和相机继续向 LCD 发起新传输，并等待当前 LCD MDMA 完成。
- 图像任务获得 LCD 独占权后先执行一次全屏黑色清除。
- 完整帧 CRC 正确后调用 `LcdDrawDma(0, 0, width - 1, height - 1, framebuffer, ...)`。
- 必须等待 LCD MDMA 完成后才能发送 `FRAME_ACK`，也才能允许 PC 发送下一帧。
- 图像模式期间 LVGL 可以继续处理非显示逻辑，但其 flush callback 不得写 LCD；被跳过的 flush 必须正确通知 LVGL 完成，不能死锁 UI task。
- 相机当前会直接使用 `LcdDrawDma()`，进入图像模式前必须停止相机显示或拒绝进入，不能与图像任务竞争 MDMA。
- 退出后恢复 LCD 所有权，重新 invalidate 当前 LVGL screen 并执行一次完整刷新。

### 7.8 协议解析和错误处理

- 解析器必须能跨 DMA 环形缓冲边界处理包头、payload 和 CRC。
- 不得假设一次 DMA 回调包含一个完整包。
- 在收到合法包头前只搜索 magic，不分配 payload 内存。
- 校验 `payloadLength` 后再写 framebuffer，任何长度均不得越过实际分配空间。
- CRC 采用增量计算，不能为了 CRC 再复制一份完整帧。
- 收到未知 type 时返回状态错误并重新寻找 magic。
- 收到 STOP 时，即使上一帧曾发生 NACK，也要优先执行正常退出流程。
- 图像模式退出操作必须集中到一个幂等函数；正常 STOP、UART 错误、DMA 错误和超时都调用同一恢复路径。

### 7.9 RTOS 要求

- 图像任务使用 CMSIS-RTOS V2 API。
- 任务循环必须阻塞等待 thread flag、消息队列或信号量，禁止忙循环。
- LCD MDMA 完成使用现有回调加信号量通知任务。
- 启动命令回调通过消息队列通知图像任务，不直接 suspend/resume 其他任务。
- 任务优先级应足以在 6000000 波特率下及时消费 16 KiB DMA 环形缓冲，但不能高于关键中断。
- 创建的线程、队列、信号量和互斥量均使用 `ASSERT` 检查。

### 7.10 工程代码规范

- 函数名使用大驼峰，例如 `Uart1EnterDisplayMode()`。
- 局部变量和结构体成员使用小驼峰。
- 全局变量使用 `g_` 前缀加小驼峰。
- 结构体类型使用大驼峰加 `_t` 后缀。
- 打印信息中的英文字母全部使用小写。
- 新增或修改的整数常量不添加 `U`/`u` 后缀。
- 函数调用不能直接写入 `if`、`while` 等判断条件，先保存返回值再判断。
- 忽略返回值时直接调用函数，不使用 `(void)Function()` 强制转换。
- 使用项目 K&R 格式；修改 C/H 文件后执行 `astyle.bat`，再检查差异。

## 8. 验收要求

### 8.1 Windows 程序

- 启动时能列出所有已经存在的 COM 口。
- 插入或拔出串口设备后列表自动刷新，选择“刷新”也能手动刷新。
- 配置文件位于 EXE 目录，重启后恢复上次有效参数。
- 支持正负桌面起始坐标，并正确校验多显示器虚拟桌面范围。
- 传输期间界面保持响应，“结束”按钮可用。
- 输出严格为未压缩 RGB565，尺寸和颜色正确。
- 显示帧数、吞吐率和 FPS，波特率越低时帧传输时间按预期增加。

### 8.2 嵌入式端

- 上电正常模式为 921600，原有测试命令和日志输出正常。
- USART1 RX 使用 DMA，6000000 连续接收无环形缓冲覆盖、overrun 或丢字节。
- 320 × 480 帧 payload 为 307200 字节，CRC 正确才显示。
- 每个 ACK 的 sequence 与输入帧一致，PC 不会出现多帧积压。
- 结束后 USART1 恢复 921600，原有测试命令立即可用。
- Windows 程序异常退出或拔掉 CH343 后，MCU 在 3000 ms 无数据超时后自动恢复正常模式。
- 连续多次开始/结束后无 PSRAM 泄漏、任务死锁、LCD MDMA busy 残留或 LVGL 停止刷新。

### 8.3 理论基准

全屏 RGB565 payload 为 307200 字节。忽略少量协议开销时，8N1 理论值如下：

| 波特率 | 理论有效载荷 | 单帧理论时间 | 理论 FPS |
|---:|---:|---:|---:|
| 921600 | 92160 B/s | 3.333 s | 0.300 |
| 1000000 | 100000 B/s | 3.072 s | 0.326 |
| 2000000 | 200000 B/s | 1.536 s | 0.651 |
| 3000000 | 300000 B/s | 1.024 s | 0.977 |
| 4000000 | 400000 B/s | 0.768 s | 1.302 |
| 6000000 | 600000 B/s | 0.512 s | 1.953 |

实际帧率还包含固定32字节协议开销、Windows串口驱动调度、CRC计算和LCD MDMA时间，应略低于理论值。实现不得通过压缩、跳帧内容或只发送变化区域提高该指标。
