// Shared by the Caesar IV Mac host: what our files add on top of pcrecomp's win32hle layer.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"
#include "win32hle.h"

typedef struct { const char *name; uint32_t va; } port_export_t;
typedef struct { const char *name, *path; const port_export_t *exports; } port_dll_t;
extern const port_dll_t port_dlls[];          // the translated DLLs (work/port/gen/tables.c)
uint32_t port_export(const char *name);       // a translated DLL's function, or 0
uint32_t port_proc_address(uint32_t base, uint32_t name);

extern const win32hle_shim port_wide[], port_shell[], port_ole[], port_misc[], port_crt[], port_gdi[], port_audio[], port_user[], port_dinput[], port_trackpad[], port_hotkeys[], port_animtables[], port_skeleton_shims[], port_pulse_shims[], port_draw_shims[];

// strings: a guest UTF-16 string as UTF-8 in this thread's scratch, and back into a guest buffer
char *port_utf8(uint32_t wide, char *out, size_t n);
uint32_t port_narrow(uint32_t wide);          // scratch copy; atoms and NULL pass through
uint32_t port_put_wide(uint32_t dst, uint32_t cap, const char *utf8);   // returns characters written, without the NUL
uint32_t port_wcslen(uint32_t wide);
// BSTRs and one-dimensional SAFEARRAYs (misc.c); arrays of strings (type 8) own them
uint32_t port_bstr(const char *utf8), port_bstr_copy(uint32_t b); void port_bstr_free(uint32_t b);
uint32_t port_safearray(int vt, uint32_t n), *port_safearray_data(uint32_t a); void port_safearray_free(uint32_t a);
void port_call(const char *shim);             // run another shim on the current guest frame
void port_log(const char *fmt, ...); double port_seconds(void);
// workers.c: job(ctx, i) for every i below n, on all cores; inside a job, port_worker_call runs translated code on that thread
void port_parallel(size_t n, void (*job)(void *ctx, size_t i), void *ctx);
uint32_t port_worker_call(uint32_t va, int n, const uint32_t *args);
void port_workers_test(void);
size_t port_stack_used(void (*job)(void *ctx, size_t i), void *ctx, size_t i);    // host stack one job needs
int port_worker_slot(void);                   // inside a job: which borrowed slot (stack, thread block) it runs on, 0 to port_worker_slots(n) - 1
int port_worker_threads(size_t n);            // threads a batch of n jobs may use now; makes a slot for each
int port_worker_slot_count(void);             // slots a batch may borrow (give each its own data for this many)
void port_worker_slot_info(int s, uint32_t *stack_lo, uint32_t *stack_hi, uint32_t *tib);
void port_parallel_on(size_t n, int threads, void (*job)(void *ctx, size_t i), void *ctx);   // port_parallel on at most that many threads
// skeletons.c: Granny sampled on several threads (plan A steps 3 and 4)
void port_skeletons_init(void); void port_skeletons_report(const char *when);
int port_skeletons_mode(void);                // SKELETONS: 0 the old order, 1 sample ahead, 2 check, 3 step 3's resample check
void port_pulses_init(void);                  // pulses.c: the simulation's thinking paced by the clock; TRACE=pulses counts it
void port_draw_init(void);                    // draw.c: less work in sending the draw list (stage 4)
void port_walk_init(void);                    // walk.c: our own walk of the scene (stage 5)
int port_think_rate(void);                     // main.m: the Settings window's thinking rate (THINK_RATE overrules it)
extern uint32_t port_moved_at;                // d3d9.c: the last frame at which the camera moved
extern uint32_t port_scene_frame;             // pulses.c: the last frame at which the city's scene was updated (none in the menus)
double port_game_time(void);                  // pulses.c: the city's game time in seconds; it stands still while paused
extern uint64_t port_input_ns;                // main.m: when the player last gave input (CLOCK_UPTIME_RAW)
int port_wait_event(double seconds);          // main.m: wait for the next event, or the time; 1 if an event came
double port_rest_rate(void);                  // main.m: frames a second while paused and nothing moves, 0 for no resting
int port_skeletons_sample(const uint32_t args[6]);      // before each sample the game makes (animtables.c's hook): 1 if made ahead
void port_skeletons_sampled(const uint32_t args[6]);    // after each sample the game makes itself
uint32_t port_skeletons_scratch(void);        // inside a job: this slot's own scratch pose
extern uint32_t port_granny_changes;          // animtables.c: grows when an animation's table or a Granny file changes
void port_unimplemented(const char *name); void port_backtrace(void);
int  port_trace(const char *topic);           // TRACE=topic,topic... or TRACE=all
uint32_t port_call_this(uint32_t fn, uint32_t self, int n, const uint32_t *a);   // screen.m: a __thiscall into the game; the callee pops
// hotkeys.c: the key map in CaesarIV.ini, and the game's own key table rewritten from it (docs/hotkeys-plan.md)
void port_hotkeys_init(void), port_hotkeys_frame(void); int port_store_text(const char *name, char *out, size_t n); void port_store_set_text(const char *name, const char *value);
int port_hotkeys_bind(const char *action, const char *keys);      // "PauseGame", "K, Pause": into CaesarIV.ini and the game's table
int port_hotkeys_key(int down, unsigned vk, int repeat);            // main.m's pump, before the game sees a key: 1 if it is bound to the port's own handling (routes P and C)
int port_hotkeys_do(const char *action, int down);                  // INPUT's "do": an action as its key would run it
void port_hotkeys_let_go(void);                                      // main.m: the app went to the background; held turns stop
void port_hotkeys_city(void);                                        // trackpad.c: the city's input step, where pressed controls and held turns run
// The Keys pane (settings.m), through hotkeys.c, on the game's thread (AppKit's)
struct port_key_row { int action, depth, children, n_keys, changed, locked, menu, held; char title[96], name[64], keys[3][48]; };   // action -1: a group's title; menu: in the Game menu, its shortcut there is the third key; held: it lasts while its key is down
int port_hotkeys_pane(struct port_key_row *rows, int max);          // the list, in order; a menu's own follow it at depth 1
int port_hotkeys_ready(void), port_hotkeys_enabled(void), port_hotkeys_find(const char *action);
void port_hotkeys_enable(int on), port_hotkeys_reset(int action); int port_hotkeys_restore_all(void);
int port_hotkeys_record(int action, int slot, const char *key, int answer, char *who, size_t n);   // 1 done, 2 another action has it, 0 refused
const char *port_hotkeys_name_key(unsigned vk, int control, int shift, int option, char *out, size_t n);
const char *port_hotkeys_name_modifier(unsigned dik, char *out, size_t n);
// The Game menu (gamemenu.m), through hotkeys.c, on the game's thread
struct port_menu_state { int can, on; unsigned short key; unsigned mods; };     // it can run now; ticked (pause: the game is paused); the character of the key to show, its modifiers: 1 Shift, 2 Control, 4 Option, 8 Command
int port_hotkeys_menu(const char *action, struct port_menu_state *st), port_hotkeys_menu_run(const char *action); const char *port_hotkeys_menu_match(unsigned key, unsigned mods);
// What each gesture does (trackpad.c), chosen in the Trackpad pane
enum { GESTURE_SLIDE, GESTURE_SLIDE_KEY, GESTURE_KEY_SLIDE, GESTURE_PINCH, GESTURE_TWIST, GESTURE_DRAG_KEY, GESTURE_REVERSE_TURN, GESTURE_REVERSE_TILT, GESTURE_TURN_SPEED, GESTURE_TILT_SPEED, GESTURE_ZOOM_SPEED, N_GESTURES };
void port_gestures_load(void), port_gestures_reset(void), port_gesture_set(int g, int v), port_gesture_set_action(int r, const char *action), port_gesture_run(int r);      // r: 0 a double tap with two fingers, 1 a force click
int port_gesture(int g), port_gesture_value(int g, const char *text); const char *port_gesture_name(int g), *port_gesture_action(int r); unsigned port_drag_key(void);
int port_hotkeys_once(const char *action), port_hotkeys_run(const char *action, const char *by);       // hotkeys.c: an action that isn't held, so a gesture can run it; run it
void port_mac_action(const char *name);                             // main.m: FullScreen, TrackpadControls, as their menu items
// The Settings window (settings.m) and what it asks main.m and screen.m
int port_trackpad_on(void), port_battery30_on(void), port_full_screen_state(int *can); unsigned port_vk_of(unsigned keycode);   // main.m
int port_screen_sizes(int (*out)[2], int max); void port_best_size(int *w, int *h); int port_game_setting(const char *name, int *v); int port_set_game_setting(const char *name, int v);
void port_game_size_now(int *w, int *h), port_game_size_default(int *w, int *h);                                                // screen.m
void port_settings_pane(const char *name), port_settings_state(void), port_choose_size(int w, int h); int port_settings_think_rate_at(int i);
#ifdef __OBJC__
@class NSEvent, NSWindow, NSMenu, NSMenuItem;
NSMenu *port_game_menu(void); void port_game_menu_log(void), port_game_menu_pick(const char *action);                        // gamemenu.m
int port_settings_key_event(NSEvent *e); NSWindow *port_settings_window(void); NSMenu *port_settings_size_menu(id target); NSMenuItem *port_fill_sizes(NSMenu *m, id target, SEL action);
void port_settings_show(id target), port_settings_picture(id target, const char *pane, const char *search), port_settings_script(id target, const char *word, const char *rest), port_settings_log_sizes(id target);
#endif
int port_camera_turn(double degrees, double tilt); void port_camera_angles(double *heading, double *down);     // trackpad.c: the game's camera
// trackpad.c: gestures for the city's camera, in points of a picture that many points high, a ratio, and degrees against the clock
void port_slide(int begins, unsigned keys, double dx, double dy, double height), port_pinch(double ratio), port_twist(double degrees), port_lists(void), port_trackpad_init(void), port_animtables_init(void), port_animtables_report(const char *when), port_count_frame(void);
