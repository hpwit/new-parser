// 9_panel.sc: a home-control panel in the console look.
//
// The four rooms' buttons switch their equipment on and off (their colour
// and text follow), the slider sets the heating's temperature, Night mode
// turns the lit buttons red. All off and Exit are buttons of the frame's
// side bar. Keys: l, h, d, a for the rooms, q to exit.

int rooms[4];            // the buttons
int state[4];            // 1: on
char *names = "LIGHTS|HEATING|DOORS|ALARM";
int temperature;         // the slider
int reading;             // its value, shown
int night;               // the switch
int status;              // the line at the bottom
char text[24];

// room k's name, then ON or OFF
void roomText(int k)
{
   int i = 0;
   int n = 0;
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
   text[n + 1] = 'O';
   if (state[k] == 1)
   {
      text[n + 2] = 'N';
      text[n + 3] = 0;
   }
   else
   {
      text[n + 2] = 'F';
      text[n + 3] = 'F';
      text[n + 4] = 0;
   }
}

// a room's button as its state: orange when on (red at night), grey off
void showRoom(int k)
{
   roomText(k);
   rooms[k].text = text;
   rooms[k].textColor = 0x000000;
   if (state[k] == 1)
   {
      rooms[k].backColor = 0xFF9900;
      if (night > 0 && night.value == 1)
         rooms[k].backColor = 0xCC6666;
   }
   else
   {
      rooms[k].backColor = 0x4A4A52;
      rooms[k].textColor = 0xAAAAAA;
   }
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
   status.text = "Heating set";
}

void onNight(int id)
{
   for (int k = 0; k < 4; k++)
      showRoom(k);
   if (night.value == 1)
      status.text = "Night mode";
   else
      status.text = "Day mode";
}

void onAllOff(int id)
{
   for (int k = 0; k < 4; k++)
   {
      state[k] = 0;
      showRoom(k);
   }
   status.text = "All off";
}

void onExit(int id)
{
   if (uiMessage("Exit", "Leave the control panel?", "Yes|No") == 0)
      uiQuit();
}

int main()
{
   uiTheme(1);
   uiBegin("Home control");
   int all = uiSideButton("All off");
   int quit = uiSideButton("Exit");
   all.backColor = 0xCC6666;
   quit.backColor = 0x9999FF;
   uiOnPress(all, onAllOff);
   uiOnPress(quit, onExit);
   uiKey(quit, 'q');

   int w = uiWidth();
   int h = uiHeight();
   int top = uiTop();
   int m = 10;
   int left = w * 2 / 5;

   // the rooms, down the left
   int bh = (h - top - m * 3) / 4;
   if (bh > 60)
      bh = 60;
   for (int k = 0; k < 4; k++)
   {
      rooms[k] = uiButton(0, top + k * (bh + m), left - m, bh, "");
      uiOnPress(rooms[k], onRoom);
   }
   state[0] = 1;
   state[1] = 1;
   uiKey(rooms[0], 'l');
   uiKey(rooms[1], 'h');
   uiKey(rooms[2], 'd');
   uiKey(rooms[3], 'a');

   // the heating and the night, on the right
   int x = left + m;
   int rw = w - x;
   uiLabel(x, top, rw, 24, "Temperature");
   temperature = uiSlider(x, top + 30, rw - 60, 30, 15, 28);
   reading = uiLabel(x + rw - 50, top + 30, 50, 30, "21");
   reading.textColor = 0xFF9900;
   temperature.value = 21;
   uiOnPress(temperature, onTemperature);
   night = uiCheckbox(x, top + 76, rw, 30, "Night mode");
   uiOnPress(night, onNight);
   for (int k = 0; k < 4; k++)
      showRoom(k);

   // the last thing done, on a block at the bottom
   status = uiLabel(x, h - 34, rw, 30, "Heating on");
   status.backColor = 0x9999FF;

   uiRun();
   return 0;
}
