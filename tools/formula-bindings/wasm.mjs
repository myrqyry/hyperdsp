// Local-only reactor; no filesystem, network or ambient host capabilities.
export async function compileWasmFormula(bytes) {
  const module = await WebAssembly.compile(bytes);
  const imports = Object.create(null);
  for (const { module: namespace, name, kind } of WebAssembly.Module.imports(module)) {
    if (namespace !== 'wasi_snapshot_preview1' || kind !== 'function' ||
        !['fd_write','fd_close','fd_seek','proc_exit'].includes(name))
      throw new Error('Unexpected WASM import: '+namespace+'.'+name);
    (imports[namespace] ??= Object.create(null))[name] = () => {
      throw new Error('Formula reactor attempted host I/O: '+name);
    };
  }
  const instance = await WebAssembly.instantiate(module, imports);
  const e = instance.exports;
  e._initialize();
  const encoder = new TextEncoder();
  return function compileFormula(text) {
    if (typeof text !== 'string') throw new TypeError('Expected a formula string');
    if (text.length > 256) return null;
    const bytes = encoder.encode(text);
    if (bytes.length > 256) return null;
    new Uint8Array(e.memory.buffer,e.formula_input(),256).set(bytes);
    if (!e.formula_compile(bytes.length)) return null;
    // Copy results: later calls or memory growth cannot invalidate them.
    return new Float32Array(e.memory.buffer,e.formula_output(),256).slice();
  };
}
