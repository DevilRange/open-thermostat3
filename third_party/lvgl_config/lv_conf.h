/* Settings of LVGL 8.4.0 for our screen. Ours, not part of LVGL.
   It stands here and not under firmware/, because LVGL takes its settings as macros only, and macros are forbidden
   in our own code (docs/coding-standard.md, Exceptions).

   Source of each value: [S] specs/05d-screen-design.md section 2 and docs/research/build-recipe.md section 2, read from
   the original; [K] default of LVGL's Kconfig file, which ESP-IDF projects such as the original use; [O] our own
   choice, without effect on the look. All defaults of Kconfig were compared with those of LVGL's own header. Of those
   that change the look only LV_COLOR_MIX_ROUND_OFS differs. Everything not named here has the same default in both and
   keeps it. */
#ifndef LV_CONF_H
#define LV_CONF_H

/* Panel */
#define LV_COLOR_DEPTH 16          /* [S] */
#define LV_COLOR_16_SWAP 0         /* [S] */
#define LV_DPI_DEF 130             /* [S] */
#define LV_COLOR_MIX_ROUND_OFS 128 /* [K] for 16 bit; with the header's 0 smooth edges are one step darker */

/* Look: dark default theme; the display driver starts it with LVGL's blue and red */
#define LV_USE_THEME_DEFAULT 1              /* [S] */
#define LV_THEME_DEFAULT_DARK 1             /* [S] */
#define LV_THEME_DEFAULT_GROW 1             /* [S] [K] */
#define LV_THEME_DEFAULT_TRANSITION_TIME 80 /* [S] [K] */
#define LV_USE_THEME_BASIC 0                /* [O] */
#define LV_USE_THEME_MONO 0                 /* [O] */
#define LV_FONT_MONTSERRAT_14 1             /* [S], also the next five */
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_26 1
#define LV_FONT_MONTSERRAT_32 1
#define LV_FONT_MONTSERRAT_36 1
#define LV_FONT_MONTSERRAT_38 1
#define LV_FONT_DEFAULT &lv_font_montserrat_14 /* [S] */

/* Timing: both timers run in every pass of 40 ms */
#define LV_DISP_DEF_REFR_PERIOD 30  /* [K] */
#define LV_INDEV_DEF_READ_PERIOD 30 /* [S] [K] */
#define LV_TICK_CUSTOM 0            /* [O] the time comes from the caller through lv_tick_inc() */

/* Memory from the system's allocator ([S]: the original does not use LVGL's own pool either). If it runs out, stop
   instead of hanging: the device restarts ([O], LVGL's default is an endless loop). */
#define LV_MEM_CUSTOM 1
#ifdef ESP_PLATFORM /* on the device: PSRAM, as in the original (docs/research/build-recipe.md, section 2) */
#define LV_MEM_CUSTOM_INCLUDE <esp_heap_caps.h>
#define LV_MEM_CUSTOM_ALLOC(size) heap_caps_malloc(size, MALLOC_CAP_SPIRAM)
#define LV_MEM_CUSTOM_REALLOC(memory, size) heap_caps_realloc(memory, size, MALLOC_CAP_SPIRAM)
#define LV_MEM_CUSTOM_FREE heap_caps_free
#else
#define LV_MEM_CUSTOM_INCLUDE <stdlib.h>
#endif
#define LV_USE_ASSERT_NULL 1   /* [K] */
#define LV_USE_ASSERT_MALLOC 1 /* [K] */
#define LV_ASSERT_HANDLER_INCLUDE <stdlib.h>
#define LV_ASSERT_HANDLER abort();

/* Widgets no page uses [O] */
#define LV_USE_ANIMIMG 0
#define LV_USE_CALENDAR 0
#define LV_USE_CANVAS 0
#define LV_USE_CHART 0
#define LV_USE_COLORWHEEL 0
#define LV_USE_LED 0
#define LV_USE_LINE 0
#define LV_USE_LIST 0
#define LV_USE_MENU 0
#define LV_USE_METER 0
#define LV_USE_MSGBOX 0
#define LV_USE_SPAN 0
#define LV_USE_SPINNER 0
#define LV_USE_TABLE 0
#define LV_USE_TILEVIEW 0
#define LV_USE_WIN 0
#define LV_BUILD_EXAMPLES 0

#endif
