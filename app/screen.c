/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* JEKYLL/HYDE edition: the panel belongs to Jekyll/Hyde (jekyllhyde/jh_ui.c).
 * The FM-1's own screens are not built (the original is in stock-ui/), which
 * frees the Flash the two engines need. The engine library only calls
 * groove_screen_init and groove_screen_control; transfer.c calls mmc.
 * Kept native (Build.ps1 builds app/screen.c without LTO) so these entry
 * points always win over the SDK's weak defaults. */
#ifdef FM1_OPEN_WEB
/* The browser simulator (build.bat --package) drives the panel through the
 * stock screen's web hooks, so it keeps the stock screen; that screen hands
 * the panel to Jekyll/Hyde the same way. Only the device build uses the
 * shell below. */
#include "../stock-ui/screen.c"
#else
#include "instrument.h"
#include "jekyllhyde/jh_ui.h"
#include "jekyllhyde/jh_bridge.h"

/* Build.ps1 requires the SDK's Bluetooth MIDI discovery/connection paths
 * in every image. Only the stock Bluetooth page called them, so keep them
 * linked here (a table reached through one volatile load). */
typedef void (*keep_fn)(void);
static const keep_fn bluetooth_keep[] = {
    (keep_fn)fm1_ble_scan, (keep_fn)fm1_ble_connect, (keep_fn)fm1_ble_disconnect,
    (keep_fn)fm1_ble_get_status, (keep_fn)fm1_ble_get_device, (keep_fn)fm1_ble_forget_bonds,
    (keep_fn)fm1_ble_set_role, (keep_fn)fm1_bluetooth_configure, (keep_fn)fm1_bluetooth_get_status,
};
static const keep_fn *volatile bluetooth_link = bluetooth_keep;

void groove_screen_init(void)
{
    if (!bluetooth_link) fm1_control_request();   /* never true; forces the load */
    fm1_controls_init();
    for (unsigned key = 0; key < 41; ++key) fm1_led_set(key, 0);
    fm1_screen_init();
    fm1_screen_fill(0, 0, FM1_SCREEN_WIDTH, FM1_SCREEN_HEIGHT, 0);   /* black while the SAFE MODE check runs */
}
void groove_screen_control(void)
{
    struct fm1_controls controls;
    fm1_controls_read(&controls);
    uint32_t now = fm1_millis();
    if (groove_master_update(controls.knob)) jh_ui_master(now);
    jh_tempo_set(groove_tempo_current());
    jh_clock_mode(groove_clock_mode() == GROOVE_CLOCK_MIDI);
    (void)jh_ui_control(&controls, now);
}
/* MIDI Machine Control from transfer.c: 1/9 stop, 2/3 play, 6 record, 7 pause */
void groove_screen_mmc(unsigned command)
{
    jh_ui_mmc(command);
}
#endif
