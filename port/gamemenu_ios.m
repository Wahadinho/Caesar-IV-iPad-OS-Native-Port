#import <Foundation/Foundation.h>
#include "port.h"

void port_game_menu_log(void) {}
void port_game_menu_pick(const char *action) { if (action && *action) port_hotkeys_menu_run(action); }
