"""lines.json + timeline.json + voice/dur.json → cues.json (same hold rule as main.js: ≥ max(1.8 s, speech + 0.6 s))"""
import json, os, sys
H = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
L = json.load(open(f'{H}/lines.json')); TL = json.load(open(f'{H}/timeline.json')); D = json.load(open(f'{H}/voice/dur.json'))
cues = []
for i, l in enumerate(L):
    t0 = TL['lines'][l['id']]; nxt = TL['lines'][L[i + 1]['id']] if i + 1 < len(L) else TL['dur']
    t1 = 49.5 if l['id'] == 'l8' else min(max(t0 + 1.8, t0 + D[l['id']] + .6), nxt - .1)
    assert t1 - t0 >= max(1.8, D[l['id']] + .6) - 1e-6, l['id']
    cues.append({'t0': t0, 't1': round(t1, 3), 'text': l['text']})
json.dump(cues, open(f'{H}/cues.json', 'w'), indent=1, ensure_ascii=False)
