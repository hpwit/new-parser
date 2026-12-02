// a method's returned value, with loops, live temporaries, methods calling methods, an index that is a method call
external void emit(int v);

struct S0 {int x; int inc() { x = x+1; return x; } };
S0 g_0;
void t0()
{
   g_0.inc(); g_0.inc();
   emit(g_0.inc());
   emit(g_0.x);
}

struct S1 {int x; int f(int a) { return x+a; } };
S1 g_1;
void t1()
{
   g_1.x=3; int s=0; for (int i=0;i<5;i++) { int t = g_1.f(i); s += t * i; } emit(s);
}

struct S2 {int x; int f(int a, int b) { return x+a*b; } };
S2 g_2;
int id_2(int a) { return a; }
void t2()
{
   g_2.x=3; int a=1; int b=2;
   emit(a + b*(id_2(5) + g_2.f(a, b)*(id_2(2) + g_2.f(b, id_2(3)))));
}

struct S3 {int x; int dbl() { return x*2; } int quad() { return dbl()*2; } int mix(int a) { if (dbl() > a) return dbl() + a; return quad(); } };
S3 s_3[2];
void t3()
{
   s_3[1].x=3;
   emit(s_3[1].quad());
   emit(s_3[1].mix(2));
   emit(s_3[1].mix(100)); int i=1;
   emit(s_3[i].mix(5) - s_3[i].dbl());
}

struct S4 {int x; int f(int a) { return x+a; } };
S4 s_4[3];
S4 g_4;
void t4()
{
   g_4.x=3; s_4[1].x=5;
   emit(g_4.f(-2));
   emit(s_4[g_4.f(-2)].x); int k = g_4.f(-2);
   emit(s_4[k].f(1));emit(s_4[g_4.f(-2)].f(1));
}

struct S5 {int x; int f(int a) { return x+a; } };
S5 s_5[3];
int id_5(int a) { return a; }
void t5()
{
   s_5[1].x=5;
   emit(s_5[id_5(1)].x);
   emit(s_5[id_5(1)].f(1));
}

struct S6 {float x; float y; float z; float hit(float ox, float oy, float oz, float dx, float dy, float dz) { return x*100.0+y*10.0+z - ox*dx - oy*dy - oz*dz; } };
S6 s_6[2];
void t6()
{
   s_6[1].x=5.0; s_6[1].y=1.0; s_6[1].z=2.0;
   emit((int)(s_6[1].hit(1.0,2.0,3.0,4.0,5.0,6.0)*1000.0));
}

struct S7 {int x; int f(int a0,int a1,int a2,int a3,int a4,int a5) { return x+a0*1+a1*10+a2*100+a3*1000+a4*10000+a5*100000; } };
S7 s_7[2];
void t7()
{
   s_7[1].x=5;
   emit(s_7[1].f(1,2,3,4,5,6));
}

void main()
{
   t0();
   t1();
   t2();
   t3();
   t4();
   t5();
   t6();
   t7();
}
