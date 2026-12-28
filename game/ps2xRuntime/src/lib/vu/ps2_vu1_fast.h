#ifndef PS2_VU1_FAST_H
#define PS2_VU1_FAST_H
#include <cstdint>
class GS;
class PS2Memory;
class VU1Interpreter;
bool srVuFastWanted(const VU1Interpreter *vu, const uint8_t *vuCode, PS2Memory *memory);
void srVuFastReset(VU1Interpreter *vu);
void srVuFastRun(VU1Interpreter *vu, uint8_t *vuCode, uint32_t codeSize, uint8_t *vuData, uint32_t dataSize, GS &gs, PS2Memory *memory, uint32_t maxCycles);
// Records a finished PATH1 packet for the side by side check; true means "do not send it".
bool srVuCapture(const VU1Interpreter *vu, const uint8_t *packet, uint32_t size);
#endif
