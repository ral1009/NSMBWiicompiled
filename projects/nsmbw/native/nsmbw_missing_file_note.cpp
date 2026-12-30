// Remembers the last screen file the game looked for and did not find (2026-12-30).
//
// 0x802B6860 is nw4r::lyt::ArcResourceAccessor::GetResource(type, name, size*): it looks a name up in an
// open layout archive and returns null when it isn't there. The game does not check: in GitHub issue 42 a
// mod's corseClear.arc lacked the layout, the layout object stayed without a root pane, and the next
// virtual call jumped to address 0. That crash names an address; this names the file.
// The body is the translated one (build/nsmbw/functions/func_802B6860.cpp) written out: it only
// reorders its arguments for FindNameResource (0x802B6620) on the accessor's handle (+4) and root (+48).
#include "nsmbw_va.h"  // NSMBW_VA / NSMBW_FUNC: guest addresses are PAL rev 1, mapped per version
#include <cstdint>
#include "hle_stubs.h"
#include "ppc_runtime.h"
#include "abi_bridge.h"
#include "memory.h"
#include "recomp_mod_loader.h"

// runtime/src/product/nsmbw_crash_summary.cpp
namespace nsmbw_crash_summary { void NoteMissingFile(const char* name) noexcept; }

extern "C" void NsmbwLytGetResource_802B6860(CpuContext* MKW_RESTRICT ctx)
{
    const uint32_t accessor = ctx->gpr[3], type = ctx->gpr[4], name = ctx->gpr[5], size = ctx->gpr[6];
    ctx->gpr[0] = name;
    ctx->gpr[3] = accessor + 4;
    ctx->gpr[4] = accessor + 48;
    ctx->gpr[5] = type;
    ctx->gpr[6] = name;
    ctx->gpr[7] = size;
    ctx->gpr[8] = type;
    InvokeDirectCpu<NSMBW_VA(0x802B6620u)>(ctx);
    if (ctx->gpr[3] != 0 || name == 0) return;
    char text[64];
    size_t length = 0;
    for (; length + 1 < sizeof(text); ++length) {
        const auto c = static_cast<char>(MemoryInline::FlatRead8(name + static_cast<uint32_t>(length)));
        if (c == '\0') break;
        text[length] = c;
    }
    text[length] = '\0';
    nsmbw_crash_summary::NoteMissingFile(text);
}
PPC_NATIVE_OVERRIDE_VOID(802B6860, NsmbwLytGetResource_802B6860, (CpuContext* ctx), (ctx));
