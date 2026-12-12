#include "nsmbw_va.h"  // NSMBW_VA: NSMBW addresses below are PAL rev 1, mapped per game version
#include "memory.h"
#include "guest_interrupt_context.h"
#include "hle_stubs.h"
#include "ppc_runtime.h"
#include "audio_backend.h"
#include "ax_dsp.h"
#include "music_attenuation.h"
#include "runtime_log.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <mutex>
#include <vector>

namespace {
constexpr uint32_t kDefaultSampleRate = 32000u;
constexpr uint32_t kAudioChannels = 2u;
constexpr uint32_t kBytesPerSample = 2u;
// The four AI library globals this HLE stands in for. Both titles link the same SDK but at
// their own addresses, so they are selected per product. NSMBW's were read off its own AIInit
// (0x8019F330): it stores its callback_stack_switch argument to r13-0x51B4, zeroes the DMA
// callback at r13-0x51B0, and sets the init flag at r13-0x51E8 last; the DMA interrupt handler
// at 0x8019F4EC sets and clears the busy flag at r13-0x51E4. r13 is 0x8042F980 for NSMBW.
// The relative layout matches MKW's (initialized/busy adjacent, stack-switch/dma-callback
// adjacent), which is the cross-check that these are the same four variables.
#ifdef MKW_RUNTIME_PRODUCT_NSMBW
constexpr uint32_t kAIInitializedAddr = NSMBW_VA(0x8042A798u);
constexpr uint32_t kAICallbackBusyAddr = NSMBW_VA(0x8042A79Cu);
constexpr uint32_t kAICallbackStackSwitchAddr = NSMBW_VA(0x8042A7CCu);
constexpr uint32_t kAIDmaCallbackAddr = NSMBW_VA(0x8042A7D0u);
#else
constexpr uint32_t kAIInitializedAddr = NSMBW_VA(0x80386448u);
constexpr uint32_t kAICallbackBusyAddr = NSMBW_VA(0x8038644Cu);
constexpr uint32_t kAICallbackStackSwitchAddr = NSMBW_VA(0x8038647Cu);
constexpr uint32_t kAIDmaCallbackAddr = NSMBW_VA(0x80386480u);
#endif

// Max completed 3 ms DMA blocks delivered per tick. Draining several at once catches up
// backlog from a long frame without letting a large stall spiral into an unbounded loop.
constexpr int kMaxBlocksPerTick = 4;

struct AIDmaState {
    std::mutex mutex;
    uint32_t startAddr = 0;
    uint32_t registerStartAddr = 0;
    uint32_t length = 0;
    uint32_t callback = 0;
    bool enabled = false;
    uint32_t sampleRate = kDefaultSampleRate;
    uint32_t bytesLeft = 0;
    double accumulatorSeconds = 0.0;
    bool tickActive = false;
    bool loggedBackendFailure = false;
    bool loggedMissingCallback = false;
    bool loggedAccessFailure = false;
};

AIDmaState g_ai{};

bool AudioBacklogLoggingEnabled() {
    static const bool enabled = std::getenv("NSMBW_LOG_AUDIO_BACKLOG") != nullptr;
    return enabled;
}

double DmaBlockSeconds(uint32_t length, uint32_t sampleRate) {
    return static_cast<double>(length) / (static_cast<double>(sampleRate) * kAudioChannels * kBytesPerSample);
}

// Audio degradation is invisible to the player except as silence, so every
// notice below reaches stderr unconditionally. The ones that sit on the
// per-DMA-frame path keep their one-shot latch in g_ai.
void ReportAudioProblem(const char* who, const char* what) {
    RT_LOGF(RT_TAG_AUDIO, "%s: %s\n", who, what);
    std::fflush(stderr);
}

bool EnsureAudioBackend(uint32_t sampleRate) {
    return AudioBackend::Instance().Init(sampleRate, kAudioChannels);
}

uint32_t EncodeAIDmaStartRegister(uint32_t startAddr) {
    return startAddr & 0x1fffffe0u;
}

uint32_t EncodeAIDmaLengthRegister(uint32_t length) {
    return length & 0x000fffe0u;
}

bool PushAudioBlock(uint32_t startAddr, uint32_t length) {
    if (startAddr == 0 || length == 0) {
        return false;
    }
    const uint32_t bytes = length;
    const uint8_t* src = nullptr;
    try {
        src = static_cast<const uint8_t*>(Memory::GetPointer(startAddr, bytes));
    } catch (const Memory::AccessViolation&) {
        src = nullptr;
    }

    if (src) {
        return AudioBackend::Instance().PushWiiAiSamplesBE16(src, bytes);
    }

    const uint32_t sampleCount = bytes / kBytesPerSample;
    if (sampleCount == 0) {
        return false;
    }
    std::vector<int16_t> samples(sampleCount);
    try {
        for (uint32_t i = 0; i < sampleCount; ++i) {
            const uint32_t addr = startAddr + i * kBytesPerSample;
            samples[i] = static_cast<int16_t>(Memory::Read16(addr));
        }
    } catch (const Memory::AccessViolation&) {
        return false;
    }
    // Memory::Read16 has converted endianness, but the Wii AI frame order is
    // still right, left. Convert it to the host's left, right convention.
    for (uint32_t i = 0; i + 1 < sampleCount; i += 2) {
        std::swap(samples[i], samples[i + 1]);
    }
    return AudioBackend::Instance().PushSamplesLE16(samples.data(), samples.size());
}

} // namespace

extern "C" void AIClockInit_801A1138(uint32_t clock_mode)
{
    // clock_mode is unused: AID/DSP rate is controlled separately by AI state, and
    // treating it as a sample-rate switch would break Wii AX's normal 32 kHz cadence.
    (void)clock_mode;
    uint32_t rate = kDefaultSampleRate;
    {
        std::lock_guard<std::mutex> lock(g_ai.mutex);
        rate = g_ai.sampleRate;
    }
    if (!EnsureAudioBackend(rate)) {
        ReportAudioProblem("__AIClockInit", "audio backend init failed");
    }
}

PPC_NATIVE_OVERRIDE_VOID(801A1138, AIClockInit_801A1138, (uint32_t clock_mode), (clock_mode));

extern "C" void OSInitAudioSystem_801A1358()
{
    AIClockInit_801A1138(1);
    AxDspHle::InitAram();
    AxDspHle::Init();
    if (!EnsureAudioBackend(kDefaultSampleRate)) {
        ReportAudioProblem("__OSInitAudioSystem", "audio backend init failed");
    }
}

PPC_NATIVE_OVERRIDE_VOID(801A1358, OSInitAudioSystem_801A1358, (), ());

extern "C" void OSStopAudioSystem_801A1520()
{
    {
        std::lock_guard<std::mutex> lock(g_ai.mutex);
        g_ai.enabled = false;
        g_ai.registerStartAddr = 0;
        g_ai.bytesLeft = 0;
        g_ai.accumulatorSeconds = 0.0;
    }
    AxDspHle::Stop();
}

PPC_NATIVE_OVERRIDE_VOID(801A1520, OSStopAudioSystem_801A1520, (), ());



// Do NOT stub Audio__Manager__Init_80717150 / Audio__Manager__InitSelf_8071724c: they must
// run translated to init AudioHandleHolder::sInstance, or createSceneSoundManager NULL-vtable crashes.


extern "C" void AIInit_801240b0(uint32_t callback_stack_switch)
{
    const uint32_t rate = kDefaultSampleRate;
    uint32_t initialized = 0;
    const bool alreadyInitialized = Memory::TryRead32(kAIInitializedAddr, initialized) && initialized == 1u;
    {
        std::lock_guard<std::mutex> lock(g_ai.mutex);
        g_ai.sampleRate = rate;
        if (!alreadyInitialized) {
            g_ai.callback = 0;
            g_ai.loggedMissingCallback = false;
            g_ai.loggedAccessFailure = false;
        }
    }
    if (!alreadyInitialized) {
        Memory::TryWrite32(kAIDmaCallbackAddr, 0);
        Memory::TryWrite32(kAICallbackBusyAddr, 0);
        Memory::TryWrite32(kAICallbackStackSwitchAddr, callback_stack_switch);
        Memory::TryWrite32(kAIInitializedAddr, 1);
    }
    if (!EnsureAudioBackend(rate)) {
        ReportAudioProblem("AIInit", "audio backend init failed");
    } else {
        RT_LOG(RT_TAG_AUDIO) << "AIInit_801240b0 called: Audio subsystem initialized (HLE)" << std::endl;
    }
}

PPC_NATIVE_OVERRIDE_VOID(801240b0, AIInit_801240b0, (uint32_t callback_stack_switch), (callback_stack_switch));

extern "C" uint32_t AICheckInit_80124094()
{
    uint32_t initialized = 0;
    Memory::TryRead32(kAIInitializedAddr, initialized);
    return initialized;
}
REGISTER_NATIVE_FUNCTION(0x80124094, AICheckInit_80124094);



extern "C" void DSPInit_8015d444()
{
    AxDspHle::Init();
    RT_LOG(RT_TAG_AUDIO) << "DSPInit_8015d444 called: DSP hardware boundary initialized (HLE)" << std::endl;
}

PPC_NATIVE_OVERRIDE_VOID(8015d444, DSPInit_8015d444, (), ());

extern "C" uint32_t DSPCheckInit_8015d504()
{
    return AxDspHle::CheckInit();
}
REGISTER_NATIVE_FUNCTION(0x8015D504, DSPCheckInit_8015d504);

extern "C" uint32_t DSPAddTask_8015d50c(uint32_t task_ptr)
{
    return AxDspHle::AddTask(task_ptr);
}
REGISTER_NATIVE_FUNCTION(0x8015D50C, DSPAddTask_8015d50c);

extern "C" void __DSP_boot_task_8015dc60(uint32_t task_ptr)
{
    AxDspHle::AssertTask(task_ptr);
    RT_LOG(RT_TAG_AUDIO) << "__DSP_boot_task called: booted DSP task at 0x"
              << std::hex << task_ptr << std::dec << std::endl;
}

PPC_NATIVE_OVERRIDE_VOID(8015dc60, __DSP_boot_task_8015dc60, (uint32_t task_ptr), (task_ptr));


extern "C" void __AXOutInitDSP_801269bc(CpuContext* ctx)
{
    AxDspHle::InitForAXOut(ctx);
    RT_LOG(RT_TAG_AUDIO) << "__AXOutInitDSP called: native AX/DSP HLE initialized." << std::endl;
}

PPC_NATIVE_OVERRIDE_VOID(801269bc, __AXOutInitDSP_801269bc, (CpuContext* ctx), (ctx));



extern "C" void AIInitDMA_80123fcc(uint32_t start_addr, uint32_t length)
{
    std::lock_guard<std::mutex> lock(g_ai.mutex);
    g_ai.startAddr = start_addr;
    g_ai.registerStartAddr = EncodeAIDmaStartRegister(start_addr);
    g_ai.length = EncodeAIDmaLengthRegister(length);
    g_ai.bytesLeft = g_ai.length;
}

PPC_NATIVE_OVERRIDE_VOID(80123fcc, AIInitDMA_80123fcc, (uint32_t start_addr, uint32_t length), (start_addr, length));



// AIRegisterDMACallback stores the callback in the guest global at 0x80386480.
// Returns the old callback pointer.
extern "C" uint32_t AIRegisterDMACallback_80123f88(uint32_t callback)
{
    uint32_t old_callback = 0;
    Memory::TryRead32(kAIDmaCallbackAddr, old_callback);
    Memory::TryWrite32(kAIDmaCallbackAddr, callback);
    {
        std::lock_guard<std::mutex> lock(g_ai.mutex);
        g_ai.callback = callback;
        g_ai.loggedMissingCallback = false;
    }
    return old_callback;
}
PPC_NATIVE_OVERRIDE(80123f88, AIRegisterDMACallback_80123f88, uint32_t, (uint32_t callback), (callback));

// AIStartDMA toggles the AI DMA control register on hardware. Keep the guest-visible
// DMA state here and let the VI tick advance the hardware boundary.
extern "C" void AIStartDMA_80124048()
{
    const uint32_t rate = kDefaultSampleRate;
    {
        std::lock_guard<std::mutex> lock(g_ai.mutex);
        g_ai.sampleRate = rate;
        g_ai.enabled = true;
        g_ai.bytesLeft = g_ai.length;
    }
    if (!EnsureAudioBackend(rate)) {
        ReportAudioProblem("AIStartDMA", "audio backend init failed");
    }
}

PPC_NATIVE_OVERRIDE_VOID(80124048, AIStartDMA_80124048, (), ());

extern "C" uint32_t AIGetDMABytesLeft_8012405c()
{
    std::lock_guard<std::mutex> lock(g_ai.mutex);
    return g_ai.bytesLeft;
}
PPC_NATIVE_OVERRIDE(8012405C, AIGetDMABytesLeft_8012405c, uint32_t, (), ());

extern "C" uint32_t AIGetDMAStartAddr_8012406c()
{
    std::lock_guard<std::mutex> lock(g_ai.mutex);
    return g_ai.registerStartAddr;
}
PPC_NATIVE_OVERRIDE(8012406C, AIGetDMAStartAddr_8012406c, uint32_t, (), ());

extern "C" uint32_t AIGetDMALength_80124084()
{
    std::lock_guard<std::mutex> lock(g_ai.mutex);
    return g_ai.length;
}
PPC_NATIVE_OVERRIDE(80124084, AIGetDMALength_80124084, uint32_t, (), ());

// Register-level view of the DMA state for runtime/src/hle/dsp.cpp, which maps the AI DMA
// registers in the DSP block (0xCC005030-0xCC00503A) onto this HLE. Needed because NSMBW's
// translator inlines AIStartDMA / AIGetDMABytesLeft / AIGetDMAStartAddr / AIGetDMALength into
// their single AX call sites, so the guest reaches those registers directly there and an
// address-level override cannot intercept it (CLAUDE.md, "inlining defeats address-based
// overrides").
extern "C" uint32_t AI_HLE_DmaEnabled()
{
    std::lock_guard<std::mutex> lock(g_ai.mutex);
    return g_ai.enabled ? 1u : 0u;
}

extern "C" uint32_t AIGetDSPSampleRate_8012409c()
{
    std::lock_guard<std::mutex> lock(g_ai.mutex);
    // SDK AIGetDSPSampleRate returns AIDFR^1: 0 for 32 kHz, 1 for 48 kHz.
    return (g_ai.sampleRate == 48000u) ? 1u : 0u;
}
PPC_NATIVE_OVERRIDE(8012409C, AIGetDSPSampleRate_8012409c, uint32_t, (), ());

extern "C" void DSPSendMailToDSP_8015d430(uint32_t mail)
{
    AxDspHle::SendMailToDSP(mail);
}
PPC_NATIVE_OVERRIDE_VOID(8015D430, DSPSendMailToDSP_8015d430, (uint32_t mail), (mail));

extern "C" void SoundPlayerSetVolume_800a35e0(uint32_t soundPlayer, float volume)
{
    MusicAttenuation::SetSoundPlayerVolume(soundPlayer, volume);
}

PPC_NATIVE_OVERRIDE_VOID(800A35E0, SoundPlayerSetVolume_800a35e0,
              (uint32_t soundPlayer, float volume), (soundPlayer, volume));

extern "C" uint32_t DSPCheckMailToDSP_8015d3fc()
{
    return AxDspHle::CheckMailToDSP();
}
PPC_NATIVE_OVERRIDE(8015D3FC, DSPCheckMailToDSP_8015d3fc, uint32_t, (), ());

extern "C" uint32_t DSPCheckMailFromDSP_8015d40c()
{
    return AxDspHle::CheckMailFromDSP();
}
REGISTER_NATIVE_FUNCTION(0x8015D40C, DSPCheckMailFromDSP_8015d40c);

extern "C" uint32_t DSPReadMailFromDSP_8015d41c()
{
    return AxDspHle::ReadMailFromDSP();
}
REGISTER_NATIVE_FUNCTION(0x8015D41C, DSPReadMailFromDSP_8015d41c);

extern "C" uint32_t DSPAssertTask_8015d57c(uint32_t taskPtr)
{
    return AxDspHle::AssertTask(taskPtr);
}
PPC_NATIVE_OVERRIDE(8015D57C, DSPAssertTask_8015d57c, uint32_t, (uint32_t taskPtr), (taskPtr));

// Each delivered block runs the AI DMA callback and deferred AX task callbacks before the
// next block, preserving the SoundThread/DSP interleave order real hardware provides.
// NSMBW_LOG_AUDIO_BACKLOG: host time per stage of the block loop (mix-worker join, SDL push, the
// guest's AI DMA callback, i.e. AX and nw4r::snd running as translated code).
std::atomic<uint64_t> g_stageJoinNanos{0};
std::atomic<uint64_t> g_stagePushNanos{0};
std::atomic<uint64_t> g_stageCallbackNanos{0};
extern std::atomic<uint64_t> g_pollCalls;
extern std::atomic<uint64_t> g_pollNanos;

namespace {
// NSMBW_LOG_AUDIO_BACKLOG=1: every 2 s, the AI accumulator (wall-clock audio time owed to the guest
// and not yet delivered as DMA blocks), blocks delivered vs. real time, and host time spent inside the
// block loop (AX mix join + the guest's AI callback chain). A backlog that keeps growing means the
// host cannot run the game's audio in real time.
void LogAudioBacklog(int blocks, std::chrono::steady_clock::duration spent, double audioSeconds)
{
    static auto windowStart = std::chrono::steady_clock::now();
    static uint64_t windowBlocks = 0;
    static uint64_t windowTicks = 0;
    static uint64_t windowCappedTicks = 0;
    static double windowAudioSeconds = 0.0;
    static std::chrono::steady_clock::duration windowSpent{};
    windowBlocks += static_cast<uint64_t>(blocks);
    ++windowTicks;
    windowCappedTicks += blocks >= kMaxBlocksPerTick ? 1 : 0;
    windowAudioSeconds += audioSeconds;
    windowSpent += spent;
    const auto now = std::chrono::steady_clock::now();
    const double elapsed = std::chrono::duration<double>(now - windowStart).count();
    if (elapsed < 2.0) {
        return;
    }
    double backlog = 0.0;
    {
        std::lock_guard<std::mutex> lock(g_ai.mutex);
        backlog = g_ai.accumulatorSeconds;
    }
    std::fprintf(stderr,
                 "[nsmbw][audio] backlog=%.3f s blocks=%llu (%.0f%% of real time) ticks=%llu capped=%llu "
                 "host time in block loop=%.0f ms per %.1f s t_ns=%lld\n",
                 backlog, static_cast<unsigned long long>(windowBlocks),
                 100.0 * windowAudioSeconds / elapsed,
                 static_cast<unsigned long long>(windowTicks), static_cast<unsigned long long>(windowCappedTicks),
                 std::chrono::duration<double, std::milli>(windowSpent).count(), elapsed,
                 static_cast<long long>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                     now.time_since_epoch()).count()));
    std::fprintf(stderr, "[nsmbw][audio]   stages: mix-worker join %.1f ms, SDL push %.1f ms, guest callback %.1f ms\n",
                 g_stageJoinNanos.exchange(0) / 1e6, g_stagePushNanos.exchange(0) / 1e6,
                 g_stageCallbackNanos.exchange(0) / 1e6);
    const uint64_t polls = g_pollCalls.exchange(0, std::memory_order_relaxed);
    const uint64_t pollNanos = g_pollNanos.exchange(0, std::memory_order_relaxed);
    std::fprintf(stderr, "[nsmbw][audio]   scheduler polls=%llu (%.0f/s) total poll time=%.1f ms per %.1f s\n",
                 static_cast<unsigned long long>(polls), static_cast<double>(polls) / elapsed,
                 static_cast<double>(pollNanos) / 1e6, elapsed);
    windowStart = now;
    windowBlocks = windowTicks = windowCappedTicks = 0;
    windowAudioSeconds = 0.0;
    windowSpent = {};
}
} // namespace

void Audio_HLE_Tick(CpuContext* ctx, uint32_t deltaMicros)
{
    {
        std::lock_guard<std::mutex> lock(g_ai.mutex);
        if (!g_ai.enabled || g_ai.startAddr == 0 || g_ai.length == 0 || g_ai.sampleRate == 0) {
            return;
        }
        // SoundThread can hit the idle scheduler before the outer AXOut frame finishes.
        // Accrue the elapsed time without entering the singleton AI/AX device again.
        g_ai.accumulatorSeconds += static_cast<double>(deltaMicros) / 1'000'000.0;
        if (g_ai.tickActive) {
            return;
        }
        g_ai.tickActive = true;
    }

    // Resets tickActive on early return; the normal exit path disarms this and clears the
    // flag itself while already holding the mutex, avoiding a redundant lock acquisition.
    struct ActiveTickReset {
        bool armed = true;
        ~ActiveTickReset()
        {
            if (!armed) {
                return;
            }
            std::lock_guard<std::mutex> lock(g_ai.mutex);
            g_ai.tickActive = false;
        }
    } activeTickReset;

    CpuContext* cpu = ctx ? ctx : &GetPersistentCpuContext();
    CpuContextScope scope(cpu);

    using Clock = std::chrono::steady_clock;
    const bool timed = AudioBacklogLoggingEnabled();
    int blocksCompleted = 0;
    double audioSeconds = 0.0;
    const auto drainStart = timed ? Clock::now() : Clock::time_point{};
    while (blocksCompleted < kMaxBlocksPerTick) {
        uint32_t startAddr, length, callback, sampleRate;
        double blockDuration;
        // Guest callbacks can stop DMA or reprogram its next transfer. Read
        // the current descriptor and claim its elapsed time under one lock.
        {
            std::lock_guard<std::mutex> lock(g_ai.mutex);
            if (!g_ai.enabled || g_ai.startAddr == 0 || g_ai.length == 0 || g_ai.sampleRate == 0) {
                break;
            }
            startAddr = g_ai.startAddr;
            length = g_ai.length;
            callback = g_ai.callback;
            sampleRate = g_ai.sampleRate;
            blockDuration = DmaBlockSeconds(length, sampleRate);
            if (g_ai.accumulatorSeconds < blockDuration) {
                break;
            }
            g_ai.accumulatorSeconds -= blockDuration;
            g_ai.bytesLeft = 0;
        }

        // Everything below reads what the AX mix wrote (PushAudioBlock) or runs guest code
        // that reads its PB write-back and aux buffers (__AXOutNewFrame via the AI DMA
        // callback), so the mix worker must finish first; the join also publishes its
        // aux-out shadow.
        const auto stageJoin = timed ? Clock::now() : Clock::time_point{};
        AxDspHle::JoinMixWorker();
        const auto stagePush = timed ? Clock::now() : Clock::time_point{};
        if (timed) {
            g_stageJoinNanos.fetch_add(static_cast<uint64_t>((stagePush - stageJoin).count()), std::memory_order_relaxed);
        }

        if (!EnsureAudioBackend(sampleRate)) {
            std::lock_guard<std::mutex> lock(g_ai.mutex);
            if (!g_ai.loggedBackendFailure) {
                g_ai.loggedBackendFailure = true;
                ReportAudioProblem("Audio", "audio backend unavailable; dropping samples");
            }
        } else {
            const bool pushed = PushAudioBlock(startAddr, length);
            if (timed) {
                g_stagePushNanos.fetch_add(static_cast<uint64_t>((Clock::now() - stagePush).count()), std::memory_order_relaxed);
            }
            if (!pushed) {
                std::lock_guard<std::mutex> lock(g_ai.mutex);
                if (!g_ai.loggedAccessFailure) {
                    g_ai.loggedAccessFailure = true;
                    ReportAudioProblem("Audio", "failed to read DMA buffer; disabling audio DMA");
                }
                g_ai.enabled = false;
                return;
            }
        }

        if (callback != 0) {
            // Pointer lookup avoids copying the registry record per audio block.
            const auto* info = TranslatedFunctionRegistry::FindByAddressPtr(callback);
            if (!info || !info->rawCpuInvoker) {
                std::lock_guard<std::mutex> lock(g_ai.mutex);
                if (!g_ai.loggedMissingCallback) {
                    g_ai.loggedMissingCallback = true;
                    ReportAudioProblem("Audio", "AI DMA callback not registered; skipping");
                }
            } else {
                Memory::TryWrite32(kAICallbackBusyAddr, 1);
                const auto stageCallback = timed ? Clock::now() : Clock::time_point{};
                try {
                    InvokeIndirectCpu(callback, cpu);
                } catch (...) {
                    Memory::TryWrite32(kAICallbackBusyAddr, 0);
                    throw;
                }
                if (timed) {
                    g_stageCallbackNanos.fetch_add(static_cast<uint64_t>((Clock::now() - stageCallback).count()),
                                                   std::memory_order_relaxed);
                }
                Memory::TryWrite32(kAICallbackBusyAddr, 0);
                AxDspHle::ServiceDeferredCallbacks();
            }
        }

        ++blocksCompleted;
        if (timed) {
            audioSeconds += blockDuration;
        }
    }

    {
        std::lock_guard<std::mutex> lock(g_ai.mutex);
        if (g_ai.enabled && g_ai.length != 0 && g_ai.sampleRate != 0) {
            const double blockProgress = g_ai.accumulatorSeconds / DmaBlockSeconds(g_ai.length, g_ai.sampleRate);
            g_ai.bytesLeft = blockProgress < 1.0
                ? g_ai.length - static_cast<uint32_t>(g_ai.length * blockProgress)
                : g_ai.length;
        }
        g_ai.tickActive = false;
        activeTickReset.armed = false;
    }
    if (timed) {
        LogAudioBacklog(blocksCompleted, Clock::now() - drainStart, audioSeconds);
    }
}

namespace {

// Wall-clock delta since the previous poll, from whichever pump ran it. All
// pumps live on the guest thread, so the one thread_local cursor is shared and
// no interval is ever counted twice or dropped between them.
int64_t ConsumeAudioPollDeltaMicros()
{
    using Clock = std::chrono::steady_clock;
    static thread_local Clock::time_point lastPoll = Clock::now();

    const Clock::time_point now = Clock::now();
    auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(now - lastPoll).count();
    lastPoll = now;

    if (elapsed < 0) {
        elapsed = 0;
    }

    // Cap the catch-up interval after a debugger pause or host stall; backlog drains via
    // kMaxBlocksPerTick per pass. Never return early on a zero delta: two scheduler passes
    // can land in the same microsecond and the backlog still needs servicing.
    constexpr int64_t kMaxPollDeltaMicros = 100'000;
    return std::min(elapsed, kMaxPollDeltaMicros);
}

} // namespace

// NSMBW_LOG_AUDIO_BACKLOG also times every scheduler poll (calls/s and total host time), the
// ground truth for the profiler's attribution of idle-loop time to Audio_HLE_Poll.
std::atomic<uint64_t> g_pollCalls{0};
std::atomic<uint64_t> g_pollNanos{0};

void Audio_HLE_Poll(CpuContext* ctx)
{
    const bool timed = AudioBacklogLoggingEnabled();
    const auto start = timed ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    MusicAttenuation::TickGuest();
    Audio_HLE_Tick(ctx, static_cast<uint32_t>(ConsumeAudioPollDeltaMicros()));
    if (timed) {
        g_pollCalls.fetch_add(1, std::memory_order_relaxed);
        g_pollNanos.fetch_add(static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                  std::chrono::steady_clock::now() - start).count()),
                              std::memory_order_relaxed);
    }
}

void Audio_HLE_PollDeferred()
{
    if (!OS_HLE_InterruptsEnabled()) {
        // Leave the elapsed interval unconsumed so the next poll still sees it.
        return;
    }

    GuestInterruptCallbackContext interrupt;
    CpuContext* cpu = interrupt.get();

    OS_HLE_BeginDeferredGuestCallbacks();
    try {
        Audio_HLE_Tick(cpu, static_cast<uint32_t>(ConsumeAudioPollDeltaMicros()));
    } catch (...) {
        OS_HLE_EndDeferredGuestCallbacks();
        throw;
    }
    OS_HLE_EndDeferredGuestCallbacks();
}
