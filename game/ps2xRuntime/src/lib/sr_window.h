#ifndef SR_WINDOW_H
#define SR_WINDOW_H
// The Windows side of the game's window.
namespace srwin
{
    constexpr unsigned kMessage = 0x8000u + 0x51u; // WM_APP + 0x51 from the launcher: 0 go on, 1 pause, 2 read the settings again
    void precise();                   // first thing: Windows must wake the threads on time, also behind other windows
    void attach(void *window);        // after the window was made
    void place(float shape);          // centred, most of the screen's height
    // Window: with its frame. Borderless: covers the monitor and lets other windows come in front.
    // Full: covers it above everything, and steps aside (minimised) when the person goes to another program.
    enum class Screen { Window, Borderless, Full };
    void screen(Screen wanted);
    Screen screen();
    // A window of exactly the monitor's size goes past Windows straight to the monitor, and a picture that comes late tears. With one line more, below
    // the edge where nobody sees it, Windows puts the pictures together as it does for every window: nothing tears, and nothing has to wait.
    void together(bool wanted);
    int height(int whole);            // the height that is seen, of a window that is so high
    unsigned refresh();               // the monitor's own rate now, in Hz
    void follow(unsigned rate);       // every picture: the pace the monitor should have while the game is in front and fills it; 0: its own
    // How busy the computer is, for the log: processor time (tenths of a microsecond) of the game, of all, and of nobody.
    struct Work { unsigned long long mine, all, idle, freeMemory; bool hidden, behind; };
    Work work();
    bool takeReload();                // the launcher asked for it since the last call
    bool takeToggle();                // Alt+Enter or F11 since the last call
    void message(const wchar_t *text); // a box over everything else, before or after the game
}
#endif
