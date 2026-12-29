#ifndef OLED_H
#define OLED_H

void oledInit();
void oledSetSignal(int percent);
void displayCenteredText(const char* line1, const char* line2 = nullptr);
void displaySplitCount(int before, int after);
void displayCombo(char letter, int number);

#endif
