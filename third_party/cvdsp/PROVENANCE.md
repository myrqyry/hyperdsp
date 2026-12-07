AUDIO_DSP by Cloves Rodrigues, MIT (LICENSE).
https://github.com/clovesrodrigues/AUDIO_DSP
Pinned 140ab06b36baf0ea354776583f719fca78af5331.
Only transitive headers needed for seven pedals and ExpressionEngine.
Whitespace normalized. HyperDSP uses fixed native 1x nonlinear processing;
PedalDriveCore and ChainsawMetalDSP prepare clipper/DC state at host rate
instead of the upstream hard-coded 8x. No other algorithm changes.
Do not enable upstream oversampling with this native-rate adaptation.
No VST SDKs, OBS SDK, GUI, or bundled binaries imported.
