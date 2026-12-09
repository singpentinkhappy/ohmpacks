"""Indonesian VO with edge-tts (id-ID neural voice), through the session's HTTPS proxy when one is set.
usage: python tools/tts_id.py lines.json voice/ [--voice id-ID-GadisNeural] [--rate +0%]
Writes <id>.wav (24 kHz mono, silence trimmed), dur.json, and words.json (word timings from the service's WordBoundary events,
shifted by the trimmed lead-in)."""
import sys, os, io, json, asyncio, subprocess, argparse, hashlib
import numpy as np, soundfile as sf
SR = 24000

async def synth(text, voice, rate, mp3):
    import edge_tts
    proxy = os.environ.get('HTTPS_PROXY') or os.environ.get('https_proxy') or None
    c = edge_tts.Communicate(text, voice, rate=rate, boundary='WordBoundary', proxy=proxy)
    words = []
    with open(mp3 + '.part', 'wb') as f:
        async for ch in c.stream():
            if ch['type'] == 'audio': f.write(ch['data'])
            elif ch['type'] == 'WordBoundary':
                words.append({'w': ch['text'], 't0': ch['offset'] / 1e7, 't1': (ch['offset'] + ch['duration']) / 1e7})
    os.replace(mp3 + '.part', mp3)
    return words

def main():
    ap = argparse.ArgumentParser(); ap.add_argument('lines'); ap.add_argument('out')
    ap.add_argument('--voice', default='id-ID-GadisNeural'); ap.add_argument('--rate', default='+0%')
    a = ap.parse_args(); os.makedirs(os.path.join(a.out, '.cache'), exist_ok=True)
    lines = json.load(open(a.lines, encoding='utf-8')); dur, allw = {}, {}
    for L in lines:
        voice, rate, say = L.get('voice', a.voice), L.get('rate', a.rate), L.get('say', L['text'])
        key = hashlib.sha1(json.dumps([voice, rate, say]).encode()).hexdigest()[:16]
        mp3 = os.path.join(a.out, '.cache', key + '.mp3'); wj = mp3 + '.words.json'
        if not (os.path.exists(mp3) and os.path.exists(wj)):
            for attempt in range(3):
                try: words = asyncio.run(synth(say, voice, rate, mp3)); break
                except Exception as e:
                    print('retry', L['id'], type(e).__name__, str(e)[:120], file=sys.stderr)
                    if attempt == 2: sys.exit(2)
            json.dump(words, open(wj, 'w'))
        words = json.load(open(wj))
        r = subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', '-i', mp3, '-ar', str(SR), '-ac', '1', '-f', 'wav', '-'], capture_output=True, check=True)
        y, sr = sf.read(io.BytesIO(r.stdout), dtype='float32')
        nz = np.where(np.abs(y) > np.abs(y).max() * .02)[0]
        s0 = max(0, nz[0] - int(.03 * sr)); y = y[s0: nz[-1] + int(.10 * sr)]
        off = s0 / sr
        allw[L['id']] = [{'w': w['w'], 't0': round(max(0, w['t0'] - off), 3), 't1': round(max(0, w['t1'] - off), 3)} for w in words]
        sf.write(os.path.join(a.out, L['id'] + '.wav'), y, sr); dur[L['id']] = round(len(y) / sr, 3)
        print(L['id'], dur[L['id']], len(words), 'words')
    json.dump(dur, open(os.path.join(a.out, 'dur.json'), 'w'), indent=1)
    json.dump(allw, open(os.path.join(a.out, 'words.json'), 'w'), indent=1, ensure_ascii=False)

if __name__ == '__main__': main()
