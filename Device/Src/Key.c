/**
 ******************************************************************************
 * @file           : Key.c
 * @brief          : 按键状态机模块，支持消抖、单击、双击、长按及长按重复事件
 ******************************************************************************
 * @使用方法
 * 
 * 1. 定义按键变量和回调函数
 *    Key_t MyKey;
 *    void MyKey_Callback(Key_t *Key, Key_Event_e Event) {
 *        switch(Event) {
 *            case KEY_EVENT_ONCE_PRESS:    // 单击处理
 *                break;
 *            case KEY_EVENT_DOUBLE_PRESS:  // 双击处理
 *                break;
 *            case KEY_EVENT_LONG_PRESS:    // 长按处理
 *                break;
 *            case KEY_EVENT_LONG_PRESS_REPEAT:  // 长按重复处理
 *                break;
 *            default:
 *                break;
 *        }
 *    }
 * 
 * 2. 初始化按键对象
 *    Key_Init(&MyKey, KEY_LEVEL_LOW);  // KEY_LEVEL_LOW表示按下为低电平
 * 
 * 3. 注册事件回调函数
 *    Key_SetEventCallback(&MyKey, MyKey_Callback);
 * 
 * 4. 在定时器中断中周期性调用Key_Tick进行状态更新
 *    void Timer_Callback(Timer_t *Timer) {
 *        Key_Tick(&MyKey, HAL_GPIO_ReadPin(GPIOx, GPIO_PIN_x));
 *    }
 * 
 * 5. 在while(1)主循环中调用Key_Trigger_Event触发事件回调
 *    while(1) {
 *        Key_Trigger_Event(&MyKey);
 *    }
 * 
 * 完整示例:
 *    // 定义按键实例
 *    Key_t Key_B_13;
 *    
 *    // 定义按键事件回调函数
 *    void Key_B_13_Press_Callback(Key_t *Key, Key_Event_e Event) {
 *        switch(Event) {
 *            case KEY_EVENT_ONCE_PRESS:
 *                LED_ON(&User_LED);
 *                break;
 *            case KEY_EVENT_DOUBLE_PRESS:
 *                LED_OFF(&User_LED);
 *                break;
 *            case KEY_EVENT_LONG_PRESS:
 *                LED_BLINK(&User_LED, 100, 100, 5);
 *                break;
 *            default:
 *                break;
 *        }
 *    }
 *    
 *    // 在初始化代码中
 *    Key_Init(&Key_B_13, KEY_LEVEL_LOW);
 *    Key_SetEventCallback(&Key_B_13, Key_B_13_Press_Callback);
 *    
 *    // 在定时器回调中更新按键状态（非阻塞）
 *    void Timer_TickCallback(Timer_t *Timer) {
 *        Key_Tick(&Key_B_13, HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_12));
 *    }
 *    
 *    // 在while(1)主循环中触发事件
 *    while(1) {
 *        Key_Trigger_Event(&Key_B_13);
 *    }
 * 
 * @note   - Key_Tick()需在定时器中断中周期性调用，默认周期为1ms
 *         - 消抖时间默认10ms，可通过修改SHAKE_TIME宏调整
 *         - 长按时间默认1000ms，可通过Key_SetLongPressTimeout()修改
 *         - 连击超时默认200ms，可通过Key_SetClickTimeout()修改
 *         - 长按重复触发间隔默认100ms，可通过Key_SetLongPressRepeatTimeout()修改
 *         - 按键事件回调在while(1)中触发，避免在中断中执行耗时操作
 ******************************************************************************
 */
#include "Key.h"
#include <stddef.h>
#include <stdint.h>

#define TICK_TIME 1                                 // 每次调用的间隔时间（定时器中断周期）
#define SHAKE_TIME (10 / TICK_TIME)                 // 消抖时间
#define CLICK_TIMEOUT (200 / TICK_TIME)             // 默认连击超时时间
#define LONG_PRESS_TIME (1000 / TICK_TIME)          // 默认长按时间
#define LONG_PRESS_REPEAT_TIME (100 / TICK_TIME)    // 长按重复事件触发间隔

/**
 * @brief 保存按键事件到按键对象
 * @param Key 按键对象指针
 * @param Event 要保存的按键事件类型
 * @note 该函数为内联函数，用于将事件写入按键对象的事件缓冲区
 */
static inline void Key_Event_Save(Key_t *Key, Key_Event_e Event){
    Key->Event = Event;
}

/**
 * @brief 根据行列坐标计算按键在一维数组中的索引
 * @param Key_Matrix 按键矩阵对象指针
 * @param Row 行坐标
 * @param Col 列坐标
 * @return 按键在矩阵数组中的索引值
 * @note 该函数为内联函数，采用行优先的方式将二维坐标映射到一维数组下标
 */
static inline uint16_t Key_Matrix_GetIndex(Key_Matrix_t *Key_Matrix, uint8_t Row, uint8_t Col){
    return Row * Key_Matrix->Config.Cols + Col;
}

/**
 * @brief 根据一维索引反解出行列坐标
 * @param Key_Matrix 按键矩阵对象指针
 * @param Index 按键在矩阵数组中的索引值
 * @param Row_Index 输出参数，用于保存计算得到的行坐标
 * @param Col_Index 输出参数，用于保存计算得到的列坐标
 * @note 该函数为内联函数，是Key_Matrix_GetIndex的逆运算
 */
static inline void Key_Matrix_Get_Row_Col(Key_Matrix_t *Key_Matrix, uint16_t Index, uint8_t *Row_Index, uint8_t *Col_Index){
    *Row_Index = Index / Key_Matrix->Config.Cols;
    *Col_Index = Index % Key_Matrix->Config.Cols;
}

/**
 * @brief 初始化按键对象
 * @param Key 按键对象指针
 * @param Press_Level 按键按下时的电平状态
 * @note 将按键状态机复位到空闲状态，并设置默认的超时时间
 */
void Key_Init(Key_t *Key, uint8_t Press_Level){
    if(Key == NULL) return;
    Key->State = KEY_STATE_IDLE;
    Key->Press_Level = Press_Level;
    Key->Time_Count = 0;
    Key->Filter_Count = 0;
    Key->Filter_Press = 0;
    Key->Click_Count = 0;
    Key->Event = KEY_EVENT_NONE;
    Key->Click_Timeout = CLICK_TIMEOUT;
    Key->Long_Press_Timeout = LONG_PRESS_TIME;
    Key->Long_Press_Repeat_Timeout = LONG_PRESS_REPEAT_TIME;
}

/**
 * @brief 设置按键连击超时时间
 * @param Key 按键对象指针
 * @param Timeout 连击超时时间（单位：Tick次数）
 * @note 用于配置两次按键之间的最大间隔时间，超过该时间则判定为新的按键序列
         将这个时间配置为0表示禁用连击检测
 */
void Key_SetClickTimeout(Key_t *Key, uint32_t Timeout){
    if(Key == NULL) return;
    Key->Click_Timeout = Timeout;
}

/**
 * @brief 设置按键长按超时时间
 * @param Key 按键对象指针
 * @param Timeout 长按超时时间（单位：Tick次数）
 * @note 用于配置判定长按事件的时间阈值，超过该时间则触发长按事件
 */
void Key_SetLongPressTimeout(Key_t *Key, uint32_t Timeout){
    if(Key == NULL) return;
    Key->Long_Press_Timeout = Timeout;
}

/**
 * @brief 设置按键长按重复触发间隔时间
 * @param Key 按键对象指针
 * @param Timeout 长按重复触发间隔时间（单位：Tick次数）
 * @note 用于配置长按状态下重复触发事件的间隔时间，超过该时间则再次触发长按事件
         将这个时间配置为0表示禁用长按重复触发
 */
void Key_SetLongPressRepeatTimeout(Key_t *Key, uint32_t Timeout){
    if(Key == NULL) return;
    Key->Long_Press_Repeat_Timeout = Timeout;
}

/**
 * @brief 设置按键事件回调函数
 * @param Key 按键对象指针
 * @param Callback 按键事件回调函数指针，当按键事件触发时会被调用
 * @note 用于注册自定义的按键事件处理函数，实现按键事件的异步处理
 */
void Key_SetEventCallback(Key_t *Key, void (*Callback)(Key_t *Key, Key_Event_e Event)){
    if(Key == NULL) return;
    Key->Key_EventCallback = Callback;
}

/**
 * @brief 按键状态机处理函数（需在定时器中断中周期性调用）
 * @param Key 按键对象指针
 * @param Cur_Level 当前检测到的按键电平状态
 * @note 该函数实现按键消抖、状态机流转及事件触发，包含以下状态：
 *       - KEY_STATE_IDLE: 空闲状态，等待按键按下
 *       - KEY_STATE_HOLD: 保持状态，判断是长按还是短按
 *       - KEY_STATE_WAIT_CLICK: 等待连击状态，统计连击次数
 *       - KEY_STATE_LONG_PRESS: 长按状态，检测长按重复事件
 */
void Key_Tick(Key_t *Key, uint8_t Cur_Level){
    if(Key == NULL) return;
    uint8_t is_press = (Cur_Level == Key->Press_Level) ? 1 : 0;

    // 按键消抖处理：连续检测到相同状态超过消抖时间才确认状态变化
    if(is_press != Key->Filter_Press){
        Key->Filter_Count ++;
        if(Key->Filter_Count >= SHAKE_TIME){
            Key->Filter_Count = 0;
            Key->Filter_Press = is_press;
        }
    }
    else {
        Key->Filter_Count = 0;
    }

    // 按键状态机处理
    switch(Key->State){
        case KEY_STATE_IDLE:  // 空闲状态
            if(Key->Filter_Press){
                Key->State = KEY_STATE_HOLD;
                Key->Time_Count = 0;
            }
            break;
        case KEY_STATE_HOLD:  // 保持状态，判断长按或短按
            if(Key->Filter_Press){
                Key->Time_Count ++;
                if(Key->Time_Count >= Key->Long_Press_Timeout){
                    Key_Event_Save(Key, KEY_EVENT_LONG_PRESS);
                    Key->State = KEY_STATE_LONG_PRESS;
                    Key->Time_Count = 0;
                }
            }
            else{
                Key->Click_Count ++;
                Key->State = KEY_STATE_WAIT_CLICK;
                Key->Time_Count = 0;
            }
            break;
        case KEY_STATE_WAIT_CLICK:  // 等待连击状态
            if(Key->Filter_Press){
                Key->State = KEY_STATE_HOLD;
                Key->Time_Count = 0;
            }
            else{
                Key->Time_Count ++;
                if(Key->Time_Count >= Key->Click_Timeout){
                    switch(Key->Click_Count){
                        case 1:
                            Key_Event_Save(Key, KEY_EVENT_ONCE_PRESS);
                            break;
                        case 2:
                            Key_Event_Save(Key, KEY_EVENT_DOUBLE_PRESS);
                            break;
                        default:
                            break;
                    }
                    Key->State = KEY_STATE_IDLE;
                    Key->Time_Count = 0;
                    Key->Click_Count = 0;
                }
            }
            break;
        case KEY_STATE_LONG_PRESS:  // 等待长按状态（长按后）
            if(Key->Filter_Press){
                Key->Time_Count ++;
                if(Key->Time_Count >= Key->Long_Press_Repeat_Timeout){
                    Key_Event_Save(Key, KEY_EVENT_LONG_PRESS_REPEAT);
                    Key->Time_Count = 0;
                }
            }
            else{
                Key->State = KEY_STATE_IDLE;
                Key->Time_Count = 0;
                Key->Click_Count = 0;
            }
            break;
        default:
            Key->State = KEY_STATE_IDLE;
            Key->Time_Count = 0;
            Key->Click_Count = 0;
            break;
    }
}

/**
 * @brief 获取按键事件并清除事件标志
 * @param Key 按键对象指针
 * @return 按键事件类型，如果没有事件则返回KEY_EVENT_NONE
 * @note 该函数会读取当前按键事件并自动清除事件标志，确保事件不会被重复读取
 */
Key_Event_e Key_GetEvent(Key_t *Key){
    if(Key == NULL) return KEY_EVENT_NONE;
    Key_Event_e Event = Key->Event;
    if(Event == KEY_EVENT_NONE) return KEY_EVENT_NONE;
    Key->Event = KEY_EVENT_NONE;  // 获取事件后清除事件标志
    return Event;
}

/**
 * @brief 触发按键事件回调函数
 * @param Key 按键对象指针
 * @note 该函数会获取当前按键事件，如果事件有效且已注册回调函数，则调用回调函数处理事件
 */
void Key_Trigger_Event(Key_t *Key){
    if(Key == NULL) return;
    if(Key->Event == KEY_EVENT_NONE) return;
    if(Key->Key_EventCallback == NULL) return;
    Key_Event_e Event = Key->Event;
    Key->Event = KEY_EVENT_NONE;
    Key->Key_EventCallback(Key, Event);
}

/**
 * @brief 初始化按键矩阵对象
 * @param Key_Matrix 按键矩阵对象指针
 * @param Config 按键矩阵配置指针，包含行列数及读写回调函数
 * @param Key 按键对象数组指针，用于存放矩阵中每个按键的状态
 * @note 根据配置中的行列数计算按键总数，并对每个按键调用Key_Init进行初始化
 */
void Key_Matrix_Init(Key_Matrix_t *Key_Matrix, Key_Matrix_Config_t *Config, Key_t *Key){
    if(Key_Matrix == NULL || Config == NULL) return;
    if(Config->Rows == 0 || Config->Cols == 0) return;

    Key_Matrix->Config = *Config;
    Key_Matrix->Key_Matrix = Key;

    uint16_t N = Config->Rows * Config->Cols;

    for(uint16_t i = 0; i < N; i++){
        Key_Init(&Key_Matrix->Key_Matrix[i], Config->Press_Level);
    }
}

/**
 * @brief 设置矩阵中指定按键的连击超时时间
 * @param Key_Matrix 按键矩阵对象指针
 * @param Row 按键行坐标
 * @param Col 按键列坐标
 * @param Timeout 连击超时时间（单位：Tick次数）
 * @note 根据行列坐标定位到对应按键，并调用Key_SetClickTimeout设置其连击超时时间
 */
void Key_Matrix_SetClickTimeout(Key_Matrix_t *Key_Matrix, uint8_t Row, uint8_t Col,uint32_t Timeout){
    if(Key_Matrix == NULL || Key_Matrix->Key_Matrix == NULL) return;

    uint16_t Index = Key_Matrix_GetIndex(Key_Matrix, Row, Col);
    Key_SetClickTimeout(&Key_Matrix->Key_Matrix[Index], Timeout);
}

/**
 * @brief 设置矩阵中指定按键的长按超时时间
 * @param Key_Matrix 按键矩阵对象指针
 * @param Row 按键行坐标
 * @param Col 按键列坐标
 * @param Timeout 长按超时时间（单位：Tick次数）
 * @note 根据行列坐标定位到对应按键，并调用Key_SetLongPressTimeout设置其长按超时时间
 */
void Key_Matrix_SetLongPressTimeout(Key_Matrix_t *Key_Matrix, uint8_t Row, uint8_t Col,uint32_t Timeout){
    if(Key_Matrix == NULL || Key_Matrix->Key_Matrix == NULL) return;

    uint16_t Index = Key_Matrix_GetIndex(Key_Matrix, Row, Col);
    Key_SetLongPressTimeout(&Key_Matrix->Key_Matrix[Index], Timeout);
}

/**
 * @brief 设置矩阵中指定按键的长按重复触发间隔时间
 * @param Key_Matrix 按键矩阵对象指针
 * @param Row 按键行坐标
 * @param Col 按键列坐标
 * @param Timeout 长按重复触发间隔时间（单位：Tick次数）
 * @note 根据行列坐标定位到对应按键，并调用Key_SetLongPressRepeatTimeout设置其长按重复触发间隔
 */
void Key_Matrix_SetLongPressRepeatTimeout(Key_Matrix_t *Key_Matrix, uint8_t Row, uint8_t Col,uint32_t Timeout){
    if(Key_Matrix == NULL || Key_Matrix->Key_Matrix == NULL) return;

    uint16_t Index = Key_Matrix_GetIndex(Key_Matrix, Row, Col);
    Key_SetLongPressRepeatTimeout(&Key_Matrix->Key_Matrix[Index], Timeout);
}

/**
 * @brief 设置矩阵中指定按键的事件回调函数
 * @param Key_Matrix 按键矩阵对象指针
 * @param Row 按键行坐标
 * @param Col 按键列坐标
 * @param Callback 按键事件回调函数指针
 * @note 根据行列坐标定位到对应按键，并调用Key_SetEventCallback注册其事件回调函数
 */
void Key_Matrix_SetEventCallback(Key_Matrix_t *Key_Matrix, uint8_t Row, uint8_t Col, void (*Callback)(Key_t *Key, Key_Event_e Event)){
    if(Key_Matrix == NULL || Key_Matrix->Key_Matrix == NULL) return;

    uint16_t Index = Key_Matrix_GetIndex(Key_Matrix, Row, Col);
    Key_SetEventCallback(&Key_Matrix->Key_Matrix[Index], Callback);
}

/**
 * @brief 为矩阵中所有按键设置相同的事件回调函数
 * @param Key_Matrix 按键矩阵对象指针
 * @param Callback 按键事件回调函数指针
 * @note 遍历矩阵中的所有按键，为每个按键统一注册相同的事件回调函数
 */
void Key_Matrix_All_SetEventCallback(Key_Matrix_t *Key_Matrix, void (*Callback)(Key_t *Key, Key_Event_e Event)){
    if(Key_Matrix == NULL || Key_Matrix->Key_Matrix == NULL) return;

    uint16_t N = Key_Matrix->Config.Rows * Key_Matrix->Config.Cols;
    for(uint16_t i = 0; i < N; i++){
        Key_SetEventCallback(&Key_Matrix->Key_Matrix[i], Callback);
    }
}

/**
 * @brief 按键矩阵状态机处理函数（需在定时器中断中周期性调用）
 * @param Key_Matrix 按键矩阵对象指针
 * @note 通过行列扫描的方式逐列（或逐行）驱动并读取按键电平，调用Key_Tick更新每个按键状态。
 *       扫描方向由USE_ROW_READ_PIN宏决定：
 *       - 为1时按列扫描、逐行读取
 *       - 为0时按行扫描、逐列读取
 */
void Key_Matrix_Tick(Key_Matrix_t *Key_Matrix){
    if(Key_Matrix == NULL || Key_Matrix->Key_Matrix == NULL) return;

    uint8_t Idle_Level = !Key_Matrix->Config.Press_Level;
#if USE_ROW_READ_PIN
    for(uint8_t Col=0; Col<Key_Matrix->Config.Cols; Col++){
        Key_Matrix->Config.Col_Write(Col, Idle_Level);
    }
    for(uint8_t Col=0; Col<Key_Matrix->Config.Cols; Col++){
        Key_Matrix->Config.Col_Write(Col, !Idle_Level);
        for(uint8_t Row=0; Row<Key_Matrix->Config.Rows; Row++){
            uint8_t level = Key_Matrix->Config.Row_Read(Row);
            uint16_t Index = Key_Matrix_GetIndex(Key_Matrix, Row, Col);
            Key_Tick(&Key_Matrix->Key_Matrix[Index], level);
        }
        Key_Matrix->Config.Col_Write(Col, Idle_Level);
    }
#else
    for(uint8_t Row=0; Row<Key_Matrix->Config.Rows; Row++){
        Key_Matrix->Config.Row_Write(Row, Idle_Level);
    }
    for(uint8_t Row=0; Row<Key_Matrix->Config.Rows; Row++){
        Key_Matrix->Config.Row_Write(Row, !Idle_Level);
        for(uint8_t Col=0; Col<Key_Matrix->Config.Cols; Col++){
            uint8_t level = Key_Matrix->Config.Col_Read(Col);
            uint16_t Index = Key_Matrix_GetIndex(Key_Matrix, Row, Col);
            Key_Tick(&Key_Matrix->Key_Matrix[Index], level);
        }
        Key_Matrix->Config.Row_Write(Row, Idle_Level);
    }
#endif
}

/**
 * @brief 触发矩阵中所有按键的事件回调
 * @param Key_Matrix 按键矩阵对象指针
 * @note 遍历矩阵中的所有按键，调用Key_Trigger_Event触发各按键已注册的事件回调函数
 */
void Key_Matrix_Trigger_Event(Key_Matrix_t *Key_Matrix){
    if(Key_Matrix == NULL || Key_Matrix->Key_Matrix == NULL) return;

    uint16_t N = Key_Matrix->Config.Rows * Key_Matrix->Config.Cols;
    for(uint16_t i = 0; i < N; i++){
        Key_Trigger_Event(&Key_Matrix->Key_Matrix[i]);
    }
}