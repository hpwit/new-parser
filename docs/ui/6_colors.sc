// 6_colors.sc: the widgets' properties. Each widget has a text colour, a
// background colour and a border colour (0xRRGGBB), can be greyed
// (enabled = 0) and hidden (visible = 0).

int sample;              // the label the buttons colour
int hide;                // the checkbox that hides it

void onRed(int id)
{
   sample.backColor = 0xB23A3A;
   sample.text = "Red";
}

void onGreen(int id)
{
   sample.backColor = 0x2E7D32;
   sample.text = "Green";
}

void onBlue(int id)
{
   sample.backColor = 0x1E4FA3;
   sample.text = "Blue";
}

void onHide(int id)
{
   sample.visible = 1 - hide.value;
}

void onQuit(int id)
{
   uiQuit();
}

int main()
{
   uiBegin("Colours");
   sample = uiLabel(20, 44, 440, 50, "Choose a colour");
   sample.backColor = 0xFFFFE0;
   sample.borderColor = 0x000000;

   int red = uiButton(20, 110, 135, 50, "Red");
   int green = uiButton(172, 110, 135, 50, "Green");
   int blue = uiButton(325, 110, 135, 50, "Blue");
   // a button's own colours
   red.backColor = 0xB23A3A;
   green.backColor = 0x2E7D32;
   blue.backColor = 0x1E4FA3;
   blue.textColor = 0xFFFF80;

   hide = uiCheckbox(20, 176, 200, 34, "Hide it");
   int off = uiButton(240, 176, 220, 40, "Greyed");
   off.enabled = 0;                // cannot be pressed
   int quit = uiButton(20, 230, 120, 46, "Quit");

   uiOnPress(red, onRed);
   uiOnPress(green, onGreen);
   uiOnPress(blue, onBlue);
   uiOnPress(hide, onHide);
   uiOnPress(quit, onQuit);
   uiRun();
   return 0;
}
