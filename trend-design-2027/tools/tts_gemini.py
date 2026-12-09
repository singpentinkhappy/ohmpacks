"""Indonesian VO with Google AI Studio (Gemini TTS).
usage: GEMINI_API_KEY=... python tools/tts_gemini.py lines.json voice/ [--model gemini-3.8-flash-tts] [--voice Kore]
The key is read from the environment only (never written to disk). Writes <id>.wav (24 kHz mono, silence trimmed),
dur.json, and words.json: word timings estimated from the audio (pauses split the line into phrases at its punctuation,
words inside a phrase share its voiced time by vowel count; no speech-to-text model is needed)."""
import sys, os, io, re, json, base64, hashlib, argparse, urllib.request
import numpy as np, soundfile as sf
SR = 24000
STYLE = ''

def tts(text, model, voice, key):
    body = {'contents': [{'parts': [{'text': STYLE + text}]}],
            'generationConfig': {'responseModalities': ['AUDIO'],
                                 'speechConfig': {'voiceConfig': {'prebuiltVoiceConfig': {'voiceName': voice}}}}}
    req = urllib.request.Request(f'https://generativelanguage.googleapis.com/v1beta/models/{model}:generateContent',
                                 data=json.dumps(body).encode(), headers={'Content-Type': 'application/json', 'x-goog-api-key': key})
    with urllib.request.urlopen(req, timeout=180) as r: d = json.load(r)
    part = d['candidates'][0]['content']['parts'][0]['inlineData']
    pcm = np.frombuffer(base64.b64decode(part['data']), dtype='<i2').astype(np.float32) / 32768
    m = re.search(r'rate=(\d+)', part.get('mimeType', '')); return pcm, int(m.group(1)) if m else SR

def vowels(w): return max(1, len(re.findall(r'[aiueo]', w.lower())) + (2 if re.search(r'\d', w) else 0))

def align(y, sr, say):
    """words share the voiced time only (pauses ≥ 0.12 s skipped), in proportion to their vowel count"""
    hop = int(.01 * sr); e = np.array([np.sqrt(np.mean(y[i:i + hop] ** 2)) for i in range(0, len(y) - hop, hop)])
    on = e > max(e.max() * .06, 1e-4); runs, i = [], 0
    while i < len(on):
        if on[i]:
            j = i
            while j < len(on) and on[j:j + 12].any(): j += 1
            runs.append((i * .01, j * .01)); i = j
        else: i += 1
    total = sum(b - a for a, b in runs)
    def at(f):   # fraction of voiced time → seconds
        v = f * total
        for a, b in runs:
            if v <= b - a: return a + v
            v -= b - a
        return runs[-1][1]
    words = say.split(); wts = [vowels(w) for w in words]; tot = sum(wts); c, out = 0, []
    for w, k in zip(words, wts):
        out.append({'w': w, 't0': round(at(c / tot), 3), 't1': round(at((c + k) / tot), 3)}); c += k
    return out

def main():
    ap = argparse.ArgumentParser(); ap.add_argument('lines'); ap.add_argument('out')
    ap.add_argument('--model', default='gemini-3.8-flash-tts'); ap.add_argument('--voice', default='Kore')
    a = ap.parse_args(); key = os.environ.get('GEMINI_API_KEY') or sys.exit('set GEMINI_API_KEY')
    os.makedirs(os.path.join(a.out, '.cache'), exist_ok=True)
    lines = json.load(open(a.lines, encoding='utf-8')); dur, allw = {}, {}
    for L in lines:
        say = L.get('say', L['text']); h = hashlib.sha1(json.dumps([a.model, a.voice, STYLE, say]).encode()).hexdigest()[:16]
        cache = os.path.join(a.out, '.cache', f'g_{h}.wav')
        if not os.path.exists(cache):
            import time
            for attempt in range(6):
                try: y, sr = tts(say, a.model, a.voice, key); break
                except Exception as e:
                    code = getattr(e, 'code', None)
                    print('retry', L['id'], type(e).__name__, code, file=sys.stderr)
                    if attempt == 5: sys.exit(2)
                    time.sleep(35 if code == 429 else 5)
            sf.write(cache, y, sr)
        y, sr = sf.read(cache, dtype='float32')
        nz = np.where(np.abs(y) > np.abs(y).max() * .02)[0]
        y = y[max(0, nz[0] - int(.03 * sr)): nz[-1] + int(.12 * sr)]
        sf.write(os.path.join(a.out, L['id'] + '.wav'), y, sr); dur[L['id']] = round(len(y) / sr, 3)
        allw[L['id']] = align(y, sr, say)
        print(L['id'], dur[L['id']], ' '.join(f"{w['w']}@{w['t0']}" for w in allw[L['id']]))
    json.dump(dur, open(os.path.join(a.out, 'dur.json'), 'w'), indent=1)
    json.dump(allw, open(os.path.join(a.out, 'words.json'), 'w'), indent=1, ensure_ascii=False)

if __name__ == '__main__': main()
