/* gcc -std=c11 -O2 -IDevice/Inc Device/Src/OLED.c Device/Src/OLED_Menu.c Tests/OLED_Menu_test.c -lm -o build/menu_test */
#include "OLED_Menu.h"
#include <assert.h>
#include <stdio.h>

typedef struct{
    unsigned Draws, Updates;
    uint8_t X, On;
} Page_Data_t;

typedef struct{
    unsigned Calls, Bytes;
    OLED_Status_e Status;
} Bus_t;

static OLED_Status_e Write(void *Data, uint8_t Address, uint8_t Control, const uint8_t *Bytes, uint16_t Size){
    Bus_t *Bus = Data;
    assert(Address == OLED_DEFAULT_ADDRESS && Bytes && Size);
    Bus->Calls++;
    if(Control == OLED_DATA_STREAM) Bus->Bytes += Size;
    return Bus->Status;
}

static void Draw(OLED_t *OLED, void *Data){
    Page_Data_t *Page = Data;
    Page->Draws++;
    OLED_DrawPixel(OLED, Page->X, 0, 1);
}

static void Update(OLED_t *OLED, void *Data){
    Page_Data_t *Page = Data;
    Page->Updates++;
    OLED_DrawPixel(OLED, Page->X, 8, Page->On);
}

int main(void){
    OLED_t OLED, Other;
    OLED_Menu_t Menu = {0}, Single;
    Bus_t Bus = {0};
    Page_Data_t A = {.X = 0, .On = 1}, B = {.X = 20}, C = {.X = 40, .On = 1};
    const OLED_Page_t Pages[] = {
        {.Draw = Draw, .Update = Update, .User_Data = &A},
        {.Draw = Draw, .User_Data = &B},
        {.Update = Update, .User_Data = &C},
    };
    const OLED_Page_t Empty = {0};
    assert(OLED_Init(&OLED, NULL) == OLED_OK && OLED_Init(&Other, NULL) == OLED_OK);
    assert(OLED_Menu_Get_Page(&Menu) == OLED_MENU_INVALID_PAGE);
    assert(OLED_Menu_Next(NULL) == OLED_ERROR && OLED_Menu_Prev(&Menu) == OLED_ERROR);
    assert(OLED_Menu_Init(&Menu, &OLED, Pages, 0) == OLED_ERROR);
    assert(OLED_Menu_Init(&Menu, &OLED, Pages, 3) == OLED_OK);
    assert(OLED_Menu_Get_Page(&Menu) == 0 && A.Draws == 0);
    assert(OLED_Menu_Update(&Menu) == OLED_NOT_READY);
    assert(A.Draws == 1 && A.Updates == 1 && OLED.Buffer[0][0] && OLED.Buffer[1][0]);
    OLED_Write_Register(&OLED, Write, &Bus);
    assert(OLED_Menu_Update(&Menu) == OLED_OK && Bus.Bytes == 1024);
    assert(A.Draws == 1 && A.Updates == 2);
    Bus.Bytes = Bus.Calls = 0;
    A.On = 0;
    assert(OLED_Menu_Update(&Menu) == OLED_OK && Bus.Bytes == 1 && A.Draws == 1);
    assert(OLED_Menu_Next(&Menu) == OLED_OK && OLED_Menu_Get_Page(&Menu) == 1);
    assert(B.Draws == 0 && OLED.Buffer[0][0] && Bus.Bytes == 1);
    assert(OLED_Menu_Update(&Menu) == OLED_OK && B.Draws == 1 && A.Updates == 3);
    assert(!OLED.Buffer[0][0] && OLED.Buffer[0][20] && Bus.Bytes == 3);
    Bus.Calls = 0;
    assert(OLED_Menu_Set_Page(&Menu, 1) == OLED_OK);
    assert(OLED_Menu_Set_Page(&Menu, 3) == OLED_ERROR);
    assert(OLED_Menu_Init(&Menu, &OLED, &Empty, 1) == OLED_ERROR);
    assert(OLED_Menu_Update(&Menu) == OLED_OK && B.Draws == 1 && Bus.Calls == 0);
    OLED_Menu_Redraw(&Menu);
    assert(OLED_Menu_Update(&Menu) == OLED_OK && B.Draws == 2 && Bus.Calls == 0);
    assert(OLED_Menu_Set_Page(&Menu, 0) == OLED_OK && OLED_Menu_Prev(&Menu) == OLED_OK);
    assert(OLED_Menu_Get_Page(&Menu) == 2 && A.Draws == 1);
    Bus.Status = OLED_TIMEOUT;
    assert(OLED_Menu_Update(&Menu) == OLED_TIMEOUT && C.Updates == 1);
    assert(!OLED.Buffer[0][20] && OLED.Buffer[1][40]);
    Bus.Bytes = 0;
    Bus.Status = OLED_OK;
    assert(OLED_Menu_Update(&Menu) == OLED_OK && Bus.Bytes == 1024);
    assert(OLED_Menu_Init(&Single, &Other, Pages, 1) == OLED_OK);
    assert(OLED_Menu_Prev(&Single) == OLED_OK && OLED_Menu_Next(&Single) == OLED_OK);
    assert(OLED_Menu_Get_Page(&Single) == 0 && OLED_Menu_Get_Page(&Menu) == 2);
    assert(OLED_Menu_Next(&Menu) == OLED_OK && OLED_Menu_Get_Page(&Menu) == 0);
    assert(OLED_Menu_Update(&Menu) == OLED_OK && A.Draws == 2 && !OLED.Buffer[1][40]);
    puts("OLED menu tests passed");
    return 0;
}
