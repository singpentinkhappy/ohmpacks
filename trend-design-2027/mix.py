"""Score + foley + voice-over → out/mix.wav.  Run events.mjs first (events.json).
Everything is synthesised here (numpy): a 120 BPM grid with one instrument added per rule, and print-shop foley.
usage: $LIB/.venv/bin/python mix.py   (LIB in the environment, as build.sh sets it)"""
import sys, os, json, numpy as np, soundfile as sf
from scipy.signal import resample_poly
from scipy.ndimage import maximum_filter1d, uniform_filter1d
HERE = os.path.dirname(os.path.abspath(__file__)); LIB = os.environ['LIB']
sys.path.insert(0, os.path.join(LIB, 'core/audio'))
import sfx
from sfx import SR, t_, env_exp, bp, lp, hp, noise, norm, add

rng = np.random.default_rng(2027)
TL = json.load(open(os.path.join(HERE, 'timeline.json')))
ev = json.load(open(os.path.join(HERE, 'events.json')))['ev']
DUR = TL['dur']; N = int(DUR * SR); S = TL['sec']
BEAT = 60 / TL['bpm']; E8 = BEAT / 2; BAR = BEAT * 4
mtof = lambda m: 440 * 2 ** ((m - 69) / 12)

# ---------------- instruments ----------------
def kick(v=1):
    d = .35; tt = t_(d); f = 45 + 75 * np.exp(-tt / .035); ph = 2 * np.pi * np.cumsum(f) / SR
    x = np.sin(ph) * env_exp(d, .16) + np.sin(2 * ph) * env_exp(d, .05) * .25 + hp(noise(d), 3000) * env_exp(d, .002) * .3
    return norm(x) * v
def hat(v=1, d=.05):
    return norm(hp(noise(d), 7000) * env_exp(d, d / 4)) * v
def snare(v=1):
    d = .22; tt = t_(d)
    return norm(bp(noise(d), 1500, 7000) * env_exp(d, .06) + np.sin(2 * np.pi * 190 * tt) * env_exp(d, .05) * .7) * v
def marimba(m, v=1):
    d = .9; tt = t_(d); f = mtof(m)
    x = sum(a * np.sin(2 * np.pi * f * k * tt) * env_exp(d, tau) for k, a, tau in [(1, 1, .32), (3.93, .22, .05), (9.2, .05, .015)])
    x += lp(noise(d), 2500) * env_exp(d, .003) * .15
    return x * v
def bass(m, v=1):
    d = .26; tt = t_(d); f = mtof(m)
    x = sum(np.sin(2 * np.pi * f * k * tt) / k for k in range(1, 7)) * env_exp(d, .12)
    return lp(x, 1100) * v
def glock(m, v=1):
    d = 2.2; tt = t_(d); f = mtof(m)
    return sum(a * np.sin(2 * np.pi * f * k * tt) * env_exp(d, tau) for k, a, tau in [(1, 1, 1.0), (2.76, .35, .35), (5.4, .15, .12), (8.93, .07, .05)]) * v

mus = np.zeros((N, 2))
CH = [(45, [69, 72, 76]), (41, [65, 69, 72]), (48, [72, 76, 79]), (43, [67, 71, 74])]   # Am F C G (bass root, marimba tones)
PAT = [0, 1, 2, 1, 0, 2, 1, 2]
def sec(t):
    for k in ['end', 'exc', 'silence', 'r5', 'r4', 'r3', 'r2', 'r1', 'hook']:
        if t >= S[k]: return k
order = ['hook', 'r1', 'r2', 'r3', 'r4', 'r5', 'silence', 'exc', 'end']
lvl = lambda k: order.index(k)
for i in range(int(S['stop'] / E8)):
    t = i * E8; k = sec(t); b = int(t // BAR); root, tones = CH[b % 4]; pos = i % 8
    if k == 'silence': continue
    if k == 'exc' and t < 42.0: continue
    full = k == 'end'
    # marimba ostinato (all sections; soft re-entry 42–44)
    mv = .32 if k == 'exc' else (.5 if k != 'r5' else .45)
    m = tones[PAT[pos]] + (12 if pos == 4 and lvl(k) >= 2 else 0)
    add(mus, marimba(m, mv), t, 1, pan=-.25 + .5 * (pos % 2))
    if k in ('r5', 'exc'): continue
    # kick: motorik 1, 3, 3&
    if pos in (0, 4, 5): add(mus, kick(.9 if pos != 5 else .6), t, .55)
    if lvl(k) >= 1 or full: add(mus, hat(.8 if pos % 2 else .5), t, .16, pan=.3)
    if (lvl(k) >= 2 or full) and pos == 0: add(mus, glock(tones[2] + 12, .5), t, .18, pan=-.2)
    if lvl(k) >= 3 or full: add(mus, bass(root + (12 if pos % 2 else 0), .9), t, .42)
    if (lvl(k) >= 4 or full) and pos in (2, 6): add(mus, snare(), t, .30, pan=.05)
# hard stop on the downbeat of bar 25
st = S['stop']
add(mus, kick(1), st, .7); add(mus, bass(45, 1) , st, .5)
for m in (69, 72, 76, 81): add(mus, glock(m + 12, .4), st, .2, pan=(m - 75) / 20)
cut = int((st + 1e-3) * SR); fade = np.ones(N); fade[cut + int(1.8 * SR):] = 0   # everything ends with the stop's ring

# the exception sings: a sine glide following the dot's height
for e in ev:
    if e['type'] != 'glide': continue
    pts = np.array(e['pts']); y0, y1 = e['y0'], e['y1']
    tt = np.arange(int(pts[0, 0] * SR), int((pts[-1, 0] + .6) * SR)) / SR
    y = np.interp(tt, pts[:, 0], pts[:, 1]); midi = 88 - 22 * (y - y0) / (y1 - y0)
    f = mtof(midi) * (1 + .004 * np.sin(2 * np.pi * 5.2 * tt))
    a = np.clip((tt - pts[0, 0]) / .3, 0, 1) * np.clip((pts[-1, 0] + .6 - tt) / .6, 0, 1)
    x = (np.sin(2 * np.pi * np.cumsum(f) / SR) + .15 * np.sin(4 * np.pi * np.cumsum(f) / SR)) * a * .16
    add(mus, x, pts[0, 0], 1, pan=0)

# ---------------- foley (print shop: metal type, paper, knife, felt pen) ----------------
def clack(v=1, big=False):
    d = .12 if big else .07; tt = t_(d); p = .92 + rng.random() * .16
    x = hp(noise(d), 2500) * env_exp(d, .0012) * .9
    x += sum(a * np.sin(2 * np.pi * f * p * tt + rng.random() * 6) * env_exp(d, tau) for f, a, tau in [(3300, .45, .010), (5100, .25, .006), (1250, .35, .016)])
    x += np.sin(2 * np.pi * (140 if big else 420) * p * tt) * env_exp(d, .03 if big else .012) * (.9 if big else .35)
    return norm(x) * v
def thunk(v=1):
    d = .14; tt = t_(d); return norm(np.sin(2 * np.pi * 92 * tt) * env_exp(d, .03) + bp(noise(d), 300, 1500) * env_exp(d, .006) * .6) * v
def paper(v=1):
    d = .25; tt = t_(d)
    return norm(lp(noise(d), 900) * env_exp(d, .03) + np.sin(2 * np.pi * 110 * tt) * env_exp(d, .04) * .6 + hp(noise(d), 3000) * env_exp(d, .006) * .4) * v
def slide(v=1, d=.3):
    tt = t_(d); return norm(bp(noise(d), 700, 5000) * np.sin(np.pi * tt / d) ** 1.5) * v
def snapf(v=1):
    d = .05; tt = t_(d); return norm(hp(noise(d), 1500) * env_exp(d, .002) + np.sin(2 * np.pi * 1900 * tt) * env_exp(d, .007) * .6) * v
def knife(v=1):
    d = .16; n = noise(d); tt = t_(d); out = np.zeros_like(n); hop = 240
    for i in range(0, len(n), hop):
        f = 1500 + 4500 * (i / len(n)) ** 1.5; s_ = bp(n[max(0, i - 1200):i + hop], f * .8, min(f * 1.25, 20000))[-hop:]; out[i:i + len(s_)] = s_
    out *= np.minimum(1, tt / (d * .7)) ** 1.5
    sn = t_(.08); out = np.concatenate([out, np.zeros(len(sn))]); out[-len(sn):] += np.sin(2 * np.pi * 4200 * sn) * env_exp(.08, .012) + hp(noise(.08), 4000) * env_exp(.08, .003)
    return norm(out) * v
def thump(v=1):
    d = .45; tt = t_(d); return norm(np.sin(2 * np.pi * 58 * tt * (1 - .25 * tt)) * env_exp(d, .09) + lp(noise(d), 250) * env_exp(d, .02) * .4) * v
def tick(v=1):
    d = .03; tt = t_(d); return norm(np.sin(2 * np.pi * 3600 * tt) * env_exp(d, .004)) * v
def pen(d, v=1):
    """felt-tip on paper: band-passed grainy noise, pressure flutter"""
    tt = t_(d); n = bp(noise(d), 1800, 5200)
    press = .6 + .4 * np.abs(np.sin(2 * np.pi * 3.1 * tt + 1)) ; grain = 1 + .5 * lp(noise(d), 40) / 0.05
    x = n * press * np.clip(grain, .3, 2) * np.minimum(1, tt / .05) * np.minimum(1, (d - tt) / .1)
    return norm(x) * v
FOL = {'clack': (lambda e: clack(), .14), 'clackBig': (lambda e: clack(big=True), .30), 'thunk': (lambda e: thunk(), .26),
       'paper': (lambda e: paper(), .30), 'slide': (lambda e: slide(), .09), 'snap': (lambda e: snapf(), .12),
       'knife': (lambda e: knife(), .24), 'thump': (lambda e: thump(), .5), 'tick': (lambda e: tick(), .10),
       'bell': (lambda e: glock(88, 1), .22), 'rule': (lambda e: slide(1, .5), .06), 'pen': (lambda e: pen(e['d']), .07)}
fol = np.zeros((N, 2))
for e in ev:
    if e['type'] not in FOL: continue
    fn, gain = FOL[e['type']]; x = fn(e).astype(np.float64); at = e['t']
    if e['type'] == 'knife': at -= len(x) / SR - .1      # the snick lands on the beat
    add(fol, x, max(0, at), gain * e.get('g', 1), pan=float(rng.uniform(-.25, .25)))
# room tone: quiet paper room
room = lp(np.cumsum(rng.standard_normal(N)) * .002, 400); room = hp(room, 30); room = norm(room, .012)
fol += np.stack([room, np.roll(room, 777)], 1)

# ---------------- voice ----------------
lines = json.load(open(os.path.join(HERE, 'lines.json')))
vo = np.zeros((N, 2)); vad = np.zeros(N)
for L in lines:
    y, sr = sf.read(os.path.join(HERE, 'voice', L['id'] + '.wav'))
    if y.ndim > 1: y = y.mean(1)
    y = resample_poly(y, SR, sr); y = hp(y, 90); y = sfx.compress(y / (np.abs(y).max() + 1e-9), thr=.3, ratio=3, att=.003, rel=.1)
    y = norm(y, .9); t0 = TL['lines'][L['id']]
    add(vo, y, t0, .74); s = int(t0 * SR); vad[s:s + len(y)] = 1
vad = maximum_filter1d(vad, size=int(.16 * SR)); vad = uniform_filter1d(vad, size=int(.25 * SR))
duck = 1 - .68 * vad

mus = mus * fade[:, None]
mus = mus / (np.abs(mus).max() + 1e-9) * .8
mus = mus * duck[:, None] * .70
mix = mus + vo + fol
for c in range(2): mix[:, c] = sfx.limit(mix[:, c], .95)
assert np.isfinite(mix).all()
os.makedirs(os.path.join(HERE, 'out'), exist_ok=True)
sf.write(os.path.join(HERE, 'out', 'mix.wav'), mix.astype(np.float32), SR, subtype='FLOAT')
db = lambda x: 20 * np.log10(np.sqrt(np.mean(x ** 2)) + 1e-9)
print('peak %.2f dBFS' % (20 * np.log10(np.abs(mix).max())))
for L in lines:
    s = int(TL['lines'][L['id']] * SR); e_ = s + int(sf.info(os.path.join(HERE, 'voice', L['id'] + '.wav')).duration * SR)
    print(f"{L['id']} voice {db(vo[s:e_]):6.1f}  music {db(mus[s:e_]):6.1f}  diff {db(vo[s:e_]) - db(mus[s:e_]):5.1f}")
lo = lp(mix[:, 0], 120); print('low end (20-120 Hz) vs full: %.1f dB' % (db(lo) - db(mix[:, 0])))
