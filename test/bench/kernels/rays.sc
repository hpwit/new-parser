// spheres and shadows: struct methods, struct pointers, float branches
external void emit(int v);
external float root(float x);
struct sphere
{
   float x;
   float y;
   float z;
   float r;
   int color;
   float hit(float ox, float oy, float oz, float dx, float dy, float dz)
   {
      float lx = x - ox;
      float ly = y - oy;
      float lz = z - oz;
      float b = lx * dx + ly * dy + lz * dz;
      float c = lx * lx + ly * ly + lz * lz - r * r;
      float d = b * b - c;
      if (d < 0.0)
         return -1.0;
      return b - root(d);
   }
};
sphere s[4];
void put(sphere *p, float x, float y, float z, float r, int color)
{
   p->x = x;
   p->y = y;
   p->z = z;
   p->r = r;
   p->color = color;
}
int trace(float dx, float dy, float dz)
{
   float best = 1000.0;
   int who = -1;
   for (int i = 0; i < 4; i++)
   {
      float t = s[i].hit(0.0, 0.0, 0.0, dx, dy, dz);
      if (t > 0.01 && t < best)
      {
         best = t;
         who = i;
      }
   }
   if (who < 0)
      return 16;
   float px = dx * best;
   float py = dy * best;
   float pz = dz * best;
   float nx = (px - s[who].x) / s[who].r;
   float ny = (py - s[who].y) / s[who].r;
   float nz = (pz - s[who].z) / s[who].r;
   float l = nx * 0.577 + ny * 0.577 - nz * 0.577;
   if (l < 0.1)
      l = 0.1;
   for (int i = 0; i < 4; i++)
   {
      if (i != who && s[i].hit(px, py, pz, 0.577, 0.577, -0.577) > 0.01)
         l = l * 0.5;
   }
   return (int)(l * (float)(s[who].color));
}
void main()
{
   put(&s[0], 0.0, 0.0, 5.0, 1.0, 200);
   put(&s[1], 1.5, 0.5, 4.0, 0.5, 120);
   put(&s[2], -1.5, -0.5, 6.0, 1.2, 250);
   put(&s[3], 0.0, -101.0, 5.0, 100.0, 90);
   int sum = 0;
   for (int y = 0; y < 24; y++)
   {
      for (int x = 0; x < 32; x++)
      {
         float dx = (float)(x - 16) * 0.05;
         float dy = (float)(12 - y) * 0.05;
         float n = 1.0 / root(dx * dx + dy * dy + 1.0);
         sum += trace(dx * n, dy * n, n);
      }
   }
   // float rounding may change a pixel by one level: the mean, not a hash
   emit(sum / 768);
}
