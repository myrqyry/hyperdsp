import { compileWasmFormula } from './wasm.mjs';
import { formulas, invalid } from './vectors.mjs';
try {
  const [binary, reference] = await Promise.all([
    fetch('/formula.wasm').then(r=>r.arrayBuffer()),
    fetch('/native.json').then(r=>r.json())
  ]);
  const compile = await compileWasmFormula(binary);
  let maxError = 0, count = 0;
  for (const f of formulas.filter(f=>!invalid.includes(f))) {
    const w=compile(f), n=reference[f];
    if (!(w instanceof Float32Array) || w.length!==256) throw Error('shape '+f);
    for(let i=0;i<256;i++){
      const err=Math.abs(w[i]-n[i]);
      if(!Number.isFinite(err)||err>2e-7||Math.abs(w[i])>1)throw Error('parity '+f+' '+i);
      maxError=Math.max(maxError,err);
    }
    count++;
  }
  for(const f of invalid)if(compile(f)!==null)throw Error('invalid accepted '+f);
  for(const v of [null,undefined,{},1]){
    let typed=false;
    try{compile(v)}catch(e){typed=e instanceof TypeError;}
    if(!typed)throw Error('type accepted');
  }
  const held=compile('0.5');compile('-1');
  if(!held.every(x=>x===.5))throw Error('buffer lifetime');
  held[0]=0;
  if(compile('0.5')[0]!==.5)throw Error('aliasing');
  document.body.textContent='BROWSER_FORMULA_PASS=1 valid='+count+' invalid='+invalid.length+' max_error='+maxError;
}catch(e){document.body.textContent='BROWSER_FORMULA_PASS=0 '+e.stack;}
