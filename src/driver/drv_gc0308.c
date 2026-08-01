#include "drv_gc0308.h"

#include <stddef.h>
#include <stdio.h>

#include "drv_i2c.h"
#include "stm32h7xx_hal.h"

#define GC0308_I2C_ADDRESS                  (0x21 << 1)
#define GC0308_I2C_TIMEOUT_MS               100

#define GC0308_PWDN_GPIO                    GPIOG
#define GC0308_PWDN_PIN                     GPIO_PIN_3
#define GC0308_RESET_GPIO                   GPIOG
#define GC0308_RESET_PIN                    GPIO_PIN_4

#define GC0308_PAGE_REGISTER                0xFE
#define GC0308_OUTPUT_FORMAT                0x24
#define GC0308_OUTPUT_ENABLE                0x25
#define GC0308_SYNC_MODE                    0x26
#define GC0308_TEST_PATTERN                 0x2E
#define GC0308_TEST_PATTERN_MASK            0x03
#define GC0308_RGB565_FORMAT                0xA6
#define GC0308_ALL_OUTPUTS_ENABLED          0x0F
#define GC0308_SYNC_HSYNC_HIGH_VSYNC_LOW    0x02

typedef struct {
    uint8_t address;
    uint8_t value;
} Gc0308Register_t;

/*
 * VGA tuning values are derived from the GC0308 data sheet and Espressif's
 * Apache-2.0 licensed esp32-camera GC0308 settings.
 */
static const Gc0308Register_t g_gc0308VgaRegisters[] = {
    {0xFE, 0x00},   // 选择寄存器第 0 页
    {0xEC, 0x20},   // AEC 最大曝光等级和最小曝光高位
    {0x05, 0x00},   // 图像窗口起始行高位
    {0x06, 0x00},   // 图像窗口起始行低位
    {0x07, 0x00},   // 图像窗口起始列高位
    {0x08, 0x00},   // 图像窗口起始列低位
    {0x09, 0x01},   // 图像窗口高度高位
    {0x0A, 0xE8},   // 图像窗口高度低位
    {0x0B, 0x02},   // 图像窗口宽度高位
    {0x0C, 0x88},   // 图像窗口宽度低位
    {0x0D, 0x02},   // 帧起始到有效行的延时
    {0x0E, 0x02},   // 最后有效行到帧结束的延时
    {0x10, 0x26},   // 像素复位及采样保持脉宽
    {0x11, 0x0D},   // 像素传输与间隔脉宽
    {0x12, 0x2A},   // 行结束后的采样保持延时
    {0x13, 0x00},   // 行尾附加时钟宽度
    {0x14, 0x11},   // CFA 顺序及镜像翻转控制
    {0x15, 0x0A},   // 传感器输出模式控制
    {0x16, 0x05},   // ADC 采样边沿及流水级数
    {0x17, 0x01},   // 黑太阳校正控制
    {0x18, 0x44},   // 传感器保留调校参数
    {0x19, 0x44},   // 传感器保留调校参数
    {0x1A, 0x2A},   // 模拟前端工作模式
    {0x1B, 0x00},   // 模拟前端保留参数
    {0x1C, 0x49},   // 像素硬复位及内部电压控制
    {0x1D, 0x9A},   // 内部参考电压控制
    {0x1E, 0x61},   // ADC 工作电流及参考控制
    {0x1F, 0x00},   // 同步、数据和像素时钟驱动能力
    {0x20, 0x7F},   // ISP 功能模块使能
    {0x21, 0xFA},   // ISP 扩展功能模块使能
    {0x22, 0x57},   // 自动降噪、锐化、饱和度和白平衡使能
    {0x24, 0xA2},   // 输出数据格式
    {0x25, 0x0F},   // 数据及同步信号输出使能
    {0x26, 0x03},   // 像素时钟及同步信号模式
    {0x28, 0x00},   // 输入时钟分频模式
    {0x2D, 0x0A},   // ISP 调试及增益更新模式
    {0x2F, 0x01},   // ISP 增益更新控制
    {0x30, 0xF7},   // 黑电平校正工作模式
    {0x31, 0x50},   // 黑电平校正限幅
    {0x32, 0x00},   // 全局黑电平偏移
    {0x33, 0x28},   // 当前红通道黑电平偏移
    {0x34, 0x2A},   // 当前绿通道黑电平偏移
    {0x35, 0x28},   // 当前蓝通道黑电平偏移
    {0x39, 0x04},   // 暗电流曝光比例
    {0x3A, 0x20},   // 黑电平偏移比例
    {0x3B, 0x20},   // 暗电流校正比例
    {0x3C, 0x00},   // G1 通道手动偏移
    {0x3D, 0x00},   // R 通道手动偏移
    {0x3E, 0x00},   // B 通道手动偏移
    {0x3F, 0x00},   // G2 通道手动偏移
    {0x50, 0x14},   // 全局模拟增益
    {0x52, 0x41},   // AEC 自动后级增益
    {0x53, 0x80},   // G1 通道预增益
    {0x54, 0x80},   // R 通道预增益
    {0x55, 0x80},   // B 通道预增益
    {0x56, 0x80},   // G2 通道预增益
    {0x5A, 0x56},   // AWB 红通道增益
    {0x5B, 0x40},   // AWB 绿通道增益
    {0x5C, 0x4A},   // AWB 蓝通道增益
    {0x5D, 0x12},   // 镜头阴影校正增益等级 1
    {0x5E, 0x1A},   // 镜头阴影校正增益等级 2
    {0x5F, 0x24},   // 镜头阴影校正增益等级 3
    {0x60, 0x07},   // 降噪工作模式
    {0x61, 0x15},   // 降噪权重比例
    {0x62, 0x08},   // 双边降噪亮度基准
    {0x64, 0x03},   // 噪声基准及中心像素权重
    {0x66, 0xE8},   // 坏点检测明暗阈值
    {0x67, 0x86},   // 坏点检测平坦区域阈值
    {0x68, 0x82},   // 坏点检测限幅及比例
    {0x69, 0x18},   // 自动降噪增益高阈值
    {0x6A, 0x0F},   // 自动降噪中心斜率及增益来源
    {0x6B, 0x00},   // 自动降噪明暗斜率
    {0x6C, 0x5F},   // 自动坏点亮度阈值及斜率
    {0x6D, 0x8F},   // 自动坏点限幅起点及斜率
    {0x6E, 0x55},   // 自动边缘增强等级 1
    {0x6F, 0x38},   // 自动边缘增强等级 2
    {0x70, 0x15},   // 自动饱和度衰减斜率
    {0x71, 0x33},   // 自动饱和度下限及衰减斜率
    {0x72, 0xDC},   // 插值和边缘增强模式 1
    {0x73, 0x00},   // 插值和边缘增强模式 2
    {0x74, 0x02},   // 方向检测低阈值
    {0x75, 0x3F},   // 方向检测高阈值
    {0x76, 0x02},   // 水平垂直差异及方向阈值
    {0x77, 0x38},   // 两级边缘增强强度
    {0x78, 0x88},   // 正负边缘增强比例
    {0x79, 0x81},   // 一级边缘增强上下限
    {0x7A, 0x81},   // 二级边缘增强上下限
    {0x7B, 0x22},   // 两级边缘检测阈值
    {0x7C, 0xFF},   // 正负边缘增强最大值
    {0x80, 0x03},   // 自动黑电平拉伸模式
    {0x8B, 0x20},   // 红通道镜头阴影二次系数
    {0x8C, 0x20},   // 绿通道镜头阴影二次系数
    {0x8D, 0x20},   // 蓝通道镜头阴影二次系数
    {0x8E, 0x14},   // 红通道镜头阴影四次系数
    {0x8F, 0x10},   // 绿通道镜头阴影四次系数
    {0x90, 0x14},   // 蓝通道镜头阴影四次系数
    {0x91, 0x3C},   // 镜头阴影行中心及四次项符号
    {0x92, 0x50},   // 镜头阴影列中心
    {0x93, 0x48},   // 色彩校正矩阵红通道系数 1
    {0x94, 0x02},   // 色彩校正矩阵红通道系数 2
    {0x95, 0x07},   // 色彩校正矩阵红通道系数 3
    {0x96, 0xE0},   // 色彩校正矩阵绿通道系数 1
    {0x97, 0x40},   // 色彩校正矩阵绿通道系数 2
    {0x98, 0xF0},   // 色彩校正矩阵绿通道系数 3
    {0x9F, 0x10},   // Gamma 曲线节点 0
    {0xA0, 0x20},   // Gamma 曲线节点 1
    {0xA1, 0x38},   // Gamma 曲线节点 2
    {0xA2, 0x4E},   // Gamma 曲线节点 3
    {0xA3, 0x63},   // Gamma 曲线节点 4
    {0xA4, 0x76},   // Gamma 曲线节点 5
    {0xA5, 0x87},   // Gamma 曲线节点 6
    {0xA6, 0xA2},   // Gamma 曲线节点 7
    {0xA7, 0xB8},   // Gamma 曲线节点 8
    {0xA8, 0xCA},   // Gamma 曲线节点 9
    {0xA9, 0xD8},   // Gamma 曲线节点 10
    {0xAA, 0xE3},   // Gamma 曲线节点 11
    {0xAB, 0xEB},   // Gamma 曲线节点 12
    {0xAC, 0xF0},   // Gamma 曲线节点 13
    {0xAD, 0xF8},   // Gamma 曲线节点 14
    {0xAE, 0xFD},   // Gamma 曲线节点 15
    {0xAF, 0xFF},   // Gamma 曲线节点 16
    {0xB1, 0x40},   // Cb 通道饱和度
    {0xB2, 0x40},   // Cr 通道饱和度
    {0xB3, 0x40},   // 亮度对比度
    {0xB6, 0xE0},   // 肤色检测 Cb 中心
    {0xBD, 0x38},   // 边缘增强联动饱和度衰减
    {0xBE, 0x36},   // 自动灰度模式及饱和度阈值
    {0xC0, 0x00},   // 亮度 Gamma 曲线节点 0
    {0xC1, 0x10},   // 亮度 Gamma 曲线节点 1
    {0xC2, 0x1C},   // 亮度 Gamma 曲线节点 2
    {0xC3, 0x30},   // 亮度 Gamma 曲线节点 3
    {0xC4, 0x43},   // 亮度 Gamma 曲线节点 4
    {0xC5, 0x54},   // 亮度 Gamma 曲线节点 5
    {0xC6, 0x65},   // 亮度 Gamma 曲线节点 6
    {0xC7, 0x75},   // 亮度 Gamma 曲线节点 7
    {0xC8, 0x93},   // 亮度 Gamma 曲线节点 8
    {0xC9, 0xB0},   // 亮度 Gamma 曲线节点 9
    {0xCA, 0xCB},   // 亮度 Gamma 曲线节点 10
    {0xCB, 0xE6},   // 亮度 Gamma 曲线节点 11
    {0xCC, 0xFF},   // 亮度 Gamma 曲线节点 12
    {0xD0, 0xCB},   // AEC 工作模式 1
    {0xD1, 0x10},   // AEC 工作模式 2
    {0xD2, 0x90},   // AEC 工作模式 3 及使能
    {0xD3, 0x48},   // AEC 目标亮度
    {0xD5, 0xF2},   // AEC 高低亮度像素计数范围
    {0xD6, 0x16},   // AEC 忽略像素控制
    {0xD9, 0x00},   // AEC 肤色及红通道偏移
    {0xDA, 0x00},   // AEC 绿通道及蓝通道偏移
    {0xDB, 0x92},   // AEC 慢速调节边界及速度
    {0xDC, 0xA5},   // AEC 快速调节边界及速度
    {0xDF, 0x23},   // AEC 积分周期及微分系数
    {0xE0, 0x09},   // AEC 积分停止低亮度边界
    {0xED, 0x04},   // AEC 最小曝光低位
    {0xEE, 0xA0},   // AEC 后级数字增益上限
    {0xEF, 0x40},   // AEC 前级数字增益上限
    {0xF0, 0x02},   // 自动黑电平拉伸范围及跳帧数
    {0xF1, 0x01},   // 自动黑电平拉伸停止边界
    {0xF2, 0x02},   // 亮度补偿及手动拉伸斜率
    {0xF3, 0x30},   // 亮度拉伸上限
    {0xF7, 0x04},   // 测光窗口左边界
    {0xF8, 0x02},   // 测光窗口上边界
    {0xF9, 0x9F},   // 测光窗口右边界
    {0xFA, 0x78},   // 测光窗口下边界

    {0xFE, 0x01},   // 选择寄存器第 1 页
    {0x00, 0xF5},   // AWB 灰点 RGB 范围
    {0x02, 0x20},   // AWB 灰点判定色差阈值
    {0x04, 0x10},   // AWB 色度上限
    {0x05, 0x08},   // AWB 感兴趣区域上边界斜率
    {0x06, 0x20},   // AWB 感兴趣区域下边界斜率
    {0x08, 0x0A},   // AWB 大色度模式色度上限
    {0x0A, 0xA0},   // AWB 有效像素数量限制
    {0x0B, 0x60},   // AWB 窗口比例、采样点及跳过模式
    {0x0C, 0x08},   // AWB 小块有效范围阈值
    {0x0E, 0x44},   // AWB 小窗口宽度步进
    {0x0F, 0x32},   // AWB 小窗口高度步进
    {0x10, 0x41},   // AWB 黄色块阈值及大色度块限制
    {0x11, 0x37},   // AWB 保留模式参数
    {0x12, 0x22},   // AWB 调节速度及停止边界
    {0x13, 0x19},   // AWB 调节周期及色温模式
    {0x14, 0x44},   // AWB 保留调校参数组 1
    {0x15, 0x44},   // AWB 保留调校参数组 1
    {0x16, 0xC2},   // AWB 保留调校参数组 1
    {0x17, 0xA8},   // AWB 保留调校参数组 1
    {0x18, 0x18},   // AWB 保留调校参数组 1
    {0x19, 0x50},   // AWB 保留调校参数组 1
    {0x1A, 0xD8},   // AWB 保留调校参数组 1
    {0x1B, 0xF5},   // AWB 保留调校参数组 1
    {0x30, 0x03},   // AWB 保留调校参数
    {0x31, 0x40},   // AWB 保留调校参数
    {0x32, 0x10},   // AWB 保留调校参数
    {0x33, 0xE0},   // AWB 保留调校参数
    {0x34, 0xE0},   // AWB 保留调校参数
    {0x35, 0x00},   // AWB 保留调校参数
    {0x36, 0x80},   // AWB 保留调校参数
    {0x37, 0x00},   // AWB 保留调校参数
    {0x38, 0x04},   // AWB 保留调校参数
    {0x39, 0x09},   // AWB 保留调校参数
    {0x3A, 0x12},   // AWB 保留调校参数
    {0x3B, 0x1C},   // AWB 保留调校参数
    {0x3C, 0x28},   // AWB 保留调校参数
    {0x3D, 0x31},   // AWB 保留调校参数
    {0x3E, 0x44},   // AWB 保留调校参数
    {0x3F, 0x57},   // AWB 保留调校参数
    {0x40, 0x6C},   // AWB 保留调校参数
    {0x41, 0x81},   // AWB 保留调校参数
    {0x42, 0x94},   // AWB 保留调校参数
    {0x43, 0xA7},   // AWB 保留调校参数
    {0x44, 0xB8},   // AWB 保留调校参数
    {0x45, 0xD6},   // AWB 保留调校参数
    {0x46, 0xEE},   // AWB 保留调校参数
    {0x47, 0x0D},   // AWB 保留调校参数
    {0x62, 0xF7},   // AWB 保留调校参数
    {0x63, 0x68},   // AWB 保留调校参数
    {0x64, 0xD3},   // AWB 保留调校参数
    {0x65, 0xD3},   // AWB 保留调校参数
    {0x66, 0x60},   // AWB 保留调校参数
    {0x70, 0x40},   // AWB 保留调校参数组 2
    {0x71, 0x58},   // AWB 保留调校参数组 2
    {0x72, 0x30},   // AWB 保留调校参数组 2
    {0x73, 0x48},   // AWB 保留调校参数组 2
    {0x74, 0x20},   // AWB 保留调校参数组 2
    {0x75, 0x60},   // AWB 保留调校参数组 2
    {0x77, 0x20},   // AWB 保留调校参数组 2
    {0x78, 0x32},   // AWB 保留调校参数组 2

    {0xFE, 0x00},   // 选择寄存器第 0 页
    {0x01, 0x32},   // 水平消隐时间低位
    {0x02, 0x0C},   // 垂直消隐时间低位
    {0x0F, 0x01},   // 垂直及水平消隐时间高位
    {0xE2, 0x00},   // 防闪烁步长高位
    {0xE3, 0x78},   // 防闪烁步长低位
    {0xE4, 0x00},   // AEC 曝光等级 1 高位
    {0xE5, 0xFE},   // AEC 曝光等级 1 低位
    {0xE6, 0x01},   // AEC 曝光等级 2 高位
    {0xE7, 0xE0},   // AEC 曝光等级 2 低位
    {0xE8, 0x01},   // AEC 曝光等级 3 高位
    {0xE9, 0xE0},   // AEC 曝光等级 3 低位
    {0xEA, 0x01},   // AEC 曝光等级 4 高位
    {0xEB, 0xE0},   // AEC 曝光等级 4 低位
    {0xFE, 0x00},   // 保持寄存器第 0 页
};

static uint8_t g_gc0308ChipId;
static bool g_cameraExist;

static void Gc0308GpioInit(void);
static void Gc0308HardwareReset(void);
static void Gc0308PrintBusDiagnostics(void);
static bool Gc0308WriteRegister(uint8_t address, uint8_t value);
static bool Gc0308WriteTable(const Gc0308Register_t *registers,
                             size_t registerCount);

bool Gc0308Init(void)
{
    uint8_t outputFormat;
    g_cameraExist = false;

    Gc0308GpioInit();
    Gc0308HardwareReset();

    if (HAL_I2C_IsDeviceReady(&hi2c4, GC0308_I2C_ADDRESS, 3,
                              GC0308_I2C_TIMEOUT_MS) != HAL_OK) {
        Gc0308PrintBusDiagnostics();
        return false;
    }

    if (!Gc0308WriteRegister(GC0308_PAGE_REGISTER, 0x00)) {
        printf("camera: gc0308 page select failed, i2c error=0x%08lx\n",
               (unsigned long)HAL_I2C_GetError(&hi2c4));
        return false;
    }
    if (!Gc0308ReadRegister(0x00, &g_gc0308ChipId)) {
        printf("camera: gc0308 id read failed, i2c error=0x%08lx\n",
               (unsigned long)HAL_I2C_GetError(&hi2c4));
        return false;
    }
    if (g_gc0308ChipId != GC0308_CHIP_ID) {
        printf("camera: unexpected gc0308 id=0x%02x expected=0x%02x\n",
               g_gc0308ChipId, GC0308_CHIP_ID);
        return false;
    }

    if (!Gc0308WriteRegister(GC0308_PAGE_REGISTER, 0xF0)) {
        return false;
    }
    HAL_Delay(80);

    if (!Gc0308WriteTable(g_gc0308VgaRegisters,
                          sizeof(g_gc0308VgaRegisters)
                          / sizeof(g_gc0308VgaRegisters[0]))) {
        return false;
    }

    if (!Gc0308WriteRegister(GC0308_PAGE_REGISTER, 0x00)
            || !Gc0308WriteRegister(GC0308_OUTPUT_FORMAT,
                                    GC0308_RGB565_FORMAT)
            || !Gc0308WriteRegister(GC0308_OUTPUT_ENABLE,
                                    GC0308_ALL_OUTPUTS_ENABLED)
            || !Gc0308WriteRegister(GC0308_SYNC_MODE,
                                    GC0308_SYNC_HSYNC_HIGH_VSYNC_LOW)
            || !Gc0308ReadRegister(GC0308_OUTPUT_FORMAT, &outputFormat)) {
        return false;
    }

    HAL_Delay(80);
    g_cameraExist = (outputFormat == GC0308_RGB565_FORMAT);
    return g_cameraExist;
}

bool Gc0308Exist(void)
{
    return g_cameraExist;
}

bool Gc0308ReadRegister(uint8_t address, uint8_t *value)
{
    if (value == NULL) {
        return false;
    }

    return HAL_I2C_Mem_Read(&hi2c4, GC0308_I2C_ADDRESS, address,
                            I2C_MEMADD_SIZE_8BIT, value, 1,
                            GC0308_I2C_TIMEOUT_MS) == HAL_OK;
}

uint8_t Gc0308GetChipId(void)
{
    return g_gc0308ChipId;
}

static void Gc0308GpioInit(void)
{
    GPIO_InitTypeDef gpioInit = {0};

    __HAL_RCC_GPIOG_CLK_ENABLE();
    HAL_GPIO_WritePin(GC0308_PWDN_GPIO, GC0308_PWDN_PIN, GPIO_PIN_SET);
    HAL_GPIO_WritePin(GC0308_RESET_GPIO, GC0308_RESET_PIN, GPIO_PIN_RESET);

    gpioInit.Pin = GC0308_PWDN_PIN | GC0308_RESET_PIN;
    gpioInit.Mode = GPIO_MODE_OUTPUT_PP;
    gpioInit.Pull = GPIO_NOPULL;
    gpioInit.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOG, &gpioInit);
}

static void Gc0308HardwareReset(void)
{
    HAL_GPIO_WritePin(GC0308_PWDN_GPIO, GC0308_PWDN_PIN, GPIO_PIN_SET);
    HAL_GPIO_WritePin(GC0308_RESET_GPIO, GC0308_RESET_PIN, GPIO_PIN_RESET);
    HAL_Delay(10);
    HAL_GPIO_WritePin(GC0308_PWDN_GPIO, GC0308_PWDN_PIN, GPIO_PIN_RESET);
    HAL_Delay(10);
    HAL_GPIO_WritePin(GC0308_RESET_GPIO, GC0308_RESET_PIN, GPIO_PIN_SET);
    HAL_Delay(20);
}

static void Gc0308PrintBusDiagnostics(void)
{
    bool deviceFound = false;

    printf("camera: no ack at i2c4 address 0x21, error=0x%08lx scl=%u sda=%u pwdn=%u reset=%u\n",
           (unsigned long)HAL_I2C_GetError(&hi2c4),
           HAL_GPIO_ReadPin(GPIOF, GPIO_PIN_14) == GPIO_PIN_SET ? 1 : 0,
           HAL_GPIO_ReadPin(GPIOF, GPIO_PIN_15) == GPIO_PIN_SET ? 1 : 0,
           HAL_GPIO_ReadPin(GC0308_PWDN_GPIO, GC0308_PWDN_PIN)
           == GPIO_PIN_SET ? 1 : 0,
           HAL_GPIO_ReadPin(GC0308_RESET_GPIO, GC0308_RESET_PIN)
           == GPIO_PIN_SET ? 1 : 0);
    printf("camera: i2c4 scan");
    for (uint32_t address = 1; address < 0x7F; address++) {
        if (HAL_I2C_IsDeviceReady(&hi2c4, (uint16_t)(address << 1), 1,
                                  10) == HAL_OK) {
            printf(" 0x%02lx", (unsigned long)address);
            deviceFound = true;
        }
    }
    if (!deviceFound) {
        printf(" none");
    }
    printf("\n");
}

static bool Gc0308WriteRegister(uint8_t address, uint8_t value)
{
    return HAL_I2C_Mem_Write(&hi2c4, GC0308_I2C_ADDRESS, address,
                             I2C_MEMADD_SIZE_8BIT, &value, 1,
                             GC0308_I2C_TIMEOUT_MS) == HAL_OK;
}

static bool Gc0308WriteTable(const Gc0308Register_t *registers,
                             size_t registerCount)
{
    for (size_t i = 0; i < registerCount; i++) {
        if (!Gc0308WriteRegister(registers[i].address,
                                 registers[i].value)) {
            return false;
        }
    }
    return true;
}
