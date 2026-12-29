# bench.py — замеры пробной копии Litt на невидимом рабочем столе. На экране пользователя ничего не появляется.
# Пробная копия: build.ps1 -Lab <папка>; папку передать в LITT_LAB_DIR (там litt.exe, свой litt.ini и data).
#   python -X utf8 bench.py frames DISPLAY6|DISPLAY1 [повторов]   — кадры: раскрытие, закрытие, вкладки, наведение, командная строка, текст песни
#   python -X utf8 bench.py idle [секунд] [раз]                    — процессор и пробуждения в покое
#   python -X utf8 bench.py cycles N                               — N раз раскрыть и закрыть: память и дескрипторы до и после
# Появился cs2.exe - сразу стоп и уборка.
import ctypes as C, ctypes.wintypes as w, sys, os, time, threading, re, subprocess, statistics as st
u = C.windll.user32; k = C.windll.kernel32; ps = C.WinDLL('psapi')
LABDIR = os.environ.get('LITT_LAB_DIR') or sys.exit('укажите папку пробной копии в LITT_LAB_DIR'); LAB = os.path.join(LABDIR, 'litt.exe'); LOG = os.path.join(LABDIR, 'litt.log')
INI = os.path.join(LABDIR, 'litt.ini')
u.CreateDesktopW.restype = w.HANDLE; u.CreateDesktopW.argtypes = [w.LPCWSTR, w.LPCWSTR, C.c_void_p, w.DWORD, w.DWORD, C.c_void_p]
u.SetThreadDesktop.argtypes = [w.HANDLE]; u.CloseDesktop.argtypes = [w.HANDLE]
u.FindWindowW.restype = w.HWND; u.FindWindowW.argtypes = [w.LPCWSTR, w.LPCWSTR]
u.FindWindowExW.restype = w.HWND; u.FindWindowExW.argtypes = [w.HWND, w.HWND, w.LPCWSTR, w.LPCWSTR]
u.PostMessageW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]
class SI(C.Structure):
    _fields_ = [('cb', w.DWORD), ('r', w.LPWSTR), ('desk', w.LPWSTR), ('title', w.LPWSTR), ('x', w.DWORD * 8), ('flags', w.DWORD), ('show', w.WORD),
                ('r2', w.WORD), ('r3', C.c_void_p), ('i', w.HANDLE), ('o', w.HANDLE), ('e', w.HANDLE)]
class PI(C.Structure): _fields_ = [('hp', w.HANDLE), ('ht', w.HANDLE), ('pid', w.DWORD), ('tid', w.DWORD)]
class PMC(C.Structure):
    _fields_ = [('cb', w.DWORD), ('faults', w.DWORD)] + [(n, C.c_size_t) for n in ('peakWS', 'WS', 'qpp', 'qp', 'qnpp', 'qnp', 'page', 'peakPage', 'priv')]
DESK = 'LittBench'

def cs2():
    out = subprocess.run(['tasklist', '/FI', 'IMAGENAME eq cs2.exe', '/NH'], capture_output=True, text=True, encoding='cp866', errors='replace').stdout
    return 'cs2.exe' in out.lower()

class Lab:
    def __init__(s, monitor):
        if cs2(): sys.exit('cs2.exe запущен - не начинаю')
        k.WritePrivateProfileStringW('island', 'monitor', '\\\\.\\' + monitor, INI)
        s.desk = u.CreateDesktopW(DESK, None, None, 0, 0x10000000, None)    # GENERIC_ALL
        if not s.desk: sys.exit('невидимый стол не создан')
        si = SI(); si.cb = C.sizeof(SI); si.desk = C.c_wchar_p(DESK); pi = PI()
        s.log0 = os.path.getsize(LOG) if os.path.exists(LOG) else 0
        if not k.CreateProcessW(LAB, C.c_wchar_p('"%s" --log' % LAB), None, None, False, 0, None, LABDIR, C.byref(si), C.byref(pi)): sys.exit('не запустилась')
        s.hp = pi.hp; s.pid = pi.pid
        s.q = []; s.res = None; s.th = threading.Thread(target=s.loop, daemon=True); s.ready = threading.Event(); s.th.start()
        s.ready.wait(10); time.sleep(3)
    # все обращения к окнам - из потока, привязанного к невидимому столу
    def loop(s):
        if not u.SetThreadDesktop(s.desk): print('SetThreadDesktop не вышел', k.GetLastError()); s.ready.set(); return
        s.ready.set()
        while True:
            if s.q:
                f, ev, box = s.q.pop(0)
                try: box.append(f())
                except Exception as e: box.append(e)
                ev.set()
            else: time.sleep(.005)
    def do(s, f):
        ev = threading.Event(); box = []; s.q.append((f, ev, box)); ev.wait(10); return box[0] if box else None
    def win(s, cls): return s.do(lambda: u.FindWindowW(cls, None))
    def post(s, cls, m, wp=0, lp=0):
        return s.do(lambda: u.PostMessageW(u.FindWindowW(cls, None) if cls != 'LittCommandLab' else u.FindWindowExW(w.HWND(-3), None, cls, None), m, wp, lp))
    def cpu(s):
        a, b, c, d = (w.FILETIME() for _ in range(4)); k.GetProcessTimes(s.hp, C.byref(a), C.byref(b), C.byref(c), C.byref(d))
        return ((c.dwHighDateTime << 32 | c.dwLowDateTime) + (d.dwHighDateTime << 32 | d.dwLowDateTime)) / 1e4
    def mem(s):
        m = PMC(); m.cb = C.sizeof(PMC); ps.GetProcessMemoryInfo(s.hp, C.byref(m), m.cb); n = w.DWORD(); k.GetProcessHandleCount(s.hp, C.byref(n))
        return {'частная, МБ': round(m.priv / 2**20, 1), 'рабочий набор, МБ': round(m.WS / 2**20, 1), 'дескрипторы': n.value,
                'GDI': u.GetGuiResources(s.hp, 0), 'USER': u.GetGuiResources(s.hp, 1)}
    def newlog(s):
        with open(LOG, 'rb') as f: f.seek(s.log0); b = f.read()
        s.log0 += len(b); return b.decode('utf-8', 'replace').replace('\ufeff', '').splitlines()
    def close(s):
        s.post('LittViewLab', 0x0010)            # WM_CLOSE только пробной копии
        k.WaitForSingleObject(s.hp, 5000); u.CloseDesktop(s.desk)

ANIM = re.compile(r'анимация (\d+) кадров: работа медиана ([\d.]+), p95 ([\d.]+), макс ([\d.]+) мс; Present в среднем ([\d.]+) мс \(ожидание буфера ([\d.]+)\); промахов раскладок (\d+); процессор на кадр ([\d.]+) мс')
RESP = re.compile(r'отклик \((.+?)\): ([\d.]+) мс')
def parse(lines):
    a = [tuple(float(x) for x in m.groups()) for m in map(ANIM.search, lines) if m]
    r = [(m.group(1), float(m.group(2))) for m in map(RESP.search, lines) if m]
    return a, r

def frames(monitor, reps):
    L = Lab(monitor); out = {}
    PIN = 0x8005
    def scen(name, f):
        if os.environ.get('BENCH_ONLY') and name not in os.environ['BENCH_ONLY'].split(','): return
        acc_a, acc_r, worst = [], [], []
        for i in range(reps):
            if cs2(): L.close(); sys.exit('появился cs2.exe - стоп')
            L.newlog(); f(); time.sleep(.3)
            lines = L.newlog(); a, r = parse(lines); acc_a += a; acc_r += [x[1] for x in r]
            worst += [l.split('худший кадр ')[-1] for l in lines if 'худший кадр' in l]
        if acc_a:
            out[name] = {'анимаций': len(acc_a), 'кадров': int(sum(x[0] for x in acc_a)), 'медиана мс': round(st.median(x[1] for x in acc_a), 2),
                         'p95 мс (медиана)': round(st.median(x[2] for x in acc_a), 2), 'макс мс (худший)': round(max(x[3] for x in acc_a), 2),
                         'макс мс (медиана)': round(st.median(x[3] for x in acc_a), 2), 'Present мс': round(st.median(x[4] for x in acc_a), 2),
                         'ожидание буфера мс': round(st.median(x[5] for x in acc_a), 2),
                         'промахи раскладок': int(sum(x[6] for x in acc_a)), 'процессор на кадр мс': round(st.median(x[7] for x in acc_a), 2)}
        if acc_r: out.setdefault(name, {})['отклик мс (медиана)'] = round(st.median(acc_r), 2); out[name]['отклик мс (худший)'] = round(max(acc_r), 2)
        print(name, out.get(name), flush=True)
        big = [x for x in worst if float(x.split('отрисовка ')[1].split(' ')[0]) > 4]
        if big: print('   кадры с отрисовкой > 4 мс:', '; '.join(big), flush=True)
    def openc(): L.post('LittViewLab', PIN, 1); time.sleep(1.0)
    def closec(): L.post('LittViewLab', PIN, 0); time.sleep(1.0)
    closec()
    def closeOnly(): L.post('LittViewLab', PIN, 1); time.sleep(1.0); L.newlog(); L.post('LittViewLab', PIN, 0); time.sleep(1.0)
    def openOnly(): L.post('LittViewLab', PIN, 0); time.sleep(1.0); L.newlog(); L.post('LittViewLab', PIN, 1); time.sleep(1.0)
    scen('раскрытие', openOnly)
    scen('закрытие', closeOnly)
    def tabs():
        L.post('LittViewLab', PIN, 1); time.sleep(1.0); L.newlog()
        for p in (2, 3, 1): L.post('LittViewLab', PIN, p); time.sleep(.8)
    scen('смена вкладки', tabs)
    def hover():
        L.post('LittViewLab', PIN, 0); time.sleep(1.0); L.newlog()
        L.post('LittPadLab', 0x0200, 0, (12 << 16) | 30); time.sleep(1.0)        # наведение: раскрытие через 110 мс
        L.post('LittPadLab', 0x02A3); time.sleep(1.0)                           # ушли: закрытие
    scen('наведение', hover)
    def command():
        L.post('LittViewLab', PIN, 0); time.sleep(1.0); L.newlog()
        L.post('LittCommandLab', 0x0312, 1); time.sleep(.8)
        for ch in 'пары пт': L.post('LittPadLab', 0x0102, ord(ch)); time.sleep(.25)
        L.post('LittPadLab', 0x0102, 27); time.sleep(.8)
    scen('командная строка', command)
    sc = 1.15 * (1.25 if monitor == 'DISPLAY1' else 1)
    def lyrics():
        L.post('LittViewLab', PIN, 1); time.sleep(1.0); L.newlog()
        x, y = int(348 * sc), int(105 * sc)                                      # «текст ›» в плеере
        L.post('LittPadLab', 0x0200, 0, (y << 16) | x); L.post('LittPadLab', 0x0201, 1, (y << 16) | x); L.post('LittPadLab', 0x0202, 0, (y << 16) | x); time.sleep(1.5)
        L.post('LittPadLab', 0x0201, 1, (y << 16) | x); L.post('LittPadLab', 0x0202, 0, (y << 16) | x); time.sleep(1.0)
    scen('текст песни', lyrics)
    L.post('LittViewLab', PIN, 0); time.sleep(1.0)
    print('память после сценариев', L.mem()); L.close()
    return out

def idle(sec, times):
    L = Lab('DISPLAY6'); L.post('LittViewLab', 0x8005, 0); time.sleep(3)
    vals = []
    for i in range(times):
        if cs2(): L.close(); sys.exit('появился cs2.exe - стоп')
        L.post('LittViewLab', 0x8000 + 40); time.sleep(.3); L.newlog()     # сбросить счётчик пробуждений
        c0 = L.cpu(); time.sleep(sec); c = L.cpu() - c0
        L.post('LittViewLab', 0x8000 + 40); time.sleep(.3)
        wakes = [l for l in L.newlog() if 'пробуждения' in l]
        vals.append(c); print('покой %d с: процессор %.1f мс; %s' % (sec, c, wakes[-1].split('[perf] ')[-1] if wakes else ''), flush=True)
    print('медиана процессора за %d с: %.1f мс' % (sec, st.median(vals))); L.close()

def cycles(n):
    L = Lab('DISPLAY6'); L.post('LittViewLab', 0x8005, 0); time.sleep(2)
    for p in (1, 0): L.post('LittViewLab', 0x8005, p); time.sleep(1)     # прогрев: всё, что создаётся один раз
    before = L.mem(); print('до', before, flush=True); t0 = time.time()
    for i in range(n):
        if i % 50 == 0 and cs2(): L.close(); sys.exit('появился cs2.exe - стоп')
        L.post('LittViewLab', 0x8005, 1); time.sleep(.32); L.post('LittViewLab', 0x8005, 0); time.sleep(.32)
    time.sleep(3); after = L.mem(); print('после %d раз (%.0f с)' % (n, time.time() - t0), after); L.close()

if __name__ == '__main__':
    m = sys.argv[1]
    if m == 'frames':
        r = frames(sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 5)
        print('ИТОГ', sys.argv[2]); [print(' ', a, b) for a, b in r.items()]
    elif m == 'idle': idle(int(sys.argv[2]) if len(sys.argv) > 2 else 20, int(sys.argv[3]) if len(sys.argv) > 3 else 3)
    elif m == 'cycles': cycles(int(sys.argv[2]))
