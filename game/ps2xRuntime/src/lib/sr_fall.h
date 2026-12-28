#ifndef SR_FALL_H
#define SR_FALL_H
// What to do when the game falls: the log says where (module, place, what the graphics card was preparing), and when it fell while opening
// the next start goes without the part under suspicion (jogo/cache/abertura.txt remembers). A game that opens never notices any of this.
namespace srfall
{
    enum Part : unsigned { Share = 1u, Prepare = 2u, Textures = 4u, Weather = 8u }; // the picture staying on the card, everything prepared ahead, the new textures, the weather
    void start();        // before anything of the graphics card is touched
    void again();        // some drivers put their own catcher in place while they start
    void picture();      // a new picture was shown
    void leaving();      // the player closed the game
    void alive();        // the game waits on purpose, for the other players
    float still();       // seconds without a new picture of the game while it should run (0: all is well)
    bool without(Part part);
}
#endif
