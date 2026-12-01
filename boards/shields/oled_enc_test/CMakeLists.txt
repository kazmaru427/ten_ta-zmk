# oled_enc_test shield build rules.
#
# The custom status screen (with the LCD animations selected via the
# OLED_ENC_TEST_ANIM_* Kconfig choice) is compiled only when the custom
# status screen is selected. zmk-flash-tool selects it by writing
# CONFIG_ZMK_DISPLAY_STATUS_SCREEN_CUSTOM=y into oled_enc_test.conf
# whenever an animation mode other than "none" is chosen; with "none"
# the stock ZMK built-in status screen is used and this file adds
# nothing.
if(CONFIG_ZMK_DISPLAY_STATUS_SCREEN_CUSTOM)
    target_sources(app PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src/status_screen.c)
endif()
