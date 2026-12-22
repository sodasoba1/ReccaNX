// Measures the calls that the graphics driver (Mesa) makes to the system.  The
// Makefile gives the linker --wrap=<name> for each of them, so that calls to <name>
// come here first and __real_<name> is the original.  Mesa runs on the main thread.
#include "driver_report.hpp"

#include <GLES2/gl2.h>
#include <switch.h>

#include <cstdio>

namespace {

struct Report {
    u64 finish = 0;  // ticks: the last picture
    u64 submit = 0;  // commands to the graphics chip
    u64 buffer = 0;  // waiting for a free picture of the screen
    u64 queue = 0;   // handing a picture to the screen
    u64 fence = 0;   // waiting for the graphics chip
    u64 memory = 0;  // getting and giving back memory
    unsigned taken = 0;
    unsigned returned = 0;
    unsigned submits = 0;
    unsigned words = 0;   // of commands
    unsigned switches = 0; // to the next of the driver's four 512 KB command buffers
};
Report report;
u64 last_commands = 0; // address of the last ones
unsigned waiting_pictures = 0; // for the screen, after the last one was handed over

// The driver writes all its commands to one buffer until it is full, and skips the rest
// of it.  An address outside the last 512 KB is therefore the next buffer.  In a list,
// two entries of the driver's own come first (not in the very first list) and one last.
void count_commands(const NvGpuChannel& channel) {
    ++report.submits;
    for (u32 i = 2; i + 1 < channel.num_entries; ++i) {
        const u64 entry = channel.entries[i].desc;
        const u64 address = entry & 0xFFFFFFFFFFull;
        report.words += static_cast<unsigned>(entry >> 42) & 0x1FFFFFu;
        if (address < last_commands || address - last_commands >= 512u * 1024u) {
            ++report.switches;
        }
        last_commands = address;
    }
}

// Adds the time until the end of the scope.
class Timer {
public:
    explicit Timer(u64& total) : total_(total), start_(armGetSystemTick()) {}
    ~Timer() { total_ += armGetSystemTick() - start_; }
    Timer(const Timer&) = delete;
    Timer& operator=(const Timer&) = delete;

private:
    u64& total_;
    u64 start_;
};

double ms(u64 ticks) {
    return static_cast<double>(armTicksToNs(ticks)) / 1e6;
}

} // namespace

extern "C" {

Result __real_nvGpuChannelKickoff(NvGpuChannel* channel);
Result __wrap_nvGpuChannelKickoff(NvGpuChannel* channel) {
    count_commands(*channel);
    const Timer timer(report.submit);
    return __real_nvGpuChannelKickoff(channel);
}

Result __real_nwindowDequeueBuffer(NWindow* window, s32* slot, NvMultiFence* fence);
Result __wrap_nwindowDequeueBuffer(NWindow* window, s32* slot, NvMultiFence* fence) {
    const Timer timer(report.buffer);
    return __real_nwindowDequeueBuffer(window, slot, fence);
}

Result __real_bqQueueBuffer(Binder* binder, s32 slot, const BqBufferInput* input,
                            BqBufferOutput* output);
Result __wrap_bqQueueBuffer(Binder* binder, s32 slot, const BqBufferInput* input,
                            BqBufferOutput* output) {
    const Timer timer(report.queue);
    const Result result = __real_bqQueueBuffer(binder, slot, input, output);
    if (R_SUCCEEDED(result)) {
        waiting_pictures = output->numPendingBuffers;
    }
    return result;
}

Result __real_nvFenceWait(NvFence* fence, s32 timeout);
Result __wrap_nvFenceWait(NvFence* fence, s32 timeout) {
    const Timer timer(report.fence);
    return __real_nvFenceWait(fence, timeout);
}

Result __real_nvMapCreate(NvMap* map, void* address, u32 size, u32 align, NvKind kind,
                          bool cached);
Result __wrap_nvMapCreate(NvMap* map, void* address, u32 size, u32 align, NvKind kind,
                          bool cached) {
    const Timer timer(report.memory);
    ++report.taken;
    return __real_nvMapCreate(map, address, size, align, kind, cached);
}

void __real_nvMapClose(NvMap* map);
void __wrap_nvMapClose(NvMap* map) {
    const Timer timer(report.memory);
    ++report.returned;
    __real_nvMapClose(map);
}

Result __real_nvAddressSpaceMap(NvAddressSpace* space, u32 handle, bool cached, NvKind kind,
                                iova_t* address);
Result __wrap_nvAddressSpaceMap(NvAddressSpace* space, u32 handle, bool cached, NvKind kind,
                                iova_t* address) {
    const Timer timer(report.memory);
    return __real_nvAddressSpaceMap(space, handle, cached, kind, address);
}

Result __real_nvAddressSpaceUnmap(NvAddressSpace* space, iova_t address);
Result __wrap_nvAddressSpaceUnmap(NvAddressSpace* space, iova_t address) {
    const Timer timer(report.memory);
    return __real_nvAddressSpaceUnmap(space, address);
}

} // extern "C"

namespace recca::switch_port {

void finish_last_picture() {
    report = {};
    u64 ticks = 0;
    {
        const Timer timer(ticks);
        glFinish();
    }
    report.finish = ticks;
}

std::string driver_report() {
    char text[280];
    std::snprintf(text, sizeof(text),
                  " finish=%.1f submit=%.1f buffer=%.1f queue=%.1f fence=%.1f memory=%.1f "
                  "(taken=%u returned=%u) submits=%u words=%u switches=%u waiting_pictures=%u",
                  ms(report.finish), ms(report.submit), ms(report.buffer), ms(report.queue),
                  ms(report.fence), ms(report.memory), report.taken, report.returned,
                  report.submits, report.words, report.switches, waiting_pictures);
    return text;
}

} // namespace recca::switch_port
