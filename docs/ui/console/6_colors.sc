// 6_colors.sc (console look): the widgets' properties. A label with a
// background colour is a flat block with its text at its right; a button's
// background colour is its pill's. Colours can be written (0xRRGGBB) or
// taken from the look's scheme with uiColor().

int sample;              // the block the buttons colour
int hide;                // the switch that hides it

void onRed(int id)
{
   sample.backColor = 0xDD4444;
   sample.text = "Red";
}

void onGreen(int id)
{
   sample.backColor = 0x66CC88;
   sample.text = "Green";
}

void onBlue(int id)
{
   sample.backColor = 0x5566FF;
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
   uiTheme(1);
   uiBegin("Colours");
   int quit = uiSideButton("Quit");
   int top = uiTop();
   int w = uiWidth();
   int wide = 440;
   if (wide > w)
      wide = w;
   sample = uiLabel(0, top, wide, 44, "Choose a colour");
   sample.backColor = uiColor(2);   // the scheme's button colour

   int bw = (wide - 20) / 3;
   int red = uiButton(0, top + 58, bw, 44, "Red");
   int green = uiButton(bw + 10, top + 58, bw, 44, "Green");
   int blue = uiButton((bw + 10) * 2, top + 58, bw, 44, "Blue");
   red.backColor = 0xDD4444;
   green.backColor = 0x66CC88;
   blue.backColor = 0x5566FF;
   blue.textColor = 0xFFFF80;

   hide = uiCheckbox(0, top + 116, 180, 30, "Hide it");
   int off = uiButton(wide - 200, top + 112, 200, 38, "Greyed");
   off.enabled = 0;                 // cannot be pressed

   uiOnPress(red, onRed);
   uiOnPress(green, onGreen);
   uiOnPress(blue, onBlue);
   uiOnPress(hide, onHide);
   uiOnPress(quit, onQuit);
   uiKey(quit, 'q');
   uiRun();
   return 0;
}
