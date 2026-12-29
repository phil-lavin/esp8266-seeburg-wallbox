#ifndef API_H
#define API_H

// Send a play command to the jukebox server.
// combo is the decoded key combination, e.g. "B7".
void sendPlay(char letter, int number);

// Send a diagnostic line to the jukebox server, which logs it
void sendDebug(const char* line);

#endif
