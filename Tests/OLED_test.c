/* 主机测试：gcc -std=c11 -O2 -IDevice/Inc Device/Src/OLED.c Tests/OLED_test.c -lm -o build/oled_test_host */
#include "OLED.h"
#include "OLED_Font.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct{
    uint8_t Pixels[8][128];
    unsigned Page, X, Bytes, Calls, Fail_At;
} Screen_t;

static OLED_Status_e Write(void *User_Data, uint8_t Address, uint8_t Control,
                           const uint8_t *Data, uint16_t Size){
    Screen_t *Screen = User_Data;
    assert(Address == OLED_DEFAULT_ADDRESS && Data && Size);
    Screen->Calls++;
    if(Control == OLED_COMMAND_STREAM){
        if(Size == 3){
            Screen->Page = Data[0] & 15;
            Screen->X = ((Data[1] & 15) << 4) | (Data[2] & 15);
        }
    }else{
        assert(Control == OLED_DATA_STREAM && Screen->Page < 8 && Screen->X + Size <= 128);
        memcpy(&Screen->Pixels[Screen->Page][Screen->X], Data, Size);
        Screen->Bytes += Size;
    }
    /* 模拟已经改动屏幕、但本次传输未能确认成功。 */
    return Screen->Calls == Screen->Fail_At ? OLED_TIMEOUT : OLED_OK;
}

static void Check_Screen(OLED_t *OLED, Screen_t *Screen){
    assert(OLED_Update(OLED) == OLED_OK);
    unsigned Offset = OLED->Config.Column_Offset;
    for(unsigned Page = 0; Page < 8; Page++){
        for(unsigned X = 0; X < 128; X++){
            uint8_t Expected = X < Offset ? 0 : OLED->Buffer[Page][X - Offset];
            assert(Screen->Pixels[Page][X] == Expected);
        }
    }
}

/* 独立的逐像素参考，验证跨页、右下角裁剪和字框外像素保护。 */
static void Check_Glyphs(OLED_t *OLED){
    for(unsigned Font = 0; Font <= 1; Font++){
        unsigned W = Font ? 8 : 6, H = Font ? 16 : 8;
        for(unsigned Y = 0; Y < 64; Y++){
            for(unsigned X = 117; X < 128; X++){
                char Char = (char)(' ' + (X + Y * 11) % 95);
                const uint8_t *Glyph = Font ? OLED_F8x16[Char - ' '] : OLED_F6x8[Char - ' '];
                uint8_t Ref[8][128];
                memset(Ref, 0xA5, sizeof(Ref));
                memcpy(OLED->Buffer, Ref, sizeof(Ref));
                for(unsigned y = 0; y < H && Y + y < 64; y++){
                    for(unsigned x = 0; x < W && X + x < 128; x++){
                        uint8_t *Byte = &Ref[(Y + y) / 8][X + x];
                        unsigned Mask = 1U << ((Y + y) % 8);
                        if(Glyph[(y / 8) * W + x] & (1U << (y % 8))) *Byte |= Mask;
                        else *Byte &= ~Mask;
                    }
                }
                OLED_DrawChar(OLED, X, Y, Char, (OLED_Font_e)Font);
                assert(memcmp(OLED->Buffer, Ref, sizeof(Ref)) == 0);
            }
        }
    }
    OLED_Clear(OLED);
}

int main(void){
    OLED_t OLED, Ref;
    Screen_t Screen = {0};
    assert(OLED_Init(&OLED, NULL) == OLED_OK && OLED_Init(&Ref, NULL) == OLED_OK);
    assert(OLED_Update(&OLED) == OLED_NOT_READY);
    Check_Glyphs(&OLED);
    OLED_Write_Register(&OLED, Write, &Screen);
    Check_Screen(&OLED, &Screen);
    assert(Screen.Bytes == 1024);
    Screen.Calls = Screen.Bytes = 0;
    OLED_DrawPixel(&OLED, 127, 63, 1);
    Check_Screen(&OLED, &Screen);
    assert(Screen.Calls == 2 && Screen.Bytes == 1 && Screen.Pixels[7][127] == 128);
    OLED_DrawPixel(&OLED, 127, 63, 1);
    Check_Screen(&OLED, &Screen);
    assert(Screen.Calls == 2);
    OLED_DrawPixel(&OLED, 127, 63, 0);
    Screen.Fail_At = Screen.Calls + 2;
    assert(OLED_Update(&OLED) == OLED_TIMEOUT);
    Screen.Fail_At = 0;
    OLED_DrawPixel(&OLED, 127, 63, 1);
    Check_Screen(&OLED, &Screen);

    OLED_Clear(&OLED);
    OLED_DrawString(&OLED, 0, 0, "012345678901234567890", OLED_FONT_6X8);
    for(int i = 0; i < 21; i++) OLED_DrawChar(&Ref, i * 6, 0, '0' + i % 10, OLED_FONT_6X8);
    OLED_DrawString(&OLED, 0, 9, "Spd", OLED_FONT_8X16);
    for(int i = 0; i < 3; i++) OLED_DrawChar(&Ref, i * 8, 9, "Spd"[i], OLED_FONT_8X16);
    OLED_DrawSignedNum(&OLED, 0, 32, INT32_MIN, 10, OLED_FONT_6X8);
    OLED_DrawString(&Ref, 0, 32, "-2147483648", OLED_FONT_6X8);
    OLED_DrawFloat(&OLED, 0, 40, 9.999f, 2, OLED_FONT_6X8);
    OLED_DrawString(&Ref, 0, 40, "10.00", OLED_FONT_6X8);
    OLED_DrawFloat(&OLED, 48, 40, NAN, 2, OLED_FONT_6X8);
    OLED_DrawString(&Ref, 48, 40, "---", OLED_FONT_6X8);
    OLED_ShowString(&OLED, 4, 1, "Hello");
    OLED_DrawString(&Ref, 0, 48, "Hello", OLED_FONT_8X16);
    assert(memcmp(Ref.Buffer, OLED.Buffer, sizeof(Ref.Buffer)) == 0);
    Check_Screen(&OLED, &Screen);
    Screen.Calls = 0;
    OLED_ShowString(&OLED, 4, 1, "Hello");
    Check_Screen(&OLED, &Screen);
    assert(Screen.Calls == 0);
    for(unsigned i = 0; i < 128; i++){
        assert(OLED_Set_Column_Offset(&OLED, i) == OLED_OK);
        Check_Screen(&OLED, &Screen);
        OLED_DrawString(&OLED, i % 110, i % 64, "123.4", (OLED_Font_e)(i & 1));
        OLED_DrawPixel(&OLED, 0, i % 64, i & 1);
        Check_Screen(&OLED, &Screen);
        OLED_ClearArea(&OLED, i % 70, i % 64, 255, 12);
        Check_Screen(&OLED, &Screen);
    }
    memset(OLED.Buffer, 0xFF, sizeof(OLED.Buffer));
    OLED_Invalidate(&OLED);
    OLED_ClearArea(&OLED, 2, 3, 200, 15);
    assert(OLED.Buffer[0][1] == 255 && OLED.Buffer[0][2] == 7 && OLED.Buffer[1][2] == 0);
    assert(OLED.Buffer[2][127] == 252 && OLED.Buffer[3][127] == 255);
    Check_Screen(&OLED, &Screen);
    puts("OLED pixel tests passed");
    return 0;
}
