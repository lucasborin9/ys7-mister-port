"""pc.py [iso]   builds the port's program from the player's own ISO on a PC (Windows, Linux, macOS) and makes the folder for the SD card.
Started by the install_* launchers. Finished steps are kept in work/, so a second start goes on where the first one ended.
Everything it makes is compared with the known results (expect.txt: SHA-256 only, no game data).
YS7_REFERENCE=1: writes the results into expect.txt and program.sha256 instead, for a changed port."""
import hashlib, json, os, platform, shutil, subprocess, sys, tarfile, time, zipfile
F = os.path.dirname(os.path.abspath(__file__)); D = os.path.dirname(F); W = D + '/work'; G = W + '/gen'; O = W + '/obj'; T = D + '/tools'; OUT = D + '/COPY TO SD CARD'
R = json.load(open(F + '/recipe.json')); ISO_SIZE, ISO_SHA = R['iso']['size'], R['iso']['sha256']
EXPECT = dict(l.split()[::-1] for l in open(F + '/expect.txt') if l.strip()); T0 = time.time(); WIN = os.name == 'nt'
os.makedirs(W, exist_ok=True); LOG = open(D + '/install-log.txt', 'a', buffering=1, encoding='utf-8', errors='replace')
os.environ.update(PYTHONDONTWRITEBYTECODE='1', PYTHONUTF8='1', PYTHONPATH=F + '/gen', ZIG_GLOBAL_CACHE_DIR=W + '/zig-cache', ZIG_LOCAL_CACHE_DIR=W + '/zig-cache')

def say(t): LOG.write(time.strftime('%H:%M:%S  ') + t + '\n'); print(t.encode(sys.stdout.encoding or 'ascii', 'replace').decode(sys.stdout.encoding or 'ascii'), flush=True)
def stop(why): say('\nSTOPPED: ' + why + '\nWhat is finished is kept: start the installer again to go on. The whole log is install-log.txt.'); sys.exit(1)
def step(n, t): say('[%d/6] %s' % (n, t))

def sha(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        while b := f.read(1 << 20): h.update(b)
    return h.hexdigest()
REFERENCE = os.environ.get('YS7_REFERENCE') == '1'              # for a changed port: takes the results as the expected ones
def right(name, path):
    if not os.path.isfile(path): return False
    h = sha(path)
    if REFERENCE and name != 'EBOOT.elf': EXPECT[name] = h
    return h == EXPECT[name]

def run(cmd, what):
    LOG.write('  %s\n' % cmd); p = subprocess.run(cmd, cwd=W, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding='utf-8', errors='replace'); LOG.write(p.stdout)
    if p.returncode: stop('%s failed (%d)\n%s' % (what, p.returncode, p.stdout[-1500:]))
    return p.stdout.splitlines()
def fill(a, **k):
    for n, v in dict(k, I=F, G=G).items(): a = a.replace('{' + n + '}', v)
    return a

def find_iso(given):
    c = [given] if given else [d + '/' + f for d in (D, os.path.dirname(D)) for f in sorted(os.listdir(d)) if f.lower().endswith('.iso') and not f.startswith('.')]
    if not c: stop('no .iso file found. Put your own ISO of Ys Seven (USA) into this folder:\n' + D)
    for f in c:
        if not os.path.isfile(f): stop('there is no file ' + f)
        if os.path.getsize(f) != ISO_SIZE: say('  not the US version (wrong size): ' + f); continue
        say('  checking ' + f)
        if sha(f) == ISO_SHA: return os.path.abspath(f)
        say('  not an unchanged copy of the US version: ' + f)
    stop('the ISO has to be the unchanged US version (ULUS10551).')

def compiler():
    arch = {'arm64': 'aarch64', 'aarch64': 'aarch64', 'amd64': 'x86_64', 'x86_64': 'x86_64'}.get(platform.machine().lower())
    if not arch: stop('this processor is not supported: ' + platform.machine())
    key = 'zig-%s-%s' % (arch, 'windows' if WIN else 'macos' if sys.platform == 'darwin' else 'linux')
    url, want = next(l.split()[1:] for l in open(F + '/downloads.txt') if l.startswith(key + ' ')); home = T + '/' + key; exe = home + '/zig' + ('.exe' if WIN else '')
    if os.path.isfile(home + '/ok'): return exe
    a = T + '/' + url.rsplit('/', 1)[1]; os.makedirs(T, exist_ok=True)
    if not (os.path.isfile(a) and sha(a) == want):
        say('  downloading the compiler (Zig, 45 to 95 MB) from ziglang.org')
        curl = os.environ.get('SystemRoot', 'C:/Windows') + '/System32/curl.exe' if WIN else shutil.which('curl')
        if subprocess.run([curl, '-fL', '--retry', '3', '-#', '-o', a, url] if curl else ['wget', '-O', a, url]).returncode: stop('the download did not work. Is the PC online?')
        if sha(a) != want: os.unlink(a); stop('the downloaded compiler is not the expected file.')
    shutil.rmtree(home + '.part', ignore_errors=True); os.makedirs(home + '.part')
    if a.endswith('.zip'):
        with zipfile.ZipFile(a) as z: z.extractall(home + '.part')
    else:
        with tarfile.open(a) as t: t.extractall(home + '.part', filter='tar')
    shutil.rmtree(home, ignore_errors=True); os.replace(home + '.part/' + os.listdir(home + '.part')[0], home); os.rmdir(home + '.part'); os.unlink(a); open(home + '/ok', 'w').close()
    return exe

def memory_mb():
    try:
        if not WIN: return os.sysconf('SC_PAGE_SIZE') * os.sysconf('SC_PHYS_PAGES') >> 20
        import ctypes; b = (ctypes.c_ulonglong * 8)(64); ctypes.windll.kernel32.GlobalMemoryStatusEx(b); return b[1] >> 20      # MEMORYSTATUSEX: length and load, then all memory
    except (OSError, ValueError, AttributeError): return 4096

def compile_all(zig, files):
    cc = [zig, 'clang'] + [fill(a) for a in R['cflags']]
    size = {f: os.path.getsize(G + '/' + f) for f in files}; total = sum(size.values()); obj = lambda f: O + '/' + f[:-2] + '.o'
    todo = [f for f in sorted(files, key=lambda f: -size[f]) if not right(f[:-2] + '.o', obj(f))]; done = total - sum(size[f] for f in todo); busy = {}; tries = {}
    jobs = max(1, min(8, (os.cpu_count() or 2) - 1, memory_mb() // 1000))
    while todo or busy:
        while todo and len(busy) < jobs: f = todo.pop(0); busy[subprocess.Popen(cc + ['-o', obj(f) + '.part', G + '/' + f], stdout=LOG, stderr=LOG, cwd=W)] = f
        time.sleep(0.2)
        for p in [p for p in busy if p.poll() is not None]:
            f = busy.pop(p)
            if p.returncode or not right(f[:-2] + '.o', obj(f) + '.part'):
                tries[f] = tries.get(f, 0) + 1; jobs = 1; todo.insert(0, f)
                if tries[f] > 2:
                    for q in busy: q.kill()
                    stop('%s does not compile as it should (%d), three times.' % (f, p.returncode))
                continue
            os.replace(obj(f) + '.part', obj(f)); done += size[f]; say('  %3d%%' % (100 * done // total))

def main():
    say('Ys Seven for the MiSTer: installer for the PC (%s %s)\n' % (platform.system(), platform.machine()))
    step(1, 'Your ISO'); iso = find_iso(sys.argv[1] if len(sys.argv) > 1 and sys.argv[1] else None)
    if shutil.disk_usage(D).free < 2500 << 20: stop('at least 2.5 GB have to be free on this drive.')
    step(2, 'The compiler'); zig = compiler(); os.makedirs(O, exist_ok=True)
    step(3, "Translating the game's program (a few minutes)")
    gen = [n for n in EXPECT if n.startswith('gen/')]; files = [n + '.c' for n in R['compile']]; k = {'ISO': iso}
    if not (all(right(n, W + '/' + n) for n in gen) and right('image.bin', W + '/image.bin')):
        for s in R['steps']:
            m = s['makes']
            if m in EXPECT and right(m, W + '/' + m): continue
            say('  ' + s['name']); l = run([sys.executable, F + '/shim.py'] + [fill(a, **k) for a in s['args']], s['name'])
            if m == 'HOOKS': k[m] = l[-1]
            for n in gen if m == 'gen' else [m] if m in EXPECT else []:
                if not right(n, W + '/' + n): stop(n + ' is not the expected result.')
    step(4, 'Compiling it (a few minutes)'); compile_all(zig, files)
    step(5, 'Putting it together'); rel = os.path.relpath(F, W).replace('\\', '/'); a = []
    for x in R['link']: a += [rel + '/rt/' + f for f in R['runtime']] if x == '{RT}' else ['obj/' + f + '.o' for f in R['compile']] if x == '{OBJ}' else [x.replace('{I}', rel).replace('{OUT}', 'ys7')]
    with open(W + '/link.rsp', 'w', newline='\n') as f: f.write('\n'.join('"%s"' % x for x in a))
    run([zig, 'ld.lld', '@link.rsp'], 'linking')
    if not right('ys7', W + '/ys7'): stop('the finished program is not the expected one.')
    if REFERENCE:
        with open(F + '/expect.txt', 'w', newline='\n') as f: f.writelines('%s %s\n' % (EXPECT[n], n) for n in EXPECT)
        with open(F + '/sd/ys7-native/data/program.sha256', 'w', newline='\n') as f: f.write('%s ys7\n%s data/image.bin\n' % (EXPECT['ys7'], EXPECT['image.bin']))
    step(6, 'The folder for the SD card'); port = OUT + '/ys7-native'; shutil.copytree(F + '/sd', OUT, dirs_exist_ok=True); os.makedirs(port + '/data', exist_ok=True)
    shutil.copyfile(W + '/ys7', port + '/ys7'); shutil.copyfile(W + '/image.bin', port + '/data/image.bin'); os.chmod(port + '/ys7', 0o755)
    to = port + '/ys7.iso'
    if not (os.path.isfile(to) and os.path.getsize(to) == ISO_SIZE):
        try: os.link(iso, to)                                   # takes no room; not every drive can do it
        except OSError: say('  copying the ISO'); shutil.copyfile(iso, to + '.part'); os.replace(to + '.part', to)
    shutil.rmtree(W, ignore_errors=True); say('\nFinished after %d min. The program is exactly the tested one.\nCopy what is in this folder to the top of the SD card (/media/fat):\n%s\nThen run ys7_setup from the Scripts menu on the MiSTer.' % ((time.time() - T0) / 60 + 1, OUT))

if __name__ == '__main__':
    try: main()
    except KeyboardInterrupt: stop('ended by you.')
    except OSError as e: stop('%s' % e)
