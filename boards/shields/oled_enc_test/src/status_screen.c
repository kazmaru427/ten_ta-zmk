/*
 * Custom status screen for the oled_enc_test shield.
 *
 * Compiled only when CONFIG_ZMK_DISPLAY_STATUS_SCREEN_CUSTOM is set,
 * which zmk-flash-tool does whenever an LCD animation mode other than
 * "none" is selected (see the managed block in oled_enc_test.conf and
 * the OLED_ENC_TEST_ANIM_* choice in Kconfig.shield).
 *
 * Layout on the 128x32 SSD1306:
 *   - top line: a small battery readout ("BAT 85%"), refreshed by a
 *     periodic work item;
 *   - below it, one animation selected at build time:
 *       OLED_ENC_TEST_ANIM_SCROLL - scrolling text label (LVGL anim)
 *       OLED_ENC_TEST_ANIM_BOUNCE - a rectangle bouncing around
 *       OLED_ENC_TEST_ANIM_BARS   - an animated bar graph
 *
 * Optional idle blanking: when CONFIG_OLED_ENC_TEST_DISPLAY_IDLE_OFF_SECS
 * is non-zero, the panel is blanked that many seconds after ZMK reports
 * the idle activity state, and unblanked when activity resumes.
 *
 * NOTE: written against the standard ZMK/LVGL APIs but not yet
 * compile-verified (the local ZMK build is currently blocked).
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>

#include <lvgl.h>

#include <zmk/battery.h>
#include <zmk/display/status_screen.h>
#include <zmk/event_manager.h>
#include <zmk/events/activity_state_changed.h>
#include <zmk/activity.h>

#define SCREEN_W 128
#define SCREEN_H 32
#define ANIM_TOP 14 /* y offset where the animation area starts */

/* Frame interval derived from the configured speed (1..10):
 * speed 1 -> 550 ms, speed 5 -> 350 ms, speed 10 -> 100 ms. */
#define FRAME_MS (600 - (CONFIG_OLED_ENC_TEST_ANIM_SPEED * 50))

static const struct device *const display_dev = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));

static lv_obj_t *battery_label;

#if IS_ENABLED(CONFIG_OLED_ENC_TEST_ANIM_BOUNCE)
static lv_obj_t *bounce_box;
static int bounce_x = 0;
static int bounce_y = ANIM_TOP;
static int bounce_dx = 1;
static int bounce_dy = 1;
#define BOUNCE_W 24
#define BOUNCE_H 10
#endif

#if IS_ENABLED(CONFIG_OLED_ENC_TEST_ANIM_BARS)
#define BAR_COUNT 8
#define BAR_W 10
static lv_obj_t *bars[BAR_COUNT];
#endif

static uint32_t frame_counter;

/* ------------------------------------------------------------------ */
/* Idle blanking                                                       */
/* ------------------------------------------------------------------ */

static bool display_blanked;
static int64_t idle_since_ms = -1;

static void set_display_blanked(bool blank) {
    if (!device_is_ready(display_dev) || blank == display_blanked) {
        return;
    }
    if (blank) {
        display_blanking_on(display_dev);
    } else {
        display_blanking_off(display_dev);
    }
    display_blanked = blank;
}

static int activity_listener(const zmk_event_t *eh) {
    const struct zmk_activity_state_changed *ev = as_zmk_activity_state_changed(eh);

    if (ev == NULL) {
        return ZMK_EV_EVENT_BUBBLE;
    }

    if (ev->state == ZMK_ACTIVITY_IDLE) {
        idle_since_ms = k_uptime_get();
    } else if (ev->state == ZMK_ACTIVITY_ACTIVE) {
        idle_since_ms = -1;
        set_display_blanked(false);
    }

    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(oled_enc_test_activity, activity_listener);
ZMK_SUBSCRIPTION(oled_enc_test_activity, zmk_activity_state_changed);

static void check_idle_off(void) {
    if (CONFIG_OLED_ENC_TEST_DISPLAY_IDLE_OFF_SECS <= 0 || idle_since_ms < 0 ||
        display_blanked) {
        return;
    }
    if (k_uptime_get() - idle_since_ms >=
        (int64_t)CONFIG_OLED_ENC_TEST_DISPLAY_IDLE_OFF_SECS * 1000) {
        set_display_blanked(true);
    }
}

/* ------------------------------------------------------------------ */
/* Animation tick                                                      */
/* ------------------------------------------------------------------ */

static void tick_handler(struct k_work *work) {
    ARG_UNUSED(work);

    check_idle_off();

    if (!display_blanked) {
        if (battery_label != NULL) {
            lv_label_set_text_fmt(battery_label, "BAT %u%%",
                                  zmk_battery_state_of_charge());
        }

        frame_counter++;

#if IS_ENABLED(CONFIG_OLED_ENC_TEST_ANIM_BOUNCE)
        {
            int step = 1 + (CONFIG_OLED_ENC_TEST_ANIM_SPEED / 3);
            bounce_x += bounce_dx * step;
            bounce_y += bounce_dy * step;
            if (bounce_x <= 0 || bounce_x >= SCREEN_W - BOUNCE_W) {
                bounce_dx = -bounce_dx;
                bounce_x = CLAMP(bounce_x, 0, SCREEN_W - BOUNCE_W);
            }
            if (bounce_y <= ANIM_TOP || bounce_y >= SCREEN_H - BOUNCE_H) {
                bounce_dy = -bounce_dy;
                bounce_y = CLAMP(bounce_y, ANIM_TOP, SCREEN_H - BOUNCE_H);
            }
            lv_obj_set_pos(bounce_box, bounce_x, bounce_y);
        }
#endif

#if IS_ENABLED(CONFIG_OLED_ENC_TEST_ANIM_BARS)
        for (int i = 0; i < BAR_COUNT; i++) {
            /* Deterministic pseudo-waveform, heights 3..19 px. */
            int h = 3 + (int)((frame_counter * (uint32_t)(i + 2) * 7u) % 17u);
            lv_obj_set_height(bars[i], h);
            lv_obj_set_y(bars[i], SCREEN_H - h);
        }
#endif
    }

    k_work_reschedule(k_work_delayable_from_work(work), K_MSEC(FRAME_MS));
}

static K_WORK_DELAYABLE_DEFINE(tick_work, tick_handler);

/* ------------------------------------------------------------------ */
/* Status screen entry point (called once by ZMK display init)         */
/* ------------------------------------------------------------------ */

lv_obj_t *zmk_display_status_screen(void) {
    lv_obj_t *screen = lv_obj_create(NULL);

    lv_obj_set_style_bg_color(screen, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_text_color(screen, lv_color_white(), LV_PART_MAIN);

    battery_label = lv_label_create(screen);
    lv_obj_set_pos(battery_label, 2, 0);
    lv_label_set_text(battery_label, "BAT --%");

#if IS_ENABLED(CONFIG_OLED_ENC_TEST_ANIM_SCROLL)
    {
        const char *text = CONFIG_OLED_ENC_TEST_ANIM_TEXT;
        lv_obj_t *label = lv_label_create(screen);

        if (text[0] == '\0') {
            text = "HELLO ZMK!";
        }
        lv_label_set_text(label, text);
        lv_obj_set_width(label, SCREEN_W - 4);
        lv_obj_set_pos(label, 2, ANIM_TOP + 2);
        lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
        /* Scroll speed in px/s, mapped from the 1..10 speed setting. */
        lv_obj_set_style_anim_speed(label, 20 + (CONFIG_OLED_ENC_TEST_ANIM_SPEED * 12),
                                    LV_PART_MAIN);
    }
#endif

#if IS_ENABLED(CONFIG_OLED_ENC_TEST_ANIM_BOUNCE)
    bounce_box = lv_obj_create(screen);
    lv_obj_set_size(bounce_box, BOUNCE_W, BOUNCE_H);
    lv_obj_set_pos(bounce_box, bounce_x, bounce_y);
    lv_obj_set_style_bg_color(bounce_box, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(bounce_box, LV_OPA_COVER, LV_PART_MAIN);
#endif

#if IS_ENABLED(CONFIG_OLED_ENC_TEST_ANIM_BARS)
    for (int i = 0; i < BAR_COUNT; i++) {
        bars[i] = lv_obj_create(screen);
        lv_obj_set_width(bars[i], BAR_W);
        lv_obj_set_height(bars[i], 3);
        lv_obj_set_pos(bars[i], 3 + i * (BAR_W + 6), SCREEN_H - 3);
        lv_obj_set_style_bg_color(bars[i], lv_color_white(), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(bars[i], LV_OPA_COVER, LV_PART_MAIN);
    }
#endif

    k_work_reschedule(&tick_work, K_MSEC(FRAME_MS));

    return screen;
}
