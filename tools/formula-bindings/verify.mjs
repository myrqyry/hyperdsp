import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
import { readFile } from 'node:fs/promises';
import { resolve } from 'node:path';
import { compileWasmFormula } from './wasm.mjs';
const require = createRequire(import.meta.url);
const native = require(resolve(process.argv[2]));
const wasm = await compileWasmFormula(await readFile(process.argv[3]));
import { formulas, invalid } from "./vectors.mjs";
for (const f of formulas.filter(f=>!invalid.includes(f))) {
  const n=native.compileFormula(f), w=wasm(f);
  assert(n instanceof Float32Array && w instanceof Float32Array);
  assert.equal(n.length,256);assert.equal(w.length,256);
  for(let i=0;i<256;i++) {
    assert(Number.isFinite(n[i]) && Math.abs(n[i])<=1);
    assert(Math.abs(n[i]-w[i])<=2e-7, f+' sample '+i);
  }
}
for(const f of invalid){assert.equal(native.compileFormula(f),null,f);assert.equal(wasm(f),null,f);}
for(const bad of [null,undefined,{},1]){assert.throws(()=>native.compileFormula(bad),TypeError);assert.throws(()=>wasm(bad),TypeError);}
const n=native.compileFormula('0.5'), w=wasm('0.5');
native.compileFormula('-1');wasm('-1');
assert(n.every(v=>v===.5)&&w.every(v=>v===.5));
n[0]=0;w[0]=0;
assert.equal(native.compileFormula('0.5')[0],.5);assert.equal(wasm('0.5')[0],.5);
console.log('FORMULA_BINDINGS_PASS=1',process.version);
