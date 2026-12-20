// mkw100 racers-1024: the forced finish past 255 racers without nesting.
//
// Once racer 0 (local player 0) finishes a GP or VS race, the race ends for everyone
// (GMDataVS/GMDataGP::CanRaceEnd, vf_0x8, return racer 0's finished bit). Each finish goes through
// Raceinfo::EndPlayerRace (0x80533C6C), which then calls the mode's vf_0x24 (GMData base,
// 0x80533C34) with the number of finished racers and the racer count. While racers are still out,
// vf_0x24 calls vf_0xC (GMData::UpdateLocalPlayer, 0x80535DE8): a loop over all racers that gives
// each one still racing an estimated time (0x805342E8, then RaceinfoPlayer::EndRace 0x805347F4).
// Those finishes go through EndPlayerRace too, so vf_0x24 starts the loop again, one level deeper:
// the game nests one level per racer still out. With 12 racers that is at most 11 levels.
//
// Past 255 racers it is up to a thousand. Each level takes 0xB0 bytes of the 64 KiB guest main
// stack (0x80389180..0x80399180), so beyond about 330 levels the stack runs over the DOL's .sdata2,
// .sbss, .sdata and .bss. At 1024 racers with racer 0 finishing near the front the host stack also
// overflows (exception 0xC00000FD); racer 0 finishing 423rd (about 600 levels) still fit the host
// stack but already ran over the guest one.
//
// Here, past 255 racers, a nested vf_0x24 that would start the loop again returns 0 at once. The
// loop one level up is still running and gives the next racer still out its time, in the order the
// nested loops would (both go by racer index and skip finished racers), so the times come out the
// same. Returning 0 instead of the game's 1 keeps EndPlayerRace from setting the race stage (3) at
// that level; as in the game, it is first set when the last racer's finish finds everyone finished.

#include "abi_bridge.h"
#include "guest_function_imports.h"
#include "guest_abi/wide_bytes.h"
#include "runtime_log.h"

#include <cstdint>

namespace forced_finish {
uint32_t g_depth = 0;      // vf_0x24 calls running (the outer one runs the loop)
uint32_t g_flattened = 0;  // nested loop starts skipped since the outer call began
}  // namespace forced_finish

extern "C" void GMData_EndRaceIfAllOut_80533c34(CpuContext* ctx) {
    namespace ff = forced_finish;
    if (!WideBytes::Enabled()) {
        MKW_GUEST_NEXT(80533C34)(ctx);
        return;
    }
    const uint32_t finished = ctx->gpr[4];
    const uint32_t racers = ctx->gpr[5];
    if (ff::g_depth > 0 && finished < racers) {
        ++ff::g_flattened;
        ctx->gpr[3] = 0;
        return;
    }
    ++ff::g_depth;
    MKW_GUEST_NEXT(80533C34)(ctx);
    --ff::g_depth;
    if (ff::g_depth == 0 && ff::g_flattened != 0) {
        RT_LOGF("forced-finish", "past 255 racers: %u racers given their time without nesting\n",
                ff::g_flattened);
        ff::g_flattened = 0;
    }
}
REGISTER_NATIVE_WRAPPER_AS(0x80533C34, GMData_EndRaceIfAllOut_80533c34, "GMData_EndRaceIfAllOut_80533c34");
