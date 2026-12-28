// How often the display really refreshes, whatever the game manages to draw.
#pragma once

namespace refresh {
void start();
void stop();
float hertz();   // 0 while it is not known
}  // namespace refresh
