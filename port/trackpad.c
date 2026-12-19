// Trackpad gestures in the city: a two-finger slide moves the map, with Option it tilts the view (up and down) or turns it (sideways); a pinch zooms, a twist turns.
// main.m gathers them from the Mac's events. The city screen takes them once a frame, where it reads its own input,
// and moves the game's camera so that the ground stays under the fingers. A slide that starts on a list or panel
// scrolls it instead, a line at a time, the way the mouse wheel does; so does one outside the city.
#include <math.h>
#include "port.h"
extern uint32_t port_frames; void hle_input_wheel(int delta);

enum {                                         // the game's own
    CITY_INPUT_SLOT = 0xA6A8D8, CITY_INPUT = 0x8B0700,        // EEUIFMainGame: read the input (ecx = the form)
    WHEEL_ZOOM_SLOT = 0xA56444, WHEEL_ZOOM = 0x7C8B10,        // TWheelZoom: the wheel turned over the map (2 arguments)
    FORM_DIALOG = 0x100, FORM_UNDER_POINTER = 0x10C,          // in the form: an open dialog, the control under the pointer
    APP = 0xD1B344, APP_GAME = 0x34, CAMERA_CONTROL = 0x82B1D0, CONTROL_BUSY = 0x14,   // a scripted flight is under way
    MOVE = 0x82D780, TURN = 0x82D880, NEW_STEP = 0x496DB0, LAST_STEP = 0x496E50, STEPS = 0xD1CC9C,   // the camera's queue of steps,
    STEP_ZOOM = 0x30, STEP_RATE = 0x38,                       // each done at its rate per second
    NEAREST = 0xD1CC5C, FARTHEST = 0xD1CC60, ZOOM = 0xD1CC64, // distances from the point looked at, and 0 to 1 between them
    LOOKED_AT = 0xD1CC68, CAMERA = 0xD1CC74,
    TILT_INVERTED = 0xD1D38A, TURN_INVERTED = 0xD1D38B, BOTH_INVERTED_NEAREST = 0xD1D38C };      // the player's settings for dragging with the right button
static const double HALF_VIEW = 25 * M_PI / 180, ABOVE_GROUND = 6;      // Camera/FieldOfView (50 degrees, top to bottom) and Camera/GroundOffset in NewConstants.txt
static const double FIRST_LINE = 4, NEXT_LINE = 15;           // points to slide before a list scrolls a line; its text is about that high
static const double ANGLE = 0.4;                              // degrees a point; dragging with the right button turns by 0.5 a pixel
static const double TELLS = 4;                                // points an Option-slide goes before it is settled whether it tilts or turns: fingers drift, and at the
                                                              // tilt's limit (7 degrees from where a city starts) the drift alone would show, as a turn

static enum { UNDECIDED, MAP, LIST } slide; static enum { EITHER, TILTS, TURNS } way; static uint32_t began, line_frame;
static double move_x, move_y, high, lines, zoom = 1, turn; static int first, angles;

// ---- from main.m: points, of a picture that many points high; a ratio; degrees against the clock
void port_slide(int begins, int option, double dx, double dy, double height) {     // what it does is settled when it begins
    if (begins) angles = option, slide = UNDECIDED, way = EITHER, move_x = move_y = lines = 0, first = 1, began = 0;
    if (!began) began = port_frames + 1;
    move_x += dx, move_y += dy, high = height, lines += dy; double most = 10 * NEXT_LINE; if (fabs(lines) > most) lines = copysign(most, lines);
}
void port_pinch(double ratio) { zoom *= ratio; }
void port_twist(double degrees) { turn += degrees; }
void port_lists(void) {                        // often: a notch of the wheel for every line; the game sees one a frame
    if (slide == UNDECIDED && began && port_frames - began > 3 && port_frames >= began) slide = LIST;      // no city took it
    if (slide != LIST || port_frames == line_frame || fabs(lines) < (first ? FIRST_LINE : NEXT_LINE)) return;
    hle_input_wheel(lines > 0 ? 120 : -120); lines = first ? 0 : lines - copysign(NEXT_LINE, lines); first = 0; line_frame = port_frames;
    if (port_trace("trackpad")) port_log("trackpad: a line");
}

// ---- in the game
static uint32_t bits(double v) { float f = (float)v; uint32_t u; memcpy(&u, &f, 4); return u; }
static uint32_t on(uint32_t eax, uint32_t f, int n, uint32_t a, uint32_t b) { g_eax = eax; return hle_call_guest(f, n, (uint32_t[]){ a, b }); }
static void at_once(void) { MEMF(hle_call_guest(LAST_STEP, 0, NULL) + STEP_RATE) = 1000; }    // the game spreads its own steps over a third of a second
static void take(uint32_t form) {
    static uint32_t last; if (port_frames - last > 5) move_x = move_y = turn = 0, zoom = 1;       // made while another screen was in front
    last = port_frames;
    if (slide == UNDECIDED && began && (move_x || move_y)) slide = MEM32(form + FORM_DIALOG) || MEM32(form + FORM_UNDER_POINTER) ? LIST : MAP;
    if (slide == MAP && angles && way == EITHER && hypot(move_x, move_y) >= TELLS) way = fabs(move_x) > fabs(move_y) ? TURNS : TILTS;
    int moves = slide == MAP && (!angles || way != EITHER);      // until it is settled, the slide adds up
    double x = moves && !(angles && way == TILTS) ? move_x : 0, y = moves && !(angles && way == TURNS) ? move_y : 0, z = zoom, t = -turn, tilt = 0; if (moves) move_x = move_y = 0;
    zoom = 1, turn = 0; uint32_t game = MEM32(APP) ? MEM32(MEM32(APP) + APP_GAME) : 0;
    if ((!x && !y && z == 1 && !t) || !game || MEM32(form + FORM_DIALOG)) return;
    g_ecx = game; uint32_t control = hle_call_guest(CAMERA_CONTROL, 0, NULL); if (MEM32(control + CONTROL_BUSY)) return;
    double d[3], far = 0; for (int i = 0; i < 3; i++) d[i] = MEMF(CAMERA + 4 * i) - MEMF(LOOKED_AT + 4 * i), far += d[i] * d[i]; far = sqrt(far); if (!(far > 0)) return;
    if (angles) {                              // the directions the player has set for the right button
        int both = !MEMF(ZOOM) && MEM8(BOTH_INVERTED_NEAREST); t += (both || MEM8(TURN_INVERTED) ? -x : x) * ANGLE, tilt = (both || MEM8(TILT_INVERTED) ? -y : y) * ANGLE; x = y = 0;
    }
    if ((x || y) && high > 0) {                              // across the screen, and over the ground, which the view meets at a slant
        double slant = fabs(d[2]) / far; if (slant < 0.2) slant = 0.2; double point = 2 * (far + ABOVE_GROUND / slant) * tan(HALF_VIEW) / high;       // how much ground one point covers
        on(control, MOVE, 2, bits(-x * point), bits(y * point / slant)); at_once();
    }
    if (t || tilt) on(control, TURN, 2, bits(t * M_PI / 180), bits(tilt * M_PI / 180)), at_once();      // it stops at the game's own steepest and flattest view
    if (z != 1) {
        double lo = MEMF(NEAREST), hi = MEMF(FARTHEST), to = hi > lo ? (far / z - lo) / (hi - lo) : 0; to = to < 0 ? 0 : to > 1 ? 1 : to;
        if (hi > lo && to != MEMF(ZOOM)) hle_call_guest(NEW_STEP, 1, (uint32_t[]){ MEM32(STEPS) + 1 }), MEMF(hle_call_guest(LAST_STEP, 0, NULL) + STEP_ZOOM) = (float)(to - MEMF(ZOOM)), at_once();
    }
    if (port_trace("trackpad")) port_log("trackpad: slide %.1f %.1f, pinch %.3f, turn %.2f, tilt %.2f; looks at %.2f %.2f %.2f from %.2f %.2f %.2f, zoom %.4f", x, y, z, t, tilt, MEMF(LOOKED_AT), MEMF(LOOKED_AT + 4), MEMF(LOOKED_AT + 8), MEMF(CAMERA), MEMF(CAMERA + 4), MEMF(CAMERA + 8), MEMF(ZOOM));
}
int port_camera_turn(double degrees, double tilt) {      // hotkeys.c: turns and tilts the view at once; 0 while the camera flies a scripted path
    uint32_t game = MEM32(APP) ? MEM32(MEM32(APP) + APP_GAME) : 0; if (!game) return 0;
    g_ecx = game; uint32_t control = hle_call_guest(CAMERA_CONTROL, 0, NULL); if (MEM32(control + CONTROL_BUSY)) return 0;
    on(control, TURN, 2, bits(degrees * M_PI / 180), bits(tilt * M_PI / 180)); at_once(); return 1;      // the tilt stops at the game's own steepest and flattest view
}
void port_camera_angles(double *heading, double *down) {      // where the view looks, in degrees: its heading, and how far below the horizon
    double d[3], far = 0; for (int i = 0; i < 3; i++) d[i] = MEMF(LOOKED_AT + 4 * i) - MEMF(CAMERA + 4 * i), far += d[i] * d[i]; far = sqrt(far);
    *heading = atan2(d[1], d[0]) * 180 / M_PI; *down = far > 0 ? -asin(d[2] / far) * 180 / M_PI : 0;
}
int port_camera_moved(void) {                  // since the last frame; the frame limit is 60 then, also on battery
    static float was[6]; float now[6]; for (int i = 0; i < 3; i++) now[i] = MEMF(CAMERA + 4 * i), now[3 + i] = MEMF(LOOKED_AT + 4 * i);
    int moved = memcmp(now, was, sizeof now) != 0; memcpy(was, now, sizeof now); return moved;
}
static void city_input(void) {                 // then the game's own, on the same stack frame
    static int ready; if (!ready) ready = 1, port_log("city ready at frame %u, %.2f s", port_frames, port_seconds()), port_animtables_report("when the city was ready"), port_skeletons_report("when the city was ready");      // for measuring how long loading takes
    uint32_t form = g_ecx, eax = g_eax, edx = g_edx; port_hotkeys_city(); take(form); g_ecx = form, g_eax = eax, g_edx = edx; recomp_lookup(CITY_INPUT)();
}
static void wheel_zoom(void) {                 // a panel that doesn't scroll passes the wheel on to the map; not for a slide
    if (line_frame && port_frames - line_frame < 4) RET(0, 2);
    recomp_lookup(WHEEL_ZOOM)();
}
const win32hle_shim port_trackpad[] = { { "Trackpad::CityInput", city_input }, { "Trackpad::WheelZoom", wheel_zoom }, { 0, 0 } };
void port_trackpad_init(void) {                // after the game is loaded
    if (MEM32(CITY_INPUT_SLOT) != CITY_INPUT || MEM32(WHEEL_ZOOM_SLOT) != WHEEL_ZOOM) { port_log("trackpad: not the game's version we know"); return; }
    MEM32(CITY_INPUT_SLOT) = hle_resolve("Trackpad::CityInput"); MEM32(WHEEL_ZOOM_SLOT) = hle_resolve("Trackpad::WheelZoom");
}
