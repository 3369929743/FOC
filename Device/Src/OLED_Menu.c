#include "OLED_Menu.h"

static inline int OLED_Menu_IsValid(const OLED_Menu_t *self){
    return self != NULL && self->OLED != NULL && self->Pages != NULL &&
           self->Current_Page < self->Page_Count;
}

/**
 * @brief  绑定屏幕和页面表，默认选择第0页，首次刷新时再绘制
 * @note   校验全部页面后才替换当前菜单，配置错误不会破坏原有菜单。
 */
OLED_Status_e OLED_Menu_Init(OLED_Menu_t *self, OLED_t *OLED, const OLED_Page_t *Pages, uint16_t Page_Count){
    if(self == NULL || OLED == NULL || Pages == NULL || Page_Count == 0U) return OLED_ERROR;
    for(uint16_t i = 0; i < Page_Count; i++){
        if(Pages[i].Draw == NULL && Pages[i].Update == NULL) return OLED_ERROR;
    }

    self->OLED = OLED;
    self->Pages = Pages;
    self->Page_Count = Page_Count;
    self->Current_Page = 0U;
    self->Need_Redraw = 1U;
    return OLED_OK;
}

OLED_Status_e OLED_Menu_Set_Page(OLED_Menu_t *self, uint16_t Page){
    if(!OLED_Menu_IsValid(self) || Page >= self->Page_Count) return OLED_ERROR;
    if(self->Current_Page != Page){
        self->Current_Page = Page;
        self->Need_Redraw = 1U;
    }
    return OLED_OK;
}

OLED_Status_e OLED_Menu_Next(OLED_Menu_t *self){
    if(!OLED_Menu_IsValid(self)) return OLED_ERROR;
    uint16_t Next = self->Current_Page + 1U;
    return OLED_Menu_Set_Page(self, Next == self->Page_Count ? 0U : Next);
}

OLED_Status_e OLED_Menu_Prev(OLED_Menu_t *self){
    if(!OLED_Menu_IsValid(self)) return OLED_ERROR;
    uint16_t Current = self->Current_Page == 0U ? self->Page_Count : self->Current_Page;
    return OLED_Menu_Set_Page(self, Current - 1U);
}

uint16_t OLED_Menu_Get_Page(const OLED_Menu_t *self){
    return OLED_Menu_IsValid(self) ? self->Current_Page : OLED_MENU_INVALID_PAGE;
}

void OLED_Menu_Redraw(OLED_Menu_t *self){
    if(OLED_Menu_IsValid(self)) self->Need_Redraw = 1U;
}

/**
 * @brief  按需绘制静态部分，更新当前页数据，最后统一差异刷新
 * @note   切页不向屏幕发送空白帧。变长字段在 Update 回调中先清除对应区域。
 *         写失败时目标显存仍保留，由 OLED_Update 负责下次重新同步。
 */
OLED_Status_e OLED_Menu_Update(OLED_Menu_t *self){
    if(!OLED_Menu_IsValid(self)) return OLED_ERROR;
    const OLED_Page_t *Page = &self->Pages[self->Current_Page];
    if(self->Need_Redraw){
        self->Need_Redraw = 0U;
        OLED_Clear(self->OLED);
        if(Page->Draw != NULL) Page->Draw(self->OLED, Page->User_Data);
    }
    if(Page->Update != NULL) Page->Update(self->OLED, Page->User_Data);
    return OLED_Update(self->OLED);
}
