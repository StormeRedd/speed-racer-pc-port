#ifndef SR_METER_H
#define SR_METER_H
// The frame counter: only the number, or the panel with everything.
namespace srmeter
{
    void counted();        // one more picture of the game was shown
    void draw(int mode, float small = 1.0f);   // 1 the number, 2 the panel
    void stop();
}
#endif
