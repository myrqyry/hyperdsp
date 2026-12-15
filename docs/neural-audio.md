# Neural Audio Lab

Add **HyperDSP Neural Audio** to an OBS source, or use the three NNComp
RNN/GRU/LSTM presets as native Effect Builder graph nodes. The native
engine is independent of PyTorch, ONNX Runtime and Anira. It supports
48 kHz, independent state on up to eight channels and no added algorithmic
delay. Graph preparation rejects incompatible rates. Custom data-only
HNN1 weights override the preset on the standalone filter. The graph
currently supports built-in models only.

Input/output gain and mix are smoothed. Model changes are prepared on
the control side and adopted at an audio boundary with a 20 ms crossfade
for compatible active formats. Rapid changes during a pending transition
are rejected; retry after adoption. Invalid weights retain the previous
compatible processor. Model selection has a measured per-host admission
budget, not a hard real-time guarantee. Select **NNComp model**
(`mode`, default 0) or **Custom model (overrides preset)**
(`model_path`, default empty).
**Reload model** (`reload_model`) rereads the current model;
**Refresh model status** (`refresh_status`) updates the status label
without reloading it. Model-field modified callbacks request a
frontend-owned property refresh rather than rebuilding properties
inside the synchronous source update. The versioned
`hyperdsp_neural_status_v1` procedure provides recent per-channel
hidden-state activity. A graphical activity meter remains future work.

## Model format and tools

HNN1 is a bounded text file, starting with
`HNN1 <rnn|gru|lstm> 48000 <hidden> <layers>`. The native model reader
checks exact coefficient counts, dimensions (1–32 hidden units, 1–4
layers), finite values and the 1 MiB limit. Matrices follow the row-major
NNComp convention, ordered by layer and gate: input matrix, recurrent
matrix, input bias, recurrent bias; then output weights and bias. Output
uses tanh. Gate order is h / r,z,n / i,f,g,o. Initial state is zero.

```sh
python3 tools/neural-model.py import-nncomp model.h model.hnn
python3 tools/neural-model.py train ./paired-wavs trained.hnn --kind gru --device cpu
python3 tools/neural-model.py export-onnx trained.hnn trained.onnx --frames 256 --channels 2
# Use a different stem to preserve the ONNX manifests.
python3 tools/neural-model.py export-torchscript trained.hnn trained-torch.pt --frames 256 --channels 2
```

The importer parses numeric data only. Training requires PyTorch, NumPy
and aligned mono PCM16 48 kHz input*.wav / target*.wav pairs. It trains
with a recurrent warmup and held-out recording tails, reports validation
loss and supports explicitly requested CUDA. It does not record or align
hardware automatically. ONNX export additionally requires the ONNX
package; the model uses planar [1,channel,time] audio and explicit
independent per-channel state. TorchScript export uses a traced, frozen CPU module with the same explicit
state contract; this is the format accepted by Anira’s LibTorch adapter.
Exports refuse to overwrite an existing model or its companion manifests.
The companion model and contract manifests
are compatible with the qualified Anira 3.0.0-alpha.3 ONNX and LibTorch configurations.
The earlier time-major experiment did not pass Anira parity; use the
planar export. Do not silently reuse older manifests.

See [NNComp provenance](../third_party/nncomp/PROVENANCE.md) for built-in
weights. Local imported models are not automatically redistributed.
The local NNComp collection is sourced from commit
56b4462b96565262302954c45518e34c9bb8a851. The model and runtime tools
do not download models automatically.

## Verification and integration boundary

Native CTest: neural-core, neural-model-format, neural-obs, graph-core,
effect-library, library-cli and the required catalog fixture. The
OBS test verifies real stereo output, a custom HNN1 model, status
telemetry, invalid-file rejection and dry mix. Model changes must not emit
`update_properties` synchronously inside source update: older OBS frontend
dropdown handlers can continue using widgets destroyed by the reentrant
refresh. The modified callbacks instead update the existing status description
and request a frontend-owned deferred refresh. Reload and Refresh model status
use the same safe property path. The native regression checks zero synchronous
refresh notifications; `tests/verify-neural-frontend.sh build/hyperdsp.so`
also exercises all three dropdown selections and visible status in isolated
real OBS.

For optional independent qualification, compile the offline probe and
run the PyTorch comparison:

```sh
c++ -std=c++20 -O3 -Isrc tools/neural-probe.cpp -o neural-probe
python3 tests/qualify-neural-models.py ./neural-probe /local/nncomp-catalog
```

All 27 original NNComp models matched PyTorch within 4.7e-7 absolute
error in a 1024-sample stereo test. Local 256-sample stereo median
processing times ranged from 0.065 to 1.413 ms (one host, not a guarantee
under streaming load). A synthetic paired-WAV fit reduced held-out MSE
from 0.11629 to 0.000159. No physical hardware capture quality is implied.

For optional Anira qualification, compile against the explicit local
3.0.0-alpha.3 shared SDK:

```sh
c++ -std=c++20 -O2 -Isrc -I"$ANIRA_ROOT/include" tools/neural-anira-probe.cpp \
  -L"$ANIRA_ROOT/lib" -lanira -Wl,-rpath,"$ANIRA_ROOT/lib" -pthread -o neural-anira-probe
./neural-anira-probe model.model.json model.contract.json model.hnn
```

The six planar ONNX and TorchScript presets passed paced, independent stereo reference
comparison with no misses, 256-sample reported latency and maximum
absolute error below 7.1e-7. The Anira executable is an external
qualification tool, not a HyperDSP runtime dependency. LLL.Sound's
experimental Neural Inference filter consumes the same exported manifests
via a separate worker. Larger-model backend integration into HyperDSP,
LiteRT and ExecuTorch backends, CUDA qualification, sample-rate adaptation, full load qualification,
cross-platform packaging, live capture and Lil Local integration remain
outstanding.
