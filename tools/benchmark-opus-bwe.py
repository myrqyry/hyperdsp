#!/usr/bin/env python3
"""Paired BWE-only objective benchmark; accepts local 48 kHz mono PCM16 WAV.
Requires NumPy and the benchmark-opus-bwe executable built against Opus 1.6.1.
No network/model downloads and no subjective quality claim.
"""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import wave
import numpy as np

def align(ref, test):
    # Find decoder lag from low-band waveform correlation, within 50 ms.
    n = min(len(ref), len(test))
    ref, test = ref[:n], test[:n]
    size = 1 << (2*n-1).bit_length()
    a = np.fft.rfft(ref, size)
    b = np.fft.rfft(test, size)
    a[np.fft.rfftfreq(size, 1/48000)>4000] = 0
    b[np.fft.rfftfreq(size, 1/48000)>4000] = 0
    c = np.fft.irfft(b*np.conj(a), size)
    lag = int(np.argmax(np.concatenate((c[-2400:], c[:2401]))))-2400
    return lag

def spectrum(x):
    length, hop = 1920, 960
    n = (len(x)-length)//hop+1
    frames = np.lib.stride_tricks.sliding_window_view(x,length)[::hop][:n]
    return abs(np.fft.rfft(frames*np.hanning(length),axis=1))**2

def score(ref, out, lag):
    start=max(48000,48000-lag)
    end=min(len(ref),len(out)-lag)
    a=spectrum(ref[start:end])
    b=spectrum(out[start+lag:end+lag])
    freq=np.fft.rfftfreq(1920,1/48000)
    # Speech-active frames only; relative spectral floor -80 dB.
    active=a.sum(axis=1)>a.sum(axis=1).max()*1e-4
    if not np.any(active):
        raise RuntimeError("No active speech windows after warmup")
    a,b=a[active],b[active]
    floor=np.maximum(a.max(axis=1,keepdims=True)*1e-8,1e-15)
    high=(freq>=8000)&(freq<=20000)
    lo=(freq>=300)&(freq<=7000)
    def db_ratio(mask):
        return float(10*np.log10((b[:,mask].sum()+1e-20)/(a[:,mask].sum()+1e-20)))
    def lsd(mask):
        diff=10*np.log10((b[:,mask]+floor)/(a[:,mask]+floor))
        return float(np.sqrt(np.mean(diff**2)))
    return {"aligned_lag_samples":lag,"active_windows":int(active.sum()),
            "high_band_energy_error_db":db_ratio(high),
            "high_band_log_spectral_error_db":lsd(high),
            "low_band_log_spectral_error_db":lsd(lo)}

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("executable",type=Path);p.add_argument("wav",type=Path)
    args=p.parse_args()
    with wave.open(str(args.wav),"rb") as w:
        if (w.getframerate(),w.getnchannels(),w.getsampwidth())!=(48000,1,2):
            p.error("Expected 48 kHz mono PCM16 WAV")
        if not 3*48000<=w.getnframes()<=60*48000:p.error("Use 3–60 seconds")
        ref=np.frombuffer(w.readframes(w.getnframes()),dtype="<i2").astype(np.float32)/32768
    if np.max(abs(ref))<.01:p.error("Input is silent")
    with tempfile.TemporaryDirectory() as tmp:
        root=Path(tmp)
        ref.tofile(root/"input.f32")
        run=subprocess.run([str(args.executable.resolve()),str(root/"input.f32"),str(root/"off.f32"),str(root/"on.f32")],check=True,capture_output=True,text=True)
        info=json.loads(run.stdout)
        off=np.fromfile(root/"off.f32",dtype=np.float32)
        on=np.fromfile(root/"on.f32",dtype=np.float32)
    if len(off)!=len(on) or np.array_equal(off,on):raise RuntimeError("BWE did not change eligible output")
    info["off"]=score(ref,off,align(ref,off))
    info["on"]=score(ref,on,align(ref,on))
    print(json.dumps(info,indent=2,allow_nan=False))
if __name__=="__main__":main()
