#pragma once

// [Agent] in SacredBild.ini (read by config.cpp): settings of the training copies.
namespace Config
{
    struct Agent
    {
        // The zlib level of the game's own save compressor (SaveZlib): 0 = leave the game as it is (it compresses at 9),
        // 1..9 = that level. A lower level freezes the screen for a fraction of the time at a few percent more disk.
        int saveZlibLevel = 0;
    };
    inline Agent agent;
}
