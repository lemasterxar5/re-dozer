#pragma once
#include <cstdint>

// SaltyNX's shared page, for the overlays that read it: Status Monitor and
// FPSLocker (frame counter) and ReverseNX-RT (handheld / docked override).
// Does nothing when SaltyNX is not running.
namespace saltynx {
void start();                                       // before other threads and services are up
void presented(uint32_t width, uint32_t height);    // after every presented picture
bool docked(bool real);                             // the mode to run in
void stop();
}  // namespace saltynx
