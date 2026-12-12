#ifndef OLED_MENU_H
#define OLED_MENU_H

#include "OLED.h"
#include <stddef.h>

#define OLED_MENU_INVALID_PAGE  UINT16_MAX

/* =================== 菜单页面 =================== */
/* 回调只绘制目标显存，不调用 OLED_Update。User_Data 为本页数据，与通信对象无关。 */
typedef void (*OLED_Page_Draw_t)(OLED_t *OLED, void *User_Data);

typedef struct{
    OLED_Page_Draw_t Draw;              // 进入页面或请求重绘时调用，绘制标题、标签等
    OLED_Page_Draw_t Update;            // 每次刷新当前页时调用，更新数值等动态内容
    void *User_Data;                    // 可传 NULL。Draw 和 Update 至少提供一个
} OLED_Page_t;

typedef struct{
    OLED_t *OLED;                       // 所有菜单页共用同一块屏幕及显存
    const OLED_Page_t *Pages;           // 调用方持有的只读页面表，建议使用 static const
    uint16_t Page_Count;                // 菜单页数，与显存的 OLED_PAGE_COUNT 无关
    uint16_t Current_Page;              // 当前页下标，从0开始
    uint8_t Need_Redraw;                // 下次刷新先清空目标显存并重绘静态内容
} OLED_Menu_t;

/* =================== 菜单控制 =================== */
/* 先初始化 OLED。页面表、屏幕和用户数据的寿命应覆盖菜单使用期间。 */
OLED_Status_e OLED_Menu_Init(OLED_Menu_t *self, OLED_t *OLED, const OLED_Page_t *Pages, uint16_t Page_Count);
/* 切页只改变选择，不绘图、不通信；上一页和下一页首尾循环。 */
OLED_Status_e OLED_Menu_Set_Page(OLED_Menu_t *self, uint16_t Page);
OLED_Status_e OLED_Menu_Next(OLED_Menu_t *self);
OLED_Status_e OLED_Menu_Prev(OLED_Menu_t *self);
uint16_t OLED_Menu_Get_Page(const OLED_Menu_t *self);  // 无效对象返回 OLED_MENU_INVALID_PAGE
void OLED_Menu_Redraw(OLED_Menu_t *self);              // 请求重绘当前页，不强制整屏发送

/* 主循环周期调用，与切页串行执行。返回 OLED_Update 的状态，无写接口也可完成排版。 */
OLED_Status_e OLED_Menu_Update(OLED_Menu_t *self);

#endif
