// RUN: %clang_cc1 -triple riscv32 -target-feature +xvortex -fsyntax-only -verify=vortex %s
// RUN: %clang_cc1 -triple riscv64 -target-feature +xvortex -fsyntax-only -verify=vortex %s
// RUN: %clang_cc1 -triple riscv32 -fsyntax-only -verify=plain %s

// x32..x255 are Vortex register-window registers: inline asm may name them
// on XVortex targets only.
// vortex-no-diagnostics

void f(void) {
  register int a asm("x31");
  register int b asm("x32");  // plain-error {{unknown register name 'x32' in asm}}
  register int c asm("x255"); // plain-error {{unknown register name 'x255' in asm}}
  asm volatile("" ::: "x40"); // plain-error {{unknown register name 'x40' in asm}}
  asm volatile("" ::: "f0", "v0", "vl");
  (void)a; (void)b; (void)c;
}
