// 5_options.sc (console look): a checkbox, here a switch, and a slider,
// here a row of cells. Their function is called when they change; their
// value is the property `value`.

int sound;               // the switch
int volume;              // the slider
int shown;               // its value

void onSound(int id)
{
   // the slider is greyed while the switch is off
   volume.enabled = sound.value;
   shown.enabled = sound.value;
}

void onVolume(int id)
{
   uiSetNumber(shown, volume.value);
}

void onQuit(int id)
{
   uiQuit();
}

int main()
{
   uiTheme(1);
   uiBegin("Options");
   int quit = uiSideButton("Quit");
   quit.backColor = 0xCC6666;
   int top = uiTop();
   int w = uiWidth();
   int wide = 420;
   if (wide > w)
      wide = w;
   sound = uiCheckbox(0, top, 200, 30, "Sound");
   uiLabel(0, top + 44, 90, 30, "Volume");
   volume = uiSlider(100, top + 44, wide - 170, 30, 0, 100);
   shown = uiLabel(wide - 56, top + 44, 56, 30, "40");
   shown.align = 3;
   shown.textColor = 0xFF9900;
   sound.value = 1;
   volume.value = 40;
   uiOnPress(sound, onSound);
   uiOnPress(volume, onVolume);
   uiOnPress(quit, onQuit);
   uiKey(quit, 'q');
   uiRun();
   return 0;
}
