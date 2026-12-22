#import <Foundation/Foundation.h>
#include "port.h"

extern void c4_save_size_v3(int w, int h);
extern void c4_apply_resolution_now(int w, int h);
void port_choose_size(int w, int h) {
    if (!w || !h) port_best_size(&w, &h);
    port_set_game_setting("Game Window Width", w);
    port_set_game_setting("Game Window Height", h);
    /* C4_CHOOSE_SIZE_LOG */ port_log("port_choose_size %dx%d", w, h);
    c4_save_size_v3(w, h);
    c4_apply_resolution_now(w, h);
}
void port_settings_pane(const char *name) { (void)name; }
void port_settings_state(void) {}
void port_settings_show(id target) { (void)target; }
void port_settings_picture(id target, const char *pane, const char *search) { (void)target; (void)pane; (void)search; }
void port_settings_script(id target, const char *word, const char *rest) { (void)target; (void)word; (void)rest; }
void port_settings_log_sizes(id target) { (void)target; }
int port_settings_think_rate_at(int i) { static const int R[] = { 20, 30, 60 }; return i >= 0 && i < 3 ? R[i] : 30; }
