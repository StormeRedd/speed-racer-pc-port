#ifndef SR_BOOT_H
#define SR_BOOT_H
#include <filesystem>
namespace srboot
{
    // Finds the ISO (command line or config.ini), checks that it is the game this program was made from,
    // puts its small files beside the program. False: the person was told what is missing.
    bool prepare(std::filesystem::path &elf);
}
#endif
