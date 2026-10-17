# prism_h7 V1.1 MCU 管脚与板级连接

本文件用于后续 agent 开发驱动时查询板级管脚。主控为 **U5 / STM32H723ZGT6 / LQFP144**；`U5.数字` 是封装物理脚号，`PA0` 等是 MCU 端口名，两者不能混用。

## 来源与使用规则

- 板级连接唯一来源：[prism_h7_Netlist_V1.1.tel](prism_h7_Netlist_V1.1.tel)，本文件不混入 V1.0 网表。
- 物理脚号与端口名：[stm32h723zgt6_lqfp144_pins.csv](stm32h723zgt6_lqfp144_pins.csv)；更多复用能力见 [管脚表说明](stm32h723xeg_pin_definitions.md)、[结构化管脚表](stm32h723xeg_pin_definitions.json) 和 [STM32H723 数据手册](stm32h723vg.pdf) 的 LQFP144 管脚表。
- 下文 `AFn`、GPIO 模式、有效电平和软件用途是整理时交叉核对的**现有驱动配置**，不是网表直接给出的信息。各节附对应源码；器件时序、电气限制仍需查对应手册。
- 查询顺序：按外设找网络名 → 确认端口和 `U5` 脚号 → 确认复用功能及现有驱动。网表没有定义外接 LCD、触摸或相机模块的完整型号，不能仅凭连接器推断模块协议或 I2C 地址。
- 网络名保留网表原文。`QSPI1_*` / `QSPI2_*` 在本芯片上由 `OCTOSPI1` / `OCTOSPI2` 配合 `OCTOSPIM` 实现；`UART1_*` 对应的外设实例为 `USART1`。
- 网表共列出 **122 个 U5 物理脚**，其中包含 92 个有端口名的脚（含 HSE 和调试脚）；另有 **22 个物理脚未列出连接**。末尾索引覆盖全部 144 脚。“网表未列出”不等于已确认可用于新外设。
- 整理日期：2026-10-17。网表 SHA-256：`d1d89f2002d521415d9214c77c708a44339ee6fa79771a455971daec850e452f`。硬件版本或网表更新后应重新核对本文件。

## 1. NOR Flash：U7 / W25Q128JVSIQ

现有驱动：[drv_qspi.c](../src/driver/drv_qspi.c)、[drv_flash.c](../src/driver/drv_flash.c)。使用 `OCTOSPI1`、`OCTOSPIM` 端口 1，四线数据总线。

| 网表网络 | MCU 端口 | 物理脚 | 功能 / 现有 AF | 直接连接 |
| --- | --- | --- | --- | --- |
| QSPI1_CLK | PB2 | U5.48 | OCTOSPIM_P1_CLK / AF9 | U7.6 |
| QSPI1_CS | PG6 | U5.91 | OCTOSPIM_P1_NCS / AF10 | U7.1 |
| QSPI1_IO0 | PA2 | U5.36 | OCTOSPIM_P1_IO0 / AF6 | U7.5 |
| QSPI1_IO1 | PD12 | U5.81 | OCTOSPIM_P1_IO1 / AF9 | U7.2 |
| QSPI1_IO2 | PA3 | U5.37 | OCTOSPIM_P1_IO2 / AF6 | U7.3 |
| QSPI1_IO3 | PA1 | U5.35 | OCTOSPIM_P1_IO3 / AF9 | U7.7 |

U7.8 接 `+3.3V`，U7.4 接 GND。CS 为低有效片选；IO2/IO3 已接 MCU，不能按普通 SPI 接法固定为高电平。

## 2. PSRAM：U6 / APS6404L-SQN-SN

现有驱动：[drv_qspi.c](../src/driver/drv_qspi.c)、[drv_psram.c](../src/driver/drv_psram.c)。使用 `OCTOSPI2`、`OCTOSPIM` 端口 2，四线数据总线。

| 网表网络 | MCU 端口 | 物理脚 | 功能 / 现有 AF | 直接连接 |
| --- | --- | --- | --- | --- |
| QSPI2_CLK | PF4 | U5.14 | OCTOSPIM_P2_CLK / AF9 | U6.6 |
| QSPI2_CS | PG12 | U5.127 | OCTOSPIM_P2_NCS / AF3 | U6.1 |
| QSPI2_IO0 | PF0 | U5.10 | OCTOSPIM_P2_IO0 / AF9 | U6.5 |
| QSPI2_IO1 | PF1 | U5.11 | OCTOSPIM_P2_IO1 / AF9 | U6.2 |
| QSPI2_IO2 | PF2 | U5.12 | OCTOSPIM_P2_IO2 / AF9 | U6.3 |
| QSPI2_IO3 | PF3 | U5.13 | OCTOSPIM_P2_IO3 / AF9 | U6.7 |

U6.8 接 `+3.3V`，U6.4 接 GND。两个存储器使用独立的四线端口，配置 `OCTOSPIM` 时需要保留另一端口的路由。

## 3. LCD：FPC1 / 40P 接口

现有驱动：[drv_fmc.c](../src/driver/drv_fmc.c)、[drv_lcd.c](../src/driver/drv_lcd.c)。使用 FMC Bank1、16 位非地址数据复用总线；网表中的 `FMC_AD0..15` 在此配置下作为 `FMC_D0..15` 使用。

| 网表网络 | MCU 端口 | 物理脚 | 功能 / 现有 AF | 直接连接 |
| --- | --- | --- | --- | --- |
| FMC_AD0 | PD14 | U5.85 | FMC_D0 / AF12 | FPC1.24 |
| FMC_AD1 | PD15 | U5.86 | FMC_D1 / AF12 | FPC1.23 |
| FMC_AD2 | PD0 | U5.114 | FMC_D2 / AF12 | FPC1.22 |
| FMC_AD3 | PD1 | U5.115 | FMC_D3 / AF12 | FPC1.21 |
| FMC_AD4 | PE7 | U5.58 | FMC_D4 / AF12 | FPC1.20 |
| FMC_AD5 | PE8 | U5.59 | FMC_D5 / AF12 | FPC1.19 |
| FMC_AD6 | PE9 | U5.60 | FMC_D6 / AF12 | FPC1.18 |
| FMC_AD7 | PE10 | U5.63 | FMC_D7 / AF12 | FPC1.17 |
| FMC_AD8 | PE11 | U5.64 | FMC_D8 / AF12 | FPC1.16 |
| FMC_AD9 | PE12 | U5.65 | FMC_D9 / AF12 | FPC1.15 |
| FMC_AD10 | PE13 | U5.66 | FMC_D10 / AF12 | FPC1.14 |
| FMC_AD11 | PE14 | U5.67 | FMC_D11 / AF12 | FPC1.13 |
| FMC_AD12 | PC0 | U5.26 | FMC_D12 / AF1 | FPC1.12 |
| FMC_AD13 | PD8 | U5.77 | FMC_D13 / AF12 | FPC1.11 |
| FMC_AD14 | PD9 | U5.78 | FMC_D14 / AF12 | FPC1.10 |
| FMC_AD15 | PD10 | U5.79 | FMC_D15 / AF12 | FPC1.9 |
| FMC_A16 | PD11 | U5.80 | FMC_A16 / AF12；命令/数据选择 | FPC1.31 |
| FMC_NE1 | PC7 | U5.97 | FMC_NE1 / AF9；低有效片选 | FPC1.32 |
| FMC_NOE | PD4 | U5.118 | FMC_NOE / AF12；低有效读使能 | FPC1.29 |
| FMC_NWE | PD5 | U5.119 | FMC_NWE / AF12；低有效写使能 | FPC1.30 |
| LCD_RST | PE15 | U5.68 | GPIO 输出；现有驱动低电平复位 | FPC1.26 |
| LCD_EN | PA5 | U5.41 | GPIO 输出；现有驱动高电平开启 LCD 电源 | U2.3 |
| LCD_BK_CTRL | PA0 | U5.34 | TIM5_CH1 / AF2；高有效 PWM | R27.1 |
| FRAME_MARK | PG2 | U5.87 | 帧标记信号；现有 LCD 驱动未使用，方向和电平需查屏幕手册 | FPC1.33 |

- `FMC_AD12` 在 **PC0**，不是 PE15；PE15 已用于 `LCD_RST`。`FMC_NE1` 在 **PC7**，不是 PD7；PD7 已用于 SDMMC2_CMD。
- 当前软件以 A16 区分命令/数据。16 位总线下对应 CPU 地址位 17，命令地址为 `0x60000000`，数据地址为 `0x60020000`。
- 背光链路：`PA0 → R27(1 kΩ) → Q2.1`；Q2.1 另经 R29(1 kΩ) 接地，Q2.2 接地，Q2.3 经 R25(10 Ω) 接 `LCD_BK_K`，后者连接 FPC1.5/6/7。背光阴极没有直接接 MCU。
- U2 为 RT9013-33GB，输入 U2.1 接 `V_IN`，输出 U2.5 为 `+3.3V_LCD`。该电源接 FPC1.8/34/35、FPC2.1，以及触摸总线上拉电阻。
- LCD 接口模式为硬件绑带：`LCD_IM0 / FPC1.3` 经 R30(10 kΩ) 下拉，`LCD_IM1 / FPC1.2` 经 R31(10 kΩ) 上拉到 `+3.3V_LCD`，`LCD_IM2 / FPC1.1` 经 R33(10 kΩ) 下拉。三者都没有 MCU 控制脚。

## 4. 触摸：FPC2 / 6P 接口

现有驱动：[drv_i2c.c](../src/driver/drv_i2c.c)、[drv_touch.c](../src/driver/drv_touch.c)。I2C2 使用开漏复用；触摸随 `+3.3V_LCD` 供电。

| 网表网络 | MCU 端口 | 物理脚 | 功能 / 现有配置 | 直接连接 |
| --- | --- | --- | --- | --- |
| I2C2_SCL | PB10 | U5.69 | I2C2_SCL / AF4，开漏 | FPC2.3、R34.2 |
| I2C2_SDA | PB11 | U5.70 | I2C2_SDA / AF4，开漏 | FPC2.4、R32.2 |
| TP_INT | PF12 | U5.50 | GPIO 输入 / EXTI12；内部上拉、下降沿 | FPC2.5 |
| TP_RST | PF11 | U5.49 | GPIO 输出；现有驱动低电平复位 | FPC2.6 |

R34/R32 均为 10 kΩ，上拉到 `+3.3V_LCD`；FPC2.1 为该电源，FPC2.2 为 GND。先开启 LCD 电源，再使用触摸 I2C。`TP_INT` 的共享 IRQ 为 `EXTI15_10_IRQn`。

## 5. 相机：CN2 / AXK724147G

现有驱动：[drv_dcmi.c](../src/driver/drv_dcmi.c)、[drv_gc0308.c](../src/driver/drv_gc0308.c)、[drv_i2c.c](../src/driver/drv_i2c.c)、[drv_gpio.c](../src/driver/drv_gpio.c)、[drv_sys.c](../src/driver/drv_sys.c)。八位数据、同步信号和像素时钟由相机输入 MCU；MCO1 由 MCU 输出。

| 网表网络 | MCU 端口 | 物理脚 | 功能 / 现有 AF | 直接连接 |
| --- | --- | --- | --- | --- |
| DCMI_D0 | PC6 | U5.96 | DCMI_D0 / AF13 | CN2.12 |
| DCMI_D1 | PA10 | U5.102 | DCMI_D1 / AF13 | CN2.8 |
| DCMI_D2 | PB13 | U5.74 | DCMI_D2 / AF13 | CN2.6 |
| DCMI_D3 | PE1 | U5.142 | DCMI_D3 / AF13 | CN2.10 |
| DCMI_D4 | PE4 | U5.3 | DCMI_D4 / AF13 | CN2.14 |
| DCMI_D5 | PD3 | U5.117 | DCMI_D5 / AF13 | CN2.18 |
| DCMI_D6 | PE5 | U5.4 | DCMI_D6 / AF13 | CN2.22 |
| DCMI_D7 | PE6 | U5.5 | DCMI_D7 / AF13 | CN2.23 |
| DCMI_HSYNC | PA4 | U5.40 | DCMI_HSYNC / AF13 | CN2.17 |
| DCMI_PIXCLK | PA6 | U5.42 | DCMI_PIXCLK / AF13 | CN2.16 |
| DCMI_VSYNC | PB7 | U5.137 | DCMI_VSYNC / AF13 | CN2.13 |
| MCO1 | PA8 | U5.100 | MCO1 / AF0 | CN2.24 |
| I2C4_SCL | PF14 | U5.54 | I2C4_SCL / AF4，开漏 | CN2.9、R28.2 |
| I2C4_SDA | PF15 | U5.55 | I2C4_SDA / AF4，开漏 | CN2.5、R26.2 |
| CAMERA_PWDN | PG3 | U5.88 | GPIO 输出；现有 GC0308 驱动高电平关断 | CN2.15 |
| CAMERA_RESET | PG4 | U5.89 | GPIO 输出；现有 GC0308 驱动低电平复位 | CN2.11 |

R28/R26 均为 10 kΩ，上拉到 `+3.3V`。CN2.21 接 `+3.3V`，CN2.3/20 接 GND。当前 MCO1 为 `HSI48 / 2 = 24 MHz`；这是软件设置，不是独立晶振。DCMI 当前采样配置为 PIXCLK 上升沿、HSYNC 低有效、VSYNC 高有效，换相机模块时需重新核对。

## 6. 音频：数字麦克风与功放

现有驱动：[drv_dfsdm.c](../src/driver/drv_dfsdm.c)、[drv_mic.c](../src/driver/drv_mic.c)、[drv_i2s.c](../src/driver/drv_i2s.c)。

| 网表网络 | MCU 端口 | 物理脚 | 功能 / 现有 AF | 直接连接 |
| --- | --- | --- | --- | --- |
| DFSDM1_CKOUT | PB0 | U5.46 | DFSDM1_CKOUT / AF6；输出麦克风时钟 | MIC1.3 |
| DFSDM1_DATIN2 | PC5 | U5.45 | DFSDM1_DATIN2 / AF3；输入麦克风数据 | MIC1.4 |
| I2S2_CK | PA9 | U5.101 | SPI2/I2S2_CK / AF5；输出位时钟 | U11.16 |
| I2S2_WS | PB12 | U5.73 | SPI2/I2S2_WS / AF5；输出帧时钟 | U11.14 |
| I2S2_SDO | PC1 | U5.27 | SPI2/I2S2_SDO / AF5；输出音频数据 | U11.1 |

- MIC1 为 MP34DT05TR-A，MIC1.1 接 `+3.3V`、MIC1.5 接地；`MIC_SEL / MIC1.2` 经 R36(0 Ω) 接地，没有 MCU 选择脚。现有 DFSDM 使用通道 2。
- U11 为 MAX98357AETE+T，`GAIN_SLOT / U11.2` 经 R35(0 Ω) 接地，没有 MCU 增益选择脚。现有 I2S2 为 SPI2 主发送模式，不输出 MCLK。
- 扬声器通过 CN3 连接。按网表原名：`U11.10 → OUTN → FB1 → SPEAKER_P → CN3.1`，`U11.9 → OUTP → FB2 → SPEAKER_N → CN3.2`；`SPEAKER_P/N` 的命名与 `OUTP/N` 交叉，保留原连接，不按名称自行交换。

## 7. MicroSD：U8 / XDFP-0090-012

现有驱动：[drv_sd.c](../src/driver/drv_sd.c)。使用 SDMMC2 四位总线。

| 网表网络 | MCU 端口 | 物理脚 | 功能 / 现有 AF | 直接连接 |
| --- | --- | --- | --- | --- |
| SDMMC2_CK | PD6 | U5.122 | SDMMC2_CK / AF11 | U8.5 |
| SDMMC2_CMD | PD7 | U5.123 | SDMMC2_CMD / AF11 | U8.3、R16.2 |
| SDMMC2_D0 | PG9 | U5.124 | SDMMC2_D0 / AF11 | U8.7、R12.2 |
| SDMMC2_D1 | PG10 | U5.125 | SDMMC2_D1 / AF11 | U8.8、R13.2 |
| SDMMC2_D2 | PG11 | U5.126 | SDMMC2_D2 / AF10 | U8.1、R14.2 |
| SDMMC2_D3 | PB4 | U5.134 | SDMMC2_D3 / AF9 | U8.2、R15.2 |
| CARD_DETECT | PC8 | U5.98 | GPIO 输入；现有驱动内部上拉、低电平有卡 | U8.9 |

R12..R16 均为 47 kΩ，上拉到 `+3.3V`；CK 未列出板载上拉。U8.4 接 `+3.3V`，U8.6/10 接地。D2、D3 的 AF 不同于 CK/CMD/D0/D1，不能统一配置为 AF11。

## 8. LoRa：U9 / Ra-01SC-I

现有驱动：[drv_spi.c](../src/driver/drv_spi.c)、[driver_llcc68_interface.c](../src/driver/llcc68/driver_llcc68_interface.c)、[drv_gpio.c](../src/driver/drv_gpio.c)。使用 SPI3，CS 由普通 GPIO 手动控制。

| 网表网络 | MCU 端口 | 物理脚 | 功能 / 现有配置 | 直接连接 |
| --- | --- | --- | --- | --- |
| SPI3_SCK | PC10 | U5.111 | SPI3_SCK / AF6 | U9.12 |
| SPI3_MISO | PC11 | U5.112 | SPI3_MISO / AF6 | U9.13 |
| SPI3_MOSI | PC12 | U5.113 | SPI3_MOSI / AF6 | U9.14 |
| RA01_CSN | PA15 | U5.110 | GPIO 输出；低有效片选 | U9.15 |
| RA01_RST | PG13 | U5.128 | GPIO 输出；现有驱动空闲置高 | U9.4 |
| RA01_BUSY | PG15 | U5.132 | GPIO 输入，无内部上下拉 | U9.10 |
| RA01_DIO1 | PB3 | U5.133 | GPIO 输入 / EXTI3，上升沿 | U9.6 |

U9.3 接 `+3.3V`，U9.2/9/16 接地。PA15 的复位后功能为 JTDI，PB3 为 JTDO/TRACESWO；使用 LoRa 时这两脚已分配，不能同时用于对应 JTAG/SWO 功能。

## 9. 串口与 Wi-Fi：H2、U10 / ESP-12F

现有驱动：[drv_uart.c](../src/driver/drv_uart.c)、[drv_power_switch.c](../src/driver/drv_power_switch.c)。TX/RX 方向均以 MCU 为准。

| 网表网络 | MCU 端口 | 物理脚 | 功能 / 现有 AF | 直接连接 |
| --- | --- | --- | --- | --- |
| UART1_TX | PB14 | U5.75 | USART1_TX / AF4 | H2.1 |
| UART1_RX | PB15 | U5.76 | USART1_RX / AF4 | H2.2 |
| UART4_RX | PB8 | U5.139 | UART4_RX / AF8 | U10.16 |
| UART4_TX | PB9 | U5.140 | UART4_TX / AF8 | U10.15 |
| WIFI_EN | PD2 | U5.116 | GPIO 输出；现有驱动高电平开启 Wi-Fi 电源 | U3.3 |

- H2.3 为 GND；USART1 使用 PB14/PB15，PA9/PA10 已分别用于音频位时钟和相机数据。
- U3 为 RT9013-33GB，U3.1 接 `V_IN`，U3.5 输出 `+3.3V_WIFI` 到 U10.1/8。`WIFI_EN` 控制的是 U3 电源使能，**没有直接连接 U10 的复位/使能脚**。
- U10.3 经 R23(1 kΩ) 上拉到 `+3.3V_WIFI`；U10.10 经 R24(1 kΩ) 下拉到地。这两个配置网络未接 MCU。

## 10. USB：USB1 / Type-C

现有配置：[usbd_conf.c](../src/usb_device/Target/usbd_conf.c)。使用 `USB_OTG_HS` 控制器的内置 FS PHY，速度为 Full Speed。

| MCU 侧网表网络 | MCU 端口 | 物理脚 | 功能 | 到接口的完整路径 |
| --- | --- | --- | --- | --- |
| $3N7997 | PA11 | U5.103 | OTG_HS_DM | R19.1 → R19(22 Ω) → R19.2 / USB_DM → USB1.A7、USB1.B7 |
| $3N7996 | PA12 | U5.104 | OTG_HS_DP | R18.1 → R18(22 Ω) → R18.2 / USB_DP → USB1.A6、USB1.B6 |
| USB_DETECT | PF8 | U5.20 | GPIO 输入 / EXTI8；双沿检测 | R7.1、R8.2；见下节分压说明 |

PA11/PA12 所在网络是两个自动编号网络，`USB_DM` / `USB_DP` 是串联电阻另一侧的网络名，不能因直接搜索不到 `U5` 就判定未连接。USB 供电检测使用 PF8；PA9 已用于 I2S2_CK，现有 USB 配置关闭控制器 VBUS sensing。CC1/CC2 分别通过 R1/R2(5.1 kΩ) 接地，未连接 MCU。

## 11. 电源检测、硬件版本、按键与 LED

现有配置：[drv_adc.c](../src/driver/drv_adc.c)、[battery.c](../src/application/battery.c)、[drv_button.c](../src/driver/drv_button.c)、[drv_gpio.c](../src/driver/drv_gpio.c)。

| 网表网络 | MCU 端口 | 物理脚 | 功能 / 现有配置 | 直接连接 |
| --- | --- | --- | --- | --- |
| V_IN_ADC | PF7 | U5.19 | ADC3_INP3，模拟输入 | R3.1、R4.2 |
| HW_VER | PB1 | U5.47 | ADC1_INP5，模拟输入 | R9.1、R11.2 |
| CHRG | PF9 | U5.21 | GPIO 输入，内部上拉；现有软件低电平表示充电 | U4.7、LED1.2 |
| KEY | PF5 | U5.15 | GPIO 输入 / EXTI5，内部上拉、下降沿 | SW3.1 |
| LED | PF6 | U5.18 | GPIO 输出，高电平点亮 LED2 | R17.1 |

- `V_IN_ADC`：`V_IN → R3(100 kΩ) → PF7 → R4(100 kΩ) → GND`，理想分压为 1/2，`V_IN = 2 × V(PF7)`。采样对象为电源开关后的 `V_IN`，不是直接采样 `V_BAT`；USB 供电时也不能一律当作电池端电压。
- `HW_VER`：`+3.3V → R9(10 kΩ) → PB1 → R11(11 kΩ) → GND`，标称约 1.729 V；版本编码规则由软件决定。
- `USB_DETECT / PF8 / U5.20`：`V_USB → R7(10 kΩ) → PF8 → R8(10 kΩ) → GND`，理想分压为 1/2；现有软件以高电平表示 USB 供电存在。
- U4 为 TP4056；`CHRG` 同时连接充电指示 LED1 的阴极。用户可控指示灯是另一颗 **LED2**：`PF6 → R17(1 kΩ) → LED2.1 → LED2.2 / GND`。
- SW3 按下将 PF5 接地；SW2 是独立的 BOOT0 按键，不能作为普通用户按键 PF5 处理。
- PF5 和 PF8 共用 `EXTI9_5_IRQn`，PF12 使用 `EXTI15_10_IRQn`，PB3 使用 `EXTI3_IRQn`；扩展中断功能时还需检查 EXTI 线路和共享 IRQ。

## 12. 时钟、复位、启动与调试

| 网表网络 | MCU 管脚 | 物理脚 | 连接与说明 |
| --- | --- | --- | --- |
| OSCI | PH0-OSC_IN | U5.23 | X1.1、C32.2、R21.1 |
| OSCO | PH1-OSC_OUT | U5.24 | X1.2、C33.2、R21.2 |
| NRST | NRST | U5.25 | R20(10 kΩ) 上拉到 +3.3V，C31(10 µF) 接地 |
| BOOT0 | BOOT0 | U5.138 | R10(10 kΩ) 下拉，SW2 按下接 +3.3V |
| SWDIO | PA13 | U5.105 | H1.2；保留用于 SWD 调试 |
| SWCLK | PA14 | U5.109 | H1.3；保留用于 SWD 调试 |

X1 为 8 MHz 晶振；C32/C33 均为 22 pF，另一端接地，R21(1 MΩ) 跨接 OSCI/OSCO。PC14/PC15 没有列出连接，网表未给出外部 32.768 kHz 晶振。

SWD 接口 H1：1 = `+3.3V`、2 = `SWDIO`、3 = `SWCLK`、4 = `GND`。网表中 NRST 没有接到 H1。

## 13. MCU 电源与专用脚

| MCU 管脚 | U5 物理脚号 | 网表连接 |
| --- | --- | --- |
| VDD | 17、30、39、52、62、72、84、108、121、131、144 | +3.3V |
| VSS | 16、38、51、61、83、94、107、120、130 | GND |
| VDDA | 33 | +3.3V |
| VSSA | 31 | GND |
| VREF+ | 32 | +3.3V |
| VBAT | 6 | +3.3V；没有直接接电池网络 V_BAT |
| VDD33USB | 95 | +3.3V |
| PDR_ON | 143 | +3.3V |
| VCAP | 71 | $3N7923 → C34(2.2 µF) → GND |
| VCAP | 106 | $3N7974 → C30(2.2 µF) → GND |

两个 VCAP 是独立网络，不能当作 GPIO 或板级供电输出。

## 14. 按物理脚号查询：U5 全部 144 脚

本表的“网表网络”保持原始网络名；`—` 表示该物理脚没有出现在 V1.1 网表的 `$NETS` 中。普通信号列出同一网络上的全部其他节点；电源网络仅列电源用途，完整扇出请回查原网表。跨串联电阻的路径见前面外设章节。

| 物理脚号 | MCU 管脚名 | 网表网络 | 同网节点 / 说明 |
| --- | --- | --- | --- |
| 1 | PE2 | — | 网表未列出连接 |
| 2 | PE3 | — | 网表未列出连接 |
| 3 | PE4 | DCMI_D4 | CN2.14 |
| 4 | PE5 | DCMI_D6 | CN2.22 |
| 5 | PE6 | DCMI_D7 | CN2.23 |
| 6 | VBAT | +3.3V | 电源 / 专用脚，见第 13 节 |
| 7 | PC13 | — | 网表未列出连接 |
| 8 | PC14-OSC32_IN | — | 网表未列出连接 |
| 9 | PC15-OSC32_OUT | — | 网表未列出连接 |
| 10 | PF0 | QSPI2_IO0 | U6.5 |
| 11 | PF1 | QSPI2_IO1 | U6.2 |
| 12 | PF2 | QSPI2_IO2 | U6.3 |
| 13 | PF3 | QSPI2_IO3 | U6.7 |
| 14 | PF4 | QSPI2_CLK | U6.6 |
| 15 | PF5 | KEY | SW3.1 |
| 16 | VSS | GND | 地，见第 13 节 |
| 17 | VDD | +3.3V | 电源 / 专用脚，见第 13 节 |
| 18 | PF6 | LED | R17.1 |
| 19 | PF7 | V_IN_ADC | R3.1、R4.2 |
| 20 | PF8 | USB_DETECT | R7.1、R8.2 |
| 21 | PF9 | CHRG | LED1.2、U4.7 |
| 22 | PF10 | — | 网表未列出连接 |
| 23 | PH0-OSC_IN | OSCI | C32.2、R21.1、X1.1 |
| 24 | PH1-OSC_OUT | OSCO | C33.2、R21.2、X1.2 |
| 25 | NRST | NRST | C31.2、R20.1 |
| 26 | PC0 | FMC_AD12 | FPC1.12 |
| 27 | PC1 | I2S2_SDO | U11.1 |
| 28 | PC2_C | — | 网表未列出连接 |
| 29 | PC3_C | — | 网表未列出连接 |
| 30 | VDD | +3.3V | 电源 / 专用脚，见第 13 节 |
| 31 | VSSA | GND | 地，见第 13 节 |
| 32 | VREF+ | +3.3V | 电源 / 专用脚，见第 13 节 |
| 33 | VDDA | +3.3V | 电源 / 专用脚，见第 13 节 |
| 34 | PA0 | LCD_BK_CTRL | R27.1 |
| 35 | PA1 | QSPI1_IO3 | U7.7 |
| 36 | PA2 | QSPI1_IO0 | U7.5 |
| 37 | PA3 | QSPI1_IO2 | U7.3 |
| 38 | VSS | GND | 地，见第 13 节 |
| 39 | VDD | +3.3V | 电源 / 专用脚，见第 13 节 |
| 40 | PA4 | DCMI_HSYNC | CN2.17 |
| 41 | PA5 | LCD_EN | U2.3 |
| 42 | PA6 | DCMI_PIXCLK | CN2.16 |
| 43 | PA7 | — | 网表未列出连接 |
| 44 | PC4 | — | 网表未列出连接 |
| 45 | PC5 | DFSDM1_DATIN2 | MIC1.4 |
| 46 | PB0 | DFSDM1_CKOUT | MIC1.3 |
| 47 | PB1 | HW_VER | R9.1、R11.2 |
| 48 | PB2 | QSPI1_CLK | U7.6 |
| 49 | PF11 | TP_RST | FPC2.6 |
| 50 | PF12 | TP_INT | FPC2.5 |
| 51 | VSS | GND | 地，见第 13 节 |
| 52 | VDD | +3.3V | 电源 / 专用脚，见第 13 节 |
| 53 | PF13 | — | 网表未列出连接 |
| 54 | PF14 | I2C4_SCL | CN2.9、R28.2 |
| 55 | PF15 | I2C4_SDA | CN2.5、R26.2 |
| 56 | PG0 | — | 网表未列出连接 |
| 57 | PG1 | — | 网表未列出连接 |
| 58 | PE7 | FMC_AD4 | FPC1.20 |
| 59 | PE8 | FMC_AD5 | FPC1.19 |
| 60 | PE9 | FMC_AD6 | FPC1.18 |
| 61 | VSS | GND | 地，见第 13 节 |
| 62 | VDD | +3.3V | 电源 / 专用脚，见第 13 节 |
| 63 | PE10 | FMC_AD7 | FPC1.17 |
| 64 | PE11 | FMC_AD8 | FPC1.16 |
| 65 | PE12 | FMC_AD9 | FPC1.15 |
| 66 | PE13 | FMC_AD10 | FPC1.14 |
| 67 | PE14 | FMC_AD11 | FPC1.13 |
| 68 | PE15 | LCD_RST | FPC1.26 |
| 69 | PB10 | I2C2_SCL | FPC2.3、R34.2 |
| 70 | PB11 | I2C2_SDA | FPC2.4、R32.2 |
| 71 | VCAP | $3N7923 | C34.2 |
| 72 | VDD | +3.3V | 电源 / 专用脚，见第 13 节 |
| 73 | PB12 | I2S2_WS | U11.14 |
| 74 | PB13 | DCMI_D2 | CN2.6 |
| 75 | PB14 | UART1_TX | H2.1 |
| 76 | PB15 | UART1_RX | H2.2 |
| 77 | PD8 | FMC_AD13 | FPC1.11 |
| 78 | PD9 | FMC_AD14 | FPC1.10 |
| 79 | PD10 | FMC_AD15 | FPC1.9 |
| 80 | PD11 | FMC_A16 | FPC1.31 |
| 81 | PD12 | QSPI1_IO1 | U7.2 |
| 82 | PD13 | — | 网表未列出连接 |
| 83 | VSS | GND | 地，见第 13 节 |
| 84 | VDD | +3.3V | 电源 / 专用脚，见第 13 节 |
| 85 | PD14 | FMC_AD0 | FPC1.24 |
| 86 | PD15 | FMC_AD1 | FPC1.23 |
| 87 | PG2 | FRAME_MARK | FPC1.33 |
| 88 | PG3 | CAMERA_PWDN | CN2.15 |
| 89 | PG4 | CAMERA_RESET | CN2.11 |
| 90 | PG5 | — | 网表未列出连接 |
| 91 | PG6 | QSPI1_CS | U7.1 |
| 92 | PG7 | — | 网表未列出连接 |
| 93 | PG8 | — | 网表未列出连接 |
| 94 | VSS | GND | 地，见第 13 节 |
| 95 | VDD33USB | +3.3V | 电源 / 专用脚，见第 13 节 |
| 96 | PC6 | DCMI_D0 | CN2.12 |
| 97 | PC7 | FMC_NE1 | FPC1.32 |
| 98 | PC8 | CARD_DETECT | U8.9 |
| 99 | PC9 | — | 网表未列出连接 |
| 100 | PA8 | MCO1 | CN2.24 |
| 101 | PA9 | I2S2_CK | U11.16 |
| 102 | PA10 | DCMI_D1 | CN2.8 |
| 103 | PA11 | $3N7997 | R19.1 |
| 104 | PA12 | $3N7996 | R18.1 |
| 105 | PA13(JTMS/SWDIO) | SWDIO | H1.2 |
| 106 | VCAP | $3N7974 | C30.2 |
| 107 | VSS | GND | 地，见第 13 节 |
| 108 | VDD | +3.3V | 电源 / 专用脚，见第 13 节 |
| 109 | PA14(JTCK/SWCLK) | SWCLK | H1.3 |
| 110 | PA15(JTDI) | RA01_CSN | U9.15 |
| 111 | PC10 | SPI3_SCK | U9.12 |
| 112 | PC11 | SPI3_MISO | U9.13 |
| 113 | PC12 | SPI3_MOSI | U9.14 |
| 114 | PD0 | FMC_AD2 | FPC1.22 |
| 115 | PD1 | FMC_AD3 | FPC1.21 |
| 116 | PD2 | WIFI_EN | U3.3 |
| 117 | PD3 | DCMI_D5 | CN2.18 |
| 118 | PD4 | FMC_NOE | FPC1.29 |
| 119 | PD5 | FMC_NWE | FPC1.30 |
| 120 | VSS | GND | 地，见第 13 节 |
| 121 | VDD | +3.3V | 电源 / 专用脚，见第 13 节 |
| 122 | PD6 | SDMMC2_CK | U8.5 |
| 123 | PD7 | SDMMC2_CMD | R16.2、U8.3 |
| 124 | PG9 | SDMMC2_D0 | R12.2、U8.7 |
| 125 | PG10 | SDMMC2_D1 | R13.2、U8.8 |
| 126 | PG11 | SDMMC2_D2 | R14.2、U8.1 |
| 127 | PG12 | QSPI2_CS | U6.1 |
| 128 | PG13 | RA01_RST | U9.4 |
| 129 | PG14 | — | 网表未列出连接 |
| 130 | VSS | GND | 地，见第 13 节 |
| 131 | VDD | +3.3V | 电源 / 专用脚，见第 13 节 |
| 132 | PG15 | RA01_BUSY | U9.10 |
| 133 | PB3(JTDO/TRACESWO) | RA01_DIO1 | U9.6 |
| 134 | PB4(NJTRST) | SDMMC2_D3 | R15.2、U8.2 |
| 135 | PB5 | — | 网表未列出连接 |
| 136 | PB6 | — | 网表未列出连接 |
| 137 | PB7 | DCMI_VSYNC | CN2.13 |
| 138 | BOOT0 | BOOT0 | R10.2、SW2.1 |
| 139 | PB8 | UART4_RX | U10.16 |
| 140 | PB9 | UART4_TX | U10.15 |
| 141 | PE0 | — | 网表未列出连接 |
| 142 | PE1 | DCMI_D3 | CN2.10 |
| 143 | PDR_ON | +3.3V | 电源 / 专用脚，见第 13 节 |
| 144 | VDD | +3.3V | 电源 / 专用脚，见第 13 节 |
