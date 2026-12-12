#include "OLED.h"
#include "OLED_Font.h"
#include <string.h>
#include <math.h>

/* 一次额外定位和写数据包含3字节定位指令和两组地址、控制字节。 */
#define OLED_MERGE_GAP          7U
#define OLED_FLOAT_MAX_DECIMALS 4U

/* =================== OLED默认配置 =================== */
const OLED_Config_t OLED_Default_Config = {
    .Write = NULL,                                        // 底层通信回调
    .User_Data = NULL,                                    // 底层通信对象
    .Address = OLED_DEFAULT_ADDRESS,                      // I2C地址
    .Contrast = 0xCFU,                                    // 对比度，0-255，0xCF为默认值
    .Direction = OLED_DIR_NORMAL,                         // 显示方向，OLED_DIR_NORMAL或OLED_DIR_ROTATE_180
    .Column_Offset = 0U,                                  // 画面偏移像素，左侧补空，右侧裁剪，0-127
    .Inverse = 0U,                                        // 是否反转显示，0-不反转，1-反转
};

static inline int OLED_Direction_Valid(OLED_Dir_e Direction){
    return Direction == OLED_DIR_NORMAL || Direction == OLED_DIR_ROTATE_180;
}

/**
 * @brief  初始化独立的显示对象，不访问总线
 * @param  Config 可传 NULL，或复制 OLED_Default_Config 后只修改需要的字段
 * @retval OLED_ERROR 参数无效，保留原对象
 */
OLED_Status_e OLED_Init(OLED_t *self, const OLED_Config_t *Config){
    if(self == NULL) return OLED_ERROR;
    if(Config == NULL) Config = &OLED_Default_Config;
    if(Config->Address > 0x7FU || Config->Column_Offset >= OLED_PIXEL_WIDTH ||
       !OLED_Direction_Valid(Config->Direction) || Config->Inverse > 1U){
        return OLED_ERROR;
    }

    self->Config = *Config;
    self->Display_Ready = 0U;
    self->Param_Dirty = 1U;
    self->Cache_Valid = 0U;
    memset(self->Cache, 0, sizeof(self->Cache));
    OLED_Clear(self);
    return OLED_OK;
}

/* 换屏或重新绑定后，保留已经排好的内容，下一次 Update 重新同步。 */
void OLED_Write_Register(OLED_t *self, OLED_Write_t Write, void *User_Data){
    if(self == NULL) return;
    self->Config.Write = Write;
    self->Config.User_Data = User_Data;
    self->Display_Ready = 0U;
    self->Cache_Valid = 0U;
}

OLED_Status_e OLED_Set_Contrast(OLED_t *self, uint8_t Contrast){
    if(self == NULL) return OLED_ERROR;
    if(self->Config.Contrast != Contrast){
        self->Config.Contrast = Contrast;
        self->Param_Dirty = 1U;
    }
    return OLED_OK;
}

OLED_Status_e OLED_Set_Direction(OLED_t *self, OLED_Dir_e Direction){
    if(self == NULL || !OLED_Direction_Valid(Direction)) return OLED_ERROR;
    if(self->Config.Direction != Direction){
        self->Config.Direction = Direction;
        self->Param_Dirty = 1U;
        self->Cache_Valid = 0U;   // 列映射改变后，按新方向重新写入画面
    }
    return OLED_OK;
}

OLED_Status_e OLED_Set_Inverse(OLED_t *self, uint8_t Inverse){
    if(self == NULL || Inverse > 1U) return OLED_ERROR;
    if(self->Config.Inverse != Inverse){
        self->Config.Inverse = Inverse;
        self->Param_Dirty = 1U;
    }
    return OLED_OK;
}

OLED_Status_e OLED_Set_Column_Offset(OLED_t *self, uint8_t Column_Offset){
    if(self == NULL || Column_Offset >= OLED_PIXEL_WIDTH) return OLED_ERROR;
    if(self->Config.Column_Offset != Column_Offset){
        self->Config.Column_Offset = Column_Offset;
        self->Cache_Valid = 0U;   // 列位置变化，必须覆盖原位置
    }
    return OLED_OK;
}

/* =================== 显示指令与差异刷新 =================== */
static inline OLED_Status_e OLED_Write(OLED_t *self, uint8_t Control,
                                       const uint8_t *Data, uint16_t Size){
    return self->Config.Write(self->Config.User_Data, self->Config.Address, Control, Data, Size);
}

static OLED_Status_e OLED_Param_Update(OLED_t *self){
    /* 页寻址，每页对应8行像素。首次写完显存再开屏。 */
    static const uint8_t Init[] = {
        0xAE, 0xD5, 0x80, 0xA8, OLED_PIXEL_HEIGHT - 1U, 0xD3, 0x00, 0x40,
        0x20, 0x02, 0xDA, 0x12, 0xD9, 0xF1, 0xDB, 0x30, 0xA4, 0x8D, 0x14
    };
    if(!self->Display_Ready){
        OLED_Status_e Status = OLED_Write(self, OLED_COMMAND_STREAM, Init, sizeof(Init));
        if(Status != OLED_OK) return Status;
    }

    const int Rotate = self->Config.Direction == OLED_DIR_ROTATE_180;
    const uint8_t Param[] = {
        Rotate ? 0xA0 : 0xA1, Rotate ? 0xC0 : 0xC8,
        0x81, self->Config.Contrast, self->Config.Inverse ? 0xA7 : 0xA6
    };
    return OLED_Write(self, OLED_COMMAND_STREAM, Param, sizeof(Param));
}

/* =================== 按页差异刷新 =================== */
void OLED_Invalidate(OLED_t *self){
    if(self != NULL) self->Cache_Valid = 0U;
}

/* 每页只记录一个半开区间，真正刷新时再按变化的字节拆分。 */
static inline void OLED_Mark_Dirty(OLED_t *self, uint8_t Page, uint8_t Start, uint8_t End){
    uint8_t Mask = (uint8_t)(1U << Page);
    if(!(self->Dirty_Pages & Mask)){
        self->Dirty_Pages |= Mask;
        self->Dirty_Start[Page] = Start;
        self->Dirty_End[Page] = End;
    }else{
        if(Start < self->Dirty_Start[Page]) self->Dirty_Start[Page] = Start;
        if(End > self->Dirty_End[Page]) self->Dirty_End[Page] = End;
    }
}

static OLED_Status_e OLED_Write_Run(OLED_t *self, uint8_t Page, uint8_t X,
                                    const uint8_t *Data, uint8_t Size){
    const uint8_t Command[] = {
        (uint8_t)(0xB0U | Page), (uint8_t)(0x10U | (X >> 4)), (uint8_t)(X & 0x0FU)
    };
    OLED_Status_e Status = OLED_Write(self, OLED_COMMAND_STREAM, Command, sizeof(Command));
    if(Status != OLED_OK) return Status;
    return OLED_Write(self, OLED_DATA_STREAM, Data, Size);
}

/* 仅重同步且有偏移时需要补齐左侧空白，常规发送直接引用显存。 */
static OLED_Status_e OLED_Refresh_All(OLED_t *self){
    uint8_t Offset = self->Config.Column_Offset;
    /* 全量刷新之前 Cache 无效，借用其中一页作为平移暂存，成功后统一提交。 */
    uint8_t *Shifted = self->Cache[0];
    if(Offset) memset(Shifted, 0, Offset);
    for(uint8_t Page = 0; Page < OLED_PAGE_COUNT; Page++){
        const uint8_t *Data = self->Buffer[Page];
        if(Offset){
            memcpy(Shifted + Offset, Data, OLED_PIXEL_WIDTH - Offset);
            Data = Shifted;
        }
        OLED_Status_e Status = OLED_Write_Run(self, Page, 0, Data, OLED_PIXEL_WIDTH);
        if(Status != OLED_OK) return Status;
    }
    memcpy(self->Cache, self->Buffer, sizeof(self->Cache));
    return OLED_OK;
}

static OLED_Status_e OLED_Refresh_Page(OLED_t *self, uint8_t Page){
    const uint8_t *Data = self->Buffer[Page];
    uint8_t *Cache = self->Cache[Page];
    uint8_t Offset = self->Config.Column_Offset;
    uint8_t X = self->Dirty_Start[Page];
    uint8_t End = self->Dirty_End[Page];
    if(End > OLED_PIXEL_WIDTH - Offset) End = OLED_PIXEL_WIDTH - Offset;
    if(X >= End || memcmp(Data + X, Cache + X, End - X) == 0) return OLED_OK;

    while(X < End){
        while(X < End && Data[X] == Cache[X]) X++;
        if(X == End) break;
        uint8_t Start = X++;
        uint8_t Stop = X;
        /* 间隔不超过重新寻址的开销时合并发送，尾部不变的字节不发送。 */
        while(X < End){
            if(Data[X] != Cache[X]) Stop = X + 1U;
            else if(X - Stop >= (int)OLED_MERGE_GAP) break;
            X++;
        }
        OLED_Status_e Status = OLED_Write_Run(self, Page, Start + Offset, Data + Start, Stop - Start);
        if(Status != OLED_OK) return Status;
        memcpy(Cache + Start, Data + Start, Stop - Start);
    }
    return OLED_OK;
}

/**
 * @brief  同步显示参数和像素数据；无改动时不访问总线，也不扫描显存。
 * @note   同一个对象的绘制与刷新应串行执行，Write 回调中不要修改该对象。
 */
OLED_Status_e OLED_Update(OLED_t *self){
    if(self == NULL) return OLED_ERROR;
    if(self->Config.Write == NULL) return OLED_NOT_READY;
    OLED_Status_e Status;
    if(!self->Display_Ready || self->Param_Dirty){
        Status = OLED_Param_Update(self);
        if(Status != OLED_OK) return Status;
        self->Param_Dirty = 0U;
    }

    if(!self->Cache_Valid){
        Status = OLED_Refresh_All(self);
        if(Status != OLED_OK) return Status;
    }else if(self->Dirty_Pages){
        for(uint8_t Page = 0; Page < OLED_PAGE_COUNT; Page++){
            if(!(self->Dirty_Pages & (1U << Page))) continue;
            Status = OLED_Refresh_Page(self, Page);
            if(Status != OLED_OK){
                /* 传输可能只完成一部分，即使下一帧改回旧值也必须重发。 */
                self->Cache_Valid = 0U;
                return Status;
            }
        }
    }
    if(!self->Display_Ready){
        const uint8_t Display_On = 0xAF;
        Status = OLED_Write(self, OLED_COMMAND_STREAM, &Display_On, 1U);
        if(Status != OLED_OK) return Status;
        self->Display_Ready = 1U;
    }
    self->Dirty_Pages = 0U;
    self->Cache_Valid = 1U;
    return OLED_OK;
}

/* =================== 像素绘制 =================== */
void OLED_Clear(OLED_t *self){
    if(self == NULL) return;
    memset(self->Buffer, 0, sizeof(self->Buffer));
    memset(self->Dirty_Start, 0, sizeof(self->Dirty_Start));
    memset(self->Dirty_End, OLED_PIXEL_WIDTH, sizeof(self->Dirty_End));
    self->Dirty_Pages = 0xFFU;
}

void OLED_DrawPixel(OLED_t *self, uint8_t X, uint8_t Y, uint8_t On){
    if(self == NULL || X >= OLED_PIXEL_WIDTH || Y >= OLED_PIXEL_HEIGHT) return;
    uint8_t Page = Y >> 3;
    uint8_t Bit = (uint8_t)(1U << (Y & 7U));
    uint8_t *Byte = &self->Buffer[Page][X];
    uint8_t Value = On ? (*Byte | Bit) : (*Byte & ~Bit);
    if(*Byte == Value) return;
    *Byte = Value;
    OLED_Mark_Dirty(self, Page, X, X + 1U);
}

void OLED_ClearArea(OLED_t *self, uint8_t X, uint8_t Y, uint8_t Width, uint8_t Height){
    if(self == NULL || X >= OLED_PIXEL_WIDTH || Y >= OLED_PIXEL_HEIGHT || Width == 0U) return;
    if(Width > OLED_PIXEL_WIDTH - X) Width = OLED_PIXEL_WIDTH - X;
    if(Height > OLED_PIXEL_HEIGHT - Y) Height = OLED_PIXEL_HEIGHT - Y;
    while(Height){
        uint8_t Page = Y >> 3;
        uint8_t Shift = Y & 7U;
        uint8_t Count = 8U - Shift;
        if(Count > Height) Count = Height;
        uint8_t *Dst = &self->Buffer[Page][X];
        if(Count == 8U){
            memset(Dst, 0, Width);
        }else{
            uint8_t Keep = (uint8_t)~(((1U << Count) - 1U) << Shift);
            for(uint8_t i = 0; i < Width; i++) Dst[i] &= Keep;
        }
        OLED_Mark_Dirty(self, Page, X, X + Width);
        Y += Count;
        Height -= Count;
    }
}

/* 字模按页排列。整页对齐时直接拷贝；非对齐时按列移位，保留字框外的像素。 */
static void OLED_Draw_Glyph(OLED_t *self, uint8_t X, uint8_t Y, const uint8_t *Glyph,
                            uint8_t Stride, uint8_t Pages){
    uint8_t Page = Y >> 3;
    uint8_t Shift = Y & 7U;
    uint8_t Width = Stride;
    if(Width > OLED_PIXEL_WIDTH - X) Width = OLED_PIXEL_WIDTH - X;
    for(uint8_t Part = 0; Part < Pages && Page < OLED_PAGE_COUNT; Part++, Page++, Glyph += Stride){
        uint8_t *Dst = &self->Buffer[Page][X];
        if(Shift == 0U){
            if(Width == 6U) memcpy(Dst, Glyph, 6U);
            else if(Width == 8U) memcpy(Dst, Glyph, 8U);
            else memcpy(Dst, Glyph, Width);
        }else{
            uint8_t Low = (uint8_t)((1U << Shift) - 1U);
            for(uint8_t i = 0; i < Width; i++){
                Dst[i] = (uint8_t)((Dst[i] & Low) | (Glyph[i] << Shift));
            }
            if(Page + 1U < OLED_PAGE_COUNT){
                uint8_t *Next = &self->Buffer[Page + 1U][X];
                for(uint8_t i = 0; i < Width; i++){
                    Next[i] = (uint8_t)((Next[i] & ~Low) | (Glyph[i] >> (8U - Shift)));
                }
                if(Part + 1U == Pages) OLED_Mark_Dirty(self, Page + 1U, X, X + Width);
            }
        }
        OLED_Mark_Dirty(self, Page, X, X + Width);
    }
}

static inline int OLED_Font_Valid(OLED_Font_e Font){
    return Font == OLED_FONT_6X8 || Font == OLED_FONT_8X16;
}

/* 一次处理连续的整字 ASCII，既不逐像素循环，也不为每个字符重复登记脏区。 */
static uint8_t OLED_Draw_ASCII(OLED_t *self, uint8_t X, uint8_t Y,
                               const char **String, OLED_Font_e Font){
    const char *Text = *String;
    uint8_t Start = X;
    uint8_t Page = Y >> 3;
    if(Font == OLED_FONT_6X8){
        while(X <= OLED_PIXEL_WIDTH - 6U && *Text >= ' ' && *Text <= '~'){
            memcpy(&self->Buffer[Page][X], OLED_F6x8[*Text++ - ' '], 6U);
            X += 6U;
        }
    }else{
        while(X <= OLED_PIXEL_WIDTH - 8U && *Text >= ' ' && *Text <= '~'){
            const uint8_t *Glyph = OLED_F8x16[*Text++ - ' '];
            memcpy(&self->Buffer[Page][X], Glyph, 8U);
            memcpy(&self->Buffer[Page + 1U][X], Glyph + 8U, 8U);
            X += 8U;
        }
        OLED_Mark_Dirty(self, Page + 1U, Start, X);
    }
    OLED_Mark_Dirty(self, Page, Start, X);
    *String = Text;
    return X;
}

void OLED_DrawString(OLED_t *self, uint8_t X, uint8_t Y, const char *String, OLED_Font_e Font){
    if(self == NULL || String == NULL || Y >= OLED_PIXEL_HEIGHT || !OLED_Font_Valid(Font)) return;
    const uint8_t Width = Font == OLED_FONT_6X8 ? 6U : 8U;
    const uint8_t Pages = Font == OLED_FONT_6X8 ? 1U : 2U;
    const int Aligned = !(Y & 7U) && Y + Pages * 8U <= OLED_PIXEL_HEIGHT;
    while(X < OLED_PIXEL_WIDTH && *String){
        if(Aligned && X + Width <= OLED_PIXEL_WIDTH && *String >= ' ' && *String <= '~'){
            X = OLED_Draw_ASCII(self, X, Y, &String, Font);
            continue;
        }
        uint8_t Char = (uint8_t)*String;
        const uint8_t *Glyph = NULL;
        if(Char < 0x80U){
            String++;
            if(Char < ' ' || Char > '~') Char = '?';
        }else if(strncmp(String, u8"\u00B0", 2U) == 0){
            Glyph = Font == OLED_FONT_6X8 ? OLED_Degree6x8 : OLED_Degree8x16;
            String += 2;
        }else{
            /* 预留原有16×16字模接口，未收录的UTF-8字符只显示一个问号。 */
            for(size_t i = 0; OLED_F16x16[i].utf8[0] != 0; i++){
                if(strncmp(String, OLED_F16x16[i].utf8, 3U) == 0){
                    Glyph = OLED_F16x16[i].pixels;
                    break;
                }
            }
            if(Glyph != NULL){
                OLED_Draw_Glyph(self, X, Y, Glyph, 16U, 2U);
                X += 16U;
                String += 3;
                continue;
            }
            do{ String++; }while(((uint8_t)*String & 0xC0U) == 0x80U);
            Char = '?';
        }
        if(Glyph == NULL){
            Glyph = Font == OLED_FONT_6X8 ? OLED_F6x8[Char - ' '] : OLED_F8x16[Char - ' '];
        }
        OLED_Draw_Glyph(self, X, Y, Glyph, Width, Pages);
        X += Width;
    }
}

void OLED_DrawChar(OLED_t *self, uint8_t X, uint8_t Y, char Char, OLED_Font_e Font){
    if(self == NULL || X >= OLED_PIXEL_WIDTH || Y >= OLED_PIXEL_HEIGHT || !OLED_Font_Valid(Font)) return;
    uint8_t Index = (Char >= ' ' && Char <= '~') ? (uint8_t)(Char - ' ') : (uint8_t)('?' - ' ');
    if(Font == OLED_FONT_6X8) OLED_Draw_Glyph(self, X, Y, OLED_F6x8[Index], 6U, 1U);
    else OLED_Draw_Glyph(self, X, Y, OLED_F8x16[Index], 8U, 2U);
}

/* =================== 数字排版 =================== */
static inline void OLED_Draw_Integer(OLED_t *self, uint8_t X, uint8_t Y, uint32_t Number,
                                     uint8_t Length, uint8_t Base, char Sign, OLED_Font_e Font){
    static const char Digits[] = "0123456789ABCDEF";
    char Text[OLED_PIXEL_WIDTH / 6U + 1U];
    uint8_t Max = Font == OLED_FONT_6X8 ? OLED_PIXEL_WIDTH / 6U : OLED_TEXT_COLUMNS;
    if(Sign) Max--;
    if(Length > Max) Length = Max;
    char *Start = Text + sizeof(Text);
    *--Start = '\0';
    while(Length--){
        *--Start = Digits[Number % Base];
        Number /= Base;
    }
    if(Sign) *--Start = Sign;
    OLED_DrawString(self, X, Y, Start, Font);
}

void OLED_DrawNum(OLED_t *self, uint8_t X, uint8_t Y, uint32_t Number, uint8_t Length, OLED_Font_e Font){
    OLED_Draw_Integer(self, X, Y, Number, Length, 10U, 0, Font);
}

void OLED_DrawHexNum(OLED_t *self, uint8_t X, uint8_t Y, uint32_t Number, uint8_t Length, OLED_Font_e Font){
    OLED_Draw_Integer(self, X, Y, Number, Length, 16U, 0, Font);
}

void OLED_DrawBinNum(OLED_t *self, uint8_t X, uint8_t Y, uint32_t Number, uint8_t Length, OLED_Font_e Font){
    OLED_Draw_Integer(self, X, Y, Number, Length, 2U, 0, Font);
}

void OLED_DrawSignedNum(OLED_t *self, uint8_t X, uint8_t Y, int32_t Number, uint8_t Length, OLED_Font_e Font){
    uint32_t Magnitude = Number < 0 ? 0U - (uint32_t)Number : (uint32_t)Number;
    OLED_Draw_Integer(self, X, Y, Magnitude, Length, 10U, Number < 0 ? '-' : '+', Font);
}

void OLED_DrawFloat(OLED_t *self, uint8_t X, uint8_t Y, float Number, uint8_t DecimalPlaces, OLED_Font_e Font){
    static const uint16_t Scale_Table[] = {1U, 10U, 100U, 1000U, 10000U};
    char Text[1U + 10U + 1U + OLED_FLOAT_MAX_DECIMALS + 1U];
    char *Start = Text + sizeof(Text);
    *--Start = '\0';
    float Magnitude = fabsf(Number);
    if(!(Magnitude < 0x1p32f)){
        OLED_DrawString(self, X, Y, "---", Font);
        return;
    }

    if(DecimalPlaces > OLED_FLOAT_MAX_DECIMALS) DecimalPlaces = OLED_FLOAT_MAX_DECIMALS;
    uint32_t Scale = Scale_Table[DecimalPlaces];
    uint32_t Whole = (uint32_t)Magnitude;
    float Remainder = Magnitude - (float)Whole;
    uint32_t Fraction = (uint32_t)(Remainder * (float)Scale);
    /* 单精度融合乘加直接与半位比较，避免乘积先舍入到 .5 导致错误进位。 */
    if(fmaf(Remainder, (float)Scale, -((float)Fraction + 0.5f)) >= 0.0f) Fraction++;
    if(Fraction == Scale){
        Whole++;
        Fraction = 0U;
    }
    for(uint8_t i = 0; i < DecimalPlaces; i++){
        *--Start = (char)('0' + Fraction % 10U);
        Fraction /= 10U;
    }
    if(DecimalPlaces != 0U) *--Start = '.';
    do{
        *--Start = (char)('0' + Whole % 10U);
        Whole /= 10U;
    }while(Whole != 0U);
    if(Number < 0.0f) *--Start = '-';
    OLED_DrawString(self, X, Y, Start, Font);
}

/* =================== 兼容原行列接口 =================== */
static inline int OLED_Position_Valid(uint8_t Line, uint8_t Column){
    return Line >= 1U && Line <= OLED_TEXT_ROWS && Column >= 1U && Column <= OLED_TEXT_COLUMNS;
}

void OLED_ShowChar(OLED_t *self, uint8_t Line, uint8_t Column, char Char){
    if(OLED_Position_Valid(Line, Column)){
        OLED_DrawChar(self, (Column - 1U) * 8U, (Line - 1U) * 16U, Char, OLED_FONT_8X16);
    }
}

void OLED_ShowString(OLED_t *self, uint8_t Line, uint8_t Column, const char *String){
    if(OLED_Position_Valid(Line, Column)){
        OLED_DrawString(self, (Column - 1U) * 8U, (Line - 1U) * 16U, String, OLED_FONT_8X16);
    }
}

void OLED_ShowNum(OLED_t *self, uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length){
    if(OLED_Position_Valid(Line, Column)){
        OLED_DrawNum(self, (Column - 1U) * 8U, (Line - 1U) * 16U, Number, Length, OLED_FONT_8X16);
    }
}

void OLED_ShowHexNum(OLED_t *self, uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length){
    if(OLED_Position_Valid(Line, Column)){
        OLED_DrawHexNum(self, (Column - 1U) * 8U, (Line - 1U) * 16U, Number, Length, OLED_FONT_8X16);
    }
}

void OLED_ShowBinNum(OLED_t *self, uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length){
    if(OLED_Position_Valid(Line, Column)){
        OLED_DrawBinNum(self, (Column - 1U) * 8U, (Line - 1U) * 16U, Number, Length, OLED_FONT_8X16);
    }
}

void OLED_ShowSignedNum(OLED_t *self, uint8_t Line, uint8_t Column, int32_t Number, uint8_t Length){
    if(OLED_Position_Valid(Line, Column)){
        OLED_DrawSignedNum(self, (Column - 1U) * 8U, (Line - 1U) * 16U, Number, Length, OLED_FONT_8X16);
    }
}

void OLED_ShowFloat(OLED_t *self, uint8_t Line, uint8_t Column, float Number, uint8_t DecimalPlaces){
    if(OLED_Position_Valid(Line, Column)){
        OLED_DrawFloat(self, (Column - 1U) * 8U, (Line - 1U) * 16U, Number, DecimalPlaces, OLED_FONT_8X16);
    }
}
