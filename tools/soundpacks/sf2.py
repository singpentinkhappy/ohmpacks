"""Minimal SoundFont 2 reader: presets -> instrument zones -> samples.

Only what the sound pack builder needs: for one preset, every sample zone with
its key and velocity range, root key, fine tune, loop points and the sample
data (mono, int16). Generators are resolved instrument-zone over preset-zone
the way SoundFont players do for ranges (intersection) and root/tune
(instrument level, plus preset-level coarse/fine offsets).
"""

import struct

import numpy as np

GEN_KEYRANGE, GEN_VELRANGE = 43, 44
GEN_INSTRUMENT, GEN_SAMPLEID = 41, 53
GEN_OVERRIDINGROOT, GEN_COARSE, GEN_FINE = 58, 51, 52
GEN_SAMPLEMODES = 54
GEN_START_OFS, GEN_END_OFS, GEN_LOOPSTART_OFS, GEN_LOOPEND_OFS = 0, 1, 2, 3
GEN_START_COARSE, GEN_END_COARSE, GEN_LOOPSTART_COARSE, GEN_LOOPEND_COARSE = 4, 12, 45, 50
GEN_ATTENUATION = 48


def _chunks(data, start, end):
    pos = start
    while pos + 8 <= end:
        cid = data[pos:pos + 4].decode("latin-1")
        size = struct.unpack("<I", data[pos + 4:pos + 8])[0]
        yield cid, pos + 8, size
        pos += 8 + size + (size & 1)


class SoundFont:
    def __init__(self, path):
        with open(path, "rb") as f:
            data = f.read()
        assert data[:4] == b"RIFF" and data[8:12] == b"sfbk"
        self.smpl = None
        pdta = {}
        for cid, pos, size in _chunks(data, 12, len(data)):
            if cid != "LIST":
                continue
            kind = data[pos:pos + 4].decode()
            for sid, spos, ssize in _chunks(data, pos + 4, pos + size):
                if kind == "sdta" and sid == "smpl":
                    self.smpl = np.frombuffer(data, dtype="<i2", count=ssize // 2, offset=spos)
                elif kind == "pdta":
                    pdta[sid] = data[spos:spos + ssize]
        self.phdr = [struct.unpack("<20sHHHIII", pdta["phdr"][i:i + 38]) for i in range(0, len(pdta["phdr"]), 38)]
        self.pbag = [struct.unpack("<HH", pdta["pbag"][i:i + 4]) for i in range(0, len(pdta["pbag"]), 4)]
        self.pgen = [struct.unpack("<HH", pdta["pgen"][i:i + 4]) for i in range(0, len(pdta["pgen"]), 4)]
        self.inst = [struct.unpack("<20sH", pdta["inst"][i:i + 22]) for i in range(0, len(pdta["inst"]), 22)]
        self.ibag = [struct.unpack("<HH", pdta["ibag"][i:i + 4]) for i in range(0, len(pdta["ibag"]), 4)]
        self.igen = [struct.unpack("<HH", pdta["igen"][i:i + 4]) for i in range(0, len(pdta["igen"]), 4)]
        self.shdr = [struct.unpack("<20sIIIIIBbHH", pdta["shdr"][i:i + 46]) for i in range(0, len(pdta["shdr"]), 46)]

    @staticmethod
    def _name(raw):
        return raw.split(b"\0")[0].decode("latin-1").strip()

    def presets(self):
        """[(bank, program, name)]"""
        return [(p[2], p[1], self._name(p[0])) for p in self.phdr[:-1]]

    def _zones(self, bags, gens, first, last):
        out = []
        for b in range(first, last):
            g0, g1 = bags[b][0], bags[b + 1][0]
            gd = {}
            for oper, amount in gens[g0:g1]:
                gd[oper] = amount
            out.append(gd)
        return out

    @staticmethod
    def _range(amount, default=(0, 127)):
        if amount is None:
            return default
        return amount & 0xFF, (amount >> 8) & 0xFF

    @staticmethod
    def _signed(v):
        return v - 65536 if v is not None and v >= 32768 else v

    def preset_zones(self, bank, program):
        idx = next(i for i, p in enumerate(self.phdr[:-1]) if p[2] == bank and p[1] == program)
        pz = self._zones(self.pbag, self.pgen, self.phdr[idx][3], self.phdr[idx + 1][3])
        pglobal = pz[0] if pz and GEN_INSTRUMENT not in pz[0] else {}
        result = []
        for z in pz:
            if GEN_INSTRUMENT not in z:
                continue
            pk = self._range(z.get(GEN_KEYRANGE, pglobal.get(GEN_KEYRANGE)))
            pv = self._range(z.get(GEN_VELRANGE, pglobal.get(GEN_VELRANGE)))
            pcoarse = self._signed(z.get(GEN_COARSE, pglobal.get(GEN_COARSE, 0)))
            pfine = self._signed(z.get(GEN_FINE, pglobal.get(GEN_FINE, 0)))
            ii = z[GEN_INSTRUMENT]
            iz = self._zones(self.ibag, self.igen, self.inst[ii][1], self.inst[ii + 1][1])
            iglobal = iz[0] if iz and GEN_SAMPLEID not in iz[0] else {}
            for s in iz:
                if GEN_SAMPLEID not in s:
                    continue
                g = dict(iglobal)
                g.update(s)
                ik = self._range(g.get(GEN_KEYRANGE))
                iv = self._range(g.get(GEN_VELRANGE))
                lo, hi = max(pk[0], ik[0]), min(pk[1], ik[1])
                vlo, vhi = max(pv[0], iv[0]), min(pv[1], iv[1])
                if lo > hi or vlo > vhi:
                    continue
                sh = self.shdr[g[GEN_SAMPLEID]]
                name, start, end, ls, le, rate, orig, corr, link, stype = sh
                sig = self._signed
                start += sig(g.get(GEN_START_OFS, 0)) + 32768 * sig(g.get(GEN_START_COARSE, 0))
                end += sig(g.get(GEN_END_OFS, 0)) + 32768 * sig(g.get(GEN_END_COARSE, 0))
                ls += sig(g.get(GEN_LOOPSTART_OFS, 0)) + 32768 * sig(g.get(GEN_LOOPSTART_COARSE, 0))
                le += sig(g.get(GEN_LOOPEND_OFS, 0)) + 32768 * sig(g.get(GEN_LOOPEND_COARSE, 0))
                root = g.get(GEN_OVERRIDINGROOT)
                root = orig if root is None or root > 127 else root
                coarse = sig(g.get(GEN_COARSE, 0)) + pcoarse
                fine = sig(g.get(GEN_FINE, 0)) + pfine
                loops = (g.get(GEN_SAMPLEMODES, 0) & 1) == 1
                result.append({
                    "sample": self._name(name), "stype": stype, "lo": lo, "hi": hi, "loVel": max(1, vlo), "hiVel": vhi,
                    # Pitch: the sample sounds at root when played at root; coarse/fine shift the played pitch.
                    "root": root - coarse - (fine + corr) / 100.0,
                    "rate": rate,
                    "data": self.smpl[start:end].astype(np.float32) / 32768.0,
                    "loop": (ls - start, le - start) if loops and le > ls else None,
                    "atten": (g.get(GEN_ATTENUATION, 0) or 0) / 10.0,
                })
        return result
