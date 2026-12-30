// Floats given to C functions and returned by them, more than six
// arguments, floats past the eighth: C passes them in registers of their
// own on RISC-V (src/asm_riscv.cpp).
external void emit(int v);
external float fmix(float a, int b, float c);
external int fmany(int a, float b, int c, int d, float e, int f, int g, int h, float i, int j, int k, int l);
external float fnine(float a, float b, float c, float d, float e, float f, float g, float h, float i, int j, float k);

float g = 2.5;
int n = 4;

int main()
{
   float r = fmix(1.5, 6, g);
   emit((int)(r * 1000.0));
   for (int i = 0; i < 3; i++)
   {
      r = r + fmix(g, i, fmix(0.5, n, 1.25));
      emit((int)(r * 1000.0));
   }
   emit(fmany(1, 2.5, 3, 4, 0.125, 6, 7, 8, 0.75, 10, 11, 12));
   emit(fmany(n, g, n + 1, 4, r, 6, n * 2, 8, g * 3.0, 10, 11, n) + fmany(1, 0.5, 1, 1, 0.5, 1, 1, 1, 0.5, 1, 1, 1));
   r = fnine(1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0, 10, 11.0);
   emit((int)(r));
   r = fnine(g, 0.5, g, 0.25, 1.0, g, 0.5, 0.125, 0.75, n, g);
   emit((int)(r * 1000.0));
   printfln("%f %d %f %d %f %d %f %d", r, n, g, 5, r * 2.0, 6, fmix(1.0, 2, 0.5), 7);
   return 0;
}
