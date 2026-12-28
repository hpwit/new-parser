// A shader that needs no screen: its picture is printed as characters on
// the Serial Monitor. A shader is a function of the script run for every
// pixel; its vint16 values are computed for 8 pixels at a time by the
// ESP32-S3's vector instructions (PIE). The same picture is also made one
// pixel at a time in plain script: the two are compared and timed.
//
// For an ESP32-S3. The guide to shaders: docs/shaders.md.
//
// What it printed on an ESP32-S3 (the times change from board to board):
//
//   +@+ -##- -#@*- :+#@%*=:. .::-===+===-::. .:=*%@#+: -*@#- -##- +@
//   #:.*@= -#@+: -*@#+-  :=+#%@@@%%###%%@@@%#+=:  -+#@*- :+@#- =@*.:
//   .-%*:.+@*: =#@*-..-+#@@#*+=-:.......:-=+*#@@#+-..-*@#= :*@+.:*%-
//   =@+ -#%= -*@*- :=#@%*=-.  .:--=====--:.  .-=*%@#=: -*@*- =%#- +@
//   @+ =%*:.+%#=..=#@#+-. :-+*##%@@@@@@@%##*+-: .-+#@#=..=#%+.:*%= +
//   + =%*:.+@*- -*@#+: .-+*%@@%#*+++++++*#%@@%*+-. :+#@*- -*@+.:*%= 
//   .-%*:.+@*: =#@*-..-+#@@#*+=-:.......:-=+*#@@#+-..-*@#= :*@+.:*%-
//   :#%- +@*: =#@+- :=*%@#+=:.   ..:::..   .:=+#@%*=: -+@#= :*@+ -%#
//   +@+ -##- -#@*- :+#@%*=:. .::-===+===-::. .:=*%@#+: -*@#- -##- +@
//   ##-.+@+.:+@#= .=#@%+=:  :-=++**###**++=-:  :=+%@#=. =#@+:.+@+.-#
//   %*.:#%= -#@+: -*%%*=:  :-=+*##%%%%%##*+=-:  :=*%%*- :+@#- =%#:.*
//   @+ -%#- =%%=..=#@#+-. .-=+*#%%@@@@@%%#*+=-. .-+#@#=..=%%= -#%- +
//   @+ =%*:.+%#=..=#@#+-. :-+*##%@@@@@@@%##*+-: .-+#@#=..=#%+.:*%= +
//   @+ -%#- =%%=..=#@#+-. .-=+*#%%@@@@@%%#*+=-. .-+#@#=..=%%= -#%- +
//   %*.:#%= -#@+: -*%%*=:  :-=+*##%%%%%##*+=-:  :=*%%*- :+@#- =%#:.*
//   ##-.+@+.:+@#= .=#@%+=:  :-=++**###**++=-:  :=+%@#=. =#@+:.+@+.-#
//   +@+ -##- -#@*- :+#@%*=:. .::-===+===-::. .:=*%@#+: -*@#- -##- +@
//   :#%- +@*: =#@+- :=*%@#+=:.   ..:::..   .:=+#@%*=: -+@#= :*@+ -%#
//   .-%*:.+@*: =#@*-..-+#@@#*+=-:.......:-=+*#@@#+-..-*@#= :*@+.:*%-
//   + =%*:.+@*- -*@#+: .-+*%@@%#*+++++++*#%@@%*+-. :+#@*- -*@+.:*%= 
//   @+ =%*:.+%#=..=#@#+-. :-+*##%@@@@@@@%##*+-: .-+#@#=..=#%+.:*%= +
//   =@+ -#%= -*@*- :=#@%*=-.  .:--=====--:.  .-=*%@#=: -*@*- =%#- +@
//   .-%*:.+@*: =#@*-..-+#@@#*+=-:.......:-=+*#@@#+-..-*@#= :*@+.:*%-
//   #:.*@= -#@+: -*@#+-  :=+#%@@@%%###%%@@@%#+=:  -+#@*- :+@#- =@*.:
//   20 pictures of 256 x 96: 0 pixels differ; the shader 3096 us a picture, plain script 4960 us

#include "script_executable.h"
#include "binding.h"

// what the script asks of the sketch: the time
uint32_t scriptMicros()
{
   return micros();
}

char script[] = R"EOF(
#define W 64
#define H 24
#define BIG_W 256
#define BIG_H 96

uint16_t picture[W * H];
uint16_t big[BIG_W * BIG_H];
uint16_t slow[BIG_W * BIG_H];
int cx;      // the middle of the picture being made
int cy;
int t;       // the time: the rings move with it

shader uint16_t rings(vint16 x, int y)
{
   int dy = (y - cy) * 2;                  // an int: computed once for the row
   int dy2 = dy * dy;                      // (a character is twice as high as wide)
   vint16 dx = x - cx;                     // a vint16: 8 columns at once
   vint16 d2 = dx * dx + dy2;              // the square of the distance to the middle
   vint16 turn = (d2 - t) & 255;           // 0 to 255, again and again: rings
   vint16 level = vabs(turn - 128) * 2;    // up and down instead of a jump
   return rgb565(rgb(level, level, level));
}

// the same pixels, one at a time
void ringsPlain(uint16_t *to, int w, int h)
{
   for (int y = 0; y < h; y++)
   {
      int dy = (y - cy) * 2;
      int dy2 = dy * dy;
      for (int x = 0; x < w; x++)
      {
         int dx = x - cx;
         int d2 = dx * dx + dy2;
         int turn = (d2 - t) & 255;
         int level = abs(turn - 128) * 2;
         if (level > 255)
         {
            level = 255;
         }
         to[y * w + x] = ((level >> 3) << 11) | ((level >> 2) << 5) | (level >> 3);
      }
   }
}

char *shades = " .:-=+*#%@";

int main()
{
   // the small picture, as characters
   cx = W / 2;
   cy = H / 2;
   t = 0;
   shade(picture, W, H, rings);
   for (int y = 0; y < H; y++)
   {
      for (int x = 0; x < W; x++)
      {
         int green = (picture[y * W + x] >> 5) & 63;      // 0 to 63
         printf("%c", shades[green * 10 / 64]);
      }
      printfln("");
   }

   // the large one, 20 times, both ways
   cx = BIG_W / 2;
   cy = BIG_H / 2;
   int differences = 0;
   uint32_t fast = 0;
   uint32_t plain = 0;
   for (int frame = 0; frame < 20; frame++)
   {
      t = frame * 12;
      uint32_t t0 = micros();
      shade(big, BIG_W, BIG_H, rings);
      uint32_t t1 = micros();
      ringsPlain(slow, BIG_W, BIG_H);
      uint32_t t2 = micros();
      fast = fast + (t1 - t0);
      plain = plain + (t2 - t1);
      for (int i = 0; i < BIG_W * BIG_H; i++)
      {
         if (big[i] != slow[i])
         {
            differences++;
         }
      }
   }
   printfln("20 pictures of %d x %d: %d pixels differ; the shader %d us a picture, plain script %d us",
            BIG_W, BIG_H, differences, fast / 20, plain / 20);
   return 0;
}
)EOF";

void setup()
{
   Serial.begin(115200);
#if !CONFIG_IDF_TARGET_ESP32S3
   Serial.println("This example is for an ESP32-S3: its script uses that chip's vector instructions (PIE).");
   return;
#endif

   bindFunction((char *)"uint32_t", (char *)"micros", NULL, (void *)scriptMicros);

   static ScriptExecutable exec = parseScript(script);
   if (exec.isExeExists())
   {
      exec.execute("main");
   }
   else
   {
      showCompileError();
   }
}

void loop()
{
}
