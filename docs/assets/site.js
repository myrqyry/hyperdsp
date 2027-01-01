(() => {
  'use strict';

  const reducedMotion = window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  const root = document.documentElement;

  /* ---------------- Theme Toggle ---------------- */
  const toggle = document.querySelector('.theme-toggle');
  const media = window.matchMedia('(prefers-color-scheme: light)');
  const stored = localStorage.getItem('hyperdsp-theme');

  const applyTheme = (theme) => {
    const light = theme === 'light';
    root.dataset.euiTheme = light ? 'light' : 'dark';
    toggle?.setAttribute('aria-pressed', String(light));
    toggle?.setAttribute('aria-label', light ? 'Switch to dark theme' : 'Switch to light theme');
    document.querySelector('meta[name="theme-color"]')?.setAttribute('content', light ? '#edf2f6' : '#11171f');
  };

  applyTheme(stored || (media.matches ? 'light' : 'dark'));
  toggle?.addEventListener('click', () => {
    const next = root.dataset.euiTheme === 'light' ? 'dark' : 'light';
    localStorage.setItem('hyperdsp-theme', next);
    applyTheme(next);
  });
  if (!stored) {
    media.addEventListener('change', (e) => applyTheme(e.matches ? 'light' : 'dark'));
  }

  /* ---------------- Scroll Reveal ---------------- */
  const revealTargets = document.querySelectorAll('[data-reveal]');
  if (!('IntersectionObserver' in window) || reducedMotion) {
    revealTargets.forEach((el) => el.classList.add('is-visible'));
  } else {
    const obs = new IntersectionObserver((entries) => {
      entries.forEach((entry) => {
        if (!entry.isIntersecting) return;
        entry.target.classList.add('is-visible');
        obs.unobserve(entry.target);
      });
    }, { threshold: 0.1 });
    revealTargets.forEach((el) => obs.observe(el));
  }

  /* ---------------- Palette Helper ---------------- */
  const getColors = () => {
    const s = getComputedStyle(root);
    return {
      cyan: s.getPropertyValue('--site-cyan').trim() || '#4ee0c6',
      violet: s.getPropertyValue('--site-violet').trim() || '#9b8cff',
      amber: s.getPropertyValue('--site-amber').trim() || '#ffb454',
      line: s.getPropertyValue('--eui-line').trim() || '#263445',
      muted: s.getPropertyValue('--eui-muted').trim() || '#9eb0c2',
      inset: s.getPropertyValue('--eui-surface-inset').trim() || '#090e14',
      text: s.getPropertyValue('--eui-text').trim() || '#eef4f8',
    };
  };

  /* ---------------- Web Audio Helper (User-Gesture Gated) ---------------- */
  let audioCtx = null;
  const ensureAudio = () => {
    if (!audioCtx) {
      const AC = window.AudioContext || window.webkitAudioContext;
      if (!AC) return null;
      audioCtx = new AC();
    }
    if (audioCtx.state === 'suspended') audioCtx.resume();
    return audioCtx;
  };

  /* ---------------- Shared Animation Clock ---------------- */
  let t = 0;
  let lastTs = performance.now();

  /* ---------------- 1. Hero Scope ---------------- */
  const heroCanvas = document.getElementById('hero-scope');
  const heroCtx = heroCanvas?.getContext('2d');

  const drawHero = (phase) => {
    if (!heroCtx || !heroCanvas) return;
    const w = heroCanvas.width;
    const h = heroCanvas.height;
    const c = getColors();
    heroCtx.clearRect(0, 0, w, h);

    // Subtle grid
    heroCtx.strokeStyle = c.line;
    heroCtx.lineWidth = 1;
    heroCtx.globalAlpha = 0.45;
    for (let x = 0; x < w; x += 68) {
      heroCtx.beginPath(); heroCtx.moveTo(x, 0); heroCtx.lineTo(x, h); heroCtx.stroke();
    }
    for (let y = 0; y < h; y += 46) {
      heroCtx.beginPath(); heroCtx.moveTo(0, y); heroCtx.lineTo(w, y); heroCtx.stroke();
    }
    heroCtx.globalAlpha = 1;

    // Background spectrum bars
    const bars = 40;
    for (let i = 0; i < bars; i++) {
      const env = Math.sin((i / bars) * Math.PI);
      const val = (0.28 + 0.52 * Math.abs(Math.sin(phase * 1.4 + i * 0.35))) * env;
      const bh = val * (h * 0.52);
      const bx = (i / bars) * w + 3;
      const bw = w / bars - 6;
      heroCtx.fillStyle = c.violet;
      heroCtx.globalAlpha = 0.18;
      heroCtx.fillRect(bx, h - bh, bw, bh);
    }
    heroCtx.globalAlpha = 1;

    // Gradient waveform
    const grad = heroCtx.createLinearGradient(0, 0, w, 0);
    grad.addColorStop(0, c.cyan);
    grad.addColorStop(0.55, c.violet);
    grad.addColorStop(1, c.amber);

    heroCtx.beginPath();
    heroCtx.lineWidth = 3;
    heroCtx.strokeStyle = grad;
    for (let x = 0; x <= w; x += 3) {
      const u = x / w;
      const win = Math.sin(u * Math.PI);
      const y = h / 2 + win * (
        Math.sin(u * 14 + phase * 2.2) * 46 +
        Math.sin(u * 29 - phase * 1.5) * 18 +
        Math.cos(u * 7 + phase * 0.9) * 14
      );
      if (x === 0) heroCtx.moveTo(x, y);
      else heroCtx.lineTo(x, y);
    }
    heroCtx.stroke();
  };

  /* ---------------- 2. Interactive Graph Lab ---------------- */
  const NODE_MODES = {
    vocoder: {
      kind: 'VOCODER', name: '16-Band Saw', meta: 'YIN track · native',
      title: 'Vocoder (16-Band)',
      desc: '4–32 filterbank bands with saw, pulse, triangle, or noise carriers, YIN pitch tracking, harmony voicing, and consonant blend.',
      latency: 0, harmonics: 1.8, freq: 220, type: 'sawtooth',
    },
    retrospace: {
      kind: 'RETRO SPACE', name: 'SC-55 Hall 2', meta: 'EmuSC · 32 kHz',
      title: 'Retro Space (SC-55)',
      desc: 'EmuSC-derived reverb and chorus running at native 32 kHz with sinc resampling for other rates and 8 ms character fades.',
      latency: 12, harmonics: 0.9, freq: 293.66, type: 'triangle',
    },
    convolution: {
      kind: 'CONVOLUTION', name: 'True Stereo IR', meta: 'FFT 128/1024',
      title: 'Convolution (Partitioned FFT)',
      desc: 'Zero-artifact partitioned FFT impulse response loader (PCM16/24/32 or float32, up to 4 s) with pre-delay and crossfade.',
      latency: 128, harmonics: 0.65, freq: 246.94, type: 'sine',
    },
    faust: {
      kind: 'FAUST DSP', name: 'Trusted Script', meta: 'libfaust 2.x',
      title: 'Faust DSP (Explicit Trust)',
      desc: 'Dynamic libfaust 2.x interpreter running local .dsp scripts (≤256 KiB, ≤64 controls) behind explicit per-node trust opt-in.',
      latency: 0, harmonics: 2.3, freq: 329.63, type: 'square',
    },
    csound: {
      kind: 'CSOUND', name: 'Cabbage / CSD', meta: 'Csound 6 · ksmps',
      title: 'Csound / Cabbage (Explicit Trust)',
      desc: 'Double-precision Csound 6 host for local .csd instruments and effects (ksmps 1–256, Cabbage 3 JSON metadata, explicit trust).',
      latency: 64, harmonics: 1.4, freq: 196.0, type: 'triangle',
    },
    lv2: {
      kind: 'LV2 HOST', name: 'Qualified LV2', meta: 'HDLV2S1 state',
      title: 'Qualified LV2 Node',
      desc: 'Linux LV2 hosting gated by 16,384-frame PCM qualification, max 16,384-sample latency, and 24 KiB POD scalar state.',
      latency: 256, harmonics: 1.1, freq: 261.63, type: 'sawtooth',
    },
  };

  let featuredMode = 'vocoder';
  let scopeMode = 'wave';
  const nodeActive = { color: true, featured: true, dynamics: true };
  let graphAudioNodes = null;

  const updateGraphUI = () => {
    const m = NODE_MODES[featuredMode];
    document.getElementById('featured-node-kind').textContent = m.kind;
    document.getElementById('featured-node-name').textContent = m.name;
    document.getElementById('featured-node-meta').textContent = m.meta;
    document.getElementById('node-detail-title').textContent = m.title;
    document.getElementById('node-detail-desc').textContent = m.desc;

    const latency = (nodeActive.color ? 24 : 0) + (nodeActive.featured ? m.latency : 0);
    document.getElementById('latency-value').textContent = String(latency);
    const activeCount = Object.values(nodeActive).filter(Boolean).length;
    document.getElementById('active-count').textContent = `${activeCount} / 3`;

    if (graphAudioNodes) {
      graphAudioNodes.osc.type = m.type;
      graphAudioNodes.osc.frequency.setTargetAtTime(m.freq, audioCtx.currentTime, 0.04);
      const gainVal = activeCount === 0 ? 0.015 : 0.045;
      graphAudioNodes.gain.gain.setTargetAtTime(gainVal, audioCtx.currentTime, 0.05);
      const cutoff = nodeActive.color ? 1800 : 4200;
      graphAudioNodes.filter.frequency.setTargetAtTime(cutoff, audioCtx.currentTime, 0.05);
    }
  };

  document.querySelectorAll('[data-node-mode]').forEach((btn) => {
    btn.addEventListener('click', () => {
      document.querySelectorAll('[data-node-mode]').forEach((b) => {
        b.classList.remove('is-active');
        b.setAttribute('aria-selected', 'false');
      });
      btn.classList.add('is-active');
      btn.setAttribute('aria-selected', 'true');
      featuredMode = btn.dataset.nodeMode;
      updateGraphUI();
    });
  });

  document.querySelectorAll('[data-scope-mode]').forEach((btn) => {
    btn.addEventListener('click', () => {
      document.querySelectorAll('[data-scope-mode]').forEach((b) => b.classList.remove('is-active'));
      btn.classList.add('is-active');
      scopeMode = btn.dataset.scopeMode;
      const labels = { wave: 'WAVEFORM', spectrum: 'SPECTRUM', vector: 'VECTORSCOPE' };
      document.getElementById('scope-label').textContent = labels[scopeMode] || 'WAVEFORM';
    });
  });

  document.querySelectorAll('.dag-node[data-dag]').forEach((btn) => {
    const key = btn.dataset.dag;
    if (!Object.prototype.hasOwnProperty.call(nodeActive, key)) return;
    btn.addEventListener('click', () => {
      nodeActive[key] = !nodeActive[key];
      btn.classList.toggle('is-bypassed', !nodeActive[key]);
      btn.classList.toggle('is-active', nodeActive[key]);
      btn.setAttribute('aria-pressed', String(nodeActive[key]));
      updateGraphUI();
    });
  });

  const graphAudioBtn = document.getElementById('graph-audio-btn');
  graphAudioBtn?.addEventListener('click', () => {
    if (graphAudioNodes) {
      graphAudioNodes.osc.stop();
      graphAudioNodes.osc.disconnect();
      graphAudioNodes = null;
      graphAudioBtn.setAttribute('aria-pressed', 'false');
      graphAudioBtn.textContent = '♪ Audition Tone';
      return;
    }
    const ctx = ensureAudio();
    if (!ctx) return;
    const m = NODE_MODES[featuredMode];
    const osc = ctx.createOscillator();
    const filter = ctx.createBiquadFilter();
    const gain = ctx.createGain();
    osc.type = m.type;
    osc.frequency.value = m.freq;
    filter.type = 'lowpass';
    filter.frequency.value = nodeActive.color ? 1800 : 4200;
    gain.gain.value = 0.04;
    osc.connect(filter);
    filter.connect(gain);
    gain.connect(ctx.destination);
    osc.start();
    graphAudioNodes = { osc, filter, gain };
    graphAudioBtn.setAttribute('aria-pressed', 'true');
    graphAudioBtn.textContent = '■ Stop Audition';
  });

  const graphCanvas = document.getElementById('graph-canvas');
  const graphCtx = graphCanvas?.getContext('2d');
  const monitorCanvas = document.getElementById('monitor-canvas');
  const monitorCtx = monitorCanvas?.getContext('2d');

  const drawGraph = (phase) => {
    if (!graphCtx || !graphCanvas) return;
    const w = graphCanvas.width;
    const h = graphCanvas.height;
    const c = getColors();
    graphCtx.clearRect(0, 0, w, h);

    const pIn = [w * 0.12, h * 0.5];
    const pTop = [w * 0.40, h * 0.28];
    const pBot = [w * 0.40, h * 0.72];
    const pMid = [w * 0.66, h * 0.5];
    const pOut = [w * 0.89, h * 0.5];

    const edges = [
      { a: pIn, b: pTop, on: nodeActive.color, color: c.cyan },
      { a: pIn, b: pBot, on: nodeActive.featured, color: c.violet },
      { a: pTop, b: pMid, on: nodeActive.color, color: c.cyan },
      { a: pBot, b: pMid, on: nodeActive.featured, color: c.violet },
      { a: pMid, b: pOut, on: nodeActive.dynamics, color: c.amber },
    ];

    edges.forEach((e, idx) => {
      const mx = (e.a[0] + e.b[0]) / 2;
      graphCtx.beginPath();
      graphCtx.moveTo(e.a[0], e.a[1]);
      graphCtx.bezierCurveTo(mx, e.a[1], mx, e.b[1], e.b[0], e.b[1]);
      graphCtx.strokeStyle = e.on ? e.color : c.line;
      graphCtx.globalAlpha = e.on ? 0.68 : 0.35;
      graphCtx.lineWidth = e.on ? 2.5 : 1.5;
      if (!e.on) graphCtx.setLineDash([5, 5]);
      else graphCtx.setLineDash([]);
      graphCtx.stroke();
      graphCtx.setLineDash([]);
      graphCtx.globalAlpha = 1;

      if (e.on) {
        const u = (phase * 0.45 + idx * 0.21) % 1;
        const iu = 1 - u;
        const px = iu * iu * iu * e.a[0] + 3 * iu * iu * u * mx + 3 * iu * u * u * mx + u * u * u * e.b[0];
        const py = iu * iu * iu * e.a[1] + 3 * iu * iu * u * e.a[1] + 3 * iu * u * u * e.b[1] + u * u * u * e.b[1];
        graphCtx.beginPath();
        graphCtx.arc(px, py, 4.5, 0, Math.PI * 2);
        graphCtx.fillStyle = e.color;
        graphCtx.fill();
      }
    });
  };

  const drawMonitor = (phase) => {
    if (!monitorCtx || !monitorCanvas) return;
    const w = monitorCanvas.width;
    const h = monitorCanvas.height;
    const c = getColors();
    const m = NODE_MODES[featuredMode];
    const gain = (nodeActive.color ? 0.35 : 0.15) + (nodeActive.featured ? 0.45 : 0.1) + (nodeActive.dynamics ? 0.2 : 0.05);
    monitorCtx.clearRect(0, 0, w, h);

    if (scopeMode === 'wave') {
      monitorCtx.beginPath();
      monitorCtx.strokeStyle = c.cyan;
      monitorCtx.lineWidth = 2.2;
      for (let x = 0; x <= w; x += 2) {
        const u = x / w;
        const y = h / 2 + Math.sin(u * 12 * m.harmonics + phase * 3.2) * (h * 0.28 * gain)
          + (nodeActive.color ? Math.sin(u * 26 - phase * 2.1) * (h * 0.08 * gain) : 0);
        if (x === 0) monitorCtx.moveTo(x, y);
        else monitorCtx.lineTo(x, y);
      }
      monitorCtx.stroke();
    } else if (scopeMode === 'spectrum') {
      const bins = 28;
      for (let i = 0; i < bins; i++) {
        const u = i / bins;
        const peak = Math.exp(-Math.pow((u - 0.28 * m.harmonics * 0.5) * 3.6, 2));
        const val = (0.12 + 0.78 * peak * Math.abs(Math.sin(phase * 2.4 + i * 0.5))) * gain;
        const bh = Math.min(h - 16, val * (h - 20));
        const bx = (i / bins) * w + 2;
        monitorCtx.fillStyle = i % 3 === 0 ? c.amber : (i % 2 === 0 ? c.violet : c.cyan);
        monitorCtx.fillRect(bx, h - bh, w / bins - 4, bh);
      }
    } else {
      monitorCtx.strokeStyle = c.violet;
      monitorCtx.lineWidth = 2;
      monitorCtx.beginPath();
      for (let i = 0; i <= 140; i++) {
        const a = (i / 140) * Math.PI * 2;
        const x = w / 2 + Math.sin(a * 2 + phase * 2) * (h * 0.34 * gain);
        const y = h / 2 + Math.cos(a * 3 - phase * 1.4) * (h * 0.34 * gain);
        if (i === 0) monitorCtx.moveTo(x, y);
        else monitorCtx.lineTo(x, y);
      }
      monitorCtx.stroke();
    }
  };

  /* ---------------- 3. Chip Lab & Retro Speech ---------------- */
  const CHIPS = {
    ym2612: { title: 'YM2612 (OPN2)', desc: 'FM synthesis with 4 operators per channel, 8 algorithms, and direct .opm/.tfi/.vgi/.vgm/.vgz patch extraction.', notes: [220, 261.6, 329.6, 440], type: 'sawtooth' },
    sid: { title: 'SID 6581 / 8580', desc: 'PAL/NTSC 3-voice synthesis with resonant multimode filter, ring mod, and custom ADSR shaping.', notes: [196, 246.9, 293.7, 392], type: 'triangle' },
    sn76489: { title: 'SN76489 PSG', desc: '3 square-wave tone generators plus programmable periodic/white noise channel.', notes: [261.6, 329.6, 392, 523.3], type: 'square' },
    nes: { title: 'NES (2A03 APU)', desc: 'Dual pulse channels with duty control, triangle bass, LFSR noise, and chip register overrides.', notes: [293.7, 349.2, 440, 587.3], type: 'square' },
    gb: { title: 'Game Boy (DMG APU)', desc: '4-channel handheld APU supporting 32-sample custom wave RAM hex editing.', notes: [329.6, 392, 493.9, 659.3], type: 'triangle' },
    opl3: { title: 'YMF262 (OPL3)', desc: '18-channel stereo FM synthesis with 4-operator pairing and classic workstation/arcade timbres.', notes: [246.9, 311.1, 370, 493.9], type: 'sawtooth' },
  };
  let activeChip = 'ym2612';

  const stepStrip = document.getElementById('step-strip');
  const activeSteps = [0, 3, 5, 8, 10, 12, 14];
  const stepEls = [];
  if (stepStrip) {
    for (let i = 0; i < 16; i++) {
      const el = document.createElement('span');
      el.className = 'seq-step' + (activeSteps.includes(i) ? ' is-on' : '');
      stepStrip.appendChild(el);
      stepEls.push(el);
    }
  }

  document.querySelectorAll('[data-chip]').forEach((btn) => {
    btn.addEventListener('click', () => {
      document.querySelectorAll('[data-chip]').forEach((b) => b.classList.remove('is-active'));
      btn.classList.add('is-active');
      activeChip = btn.dataset.chip;
      document.getElementById('chip-readout-title').textContent = CHIPS[activeChip].title;
      document.getElementById('chip-readout-desc').textContent = CHIPS[activeChip].desc;
    });
  });

  document.getElementById('chip-play-btn')?.addEventListener('click', () => {
    const ctx = ensureAudio();
    if (!ctx) return;
    const chip = CHIPS[activeChip];
    const now = ctx.currentTime;
    chip.notes.forEach((freq, idx) => {
      const osc = ctx.createOscillator();
      const g = ctx.createGain();
      osc.type = chip.type;
      osc.frequency.setValueAtTime(freq, now + idx * 0.11);
      g.gain.setValueAtTime(0.001, now + idx * 0.11);
      g.gain.linearRampToValueAtTime(0.06, now + idx * 0.11 + 0.01);
      g.gain.exponentialRampToValueAtTime(0.001, now + idx * 0.11 + 0.14);
      osc.connect(g);
      g.connect(ctx.destination);
      osc.start(now + idx * 0.11);
      osc.stop(now + idx * 0.11 + 0.16);
    });
  });

  const SPEECH = {
    klatt80: { title: 'klatt80 · Clean-room Formant', desc: 'Cascade/parallel formant frames up to 256 frames (9 s), with pitch, rate, and breathiness controls.', f: [520, 1400, 2500] },
    sc01: { title: 'sc01_style · Analog Formants', desc: 'Built-in clean-room analog formant model up to 128 phoneme tokens with inflection and formant controls.', f: [660, 1700, 2600] },
    sp0256: { title: 'sp0256_style · 12-Pole LPC', desc: 'Built-in clean-room 12-pole LPC allophone engine with formant, bandwidth, and noise shaping.', f: [440, 1200, 2200] },
    tms5220: { title: 'tms5220_lpc · Native 8 kHz', desc: 'Built-in native TMS5220 core accepting LSB-first hex LPC streams (up to 380 frames) or text via Levinson-Durbin.', f: [380, 980, 2100] },
    kelly: { title: 'kelly_lochbaum · Waveguide', desc: 'Oral/nasal acoustic tube waveguide (10-section 20 kHz or 40-section 80 kHz internal) across 34 phones.', f: [580, 1520, 2750] },
    sam: { title: 'sam · 22.05 kHz Phonetic', desc: 'User-supplied ABI-v1 bridge supporting sing mode, phonetic input, and sequence directives.', f: [700, 1180, 2400] },
  };
  let activeSpeech = 'klatt80';

  document.querySelectorAll('[data-speech]').forEach((btn) => {
    btn.addEventListener('click', () => {
      document.querySelectorAll('[data-speech]').forEach((b) => b.classList.remove('is-active'));
      btn.classList.add('is-active');
      activeSpeech = btn.dataset.speech;
      document.getElementById('speech-readout-title').textContent = SPEECH[activeSpeech].title;
      document.getElementById('speech-readout-desc').textContent = SPEECH[activeSpeech].desc;
    });
  });

  document.getElementById('speech-play-btn')?.addEventListener('click', () => {
    const ctx = ensureAudio();
    if (!ctx) return;
    const sp = SPEECH[activeSpeech];
    const now = ctx.currentTime;
    const osc = ctx.createOscillator();
    osc.type = 'sawtooth';
    osc.frequency.setValueAtTime(118, now);
    osc.frequency.linearRampToValueAtTime(132, now + 0.25);
    osc.frequency.linearRampToValueAtTime(104, now + 0.52);

    const bp = ctx.createBiquadFilter();
    bp.type = 'bandpass';
    bp.Q.value = 6;
    bp.frequency.setValueAtTime(sp.f[0], now);
    bp.frequency.linearRampToValueAtTime(sp.f[1], now + 0.25);
    bp.frequency.linearRampToValueAtTime(sp.f[2] * 0.6, now + 0.52);

    const g = ctx.createGain();
    g.gain.setValueAtTime(0.001, now);
    g.gain.linearRampToValueAtTime(0.11, now + 0.04);
    g.gain.exponentialRampToValueAtTime(0.001, now + 0.56);

    osc.connect(bp);
    bp.connect(g);
    g.connect(ctx.destination);
    osc.start(now);
    osc.stop(now + 0.6);
  });

  const formantCanvas = document.getElementById('formant-canvas');
  const formantCtx = formantCanvas?.getContext('2d');
  const drawFormants = (phase) => {
    if (!formantCtx || !formantCanvas) return;
    const w = formantCanvas.width;
    const h = formantCanvas.height;
    const c = getColors();
    const f = SPEECH[activeSpeech].f;
    formantCtx.clearRect(0, 0, w, h);
    formantCtx.beginPath();
    formantCtx.strokeStyle = c.violet;
    formantCtx.lineWidth = 2.4;
    for (let x = 0; x <= w; x += 3) {
      const hz = (x / w) * 3200;
      const wobble = Math.sin(phase * 2.2) * 90;
      const amp =
        Math.exp(-Math.pow((hz - (f[0] + wobble * 0.5)) / 180, 2)) * 0.9 +
        Math.exp(-Math.pow((hz - (f[1] - wobble)) / 240, 2)) * 0.72 +
        Math.exp(-Math.pow((hz - (f[2] + wobble * 0.4)) / 290, 2)) * 0.5;
      const y = h - 8 - amp * (h - 20);
      if (x === 0) formantCtx.moveTo(x, y);
      else formantCtx.lineTo(x, y);
    }
    formantCtx.stroke();
  };

  /* ---------------- 4. Modulation Studio ---------------- */
  const MOD_MODES = {
    lfo: { title: 'Source 1 · LFO (Sine / Tri / Saw / Custom)', desc: '0.05–20 Hz periodic modulation with audio-rate smoothing and deterministic phase alignment.', spec: 'Target: Tape Drive' },
    formula: { title: 'Shape 4 · Custom Formula (TinyExpr)', desc: 'Compiles off the audio thread into a 256-point periodic curve clamped to [-1, 1] using p, sin, cos, tanh, etc.', spec: 'expr: sin(p*2*pi)*cos(p*6*pi)' },
    envelope: { title: 'Source 2 · Input Envelope', desc: 'Tracks incoming audio level with 1–200 ms attack and 10–2000 ms release.', spec: 'Attack 12 ms · Release 180 ms' },
    sidechain: { title: 'Source 11 · Sidechain Peak / Ring', desc: 'Weak audio capture tap with 150 ms freshness and an 8192-sample lock-free ring for Dynamics / Dynamic EQ.', spec: 'Freshness: 150 ms' },
    timeline: { title: 'Sources 13–20 · Music Intent Lanes', desc: 'Optional Beat, Accent, Vocal phrase, Chorus power, Breakdown relief, and Silence tension lanes from Timeline.', spec: '8 lanes · 100 ms freshness' },
    bridge: { title: 'Gap-Aware Modulation Bridging', desc: 'Smoothly bridges sparse upstream producer updates so controls glide cleanly without stepping or dropping out.', spec: 'Sparse dots → smooth bridge' },
  };
  let modMode = 'lfo';
  const modRate = document.getElementById('mod-rate');
  const modAmount = document.getElementById('mod-amount');
  const modDialArc = document.getElementById('mod-dial-arc');
  const modMacroPct = document.getElementById('mod-macro-pct');
  const modCanvas = document.getElementById('mod-canvas');
  const modCtx = modCanvas?.getContext('2d');

  const evalMod = (mode, x) => {
    switch (mode) {
      case 'formula': return 0.5 + 0.45 * Math.sin(x * 2) * Math.cos(x * 5);
      case 'envelope': {
        const cyc = ((x % (Math.PI * 2)) + Math.PI * 2) % (Math.PI * 2) / (Math.PI * 2);
        return cyc < 0.15 ? cyc / 0.15 : Math.exp(-(cyc - 0.15) * 4.2);
      }
      case 'sidechain': {
        const cyc = ((x * 1.4) % (Math.PI * 2) + Math.PI * 2) % (Math.PI * 2) / (Math.PI * 2);
        return 1 - Math.min(1, (cyc < 0.08 ? cyc / 0.08 : Math.exp(-(cyc - 0.08) * 5.2)) * 0.9);
      }
      case 'timeline': {
        const beat = Math.floor(x / 1.1);
        return beat % 4 === 0 ? 0.92 : beat % 2 === 0 ? 0.62 : 0.28;
      }
      case 'bridge': return 0.5 + 0.36 * Math.sin(x * 1.15) + 0.12 * Math.sin(x * 2.8);
      default: return 0.5 + 0.44 * Math.sin(x * 1.6);
    }
  };

  document.querySelectorAll('[data-mod-mode]').forEach((btn) => {
    btn.addEventListener('click', () => {
      document.querySelectorAll('[data-mod-mode]').forEach((b) => {
        b.classList.remove('is-active');
        b.setAttribute('aria-selected', 'false');
      });
      btn.classList.add('is-active');
      btn.setAttribute('aria-selected', 'true');
      modMode = btn.dataset.modMode;
      const m = MOD_MODES[modMode];
      document.getElementById('mod-source-title').textContent = m.title;
      document.getElementById('mod-source-desc').textContent = m.desc;
      document.getElementById('mod-source-spec').textContent = m.spec;
    });
  });

  const drawMod = (phase) => {
    if (!modCtx || !modCanvas) return;
    const w = modCanvas.width;
    const h = modCanvas.height;
    const c = getColors();
    const rate = parseFloat(modRate?.value || '1.2');
    const amt = parseFloat(modAmount?.value || '78') / 100;
    modCtx.clearRect(0, 0, w, h);

    // Grid
    modCtx.strokeStyle = c.line;
    modCtx.globalAlpha = 0.35;
    for (let y = 38; y < h; y += 46) {
      modCtx.beginPath(); modCtx.moveTo(0, y); modCtx.lineTo(w, y); modCtx.stroke();
    }
    modCtx.globalAlpha = 1;

    // Curve
    modCtx.beginPath();
    modCtx.strokeStyle = modMode === 'bridge' ? c.amber : c.cyan;
    modCtx.lineWidth = 3;
    for (let x = 0; x <= w; x += 3) {
      const u = (x / w) * 6.28 * rate + phase * 1.4;
      const v = 0.5 + (evalMod(modMode, u) - 0.5) * amt;
      const y = h - 22 - v * (h - 44);
      if (x === 0) modCtx.moveTo(x, y);
      else modCtx.lineTo(x, y);
    }
    modCtx.stroke();

    // Sparse producer dots for gap-aware bridging
    if (modMode === 'bridge') {
      const dots = 9;
      for (let i = 0; i <= dots; i++) {
        const x = (i / dots) * w;
        const u = (x / w) * 6.28 * rate + phase * 1.4;
        const v = 0.5 + (evalMod(modMode, u) - 0.5) * amt;
        const y = h - 22 - v * (h - 44);
        modCtx.beginPath();
        modCtx.arc(x, y, 5, 0, Math.PI * 2);
        modCtx.fillStyle = c.violet;
        modCtx.fill();
      }
    }

    const cur = 0.5 + (evalMod(modMode, 6.28 * rate + phase * 1.4) - 0.5) * amt;
    const pct = Math.round(Math.max(0, Math.min(1, cur)) * 100);
    if (modMacroPct) modMacroPct.textContent = `${pct}%`;
    if (modDialArc) modDialArc.style.strokeDashoffset = String(301.59 * (1 - pct / 100));
  };

  /* ---------------- 5. Catalog Tabs ---------------- */
  document.querySelectorAll('[data-cat]').forEach((btn) => {
    btn.addEventListener('click', () => {
      document.querySelectorAll('[data-cat]').forEach((b) => {
        b.classList.remove('is-active');
        b.setAttribute('aria-selected', 'false');
      });
      btn.classList.add('is-active');
      btn.setAttribute('aria-selected', 'true');
      const key = btn.dataset.cat;
      document.querySelectorAll('[data-cat-panel]').forEach((p) => {
        p.classList.toggle('is-active', p.dataset.catPanel === key);
      });
    });
  });

  /* ---------------- Main Loop ---------------- */
  let lastStep = -1;
  const render = (now) => {
    const dt = Math.min(0.05, (now - lastTs) / 1000);
    lastTs = now;
    if (!reducedMotion) t += dt;

    drawHero(t);
    drawGraph(t);
    drawMonitor(t);
    drawFormants(t);
    drawMod(t);

    if (stepEls.length && !reducedMotion) {
      const step = Math.floor(t * 4) % 16;
      if (step !== lastStep) {
        if (lastStep >= 0) stepEls[lastStep].classList.remove('is-playhead');
        stepEls[step].classList.add('is-playhead');
        lastStep = step;
      }
    }

    if (!reducedMotion) requestAnimationFrame(render);
  };

  updateGraphUI();
  render(performance.now());
})();
