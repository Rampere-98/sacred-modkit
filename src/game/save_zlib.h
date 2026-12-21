#pragma once

// [Agent] SaveZlibLevel: the zlib level of the game's save compressor (the block compressor 0x607520 pushes level 9 for
// compress2: ~2.9 s of frozen screen per save of A4's GAME13, 0.5 s at level 6). The stream stays a valid zlib one
// whatever the level, so the game loads it as before.
namespace SaveZlib
{
    // Code patch; outside a Patch transaction. `level` 0 (or out of 1..9) leaves the game alone. Writes the 2 bytes of
    // `push 9` only when the bytes there and the call after them are the ones expected; otherwise logs once and leaves
    // the game as it is. Returns whether the level was set (or already was).
    bool install(int level);
}
