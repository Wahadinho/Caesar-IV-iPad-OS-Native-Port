"""Run the game hidden and muted, and measure what it uses in each phase: processor, energy, graphics time, memory, wake-ups.

    python3 tools/measure.py <name> <seconds> "<INPUT>" '<label>:<from frame>:<seconds>' ...

A * after a label also records a `sample` there. The logs and recordings go to work/port/measure. For example, the saved city Caralis:
    python3 tools/measure.py caralis 90 "200 key 27; 500 key 27; 900 click 640 308; 1000 click 640 239; 1060 click 324 645" 'city:2000:6'
Without FPS the port's own limit applies: 60, or 30 on battery (ON_BATTERY=1 pretends, BATTERY30=0 turns that off), and a paused city
with nothing moving rests at 5 frames a second (REST_FPS=0 turns that off). Compare runs at the same
frame rate only: the work is the same each frame, so a higher rate costs more. Close other programs that load the Mac. If the city is loaded,
the time from the last input before it to the city being ready is printed too."""
import ctypes, os, re, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); OUT = os.path.join(ROOT, 'work/port/measure'); os.makedirs(OUT, exist_ok=True)
if len(sys.argv) < 5: sys.exit(__doc__)
name, secs, inp, phases = sys.argv[1], sys.argv[2], sys.argv[3], [p.split(':') for p in sys.argv[4:]]

lib = ctypes.CDLL('/usr/lib/libproc.dylib')
class Base(ctypes.Structure): _fields_ = [('n', ctypes.c_uint32), ('d', ctypes.c_uint32)]
base = Base(); ctypes.CDLL(None).mach_timebase_info(ctypes.byref(base)); TICK = base.n / base.d / 1e9
class Usage(ctypes.Structure): _fields_ = [('uuid', ctypes.c_uint8 * 16), ('v', ctypes.c_uint64 * 80)]       # rusage_info_v6, as numbers
def usage(pid):
    r = Usage(); assert lib.proc_pid_rusage(pid, 6, ctypes.byref(r)) == 0; v = r.v
    return dict(cpu=(v[0] + v[1]) * TICK, wakes=v[2] + v[3], memory=v[7] / 1e9, energy=v[40] / 1e9)
def graphics(pid):
    o = subprocess.run(['ioreg', '-r', '-c', 'AGXDeviceUserClient', '-l', '-w', '0'], capture_output=True, text=True).stdout
    return sum(int(x) for b in o.split('+-o ')[1:] if re.search(r'"IOUserClientCreator" = "pid %d,' % pid, b) for x in re.findall(r'"accumulatedGPUTime"=(\d+)', b)) / 1e9

log = f'{OUT}/{name}.log'
env = dict(os.environ, PORT_LOG=f'{OUT}/{name}.port.log', BEHIND='1', MUTE='1', NO_DIALOGS='1', TRACE='frames', T=secs, INPUT=inp)
p = subprocess.Popen(['port/run.sh'], cwd=ROOT, env=env, stdout=open(log, 'w'), stderr=subprocess.STDOUT)        # run.sh becomes the game: same process
def frame(): m = re.findall(r'frame (\d+):', open(log, errors='replace').read()); return int(m[-1]) if m else 0
def next_line():                                # waits for the next "frame" line, written every 60 frames, so frames are counted exactly
    f = frame()
    while p.poll() is None:
        time.sleep(.02); g = frame()
        if g != f: return g, time.time()
    return f, time.time()
for label, start, length in phases:
    while frame() < int(start) and p.poll() is None: time.sleep(.2)
    if p.poll() is not None: print(label, 'ended early'); break
    f, t = next_line(); a, g = usage(p.pid), graphics(p.pid); time.sleep(max(0, float(length) - 1)); e, u = next_line(); b, h = usage(p.pid), graphics(p.pid); d = u - t
    print(f"{label}: {(e - f) / d:.1f} frames/s | CPU {100 * (b['cpu'] - a['cpu']) / d:.0f}% of one core, {(b['energy'] - a['energy']) / d:.2f} W | GPU busy {100 * (h - g) / d:.1f}% | memory {b['memory']:.2f} GB | wake-ups {(b['wakes'] - a['wakes']) / d:.0f}/s", flush=True)
    if label.endswith('*'): subprocess.run(['sample', str(p.pid), '5', '-file', f'{OUT}/{name}.sample'], capture_output=True)
if p.poll() is None: p.terminate()
p.wait()
text = open(log, errors='replace').read(); ready = re.search(r'city ready at frame \d+, ([\d.]+) s', text)
inputs = ready and re.findall(r'input at frame \d+: \w+, ([\d.]+) s', text[:ready.start()])
if inputs: print(f'loading: {float(ready[1]) - float(inputs[-1]):.1f} s from the last input to the city being ready')
