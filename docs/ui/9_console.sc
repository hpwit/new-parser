// 9_console.sc: a home-control panel in the console look.
//
// uiTheme(1) before uiBegin() switches every widget to the console look: a
// black screen framed by flat coloured bars, pill buttons, capitals. The
// widgets are the same as in the classic look; their x counts from the
// frame's right edge, and uiWidth() is the room right of it. The layout is
// computed from uiWidth() and uiHeight(), so it fits any screen.
//
// The four rooms' buttons switch their equipment on and off (their colour
// and text follow), the slider sets the heating's temperature, Night mode
// dims everything, All off switches everything off, and Exit asks before
// leaving. Keys: l, h, d, a for the rooms, q to exit.

int rooms[4];            // the buttons
int state[4];            // 1: on
char *names = "LIGHTS|HEATING|DOORS|ALARM";
int temperature;         // the slider
int reading;             // its value, shown
int night;               // the checkbox
int status;              // the line at the bottom
char text[24];

// the name of room k, with ON or OFF after it
void roomText(int k)
{
   int i = 0;
   int n = 0;
   // the k-th name of names
   int part = 0;
   while (names[i] != 0 && part < k)
   {
      if (names[i] == '|')
         part++;
      i++;
   }
   while (names[i] != 0 && names[i] != '|')
   {
      text[n] = names[i];
      n++;
      i++;
   }
   text[n] = ' ';
   n++;
   if (state[k] == 1)
   {
      text[n] = 'O';
      text[n + 1] = 'N';
      n = n + 2;
   }
   else
   {
      text[n] = 'O';
      text[n + 1] = 'F';
      text[n + 2] = 'F';
      n = n + 3;
   }
   text[n] = 0;
}

// a room's button as its state: lit when on, dark when off
void showRoom(int k)
{
   roomText(k);
   rooms[k].text = text;
   if (state[k] == 1)
   {
      rooms[k].backColor = 0xFF9900;     // orange
      if (night.value == 1)
         rooms[k].backColor = 0xCC6666;  // red at night
   }
   else
      rooms[k].backColor = 0x444444;     // grey
   rooms[k].textColor = 0x000000;
   if (state[k] == 0)
      rooms[k].textColor = 0xAAAAAA;
}

void onRoom(int id)
{
   int k = 0;
   while (k < 3 && rooms[k] != id)
      k++;
   state[k] = 1 - state[k];
   showRoom(k);
   roomText(k);
   status.text = text;
}

void onTemperature(int id)
{
   uiSetNumber(reading, temperature.value);
   status.text = "HEATING SET";
}

void onNight(int id)
{
   for (int k = 0; k < 4; k++)
      showRoom(k);
   if (night.value == 1)
      status.text = "NIGHT MODE";
   else
      status.text = "DAY MODE";
}

void onAllOff(int id)
{
   for (int k = 0; k < 4; k++)
   {
      state[k] = 0;
      showRoom(k);
   }
   status.text = "ALL OFF";
}

void onExit(int id)
{
   if (uiMessage("Exit", "Leave the control panel?", "Yes|No") == 0)
      uiQuit();
}

int main()
{
   uiTheme(1);                       // the console look
   uiBegin("Home control");
   int w = uiWidth();
   int h = uiHeight();
   int m = 8;
   int top = 34;
   int left = w * 2 / 5;             // the rooms' column

   // the rooms, down the left
   int bh = (h - top - m * 5) / 4;
   if (bh > 64)
      bh = 64;
   for (int k = 0; k < 4; k++)
   {
      rooms[k] = uiButton(0, top + k * (bh + m), left - m, bh, "");
      uiOnPress(rooms[k], onRoom);
      showRoom(k);
   }
   uiKey(rooms[0], 'l');
   uiKey(rooms[1], 'h');
   uiKey(rooms[2], 'd');
   uiKey(rooms[3], 'a');

   // the heating, on the right
   int x = left + m;
   int rw = w - x - m;
   uiLabel(x, top, rw, 26, "Temperature");
   temperature = uiSlider(x, top + 32, rw - 70, 34, 15, 28);
   reading = uiLabel(x + rw - 60, top + 32, 60, 34, "21");
   temperature.value = 21;
   uiOnPress(temperature, onTemperature);
   night = uiCheckbox(x, top + 80, rw, 32, "Night mode");
   uiOnPress(night, onNight);

   // the commands
   int all = uiButton(x, top + 128, rw / 2 - m / 2, 44, "All off");
   int quit = uiButton(x + rw / 2 + m / 2, top + 128, rw / 2 - m / 2, 44, "Exit");
   all.backColor = 0xCC6666;
   quit.backColor = 0x9999FF;
   uiOnPress(all, onAllOff);
   uiOnPress(quit, onExit);
   uiKey(quit, 'q');

   // the last thing done, in a box at the bottom
   status = uiLabel(x, h - 40, rw, 32, "READY");
   status.borderColor = 0xCC99CC;

   uiRun();
   return 0;
}
