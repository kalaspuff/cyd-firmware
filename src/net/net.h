// What the talks screens may know about the WiFi. The rest is in updater.h.
#pragma once

namespace net {

// Whether the CYD looks for a WiFi now and then, so that the time may come by itself.
bool looking();
void set_looking(bool on);

// Someone looks at a clock that isn't certain, so the next try had better be soon. Any task may call this, as
// often as it likes.
void want_time();

}  // namespace net
