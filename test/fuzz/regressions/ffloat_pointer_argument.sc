// A pointer given to a function whose result goes to an ffloat was shifted
// as an int going to an ffloat: `ffloat r = first(&b[2]);` read 65536
// times too far (a crash). An address is an int whatever the expression
// the call is in.
external void emit(int v);

s_int b[16];
int g[4];

int first(s_int *p)
{
   return p[0];
}

int sumOf(s_int *p, int n, int *also)
{
   return p[0] + p[n] + also[1];
}

ffloat half(s_int *p)
{
   ffloat v = p[1];
   return v / 2;
}

int main()
{
   for (int i = 0; i < 16; i++)
   {
      b[i] = i * 3 + 1;
   }
   g[1] = 1000;
   int k = 5;
   ffloat r = first(&b[2]);
   int w = r;
   emit(w);
   ffloat s = first(&b[k]) + first(&b[k + 1]);
   w = s;
   emit(w);
   ffloat t = sumOf(&b[k - 2], 3, g);
   w = t;
   emit(w);
   ffloat u = half(&b[4]) * 4;
   w = u;
   emit(w);
   float f = first(&b[7]);
   w = f;
   emit(w);
   return 0;
}
