// p->f() and p[i].f(): `this` was the pointer's own address
external void emit(int v);

struct S0 {int x; int f(int a) { return x+a; } };
S0 s_0[2];
int t_0(S0 *p, int k) { return p->f(k) + p->x; }
void t0()
{
   s_0[1].x=4;
   emit(t_0(&s_0[1],2));
}

struct S1 {int x; int f(int a) { return x+a; } };
S1 s_1[2];
void t1()
{
   s_1[1].x=4; S1 *p; p = &s_1[1];
   emit(p->x);
   emit(p->f(3));
}

struct S2 {int x; void f(int a) { x = a; } };
S2 s_2[2];
void t_2(S2 *p) { p->f(9); }
void t2()
{
   t_2(&s_2[1]);
   emit(s_2[1].x); S2 *p; p = &s_2[0]; p->f(8);
   emit(s_2[0].x);
}

struct S3 {int x; int y; void set(int a, int b) { x=a; y=b; } int sum() { return x+y; } };
S3 s_3[4];
int tot_3(S3 *p, int n) { int t=0; for (int i=0;i<n;i++) { t += p[i].sum(); } return t; }
void fill_3(S3 *p, int n) { for (int i=0;i<n;i++) p[i].set(i, i*10); }
void t3()
{
   fill_3(s_3, 4);
   emit(tot_3(s_3,4));
   emit(tot_3(&s_3[2],2)); S3 *p; p = &s_3[1];
   emit(p->sum());
   emit(p[1].sum()); p->set(7,8);
   emit(s_3[1].x + s_3[1].y); if (p->sum() == 15) emit(1); int k=1;
   emit(p[k+1].sum()+p->sum()*2);
}

struct S4 {int x; int get() { return x; } };
S4 a_4[3];
int f_4(S4 *p) { return p->get() + p[1].get()*10; }
void t4()
{
   a_4[0].x=1; a_4[1].x=2; a_4[2].x=3;
   emit(f_4(a_4));
   emit(f_4(&a_4[1]));
}

struct S5 {uint8_t r; uint8_t g; uint8_t b; int get() { return r*100+g*10+b; } };
S5 a_5[3];
int f_5(S5 *p, int i) { return p[i].get(); }
void t5()
{
   a_5[1].r=1; a_5[1].g=2; a_5[1].b=3; a_5[2].b=9;
   emit(f_5(a_5,1));
   emit(f_5(a_5,2));
   emit(f_5(&a_5[1],0));
}

struct S6 {int x; int get() { return x; } };
S6 a_6[3];
S6 *gp_6;
void t6()
{
   a_6[1].x=5; a_6[2].x=6; gp_6 = &a_6[1];
   emit(gp_6->get());
   emit(gp_6[1].get()); int i=1;
   emit(gp_6[i].get());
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
}
