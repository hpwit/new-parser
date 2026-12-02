// parameters past the sixth: a float one was lost, narrow ones read at the wrong place, nested calls overwrote them
external void emit(int v);

float f_0(float a0,float a1,float a2,float a3,float a4,float a5,float a6) { return a0*1.0+a1*2.0+a2*3.0+a3*4.0+a4*5.0+a5*6.0+a6*7.0; }
void t0()
{
   emit((int)(f_0(1.0,2.0,3.0,4.0,5.0,6.0,7.0)));
}

int f_1(int a0,int a1,int a2,int a3,int a4,int a5,int a6,int a7) { return a0*1+a1*10+a2*100+a3*1000+a4*10000+a5*100000+a6*1000000+a7*10000000; }
void t1()
{
   emit(f_1(1,2,3,4,5,6,7,8));
}

struct S2 {float x; float m;};
S2 b_2[5];
void set_2(int i, float x, float y, float z, float vx, float vy, float vz, float m) { b_2[i].x = x+y+z+vx+vy+vz; b_2[i].m = m; }
void t2()
{
   set_2(1,1.0,2.0,3.0,4.0,5.0,6.0,7.5);
   emit((int)(b_2[1].x));
   emit((int)(b_2[1].m*10.0));
}

float f_3(float a0,float a1,float a2,float a3,float a4,float a5,float a6,float a7) { float s = 0; for (int i=0;i<3;i++) s += a6*a7 + a0; a7 = 2.0; return s*a7+a1-a2+a3-a4+a5; }
void t3()
{
   emit((int)(f_3(1.0,2.0,3.0,4.0,5.0,6.0,7.0,8.0)*10.0));
}

float f_4(int a0,float a1,int a2,float a3,int a4,float a5,int a6,float a7,int a8) { return a0+a1*2.0+a2*3+a3*4.0+a4*5+a5*6.0+a6*7+a7*8.0+a8*9; }
void t4()
{
   emit((int)(f_4(1,2.0,3,4.0,5,6.0,7,8.0,9)));
}

float f_5(float a0,float a1,float a2,float a3,float a4,float a5,float a6,float a7) { return a0+a1*2.0+a2*3.0+a3*4.0+a4*5.0+a5*6.0+a6*7.0+a7*8.0; }
void t5()
{
   emit((int)(f_5(f_5(1.0,1.0,1.0,1.0,1.0,1.0,1.0,1.0),2.0,f_5(1.0,0.0,0.0,0.0,0.0,0.0,0.0,1.0),4.0,5.0,6.0,7.0,8.0)));
}

struct S6 {float x; float f(float a0,float a1,float a2,float a3,float a4,float a5,float a6) { return x+a0+a1*2.0+a2*3.0+a3*4.0+a4*5.0+a5*6.0+a6*7.0; } int g(int a0,int a1,int a2,int a3,int a4,int a5,int a6) { return a0+a1*2+a2*3+a3*4+a4*5+a5*6+a6*7; }};
S6 k_6;
void t6()
{
   k_6.x=100.0;
   emit((int)(k_6.f(1.0,2.0,3.0,4.0,5.0,6.0,7.0)));
   emit(k_6.g(1,2,3,4,5,6,7));
}

int f_7(int a0,int a1,int a2,int a3,int a4,int a5,int a6,int a7) { return a0+a1*2+a2*3+a3*4+a4*5+a5*6+a6*7+a7*8; }
void t7()
{
   emit(f_7(f_7(1,1,1,1,1,1,1,1),2,f_7(1,0,0,0,0,0,0,1),4,5,6,7,8));
   emit(f_7(1,2,3,4,5,6,f_7(1,2,3,4,5,6,7,8),f_7(8,7,6,5,4,3,2,1)));
}

int a_8[3];
int f_8(int a0,int a1,int a2,int a3,int a4,int a5,int *p,int a7) { return p[1]+a7; }
void t8()
{
   a_8[1]=42;
   emit(f_8(1,2,3,4,5,6,a_8,8));
}

int8_t a_9[3];
int f_9(int a0,int a1,int a2,int a3,int a4,int a5,uint8_t u,int8_t s) { return u+s; }
void t9()
{
   a_9[1]=42;
   emit(f_9(1,2,3,4,5,6,300,200));
}

float acc_10(int n, float a, float b, float c, float d, float e, float f, float g, int m) { float s = 0; for (int i=0;i<n;i++) { if ((i & 1) == 0) s += f*g; else s -= a; g += 1.0; m--; } return s + b*c + d - e + m; }
void t10()
{
   float t=0; for (int k=0;k<4;k++) t += acc_10(k+2, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, k);
   emit((int)(t));
}

int id_11(int x) { return x; }
float fid_11(float x) { return x; }
float h_11(float a, float b, float c, float d, float e, float f, float g, float k) { float s = fid_11(g) + id_11(3); s += fid_11(k)*g; return s + fid_11(a)*b + g - k; }
void t11()
{
   emit((int)(h_11(1.0,2.0,3.0,4.0,5.0,6.0,fid_11(7.0),fid_11(8.0))));
   emit((int)(h_11(fid_11(1.0),2.0,3.0,id_11(4),5.0,6.0,h_11(1.0,1.0,1.0,1.0,1.0,1.0,2.0,3.0),8.0)));
}

int t_12(int a, int b, int c, int d, int e, int f, int g, int h) { int s=0; for (int i=0;i<3;i++) s += a+g; return s+h; }
void t12()
{
   emit(t_12(1,2,3,4,5,6,7,8));
}

int t_13(int a, int b, int c, int d, int e, int f, int g, int h) { g = g + 1; h += g; a += h; return a*g; }
void t13()
{
   emit(t_13(1,2,3,4,5,6,7,8));
}

int t_14(uint8_t a, int8_t b, uint16_t c, s_int d, int e, uint32_t f, uint8_t g, s_int h, int8_t i, uint16_t j, float k, int l) { return a+b+c+d+e+f+g*3+h*5+i*7+j*11+(int)(k)*13+l*17; }
void t14()
{
   emit(t_14(1,-2,3,-4,5,6,7,-8,-9,60000,11.0,12));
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
   t9();
   t10();
   t11();
   t12();
   t13();
   t14();
}
