// LVGL 8.3 display glue for the ST7735 panel (80x160 or rotated 160x80).
// Two partial draw buffers let LVGL render the next area while the previous
// one is on the wire; lv_disp_flush_ready() is called from the SPI DMA done ISR.
#include "Board_Lvgl.h"
#include "Board_Config.h"
#include "Board_Lcd.h"
#include "Board_Sd.h"
#include "Board_Storage.h"
#include "lvgl.h"
#include "FreeRTOS.h"
#include "task.h"

#define BOARD_LVGL_BUF_LINES   20U
#define BOARD_LVGL_BUF_PIXELS  (BOARD_LCD_WIDTH * BOARD_LVGL_BUF_LINES)

static lv_color_t s_buf1[BOARD_LVGL_BUF_PIXELS] __attribute__((aligned(4)));
static lv_color_t s_buf2[BOARD_LVGL_BUF_PIXELS] __attribute__((aligned(4)));
static lv_disp_draw_buf_t s_draw_buf;
static lv_disp_drv_t s_disp_drv;
static lv_obj_t *s_bar;
static lv_obj_t *s_sd_label;
static lv_obj_t *s_heap_label;
static volatile uint8_t s_paused = 0U;

void Board_Lvgl_SetPaused(uint8_t paused)
{
    s_paused = paused;
}

void Board_Lvgl_Resume(void)
{
    s_paused = 0U;
    lv_obj_invalidate(lv_scr_act());
}

static void Board_Lvgl_FlushDone(void)
{
    lv_disp_flush_ready(&s_disp_drv);
}

static void Board_Lvgl_Flush(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_p)
{
    uint32_t w = (uint32_t)(area->x2 - area->x1 + 1);
    uint32_t h = (uint32_t)(area->y2 - area->y1 + 1);
    uint32_t bytes = w * h * (uint32_t)sizeof(lv_color_t);

    Board_Lcd_BusAcquire();
    if (!Board_Lcd_SetWindow((uint16_t)area->x1, (uint16_t)area->y1,
                             (uint16_t)area->x2, (uint16_t)area->y2) ||
        !Board_Lcd_StartPixelsDma((const uint8_t *)color_p, bytes))
    {
        Board_Lcd_BusRelease();
        lv_disp_flush_ready(drv);
        return;
    }
    // Completion is signalled by Board_Lvgl_FlushDone() from the DMA ISR.
}

static void Board_Lvgl_UiTimer(lv_timer_t *timer)
{
    size_t free_heap = xPortGetFreeHeapSize();
    uint32_t used_percent = (uint32_t)(100U - ((free_heap * 100U) / configTOTAL_HEAP_SIZE));

    (void)timer;
    lv_bar_set_value(s_bar, (int32_t)used_percent, LV_ANIM_OFF);
    lv_label_set_text_fmt(s_heap_label, "H:%uK", (unsigned)(free_heap / 1024U));
    lv_label_set_text_fmt(s_sd_label, "SD:%s%s",
                          Board_Sd_CdPresent() ? "in" : "out",
                          Board_Storage_IsMounted() ? " FS" : "");
}

static void Board_Lvgl_CreateUi(void)
{
    lv_obj_t *scr = lv_scr_act();
    lv_obj_t *title = lv_label_create(scr);
    lv_obj_t *sub = lv_label_create(scr);
    lv_timer_t *timer;

    lv_obj_set_style_bg_color(scr, lv_color_hex(0x101820), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, LV_PART_MAIN);

    lv_obj_set_style_text_color(title, lv_color_hex(0xFFFFFF), LV_PART_MAIN);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_label_set_text(title, "Mangguo");

    lv_obj_set_style_text_color(sub, lv_color_hex(0x7FDBFF), LV_PART_MAIN);
    lv_label_set_text(sub, "RTOS+LVGL");

    s_bar = lv_bar_create(scr);
    lv_bar_set_range(s_bar, 0, 100);

    s_sd_label = lv_label_create(scr);
    lv_label_set_text(s_sd_label, "SD:--");

    s_heap_label = lv_label_create(scr);
    lv_label_set_text(s_heap_label, "H:--K");

#if BOARD_LCD_WIDTH > BOARD_LCD_HEIGHT
    /* Landscape 160x80: title/sub centred, bar under them, status labels on
     * the bottom-left and bottom-right so nothing overlaps at 80 px height. */
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 2);
    lv_obj_align(sub, LV_ALIGN_TOP_MID, 0, 20);
    lv_obj_set_size(s_bar, 120, 8);
    lv_obj_align(s_bar, LV_ALIGN_TOP_MID, 0, 38);
    lv_obj_align(s_sd_label, LV_ALIGN_BOTTOM_LEFT, 8, -6);
    lv_obj_align(s_heap_label, LV_ALIGN_BOTTOM_RIGHT, -8, -6);
#else
    /* Portrait 80x160 (original layout). */
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 8);
    lv_obj_align(sub, LV_ALIGN_TOP_MID, 0, 30);
    lv_obj_set_size(s_bar, 64, 10);
    lv_obj_align(s_bar, LV_ALIGN_TOP_MID, 0, 52);
    lv_obj_align(s_sd_label, LV_ALIGN_TOP_MID, 0, 74);
    lv_obj_align(s_heap_label, LV_ALIGN_BOTTOM_MID, 0, -10);
#endif

    timer = lv_timer_create(Board_Lvgl_UiTimer, 500U, NULL);
    configASSERT(timer != NULL);
    Board_Lvgl_UiTimer(timer);
    lv_obj_invalidate(scr);
}

void Board_Lvgl_Init(void)
{
    Board_Lcd_Init();
    lv_init();

    lv_disp_draw_buf_init(&s_draw_buf, s_buf1, s_buf2, BOARD_LVGL_BUF_PIXELS);
    lv_disp_drv_init(&s_disp_drv);
    s_disp_drv.hor_res = BOARD_LCD_WIDTH;
    s_disp_drv.ver_res = BOARD_LCD_HEIGHT;
    s_disp_drv.flush_cb = Board_Lvgl_Flush;
    s_disp_drv.draw_buf = &s_draw_buf;
    s_disp_drv.full_refresh = 0;
    (void)lv_disp_drv_register(&s_disp_drv);

    Board_Lcd_SetTxDoneHook(Board_Lvgl_FlushDone);
    Board_Lvgl_CreateUi();
}

uint32_t Board_Lvgl_Process(void)
{
    if (s_paused != 0U)
    {
        return 50U;
    }
    return lv_timer_handler();
}
