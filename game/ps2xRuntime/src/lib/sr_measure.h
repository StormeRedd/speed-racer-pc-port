#pragma once
namespace srmeasure
{
    // "Analise minhas configurações": SpeedRacer.exe --medir. No window and nothing of the game: draws made-up pictures as heavy as
    // those of a race with srgpu.dll, times them, looks at the processor, the memory and the monitor, writes it all to cache/analise.txt and ends.
    int run();
    // SpeedRacer.exe --placa: can this computer's card draw the game at all? Writes cache/placa.txt and ends, in about a second.
    int card();
}
