// struct array, float, division, a host call (square root)
external void emit(int v);
external float root(float x);
struct body
{
   float x;
   float y;
   float z;
   float vx;
   float vy;
   float vz;
   float m;
};
body b[5];
void set(int i, float x, float y, float z, float vx, float vy, float vz, float m)
{
   b[i].x = x;
   b[i].y = y;
   b[i].z = z;
   b[i].vx = vx;
   b[i].vy = vy;
   b[i].vz = vz;
   b[i].m = m;
}
void step(float dt)
{
   for (int i = 0; i < 5; i++)
   {
      for (int j = i + 1; j < 5; j++)
      {
         float dx = b[i].x - b[j].x;
         float dy = b[i].y - b[j].y;
         float dz = b[i].z - b[j].z;
         float d2 = dx * dx + dy * dy + dz * dz;
         float mag = dt / (d2 * root(d2));
         float mj = b[j].m * mag;
         float mi = b[i].m * mag;
         b[i].vx -= dx * mj;
         b[i].vy -= dy * mj;
         b[i].vz -= dz * mj;
         b[j].vx += dx * mi;
         b[j].vy += dy * mi;
         b[j].vz += dz * mi;
      }
   }
   for (int i = 0; i < 5; i++)
   {
      b[i].x += dt * b[i].vx;
      b[i].y += dt * b[i].vy;
      b[i].z += dt * b[i].vz;
   }
}
void main()
{
   set(0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 39.478418);
   set(1, 4.841431, -1.160320, -0.103622, 0.606326, 2.811987, -0.025218, 0.037694);
   set(2, 8.343367, 4.124799, -0.403523, -1.010774, 1.825662, 0.008416, 0.011286);
   set(3, 12.894369, -15.111151, -0.223308, 1.082791, 0.868713, -0.010833, 0.001724);
   set(4, 15.379697, -25.919314, 0.179259, 0.979091, 0.594699, -0.034756, 0.002034);
   for (int k = 0; k < 100; k++)
      step(0.01);
   for (int i = 0; i < 5; i++)
   {
      emit((int)(b[i].x * 100.0));
      emit((int)(b[i].y * 100.0));
   }
}
