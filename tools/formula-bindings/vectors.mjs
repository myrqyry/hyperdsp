export const formulas = ['sin(2*pi*p)', '1-4*abs(p-0.5)', 'sin(2*pi*p)^3',
  'sin(2*pi*p)+0.25*sin(6*pi*p)', 'floor(4*p)/2-1', '0.5', '20', '-20',
  'sqrt(p)', 'exp(-p)', 'p%0.25', '0', '1/(1-p)'];
export const invalid = ['', 'sin(', '1/0', 'sqrt(-1)', 'fac(9)', 'ncr(9,2)',
  'unknown', 'p;1', 'p,1', '1'.repeat(257), 'p\0+1', 'π', '😀', '1/(1-p)'];
