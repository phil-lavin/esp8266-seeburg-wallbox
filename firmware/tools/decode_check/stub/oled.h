#pragma once
inline void oledInit() {}
inline void oledSetSignal(int) {}
void displayCenteredText(const char* line1, const char* line2 = nullptr);
void displaySplitCount(int before, int after);
void displayCombo(char letter, int number);
