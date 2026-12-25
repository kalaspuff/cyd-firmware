// The WiFi, as net/updater.h needs it, and the task that it runs in.
#pragma once
#include <cstddef>
#include <cstdint>

#include "core/console.h"

void net_begin();  // before the first frame

// TLS needs two buffers of 16.7 KB, which the heap can't give while the WiFi runs. So the task that draws lends
// it this much from the end of the arena: while net_wants_room() isn't 0, make room, and pass that number
// to net_has_room() with the memory.
constexpr size_t NET_ROOM = 33 * 1024;
uint32_t net_wants_room();
void net_has_room(uint32_t request, uint8_t* memory);

unsigned net_stack_free();

// The console's commands: see Updater.
bool net_tell(Console& out, const char* name, const char* args);
bool net_command(const char* name, const char* args, const char*& error);
const char* net_help();
