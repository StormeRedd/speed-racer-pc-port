#ifndef SR_CONFIG_H
#define SR_CONFIG_H
// The player's settings: config.ini beside the game, written by the launcher and read again while playing.
#include <cstdint>
#include <filesystem>
#include <string>
namespace srcfg
{
    std::filesystem::path beside(const wchar_t *name); // a file beside the program
    const std::wstring &disc(const std::wstring &given = {}); // the ISO the game was opened with, else the one of config.ini
    enum Input { Cross, Circle, Square, Triangle, L1, R1, L2, R2, L3, R3, Start, Select, Up, Down, Left, Right,
                 LUp, LDown, LLeft, LRight, RUp, RDown, RLeft, RRight, InputCount };
    enum class Shape { Original, Wide, Fill, Stretch }; // 4:3, 16:9, the whole window with more track, 4:3 stretched
    struct Settings
    {
        std::filesystem::path iso;
        int screen = 0; // 0 window, 1 borderless, 2 full screen: srwin::Screen
        bool followScreen = true; // the monitor goes at the pace of the game while it fills the screen
        bool vsync = true, sharpTextures = true, vibration = true;
        uint32_t speed = 100;              // the feeling of speed (wind and blur at the edges), per cent; 0: none
        uint32_t rate = 120;               // pictures per second in a race, 60 or 120 (30 only with "lean"); menus always have 60
        uint32_t lean = 0;                 // the mode for a weak computer: 60 or 30 pictures a second of the lightest kind, over what was chosen, which stays in the file; 0: off
        uint32_t lens = 100;               // water and snow on the lens of the camera, per cent; 0: none
        uint32_t reflect = 100;            // scenery in the cars' paint, per cent; 0: the game's own still picture
        uint32_t detail = 100;             // clear paint and shade under the cars (50), and what the track has as well (100); 0: as the game draws it
        uint32_t rift = 100;               // the fourth boost in a row: 100 the car goes through the barrier, less: softer, 0: as the game draws it
        uint32_t impact = 100;             // sparks, chips, light and the shake of a blow: 100 all, less: fewer of them and no shake, 0: as the game draws it
        std::string spaceAir = "proprio";     // the weather of the Grand Prix Space: auto, limpo, poeira, solar, proprio
        bool starDust = true, sunFlash = true, dustCloud = false; // out there: dust that glints, the bright breath of a storm, a cloud that hides the way
        std::string rain = "auto";         // the weather of the races: auto (it comes and goes), sempre, nunca
        bool modern = true;                // the redrawn menus and panel; false: the game's own (read once, when it starts)
        std::string icons = "auto";        // pictures of the buttons: auto (what is being used), playstation, xbox, teclado, original
        bool physics = false;              // the improved handling of the cars (read once)
        bool unlocked = false;             // every driver, car and track open, without touching what was saved (read once)
        bool replaceTextures = true;       // use the pictures of the packs below
        std::wstring textures;             // folders of texture packs, the first ones win, separated by |
        std::wstring textureDump;          // where to save the pictures that have none, empty: nowhere
        uint32_t samples = 8u;             // how finely the 3D is drawn
        uint32_t first = 0; // the fineness "Automática" begins with
        bool automatic = true;             // ... and the game itself may take less when the computer cannot keep the rate
        int light = 60;                    // glow, depth and colour added to the picture, 0 to 100
        int smooth = 2;                    // jagged edges: 0 as they are, 1 cheap, 2 good, 3 strongest
        Shape shape = Shape::Fill;
        int sharpen = 0, volume = 100, pad = 0, fps = 0; // fps: 1 the number, 2 the panel with everything
        int gameSound = 100, musicSound = 100, rainSound = 100, snowSound = 100; // of the volume: the game without its music, the music, rain and thunder, snow and wind
        float deadzone = 0.0f;
        int keys[InputCount] = {};         // raylib keys, 0 = none
        std::string buttons[InputCount];   // "FaceSouth", "+LeftTrigger"...
    };
    const std::filesystem::path &home();           // the folder of the program
    void load();                                   // reads config.ini (missing: defaults)
    const Settings &get();                         // the newest; a reference stays good
    float gameAspect();                            // the shape the game has to draw for: 4/3 unless a wide one was chosen
    bool wideLayout();                             // the panel and the menus made for 16:9 or those for 4:3: chosen when the game asks first
    void windowSize(int width, int height);        // told by the window, for Shape::Fill
    bool paused();
    void pause(bool on);
}
#endif
