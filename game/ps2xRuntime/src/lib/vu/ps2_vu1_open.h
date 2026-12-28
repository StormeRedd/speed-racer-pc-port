#ifndef PS2_VU1_OPEN_H
#define PS2_VU1_OPEN_H
// The VU sources share the interpreter's internals. Opening the class only inside src/lib/vu keeps the
// public header untouched, so the translated game code does not have to be rebuilt.
#include <array>
#include <cstdint>
#define private public
#include "runtime/ps2_vu1.h"
#undef private
#endif
