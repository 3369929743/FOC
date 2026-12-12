#ifndef __KEY_H__
#define __KEY_H__

#include <stdint.h>

#define KEY_LEVEL_LOW 0
#define KEY_LEVEL_HIGH 1

/* ======================= 行读取引脚 ======================= */
#define USE_ROW_READ_PIN 1

typedef enum{
    KEY_STATE_IDLE = 0,               // 空闲状态
    KEY_STATE_HOLD = 1,               // 按住状态
    KEY_STATE_WAIT_CLICK = 2,         // 等待连击
    KEY_STATE_LONG_PRESS = 3,         // 长按状态
} Key_State_e;

typedef enum{
    KEY_EVENT_NONE = 0,               // 无事件
    KEY_EVENT_ONCE_PRESS = 1,         // 单击事件
    KEY_EVENT_DOUBLE_PRESS = 2,       // 双击事件
    KEY_EVENT_LONG_PRESS = 3,         // 长按事件
    KEY_EVENT_LONG_PRESS_REPEAT = 4,  // 长按重复事件
} Key_Event_e;

typedef struct Key_Struct{
    uint8_t Press_Level;                    // 按键按下时的电平

    uint8_t Filter_Count;                   // 消抖计数器
    uint8_t Filter_Press;                   // 消抖后的按键是否按下

    Key_State_e State;                      // 按键状态

    uint16_t Time_Count;                    // 按键按下时间计数器
    uint8_t Click_Count;                    // 连击计数器
    uint16_t Click_Timeout;                 // 连击超时时间计数器
    uint16_t Long_Press_Timeout;            // 长按超时时间计数器
    uint16_t Long_Press_Repeat_Timeout;     // 长按重复事件超时时间计数器

    volatile Key_Event_e Event; // 按键事件

    void (*Key_EventCallback)(struct Key_Struct *Key, Key_Event_e Event); // 按键事件回调函数指针
} Key_t;

#if USE_ROW_READ_PIN
typedef uint8_t (*Key_Matrix_Row_Read_t)(uint8_t Row_Index);
typedef void (*Key_Matrix_Col_Write_t)(uint8_t Col_Index, uint8_t Level);
#else
typedef uint8_t (*Key_Matrix_Col_Read_t)(uint8_t Col_Index);
typedef void (*Key_Matrix_Row_Write_t)(uint8_t Row_Index, uint8_t Level);
#endif


typedef struct {
    uint8_t Rows;     // 行数
    uint8_t Cols;     // 列数

    uint8_t Press_Level; // 按键按下时的电平

#if USE_ROW_READ_PIN
    Key_Matrix_Row_Read_t Row_Read; // 行读取函数指针
    Key_Matrix_Col_Write_t Col_Write; // 列写入函数指针
#else
    Key_Matrix_Col_Read_t Col_Read; // 列读取函数指针
    Key_Matrix_Row_Write_t Row_Write; // 行写入函数指针
#endif

}Key_Matrix_Config_t;

typedef struct{
    Key_t *Key_Matrix;        // 按键矩阵数组指针
    Key_Matrix_Config_t Config; // 按键矩阵配置结构体

}Key_Matrix_t;

/* ======================= 单个按键 ======================= */
void Key_Init(Key_t *Key, uint8_t Press_Level);
void Key_SetClickTimeout(Key_t *Key, uint32_t Timeout);
void Key_SetLongPressTimeout(Key_t *Key, uint32_t Timeout);
void Key_SetLongPressRepeatTimeout(Key_t *Key, uint32_t Timeout);
void Key_SetEventCallback(Key_t *Key, void (*Callback)(Key_t *Key, Key_Event_e Event));
Key_Event_e Key_GetEvent(Key_t *Key);

void Key_Tick(Key_t *Key, uint8_t Cur_Level);
void Key_Trigger_Event(Key_t *Key);

/* ======================= 按键矩阵 ======================= */
void Key_Matrix_Init(Key_Matrix_t *Key_Matrix, Key_Matrix_Config_t *Config, Key_t *Key);
void Key_Matrix_SetClickTimeout(Key_Matrix_t *Key_Matrix, uint8_t Row, uint8_t Col,uint32_t Timeout);
void Key_Matrix_SetLongPressTimeout(Key_Matrix_t *Key_Matrix, uint8_t Row, uint8_t Col,uint32_t Timeout);
void Key_Matrix_SetLongPressRepeatTimeout(Key_Matrix_t *Key_Matrix, uint8_t Row, uint8_t Col,uint32_t Timeout);
void Key_Matrix_SetEventCallback(Key_Matrix_t *Key_Matrix, uint8_t Row, uint8_t Col, void (*Callback)(Key_t *Key, Key_Event_e Event));
void Key_Matrix_All_SetEventCallback(Key_Matrix_t *Key_Matrix, void (*Callback)(Key_t *Key, Key_Event_e Event));

void Key_Matrix_Tick(Key_Matrix_t *Key_Matrix);
void Key_Matrix_Trigger_Event(Key_Matrix_t *Key_Matrix);

#endif