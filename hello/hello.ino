// Test sketch for the original Thumby: display, buttons, sound, USB serial.
// The D-pad moves the circle, A beeps, B centers it.
#include <Thumby.h>

Thumby thumby;

const int R = 3;
const int TOP = 12;  // the text is above this line
int x, y;

void center() {
  x = THUMBY_SCREEN_WIDTH / 2;
  y = (TOP + THUMBY_SCREEN_HEIGHT) / 2;
}

void setup() {
  Serial.begin(115200);
  thumby.begin();
  center();
}

void loop() {
  if (thumby.isPressed(BUTTON_L)) x--;
  if (thumby.isPressed(BUTTON_R)) x++;
  if (thumby.isPressed(BUTTON_U)) y--;
  if (thumby.isPressed(BUTTON_D)) y++;
  if (thumby.isPressed(BUTTON_B)) center();
  x = constrain(x, R, THUMBY_SCREEN_WIDTH - 1 - R);
  y = constrain(y, TOP + R, THUMBY_SCREEN_HEIGHT - 1 - R);

  if (thumby.isPressed(BUTTON_A)) thumby.play(4000);
  else thumby.stopPlay();

  thumby.clear();
  thumby.setCursor(0, 0);
  thumby.print("Hello Thumby");
  thumby.drawCircle(x, y, R, 1);
  thumby.writeBuffer(thumby.getBuffer(), thumby.getBufferSize());

  static uint32_t last = 0;
  if (millis() - last >= 1000) {
    last = millis();
    Serial.printf("t=%lus x=%d y=%d\n", (unsigned long)(last / 1000), x, y);
  }
  delay(20);
}
