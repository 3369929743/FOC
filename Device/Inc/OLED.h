#ifndef OLED_H
#define OLED_H

#include <stdint.h>

/* =================== 128×64 显示参数 =================== */
#ifndef OLED_DEFAULT_ADDRESS
#define OLED_DEFAULT_ADDRESS    0x3CU   // 7位地址，原写地址为 0x78，左移由适配层完成
#endif
#define OLED_PIXEL_WIDTH        128U
#define OLED_PIXEL_HEIGHT       64U
#define OLED_PAGE_COUNT         (OLED_PIXEL_HEIGHT / 8U)
#define OLED_TEXT_ROWS          (OLED_PIXEL_HEIGHT / 16U)
#define OLED_TEXT_COLUMNS       (OLED_PIXEL_WIDTH / 8U)

#define OLED_COMMAND_STREAM     0x00U
#define OLED_DATA_STREAM        0x40U

typedef enum{
    OLED_OK = 0x0U,
    OLED_ERROR,
    OLED_BUSY,
    OLED_TIMEOUT,
    OLED_NOT_READY,                     // 尚未注册写接口
} OLED_Status_e;

typedef enum{
    OLED_DIR_NORMAL = 0,
    OLED_DIR_ROTATE_180,
} OLED_Dir_e;

typedef enum{
    OLED_FONT_6X8 = 0,
    OLED_FONT_8X16,
} OLED_Font_e;

/* 同步写入：Address 为7位地址，Control 单独传入，不计入 Size。
 * 返回 OLED_OK 代表整段写完；回调返回后 Data 指向的临时数据不再有效。 */
typedef OLED_Status_e (*OLED_Write_t)(void *User_Data, uint8_t Address, uint8_t Control,
                                     const uint8_t *Data, uint16_t Size);

typedef struct{
    OLED_Write_t Write;                 // 可暂不注册，仍可在内存中排版
    void *User_Data;                    // 由调用方持有，原样传给 Write
    uint8_t Address;                    // 7位设备地址

    uint8_t Contrast;                   // 对比度 0~255
    OLED_Dir_e Direction;               // 正常或旋转180°
    uint8_t Column_Offset;              // 逻辑画面右移 0~127 像素，左侧补空，右侧裁剪
    uint8_t Inverse;                    // 0 正常，1 反色
} OLED_Config_t;

extern const OLED_Config_t OLED_Default_Config;

typedef struct{
    OLED_Config_t Config;               // 初始化时复制，不保存外部配置指针
    /* 每页8行像素，Buffer[Y >> 3][X] 的 bit(Y & 7) 对应该像素。
     * 通过绘制接口修改，直接写 Buffer 后调用 OLED_Invalidate 标记整屏重发。 */
    uint8_t Buffer[OLED_PAGE_COUNT][OLED_PIXEL_WIDTH];   // 目标像素
    uint8_t Cache[OLED_PAGE_COUNT][OLED_PIXEL_WIDTH];    // 上次成功同步的像素
    uint8_t Dirty_Start[OLED_PAGE_COUNT];                // 每页待比较的起始列
    uint8_t Dirty_End[OLED_PAGE_COUNT];                  // 结束列，不包含该列
    uint8_t Dirty_Pages;                // 每一位对应一页
    uint8_t Cache_Valid;                // 为0时下一次全量刷新
    uint8_t Param_Dirty;                // 显示参数有变化
    uint8_t Display_Ready;              // 已完成首次初始化与刷新
} OLED_t;

/* =================== 初始化与刷新 =================== */
/* Config 传 NULL 使用默认配置。Init、Clear、Set、Show 均只修改内存。 */
OLED_Status_e OLED_Init(OLED_t *self, const OLED_Config_t *Config);
void OLED_Write_Register(OLED_t *self, OLED_Write_t Write, void *User_Data);
void OLED_Clear(OLED_t *self);
void OLED_Invalidate(OLED_t *self);
/* 唯一的输出入口：首次初始化并全量刷新，之后只发送变化区域。 */
OLED_Status_e OLED_Update(OLED_t *self);

/* =================== 显示参数设置 =================== */
OLED_Status_e OLED_Set_Contrast(OLED_t *self, uint8_t Contrast);
OLED_Status_e OLED_Set_Direction(OLED_t *self, OLED_Dir_e Direction);
OLED_Status_e OLED_Set_Column_Offset(OLED_t *self, uint8_t Column_Offset);
OLED_Status_e OLED_Set_Inverse(OLED_t *self, uint8_t Inverse);

/* =================== 像素绘制 =================== */
/* 左上角 (0,0)，X 向右、Y 向下，边界自动裁剪。文字覆盖整个字框，不自动换行。
 * Y 为 8 的倍数时直接复制字模。6×8 最多 21 列 8 行，8×16 最多 16 列 4 行。
 * 动态数字变短前可用 ClearArea 清除该字段，再绘制；只在一帧完成后 Update。 */
void OLED_DrawPixel(OLED_t *self, uint8_t X, uint8_t Y, uint8_t On);
void OLED_ClearArea(OLED_t *self, uint8_t X, uint8_t Y, uint8_t Width, uint8_t Height);
void OLED_DrawChar(OLED_t *self, uint8_t X, uint8_t Y, char Char, OLED_Font_e Font);
void OLED_DrawString(OLED_t *self, uint8_t X, uint8_t Y, const char *String, OLED_Font_e Font);
void OLED_DrawNum(OLED_t *self, uint8_t X, uint8_t Y, uint32_t Number, uint8_t Length, OLED_Font_e Font);
void OLED_DrawSignedNum(OLED_t *self, uint8_t X, uint8_t Y, int32_t Number, uint8_t Length, OLED_Font_e Font);
void OLED_DrawHexNum(OLED_t *self, uint8_t X, uint8_t Y, uint32_t Number, uint8_t Length, OLED_Font_e Font);
void OLED_DrawBinNum(OLED_t *self, uint8_t X, uint8_t Y, uint32_t Number, uint8_t Length, OLED_Font_e Font);
void OLED_DrawFloat(OLED_t *self, uint8_t X, uint8_t Y, float Number, uint8_t DecimalPlaces, OLED_Font_e Font);

/* =================== 兼容原行列接口，固定 8×16 =================== */
/* 行列从1开始，4行16列。已启用的汉字占两列，ASCII和°占一列，超出行尾截断。
 * Show 只覆盖写入区域。动态文本可每帧先 Clear 再排版，Update 仍按差异发送。 */
void OLED_ShowChar(OLED_t *self, uint8_t Line, uint8_t Column, char Char);
void OLED_ShowString(OLED_t *self, uint8_t Line, uint8_t Column, const char *String);
void OLED_ShowNum(OLED_t *self, uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length);
void OLED_ShowSignedNum(OLED_t *self, uint8_t Line, uint8_t Column, int32_t Number, uint8_t Length);
void OLED_ShowHexNum(OLED_t *self, uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length);
void OLED_ShowBinNum(OLED_t *self, uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length);
/* 四舍五入，最多4位小数，超出范围显示 --- */
void OLED_ShowFloat(OLED_t *self, uint8_t Line, uint8_t Column, float Number, uint8_t DecimalPlaces);

#endif
