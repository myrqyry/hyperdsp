#!/usr/bin/env python3
"""Local HNN1 model conversion, training and state-explicit ONNX export.

No C++ headers or serialized Python objects are executed. Torch/ONNX are
optional tools, never dependencies of the OBS audio callback.
"""
import argparse
import json
import math
import re
import wave
from pathlib import Path

GATES = {"rnn": "h", "gru": "rzn", "lstm": "ifgo"}
LIMIT = 1024 * 1024

def read_text(path):
    with Path(path).open("rb") as source:
        data = source.read(LIMIT + 1)
    if len(data) > LIMIT:
        raise ValueError("model exceeds 1 MiB")
    return data.decode("utf-8")

def shapes(kind, hidden, layers):
    if kind not in GATES or not 1 <= hidden <= 32 or not 1 <= layers <= 4:
        raise ValueError("unsupported architecture")
    result = []
    for l in range(layers):
        dim = hidden if l else 1
        for g in GATES[kind]:
            result += [(f"l{l}.Wi{g}", hidden * dim), (f"l{l}.Wh{g}", hidden * hidden),
                       (f"l{l}.bi{g}", hidden), (f"l{l}.bh{g}", hidden)]
    return result + [("f.A", hidden), ("f.b", 1)]

def checked(values, count):
    data = [float(v) for v in values]
    if len(data) != count or not all(math.isfinite(v) and abs(v) <= 1000 for v in data):
        raise ValueError("invalid coefficient count or magnitude")
    return data

def import_header(path):
    source = re.sub(r"/\*.*?\*/|//[^\n]*", "", read_text(path), flags=re.S)
    match = re.search(r"class\s+(Rnn|Gru|Lstm)_(\d+)_(\d+)\b", source)
    if not match:
        raise ValueError("expected a generated NNComp header")
    kind, hidden, layers = match[1].lower(), int(match[2]), int(match[3])
    schema = shapes(kind, hidden, layers)
    values = {}
    for key, value in re.findall(r"\b(l\d+\.\w+|f\.\w+)\s*<<\s*([^;]+);", source):
        if key in values:
            raise ValueError("duplicate tensor: " + key)
        values[key] = value.split(",")
    for l in range(layers):
        for state in (["htn1", "ctn1"] if kind == "lstm" else ["htn1"]):
            if any(checked(values.pop(f"l{l}.{state}"), hidden)):
                raise ValueError("nonzero initial state not supported")
    if set(values) != {k for k, _ in schema}:
        raise ValueError("unexpected or missing NNComp tensor")
    return kind, hidden, layers, [v for key, size in schema for v in checked(values[key], size)]

def read_hnn(path):
    magic, kind, rate, h, l, *weights = read_text(path).split()
    if magic != "HNN1" or rate != "48000":
        raise ValueError("expected 48 kHz HNN1")
    h, l = int(h), int(l)
    return kind, h, l, checked(weights, sum(n for _, n in shapes(kind, h, l)))

def save_hnn(path, model):
    kind, hidden, layers, weights = model
    weights = checked(weights, sum(n for _, n in shapes(kind, hidden, layers)))
    with Path(path).open("x") as f:
        f.write(f"HNN1 {kind} 48000 {hidden} {layers}\n")
        for i in range(0, len(weights), 16):
            f.write(" ".join(format(x, ".9g") for x in weights[i:i+16]) + "\n")

def torch_model(kind, hidden, layers):
    import torch
    from torch import nn
    class Net(nn.Module):
        def __init__(self):
            super().__init__()
            self.recurrent = {"rnn": nn.RNN, "gru": nn.GRU, "lstm": nn.LSTM}[kind](1, hidden, layers)
            self.linear = nn.Linear(hidden, 1)
        def forward(self, x, h, c=None):
            if kind == "lstm":
                y, (h, c) = self.recurrent(x, (h, c))
                return torch.tanh(self.linear(y)), h, c
            y, h = self.recurrent(x, h)
            return torch.tanh(self.linear(y)), h
    return Net()

def load_torch(model):
    import torch
    kind, hidden, layers, weights = model
    net = torch_model(kind, hidden, layers)
    pos = 0
    with torch.no_grad():
        for l in range(layers):
            dim = hidden if l else 1
            for g in range(len(GATES[kind])):
                for name, width in (("weight_ih", dim), ("weight_hh", hidden), ("bias_ih", 1), ("bias_hh", 1)):
                    t = getattr(net.recurrent, f"{name}_l{l}")[g*hidden:(g+1)*hidden]
                    n = hidden * width
                    t.copy_(torch.tensor(weights[pos:pos+n], dtype=t.dtype).reshape(t.shape))
                    pos += n
        net.linear.weight.copy_(torch.tensor(weights[pos:pos+hidden]).reshape(1, hidden))
        net.linear.bias.copy_(torch.tensor(weights[pos+hidden:pos+hidden+1]))
    return net.eval()

def from_torch(kind, hidden, layers, net):
    weights = []
    for l in range(layers):
        for g in range(len(GATES[kind])):
            for name in ("weight_ih", "weight_hh", "bias_ih", "bias_hh"):
                t = getattr(net.recurrent, f"{name}_l{l}")[g*hidden:(g+1)*hidden]
                weights.extend(t.detach().cpu().reshape(-1).tolist())
    weights += net.linear.weight.detach().cpu().reshape(-1).tolist()
    weights += net.linear.bias.detach().cpu().tolist()
    return kind, hidden, layers, weights

def read_wav(path):
    import numpy as np
    with wave.open(str(path), "rb") as wav:
        if wav.getframerate() != 48000 or wav.getnchannels() != 1 or wav.getsampwidth() != 2:
            raise ValueError("training expects mono PCM16 WAV at 48000 Hz: " + str(path))
        if wav.getnframes() > 48000 * 600:
            raise ValueError("pair exceeds ten minutes; split it first")
        return np.frombuffer(wav.readframes(wav.getnframes()), dtype="<i2").astype(np.float32)/32768.

def train(args):
    import torch
    torch.manual_seed(args.seed)
    torch.set_num_threads(args.threads)
    if args.device == "cuda" and not torch.cuda.is_available():
        raise ValueError("CUDA requested but unavailable; no silent CPU fallback")
    pairs = []
    for inp in sorted(args.dataset.glob("input*.wav")):
        target = inp.with_name("target" + inp.name[len("input"):])
        x, y = read_wav(inp), read_wav(target)
        if len(x) != len(y) or len(x) < args.window * 4:
            raise ValueError("unaligned or too-short pair: " + str(inp))
        pairs.append((torch.from_numpy(x), torch.from_numpy(y)))
    if not pairs:
        raise ValueError("no input*.wav / target*.wav pairs")
    if args.output.exists():
        raise FileExistsError(args.output)
    net = torch_model(args.kind, args.hidden, args.layers).to(args.device)
    optimizer = torch.optim.Adam(net.parameters(), lr=args.lr)
    rng = torch.Generator().manual_seed(args.seed)
    # Held-out tail of each recording. Never sample across its boundary.
    def batch(validation):
        xx, yy = [], []
        for _ in range(args.batch):
            a, b = pairs[int(torch.randint(len(pairs), (1,), generator=rng))]
            cut = int(len(a)*.75)
            lo, hi = (cut, len(a)) if validation else (0, cut)
            start = int(torch.randint(lo, hi-args.window+1, (1,), generator=rng))
            xx.append(a[start:start+args.window]); yy.append(b[start:start+args.window])
        return torch.stack(xx,1).unsqueeze(-1).to(args.device), torch.stack(yy,1).unsqueeze(-1).to(args.device)
    def predict(x):
        state = torch.zeros(args.layers, x.shape[1], args.hidden, device=x.device)
        return net(x, state, state if args.kind=="lstm" else None)[0]
    validation = batch(True)
    def val():
        with torch.no_grad():
            return float(torch.nn.functional.mse_loss(predict(validation[0])[args.warmup:], validation[1][args.warmup:]))
    before = val()
    for step in range(args.steps):
        x, y = batch(False)
        optimizer.zero_grad(set_to_none=True)
        loss = torch.nn.functional.mse_loss(predict(x)[args.warmup:],y[args.warmup:])
        loss.backward()
        torch.nn.utils.clip_grad_norm_(net.parameters(), 1.)
        optimizer.step()
    after = val()
    if not math.isfinite(after):
        raise ValueError("nonfinite validation loss")
    save_hnn(args.output, from_torch(args.kind,args.hidden,args.layers,net))
    print(json.dumps({"pairs": len(pairs), "validation_mse_before": before, "validation_mse_after": after, "device": args.device}))

def export_model(args, engine):
    import torch
    kind, hidden, layers, _ = model = read_hnn(args.input)
    net = load_torch(model)
    expected_suffix = ".onnx" if engine == "onnxruntime" else ".pt"
    if args.output.suffix != expected_suffix:
        raise ValueError("Expected output extension " + expected_suffix)
    for path in (args.output, args.output.with_suffix(".model.json"), args.output.with_suffix(".contract.json")):
        if path.exists():
            raise FileExistsError(path)
    # Planar stream contract [batch, channel, time], matching Anira's
    # stereo model fixtures. Each channel carries independent recurrent state.
    class Planar(torch.nn.Module):
        def __init__(self, net):
            super().__init__()
            self.net = net
        def forward(self, audio, hidden_in, cell_in=None):
            x = audio.permute(2, 1, 0).contiguous()
            h = hidden_in.reshape(args.channels, layers, hidden).permute(1, 0, 2).contiguous()
            if kind == "lstm":
                c = cell_in.reshape(args.channels, layers, hidden).permute(1, 0, 2).contiguous()
                y, h, c = self.net(x, h, c)
                return y.permute(2, 1, 0).contiguous(), h.permute(1, 0, 2).reshape(1, args.channels, layers*hidden), c.permute(1, 0, 2).reshape(1, args.channels, layers*hidden)
            y, h = self.net(x, h)
            return y.permute(2, 1, 0).contiguous(), h.permute(1, 0, 2).reshape(1, args.channels, layers*hidden)
    x = torch.zeros(1, args.channels, args.frames)
    h = torch.zeros(1, args.channels, layers*hidden)
    inputs = ("audio_in","hidden_in")
    outputs = ("audio_out","hidden_out")
    tensors = (x,h)
    if kind == "lstm":
        inputs += ("cell_in",); outputs += ("cell_out",); tensors += (h.clone(),)
    module = Planar(net).eval()
    if engine == "onnxruntime":
        torch.onnx.export(module,tensors,str(args.output),input_names=list(inputs),output_names=list(outputs),
                          opset_version=17,dynamo=False)
    elif engine == "libtorch":
        with torch.no_grad():
            traced = torch.jit.freeze(torch.jit.trace(module,tensors,check_trace=True))
        traced.save(str(args.output))
    else:
        raise ValueError("Unknown export engine")
    axes = [["batch",1],["channel",args.channels],["time",args.frames]]
    state_axes = [["batch",1],["channel",args.channels],["any",layers*hidden]]
    def tensor(name, role, dims, **extra):
        return dict(name=name,dtype="float32",role=role,axes=dims,**extra)
    ins = [tensor("audio_in","streamed",axes,window={"min":args.frames,"max":args.frames}),
           tensor("hidden_in","state",state_axes,state_source="hidden_out")]
    outs = [tensor("audio_out","streamed",axes,window={"min":args.frames,"max":args.frames}),
            tensor("hidden_out","state",state_axes)]
    if kind == "lstm":
        ins.append(tensor("cell_in","state",state_axes,state_source="cell_out"))
        outs.append(tensor("cell_out","state",state_axes))
    for suffix, value in ((".model.json",{"models":[{"engine":engine,"provider":"cpu","path":args.output.name}],"inputs":ins,"outputs":outs}),
                          (".contract.json",{"hard":{"budget":"measured","warmup":"until_stable"}})):
        with args.output.with_suffix(suffix).open("x") as f:
            json.dump(value,f,indent=2);f.write("\n")

def export_onnx(args):
    export_model(args, "onnxruntime")

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command",required=True)
    p = sub.add_parser("import-nncomp")
    p.add_argument("input",type=Path);p.add_argument("output",type=Path)
    p = sub.add_parser("train")
    p.add_argument("dataset",type=Path);p.add_argument("output",type=Path)
    p.add_argument("--kind",choices=GATES,default="gru")
    p.add_argument("--hidden",type=int,default=8);p.add_argument("--layers",type=int,default=1)
    p.add_argument("--steps",type=int,default=500);p.add_argument("--window",type=int,default=1024)
    p.add_argument("--warmup",type=int,default=128);p.add_argument("--batch",type=int,default=8)
    p.add_argument("--lr",type=float,default=.003);p.add_argument("--threads",type=int,default=2)
    p.add_argument("--device",choices=["cpu","cuda"],default="cpu");p.add_argument("--seed",type=int,default=7)
    for command in ("export-onnx", "export-torchscript"):
        p = sub.add_parser(command)
        p.add_argument("input",type=Path);p.add_argument("output",type=Path)
        p.add_argument("--frames",type=int,default=256);p.add_argument("--channels",type=int,default=2)
    args = parser.parse_args()
    if args.command == "import-nncomp":
        save_hnn(args.output, import_header(args.input))
    elif args.command == "train":
        shapes(args.kind,args.hidden,args.layers)
        if not (1 <= args.steps <= 100000 and 16 <= args.window <= 16384 and 0 <= args.warmup < args.window and 1 <= args.batch <= 64 and 1 <= args.threads <= 16 and 0 < args.lr <= .1):
            parser.error("training configuration outside supported bounds")
        train(args)
    else:
        if not 16 <= args.frames <= 8192 or not 1 <= args.channels <= 8:
            parser.error("invalid frames or channel count")
        export_model(args, "onnxruntime" if args.command == "export-onnx" else "libtorch")

if __name__ == "__main__":
    main()
