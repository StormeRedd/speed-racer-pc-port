#ifndef SR_LOAD_H
#define SR_LOAD_H
// How busy the PC is, for the full meter. Measured on a thread of its own, once a second, only while shown.
namespace srload
{
    struct Numbers
    {
        float processor = -1.0f, card = -1.0f;      // percent, below zero: not known
        float cardMemory = -1.0f, memory = -1.0f;   // GB in use
    };
    Numbers now();                                  // also asks for the measuring to go on
    void stop();
    const char *systemFont();                       // a font of this PC with accents
}
#endif
