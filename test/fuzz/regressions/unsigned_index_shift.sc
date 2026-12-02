// w[k] >> 2 with k unsigned (or a uint32_t argument) was an unsigned shift
external void emit(int v);

int w_0[256];
void t0()
{
   uint32_t p=0x10000000; w_0[16]=-100;
   emit(w_0[p >> 24] >> 2);
   emit((w_0[p>>24]*3)>>2);
   emit(w_0[p >> 24] / 3); if (w_0[p>>24] < 5) emit(1); else emit(0);
   emit(w_0[p >> 24] % 7);
}

int w_1[256];
void t1()
{
   uint32_t p=16; w_1[16]=-100;
   emit(w_1[p] >> 2);
   emit(w_1[p] / 3); if (w_1[p] < 5) emit(1); else emit(0);
}

int f_2(uint32_t k) { return -100; }
void t2()
{
   uint32_t p=16;
   emit(f_2(p) >> 2);
   emit(f_2(p) / 3);
   emit((f_2(p>>1)*3)>>2);
}

s_int w_3[256];
int lv_3;
void t3()
{
   for (int i=0;i<256;i++) w_3[i]=i*100-9000; lv_3=250; uint32_t p=0xF0000000; int mix=0; mix += (w_3[p >> 24] * lv_3) >> 8;
   emit(mix); p = 0x10000000; mix += (w_3[p>>24]*lv_3)>>8;
   emit(mix);
}

s_int w_4[256];
int lv_4;
void t4()
{
   for (int i=0;i<256;i++) w_4[i]=i*100-9000; lv_4=250; uint32_t p=0x10000000;
   emit((w_4[p >> 24] * lv_4)>>8);
   emit((w_4[3] * lv_4)>>8); int q = w_4[p>>24];
   emit(q);
   emit((q*lv_4)>>8);
   emit(w_4[p >> 24] * lv_4);
}

void main()
{
   t0();
   t1();
   t2();
   t3();
   t4();
}
