// Synchronous compilation is intended for a control thread / Web Worker.
export type CompileFormula = (expression: string) => Float32Array | null;
export function compileWasmFormula(bytes: BufferSource): Promise<CompileFormula>;
