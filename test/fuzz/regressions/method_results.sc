// a method's returned value, in every kind of expression: the caller read an empty node left in front of the call
external void emit(int v);

struct S0 {int x; int f(int a) { return x+a; } };
S0 s_0[3];
S0 g_0;
void t0()
{
   s_0[1].x=5; g_0.x=1; if (s_0[1].f(2) > 6) emit(1); else emit(2); int i=1; while (s_0[i].f(i) < 8) { s_0[i].x++;
   emit(s_0[i].x); } emit(g_0.f(1) + s_0[1].f(2)*3);
   emit(3 - g_0.f(2));
   emit(-g_0.f(4)); if (g_0.f(0) == 1 && s_0[1].f(0) > 3) emit(9);
}

struct S1 {int x; int f(int a) { return x+a; } int h(int a, int b) { return x*a+b; } };
S1 s_1[3];
S1 g_1;
void t1()
{
   s_1[1].x=5; g_1.x=3;
   emit(g_1.f(s_1[1].f(2)));
   emit(g_1.h(g_1.f(1), s_1[1].h(2, g_1.f(3))));
   emit(s_1[g_1.f(-2)].f(1));
   emit(g_1.f(1)*g_1.f(2)-g_1.f(3));
}

struct S2 {int x; int f(int a_2) { return x+a_2; } };
S2 g_2;
int a_2[10];
void t2()
{
   g_2.x=3; a_2[g_2.f(1)] = 7;
   emit(a_2[4]); a_2[2]=g_2.f(5);
   emit(a_2[2]); a_2[g_2.f(0)] += g_2.f(2);
   emit(a_2[3]);
   emit(a_2[g_2.f(1)]);
}

struct S3 {int x; int f(int a) { return x+a; } };
void t3()
{
   S3 g; g.x=3;
   emit(g.f(1)); int r = g.f(2) + 1;
   emit(r); S3 k; k.x=10; r = k.f(g.f(1));
   emit(r); r += g.f(1);
   emit(r);
}

struct S4 {int x; int f(int a) { return x+a; } };
S4 g_4;
int t_4(int a) { return g_4.f(a); }
int u_4(int a) { return g_4.f(a) + g_4.f(1); }
void t4()
{
   g_4.x=3;
   emit(t_4(4));
   emit(u_4(4));
}

struct S5 {int x; int f(int a) { return x+a; } };
S5 g_5;
void t5()
{
   g_5.x=3; int r = g_5.f(1) > 3 ? g_5.f(10) : g_5.f(20);
   emit(r);
   emit(g_5.f(1) > 4 ? g_5.f(10) : g_5.f(20));
}

struct S6 {int x; int f(int a) { return x+a; } };
S6 g_6;
void t6()
{
   g_6.x=3; switch (g_6.f(1)) { case 4: emit(44); break; default: emit(0); } for (int i = g_6.f(0); i < g_6.f(3); i += g_6.f(-2)) emit(i);
}

struct S7 {float x; float f(float a) { return x*a; } bool big() { return x > 2.0; } };
S7 s_7[2];
S7 g_7;
void t7()
{
   g_7.x=1.5; s_7[1].x=4.0; float r = g_7.f(2.0) + s_7[1].f(0.5);
   emit((int)(r*10.0)); if (s_7[1].f(2.0) > 7.5) emit(1); if (g_7.big()) emit(2); else emit(3); if (!g_7.big()) emit(5); if (s_7[1].big()) emit(4); bool b = s_7[1].big();
   emit(b);
   emit((int)(g_7.f(g_7.f(2.0))*10.0)); r = -g_7.f(2.0);
   emit((int)(r));
}

struct S8 {int x; void add(int a) { x = x+a; } int get() { return x; } void twice(int a) { add(a); add(a); } int sq() { return get()*get(); } };
S8 s_8[2];
S8 g_8;
void t8()
{
   g_8.add(3); s_8[1].add(5); s_8[1].add(g_8.get());
   emit(s_8[1].get());
   emit(s_8[0].get()); g_8.twice(2);
   emit(g_8.get());
   emit(g_8.sq());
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
   t8();
}
