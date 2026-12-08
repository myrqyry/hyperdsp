AUDIO_DSP by Cloves Rodrigues, MIT (LICENSE).
https://github.com/clovesrodrigues/AUDIO_DSP
Pinned 140ab06b36baf0ea354776583f719fca78af5331.
Only transitive headers for seven pedals, ExpressionEngine, tube preamp,
power amp, and four tone stacks.
Whitespace normalized. HyperDSP uses fixed native 1x nonlinear processing;
PedalDriveCore and ChainsawMetalDSP prepare clipper/DC state at host rate
instead of the upstream hard-coded 8x. TriodeStage uses its original
transfer at host rate instead of its upstream 4x path. TriodeStage and
PentodeStage subtract their zero-input operating point before DC removal
to prevent silent-channel startup pops while retaining bias curvature.
Do not enable upstream oversampling with this native-rate adaptation.
No VST SDKs, OBS SDK, GUI, or bundled binaries imported.

Bass Finger adds four transitive headers from the same pinned revision.
The voice receives two small host-facing methods: pitch bend updates the
oscillator frequencies without retriggering, and release time sets the
existing ADSR release. Preset recipes and MIDI note arbitration are
HyperDSP-owned; upstream synthesis and effects are otherwise unchanged.

DCBlocker usage-example comment: reworded a documentation ellipsis to
avoid a false positive in the repository shipping check. No DSP code changed.
