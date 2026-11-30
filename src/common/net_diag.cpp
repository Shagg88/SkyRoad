// Diagnostic (2026-11-05, crossplay's last difference): env CS_NET_DIAG=1 logs every control the game activates
// through 0x133550 (US 0x130160, thiscall Activate(name): finds the registered control by name, gives it a slot and
// a serial; "Control %s not registered" if none), with the slot (+4) and serial (+6) it got. A Japanese host and a US
// host logged side by side show where their numbering parts. Off unless the variable is set.
#include <cstdint>
#include <cstdlib>

#include "core/log.h"
#include "kernel/kernel.h"
#include "xdk/hle.h"

namespace {
bool On() {
    static const bool on = [] {
        const char* e = std::getenv("CS_NET_DIAG");
        return e && e[0] == '1';
    }();
    return on;
}
int g_lines = 0;

template <auto Orig, class Ctx, class Base>
void Activate(Ctx& ctx, Base base) {
    uint32_t name = kernel::R32(ctx.esp + 4);
    Orig(ctx, base);
    if (!On() || g_lines >= 3000) return;
    g_lines++;
    uint32_t obj = ctx.eax;
    const char* n = name >= 0x10000 ? static_cast<const char*>(kernel::HostPtr(name)) : "?";
    if (!obj) {
        LOGR("netdiag: activate %s -> none", n);
        return;
    }
    uint32_t w = kernel::R32(obj + 4);
    LOGR("netdiag: activate %s -> slot %u serial %u", n, w & 0xFFFF, w >> 16);
}
}  // namespace

#ifdef CS_US
X86_EXTERN_FUNC(__imp__sub_00130160);
X86_FUNC(sub_00130160) { Activate<__imp__sub_00130160>(ctx, base); }
#else
X86_EXTERN_FUNC(__imp__sub_00133550);
X86_FUNC(sub_00133550) { Activate<__imp__sub_00133550>(ctx, base); }
#endif
