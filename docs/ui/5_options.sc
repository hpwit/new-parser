// 5_options.sc: a checkbox and a slider. Their function is called when the
// box is ticked or the slider moved; their value is the property `value`.

int sound;               // the checkbox
int volume;              // the slider
int shown;               // the label with the slider's value

void onSound(int id)
{
   // the slider is greyed while the box is not ticked
   volume.enabled = sound.value;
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
   uiBegin("Options");
   sound = uiCheckbox(20, 48, 200, 34, "Sound");
   uiLabel(20, 96, 100, 34, "Volume");
   volume = uiSlider(130, 96, 240, 34, 0, 100);
   shown = uiLabel(385, 96, 80, 34, "40");
   int quit = uiButton(20, 160, 120, 46, "Quit");
   sound.value = 1;
   volume.value = 40;
   uiOnPress(sound, onSound);
   uiOnPress(volume, onVolume);
   uiOnPress(quit, onQuit);
   uiRun();
   return 0;
}
