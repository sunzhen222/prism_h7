# Prism H7 开发板

基于 STM32H723 的嵌入式图形与多媒体开发板。本仓库提供应用固件，使用 STM32 HAL、FreeRTOS（CMSIS-RTOS V2）和 LVGL 9.5，包含相机、音乐播放、图库等功能。

## 开发板介绍

| 项目 | 配置 |
| --- | --- |
| 主控 | STM32H723ZGT6，Arm Cortex-M7 |
| 外部存储 | 8 MiB PSRAM（APS6404L）、16 MiB NOR Flash（W25Q128JV） |
| 显示 | 320 × 480 LCD，FMC 并口，I²C 触摸接口 |
| 音视频 | DCMI 摄像头接口、MP34DT05 数字麦克风、MAX98357A 音频功放 |
| 无线 | ESP-12F Wi-Fi 模块、Ra-01SC LoRa 模块 |
| 其他接口 | USB Type-C、MicroSD、串口、SWD |

硬件网表和芯片资料位于 `hardware/`，驱动位于 `src/driver/`，界面代码位于 `src/ui/`。开发驱动前可查询 [MCU 管脚与板级连接](hardware/mcu_pin.md)（依据 V1.1 网表整理）。

## 编译教程

### 1. 准备环境

Windows 下使用 **MSYS2 UCRT64** 搭建编译环境。下载并安装 [MSYS2](https://www.msys2.org/)，打开 **MSYS2 UCRT64** 终端，更新系统：

```bash
pacman -Syu
```

如提示关闭终端，重新打开后再次运行 `pacman -Syu`。更新完成后安装工具链：

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-arm-none-eabi-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja coreutils
```

`coreutils` 提供构建脚本使用的 `touch` 命令。将以下路径按顺序加入 Windows 环境变量 `Path`（按实际安装位置调整）：

```text
C:\msys64\ucrt64\bin
C:\msys64\usr\bin
```

另外安装 Windows 版 **Python 3** 和 **Node.js（含 npm）**，并加入 `Path`，用于资源打包和字体生成。首次生成字体需要联网下载 `lv_font_conv`。

项目还使用 Rust 静态库，需通过 rustup 安装 **Rust / Cargo**，并在 PowerShell 中添加固件目标：

```powershell
rustup target add thumbv7em-none-eabihf
```

首次编译时 Cargo 会下载依赖。

重新打开 PowerShell 和 IDE，使环境变量生效。确认 `cmake`、`ninja`、`arm-none-eabi-gcc`、`python`、`npx.cmd` 和 `touch` 均可调用；CMake 需为 3.22 或更高版本。

### 2. 执行编译

下载完整工程，放到不含空格的路径下，在工程根目录打开 PowerShell。

首次使用或修改字体、图片、声音后，编译完整升级包：

```powershell
.\build.bat full
```

日常只修改程序代码时：

```powershell
.\build.bat
```

需要清除旧构建结果时，执行 `.\build.bat rebuild`；完整重新编译使用 `.\build.bat rebuild full`。

### 3. 获取与烧录固件

编译结果位于 `build/`：

| 文件 | 用途 |
| --- | --- |
| `prism_h7.elf` | 调试固件 |
| `prism_h7.hex` / `prism_h7.bin` | 应用固件，起始地址为 `0x08020000` |
| `update.bin` | 供配套 bootloader 安装的升级包；带 `full` 时包含字体、图片和声音资源 |

使用 J-Link 时，安装其软件并将 `JLink` 加入 `PATH`，连接开发板 SWD 接口后执行：

```powershell
.\build.bat flash
```

J-Link 仅烧录应用固件，不更新片外资源。字体、图片和声音需使用 `.\build.bat full` 生成的 `update.bin`，通过配套 bootloader 安装；应用固件依赖配套 bootloader 启动。

### 4. 编译与运行模拟器

模拟器用于在电脑上预览和调试界面，无需连接开发板。在上述环境基础上，打开 **MSYS2 UCRT64** 终端，安装本机 GCC、SDL2 和 pkg-config：

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-SDL2 mingw-w64-ucrt-x86_64-pkgconf
```

在工程根目录打开 PowerShell，添加 Rust 模拟器目标并编译：

```powershell
rustup target add x86_64-pc-windows-gnu
.\build.bat simulator
```

编译完成后自动启动模拟器，程序和字体文件位于 `simulator_build/`。需要清除后重新编译时，执行 `.\build.bat rebuild simulator`。模拟器同样需要 Python 和 Node.js 生成中文字体。
