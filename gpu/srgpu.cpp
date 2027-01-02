#define SRGPU_BUILD
#include "srgpu.h"
#include "gs_interface.hpp"
#include "sr_textures.hpp"
#include "context.hpp"
#include "device.hpp"
#include "command_buffer.hpp"
#include "thread_id.hpp"
#include "logging.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

using namespace ParallelGS;
namespace Vulkan { extern std::atomic<bool> sr_lost, sr_pretend_lost; }
namespace Vulkan { struct SrCompiling { std::atomic<uint32_t> thread; char what[120]; }; extern SrCompiling sr_compiling[16]; }
namespace
{
using Clock = std::chrono::steady_clock;
enum Kind : uint32_t { KindSkip, KindGif, KindRegister, KindVSync, KindRead, KindReset, KindStop, KindConfigure, KindTextures, KindReflect, KindButtons, KindPanel, KindWeather, KindPaint };
struct Record { uint32_t kind, arg, bytes, pad; uint64_t value, value2; }; // 32 bytes, then the data

constexpr size_t kRing = size_t(64) << 20;
constexpr uint32_t kFramesInFlight = 2;

struct LogBridge : Util::LoggingInterface
{
    void (*out)(const char *) = nullptr;
    bool log(const char *tag, const char *fmt, va_list va) override
    {
        char text[1024];
        int n = std::snprintf(text, sizeof(text), "[gpu] %s", tag);
        std::vsnprintf(text + n, sizeof(text) - n, fmt, va);
        if (out)
            out(text);
        return true;
    }
};

// Places on the graphics card that both sides know. They are used in turns: what is shown stays untouched for some pictures.
constexpr uint32_t kShared = 6;

struct Pending
{
    Vulkan::BufferHandle buffer;
    uint64_t shared = 0; // number of the place, 0: the picture goes through the memory
    Vulkan::Fence fence;
    uint32_t width = 0, height = 0, modeWidth = 0, modeHeight = 0;
};

struct Engine
{
    SrGpuOptions options = {};
    LogBridge logger;
    std::unique_ptr<Vulkan::Context> context;
    std::unique_ptr<Vulkan::Device> device;
    std::unique_ptr<GSInterface> gs;
    std::unique_ptr<SrTextures> textures;
    std::wstring textureFolder, textureDump;
    SrTextures::Stats textureStats = {};

    // The game writes at `head`, the drawing thread reads at `tail`; both only grow.
    std::unique_ptr<uint8_t[]> storage;
    uint8_t *ring = nullptr;
    alignas(64) std::atomic<uint64_t> head{0};
    alignas(64) std::atomic<uint64_t> tail{0};
    alignas(64) std::mutex sleepLock;
    std::condition_variable wakeWorker, wakeProducer;
    std::atomic<bool> workerSleeps{false}, producerSleeps{false};

    std::thread worker, finisher;
    uint64_t finished = 0;
    size_t prepared = 0; // bytes of the preparation on disk
    std::mutex startLock;
    std::condition_variable startSignal;
    int startResult = -1;

    std::mutex frameLock; // pending list and newest image
    std::condition_variable frameSignal;
    std::vector<Pending> pending;
    Pending newest;
    uint64_t newestId = 0;
    uint32_t vsyncsQueued = 0; // asked for and not finished yet
    bool stopping = false;
    std::mutex shownLock;      // held while the caller reads the image
    std::atomic<bool> share{false};
    Vulkan::BufferHandle places[kShared];
    uint64_t placeNumbers[kShared] = {}, placesMade = 0;
    uint32_t nextPlace = 0;

    // The place for the next picture, or nothing when sharing does not work.
    Vulkan::BufferHandle sharedPlace(VkDeviceSize bytes, uint64_t &number)
    {
        bytes = (bytes + 0xffff) & ~VkDeviceSize(0xffff);
        const uint32_t n = nextPlace;
        nextPlace = (nextPlace + 1) % kShared;
        if (!places[n] || places[n]->get_create_info().size != bytes)
        {
            Vulkan::BufferCreateInfo info = {};
            info.size = bytes;
            info.domain = Vulkan::BufferDomain::Device;
            info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
            info.misc = Vulkan::BUFFER_MISC_EXTERNAL_MEMORY_BIT;
            places[n] = device->create_buffer(info);
            placeNumbers[n] = ++placesMade;
        }
        if (!places[n])
        {
            say("[gpu] the picture cannot stay on the card\n");
            share = false;
            return {};
        }
        number = placeNumbers[n];
        return places[n];
    }

    std::mutex readLock;
    std::condition_variable readSignal;
    bool readDone = false;

    std::atomic<uint64_t> frames{0}, gifBytes{0}, busy{0}, waiting{0}, producerWait{0}, cardUsed{0}, cardRoom{0};

    void say(const char *text) { if (options.log) options.log(text); }

    // ---- producer ----
    uint8_t *reserve(size_t bytes)
    {
        const uint64_t at = head.load(std::memory_order_relaxed);
        while (at + bytes - tail.load(std::memory_order_acquire) > kRing)
        {
            const auto t0 = Clock::now();
            std::unique_lock<std::mutex> lock(sleepLock);
            producerSleeps.store(true);
            wakeProducer.wait_for(lock, std::chrono::milliseconds(2));
            producerSleeps.store(false);
            producerWait += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t0).count());
        }
        return ring + at % kRing;
    }
    void commit(size_t bytes)
    {
        head.store(head.load(std::memory_order_relaxed) + bytes, std::memory_order_seq_cst);
        if (workerSleeps.load(std::memory_order_seq_cst))
        {
            std::lock_guard<std::mutex> lock(sleepLock);
            wakeWorker.notify_one();
        }
    }
    void push(uint32_t kind, uint32_t arg, uint64_t value, uint64_t value2, const void *data, uint32_t bytes)
    {
        const size_t need = sizeof(Record) + ((size_t(bytes) + 31) & ~size_t(31));
        const size_t left = kRing - head.load(std::memory_order_relaxed) % kRing;
        if (left < need)
        {
            uint8_t *at = reserve(left);
            Record skip = {KindSkip, 0, uint32_t(left - sizeof(Record)), 0, 0, 0};
            std::memcpy(at, &skip, sizeof(skip));
            commit(left);
        }
        uint8_t *at = reserve(need);
        const Record record = {kind, arg, bytes, 0, value, value2};
        std::memcpy(at, &record, sizeof(record));
        if (bytes)
            std::memcpy(at + sizeof(record), data, bytes);
        commit(need);
    }

    // The ring belongs to the game's thread alone. What the window's thread asks for waits here until the picture is finished.
    struct Asked { uint32_t kind, arg; uint64_t value, value2; std::wstring text; std::vector<SrTextureName> names; std::vector<uint8_t> rgba; };
    std::mutex askedLock;
    std::vector<Asked> asked;
    std::atomic<bool> anyAsked{false};
    std::vector<Asked> kept; // the last of each, for a drawing that has to be started again; drawing thread
    std::mutex deviceLock;   // whoever uses the device, the drawing or the textures from another thread
    bool holding = false;    // the finishing thread still has a picture in its hands (frameLock)
    uint32_t revived = 0;
    void askPaint(std::vector<SrTextureName> names, std::vector<uint8_t> rgba, uint32_t side, bool dull)
    {
        std::lock_guard<std::mutex> lock(askedLock);
        asked.push_back({KindPaint, side, dull ? 1u : 0u, 0, {}, std::move(names), std::move(rgba)});
        anyAsked.store(true, std::memory_order_release);
    }
    void ask(uint32_t kind, uint32_t arg, uint64_t value = 0, uint64_t value2 = 0, std::wstring text = {})
    {
        std::lock_guard<std::mutex> lock(askedLock);
        asked.push_back({kind, arg, value, value2, std::move(text)});
        anyAsked.store(true, std::memory_order_release);
    }

    // ---- drawing thread ----
    void answer()
    {
        if (!anyAsked.load(std::memory_order_acquire))
            return;
        std::vector<Asked> now;
        {
            std::lock_guard<std::mutex> lock(askedLock);
            now.swap(asked);
            anyAsked.store(false, std::memory_order_release);
        }
        for (Asked &a : now)
        {
            if (a.kind != KindConfigure) // the options remember that one
            {
                const auto same = [&](const Asked &k) { return k.kind == a.kind && (a.kind != KindPaint || (!k.names.empty() && !a.names.empty() && k.names[0].texture == a.names[0].texture && k.names[0].palette == a.names[0].palette)); };
                kept.erase(std::remove_if(kept.begin(), kept.end(), same), kept.end());
                if (a.kind != KindPaint || !a.rgba.empty())
                    kept.push_back(a);
            }
            apply(a);
        }
    }

    void apply(Asked &a)
    {
            switch (a.kind)
            {
            case KindConfigure:
                configure(a.arg, a.value != 0, a.value2 != 0);
                break;
            case KindTextures:
                if (textures)
                    textures->setSmall((a.arg & 2u) != 0), textures->setUse((a.arg & 1u) != 0);
                break;
            case KindPanel:
            {
                float squeeze, shape;
                const uint32_t bits = uint32_t(a.value);
                std::memcpy(&squeeze, &a.arg, 4);
                std::memcpy(&shape, &bits, 4);
                gs->flush();
                gs->set_panel(squeeze, shape);
                break;
            }
            case KindButtons:
                if (textures)
                    textures->setButtons(a.text);
                break;
            case KindPaint:
                if (!textures && !a.rgba.empty()) // no folder of textures here: only the painted cars are swapped, all else stays as it was
                {
                    textures = std::make_unique<SrTextures>(*device);
                    textures->setPlain();
                    textures->open({}, {}, false);
                    gs->set_texture_replacer(textures.get());
                }
                if (textures)
                    textures->setPaint(a.names, a.rgba, a.arg, a.value != 0);
                break;
            case KindReflect:
                if (textures)
                    textures->setReflect(std::min(a.arg, 200u));
                break;
            }
    }

    static SuperSampling samples(uint32_t n)
    {
        return n >= 16 ? SuperSampling::X16 : n >= 8 ? SuperSampling::X8 : n >= 4 ? SuperSampling::X4 : n >= 2 ? SuperSampling::X2 : SuperSampling::X1;
    }

    void configure(uint32_t n, bool high, bool textures)
    {
        options.superSampling = n;
        options.highResolution = high;
        options.sampledTextures = textures;
        gs->flush();
        gs->set_super_sampling_rate(samples(n), true, textures && n > 1);
        char text[96];
        std::snprintf(text, sizeof(text), "[gpu] now %u samples\n", n);
        say(text);
    }

    bool open()
    {
        if (!Vulkan::Context::init_loader(nullptr))
            return false;
        context = std::make_unique<Vulkan::Context>();
        context->set_num_thread_indices(2);
        if (!context->init_instance_and_device(nullptr, 0, nullptr, 0,
                                               (std::getenv("SR_ROBUST") ? Vulkan::CONTEXT_CREATION_ENABLE_ROBUSTNESS_2_BIT : 0u) |
                                                   Vulkan::CONTEXT_CREATION_ENABLE_PUSH_DESCRIPTOR_BIT |
                                                   Vulkan::CONTEXT_CREATION_ENABLE_DESCRIPTOR_HEAP_BIT |
                                                   Vulkan::CONTEXT_CREATION_ENABLE_DESCRIPTOR_BUFFER_BIT))
            return false;
        device = std::make_unique<Vulkan::Device>();
        device->set_context(*context);
        const char *contexts = std::getenv("SR_CONTEXTS"); // to compare
        device->init_frame_contexts(contexts ? unsigned(std::atoi(contexts)) : 8u); // with 4 the processor waited for the card at a crowded start, though the card was half idle
        readPrepared();
        gs = std::make_unique<GSInterface>();
        GSOptions o;
        o.super_sampling = samples(options.superSampling);
        o.super_sampled_textures = options.sampledTextures != 0 && options.superSampling > 1;
        o.dynamic_super_sampling = true; // the player may change it while playing
        if (!gs->init(device.get(), o))
            return false;
        Hacks hacks;
        hacks.backbuffer_promotion = options.promoteBackbuffer != 0;
        gs->set_hacks(hacks);
        if (std::getenv("SR_CARDTIMES")) // tests: how long the card takes with each part of a picture
        {
            DebugMode mode;
            mode.timestamps = true;
            gs->set_debug_mode(mode);
        }
        if (!textureFolder.empty() || !textureDump.empty())
        {
            textures = std::make_unique<SrTextures>(*device);
            textures->setSmall((options.useTextures & 2u) != 0);
            textures->open(textureFolder, textureDump, (options.useTextures & 1u) != 0);
            gs->set_texture_replacer(textures.get());
            char line[96];
            std::snprintf(line, sizeof(line), "[gpu] %u replacement textures in the folder\n", textures->stats.files);
            say(line);
        }
        char text[256];
        std::snprintf(text, sizeof(text), "[gpu] drawing on %s, %u samples\n", context->get_gpu_props().deviceName, options.superSampling);
        say(text);
        return true;
    }

    // What the graphics card prepared the last times, beside the game: opening it again costs nothing.
    static std::filesystem::path preparedFile()
    {
        wchar_t name[1024] = {};
        GetModuleFileNameW(nullptr, name, 1023);
        return std::filesystem::path(name).parent_path() / L"cache" / L"placa.bin";
    }

    void readPrepared()
    {
        std::vector<uint8_t> data;
        std::ifstream file(preparedFile(), std::ios::binary);
        if (file)
            data.assign(std::istreambuf_iterator<char>(file), {});
        device->init_pipeline_cache(data.empty() ? nullptr : data.data(), data.size());
        prepared = data.size();
    }

    void writePrepared()
    {
        const size_t size = device->get_pipeline_cache_size();
        if (std::getenv("SR_PIPES"))
            std::fprintf(stderr, "[prepared] %zu now, %zu on disk\n", size, prepared);
        if (size <= prepared + 1024)
            return;
        std::vector<uint8_t> data(size);
        if (!device->get_pipeline_cache_data(data.data(), size))
            return;
        std::error_code error;
        const auto file = preparedFile();
        auto next = file;
        next += L".novo";
        std::filesystem::create_directories(file.parent_path(), error);
        {
            std::ofstream out(next, std::ios::binary | std::ios::trunc);
            if (!out.write(reinterpret_cast<const char *>(data.data()), std::streamsize(size)))
                return;
        }
        std::filesystem::rename(next, file, error);
        prepared = size;
    }

    // The driver gave the card up (very rare: a fault of the card or of its driver). Without a new start no picture would ever come
    // again. The game goes on meanwhile and waits a moment; it sends its pictures anew all the time, so nothing is missing afterwards.
    void revive()
    {
        const auto t0 = Clock::now();
        say("[gpu] the card has stopped: starting the drawing again\n");
        if (!Vulkan::sr_pretend_lost)
            device->sr_report_faults();
        {
            std::unique_lock<std::mutex> lock(frameLock);
            frameSignal.wait(lock, [&] { return pending.empty() && !holding; });
        }
        const RegisterState registers = gs->get_register_state();
        std::lock_guard<std::mutex> user(deviceLock);
        {
            std::lock_guard<std::mutex> shown(shownLock);
            std::lock_guard<std::mutex> lock(frameLock);
            newest = {};
            for (auto &place : places)
                place.reset();
        }
        SrTextures::Memory memory;
        if (textures)
            memory = textures->take();
        const auto close = [&] { gs.reset(); textures.reset(); device.reset(); context.reset(); };
        close();
        for (int n = 0;; ++n)
        {
            Vulkan::sr_pretend_lost = false;
            Vulkan::sr_lost = false;
            if (open())
                break;
            close();
            if (n == 20)
            {
                say("[gpu] the card does not come back\n");
                std::abort(); // the game writes down what happened
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        }
        gs->get_register_state() = registers;
        gs->clobber_register_state();
        for (const Asked &k : kept)
        {
            Asked a = k;
            apply(a);
        }
        if (textures && !memory.vram.empty())
        {
            const std::vector<uint8_t> &vram = textures->give(std::move(memory));
            const size_t all = std::min(vram.size(), size_t(4) << 20); // the console's
            if (void *place = gs->map_vram_write(0, all))
            {
                std::memcpy(place, vram.data(), all);
                gs->end_vram_write(0, all);
            }
        }
        ++revived;
        char text[96];
        std::snprintf(text, sizeof(text), "[gpu] drawing again after %.0f ms (time %u)\n", std::chrono::duration<double, std::milli>(Clock::now() - t0).count(), revived);
        say(text);
    }

    void present(const uint64_t *priv, uint32_t field)
    {
        for (int n = 0; n < 15; ++n)
            gs->get_priv_register_state().qwords_lo[n * 2] = priv[n];
        VSyncInfo info = {};
        info.phase = field;
        info.force_progressive = true;
        info.overscan = false;
        info.anti_blur = options.antiBlur != 0;
        info.crtc_offsets = false;
        info.adapt_to_internal_horizontal_resolution = true;
        info.raw_circuit_scanout = true;
        info.high_resolution_scanout = options.highResolution != 0;
        info.dst_layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        info.dst_stage = VK_PIPELINE_STAGE_2_COPY_BIT;
        info.dst_access = VK_ACCESS_2_TRANSFER_READ_BIT;
        gs->flush();
        ScanoutResult result = gs->vsync(info);
        Pending p;
        if (result.image)
        {
            p.width = result.image->get_width();
            p.height = result.image->get_height();
            p.modeWidth = result.mode_width;
            p.modeHeight = result.mode_height;
            Vulkan::BufferCreateInfo buffer = {};
            buffer.size = VkDeviceSize(p.width) * p.height * 4;
            buffer.domain = Vulkan::BufferDomain::CachedHost;
            buffer.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
            if (share)
                p.buffer = sharedPlace(buffer.size, p.shared);
            if (!p.buffer)
            {
                p.shared = 0;
                p.buffer = device->create_buffer(buffer);
            }
            auto cmd = device->request_command_buffer();
            cmd->copy_image_to_buffer(*p.buffer, *result.image, 0, {}, {p.width, p.height, 1}, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1});
            cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
            if (textures)
            {
                cmd->image_barrier(*result.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT, 0,
                                   VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
                textures->reflect(*cmd, *result.image);
                textures->live(*cmd);
            }
            device->submit(cmd, &p.fence);
        }
        device->next_frame_context();
        ++frames;
        if (static const bool times = std::getenv("SR_CARDTIMES") != nullptr; times && frames % 180 == 0)
        {
            static const char *const names[] = {"host to memory", "copies", "palettes", "textures", "setup", "binning", "shading", "readback", "screen"};
            static double before[int(TimestampType::Count)] = {};
            std::string line = "[card] ms a picture:";
            for (int i = 0; i < int(TimestampType::Count); ++i)
            {
                const double all = gs->get_accumulated_timestamps(TimestampType(i));
                char one[64];
                std::snprintf(one, sizeof(one), " %s %.2f,", names[i], (all - before[i]) * 1000.0 / 180.0);
                line += one;
                before[i] = all;
            }
            std::fprintf(stderr, "%s\n", line.c_str());
        }
        if (frames % 60 == 0)
        {
            // What the other programs leave of the card's memory changes all the time. Beyond it Windows moves pictures out and
            // back in for every one drawn, and the race crawls.
            // What was let go of stays reserved until it is handed back: without that the card looks as full as before, and more and
            // more textures would be thrown away for nothing.
            const bool tight = cardRoom && cardUsed > cardRoom / 100 * 75;
            static GSRenderer::Spare spare = {};
            if (frames % 600 == 0 || (tight && frames % 180 == 0))
                spare = gs->trim_spare(tight);
            if (tight)
                device->trim_memory();
            Vulkan::HeapBudget heaps[VK_MAX_MEMORY_HEAPS] = {};
            device->get_memory_budget(heaps);
            const auto &memory = device->get_memory_properties();
            uint64_t used = 0, room = 0, most = 0;
            for (uint32_t i = 0; i < memory.memoryHeapCount; ++i)
                if ((memory.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) && heaps[i].max_size > most)
                    most = heaps[i].max_size, used = heaps[i].device_usage, room = heaps[i].budget_size;
            static const uint64_t test = std::getenv("SR_TESTVRAM") ? uint64_t(std::atoi(std::getenv("SR_TESTVRAM"))) << 20 : 0; // tests: a card with less
            if (test)
                room = std::min(room, test);
            cardUsed = used;
            cardRoom = room;
            static const bool tell = std::getenv("SR_TEXLOG") != nullptr;
            if (tell)
                std::fprintf(stderr, "[card] %llu of %llu MB used, %llu MB of it new textures, %llu MB spare\n", static_cast<unsigned long long>(used >> 20), static_cast<unsigned long long>(room >> 20), static_cast<unsigned long long>((textures ? textures->stats.memory : 0) >> 20), static_cast<unsigned long long>(spare.kept >> 20));
            if (textures && used && room)
                textures->keepWithin(used, room);
        }
        if (textures)
        {
            textures->frame();
            std::lock_guard<std::mutex> lock(frameLock);
            textureStats = textures->stats;
            static const bool log = std::getenv("PS2X_PERF_LOG") != nullptr;
            static SrTextures::Stats before = {};
            if (log && frames % 180 == 0)
            {
                char line[320];
                std::snprintf(line, sizeof(line), "[tex] uploads=%u (%.2f MB, %.2f ms) palettes=%u (%.2f ms) hash=%.2f ms same=%u wrong=%u; looked=%u hashed=%u matched=%u unknown=%u loaded=%u dumped=%u memory=%u MB rest=%.2f ms/frame\n",
                              (textureStats.uploads - before.uploads) / 180u, double(textureStats.bytes - before.bytes) / 180e6, double(textureStats.inUpload - before.inUpload) / 180e6, (textureStats.palettes - before.palettes) / 180u,
                              double(textureStats.inPalette - before.inPalette) / 180e6, double(textureStats.inHash - before.inHash) / 180e6, (textureStats.same - before.same) / 180u, textureStats.wrong,
                              textureStats.looked - before.looked, textureStats.hashed - before.hashed, textureStats.matched - before.matched, textureStats.unknown - before.unknown, textureStats.loaded,
                              textureStats.dumped, uint32_t(textureStats.memory >> 20), double(textureStats.nanos - before.nanos) / 180e6);
                say(line);
                before = textureStats;
            }
        }
        {
            std::lock_guard<std::mutex> lock(frameLock);
            pending.push_back(std::move(p));
        }
        frameSignal.notify_all();
    }

    void drawLoop()
    {
        Util::register_thread_index(0);
        Util::set_thread_logging_interface(&logger);
        const bool ok = open();
        {
            std::lock_guard<std::mutex> lock(startLock);
            startResult = ok ? 1 : 0;
        }
        startSignal.notify_all();
        if (!ok)
            return;
        uint64_t at = 0;
        for (;;)
        {
            if (head.load(std::memory_order_acquire) == at)
            {
                const auto t0 = Clock::now();
                for (int spin = 0; spin < 2000 && head.load(std::memory_order_acquire) == at; ++spin)
                    _mm_pause();
                if (head.load(std::memory_order_acquire) == at)
                {
                    std::unique_lock<std::mutex> lock(sleepLock);
                    workerSleeps.store(true, std::memory_order_seq_cst);
                    const bool more = wakeWorker.wait_for(lock, std::chrono::milliseconds(50), [&] { return head.load(std::memory_order_seq_cst) != at; });
                    workerSleeps.store(false);
                    lock.unlock();
                    if (!more) // nothing is being drawn: no need to wait for the end of a picture
                        answer();
                }
                waiting += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t0).count());
                continue;
            }
            const auto t0 = Clock::now();
            const uint64_t end = head.load(std::memory_order_acquire);
            while (at != end)
            {
                Record record;
                const uint8_t *from = ring + at % kRing;
                std::memcpy(&record, from, sizeof(record));
                const uint8_t *data = from + sizeof(record);
                switch (record.kind)
                {
                case KindGif:
                    gs->get_gif_path(record.arg) = {}; // the game's packets always begin with a tag
                    gs->gif_transfer(record.arg, data, record.bytes);
                    gifBytes += record.bytes;
                    break;
                case KindRegister:
                    gs->write_register(RegisterAddr(record.arg), record.value);
                    break;
                case KindVSync:
                {
                    uint64_t priv[15];
                    std::memcpy(priv, data, sizeof(priv));
                    static const uint64_t test = std::getenv("SR_TESTLOST") ? uint64_t(std::atoi(std::getenv("SR_TESTLOST"))) : 0; // tests: every so many pictures the card stops
                    if (test && frames % test == test - 1)
                    {
                        device->get_device_table().vkDeviceWaitIdle(device->get_device()); // a card that has stopped does nothing any more either
                        Vulkan::sr_pretend_lost = true;
                    }
                    present(priv, record.arg);
                    if (Vulkan::sr_lost.load(std::memory_order_acquire))
                        revive();
                    answer();
                    break;
                }
                case KindRead:
                {
                    gs->read_transfer_fifo(reinterpret_cast<void *>(record.value), record.arg);
                    std::lock_guard<std::mutex> lock(readLock);
                    readDone = true;
                    readSignal.notify_all();
                    break;
                }
                case KindReset:
                    gs->reset_context_state();
                    break;
                case KindWeather:
                {
                    WeatherData weather;
                    if (record.bytes == sizeof(weather))
                        std::memcpy(&weather, data, sizeof(weather));
                    gs->set_weather(record.bytes == sizeof(weather) ? &weather : nullptr);
                    break;
                }
                case KindStop:
                    return;
                default:
                    break;
                }
                at += sizeof(record) + ((size_t(record.bytes) + 31) & ~size_t(31));
                tail.store(at, std::memory_order_release);
                if (producerSleeps.load())
                    wakeProducer.notify_one();
            }
            busy += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t0).count());
        }
    }

    // Waits for the card and publishes the image, so neither the game nor the drawing thread has to.
    void finishLoop()
    {
        Util::register_thread_index(1);
        Util::set_thread_logging_interface(&logger);
        for (;;)
        {
            Pending p;
            {
                std::unique_lock<std::mutex> lock(frameLock);
                frameSignal.wait(lock, [&] { return stopping || !pending.empty(); });
                if (pending.empty())
                    return;
                p = std::move(pending.front());
                pending.erase(pending.begin());
                holding = true;
            }
            if (p.fence)
                p.fence->wait();
            Pending old;
            {
                std::lock_guard<std::mutex> shown(shownLock);
                std::lock_guard<std::mutex> lock(frameLock);
                if (p.buffer && !Vulkan::sr_lost.load(std::memory_order_acquire))
                {
                    old = std::move(newest);
                    newest = std::move(p);
                    ++newestId;
                }
            }
            old = {};
            p = {};
            {
                std::lock_guard<std::mutex> lock(frameLock);
                holding = false;
                --vsyncsQueued;
            }
            frameSignal.notify_all();
            // Every half minute, if there is something new: the game may be closed in any way.
            if (++finished % 1800 == 900)
            {
                std::lock_guard<std::mutex> user(deviceLock);
                if (device)
                    writePrepared();
            }
        }
    }
};
Engine *g = nullptr;
}

namespace ParallelGS { void sr_write_notes(const char *path); }
extern "C"
{
int srgpu_start(const SrGpuOptions *options)
{
    if (g)
        return 1;
    g = new Engine;
    if (options)
        std::memcpy(&g->options, options, std::min<size_t>(sizeof(SrGpuOptions), options->structSize));
    g->logger.out = g->options.log;
    if (g->options.textures)
        g->textureFolder = g->options.textures;
    if (g->options.textureDump)
        g->textureDump = g->options.textureDump;
    if (const wchar_t *folder = _wgetenv(L"SR_TEXTURES")) // tests
    {
        g->textureFolder = folder;
        g->options.useTextures = 1;
    }
    if (const wchar_t *folder = _wgetenv(L"SR_TEXDUMP"))
        g->textureDump = folder;
    g->storage.reset(new uint8_t[kRing + 64]);
    g->ring = reinterpret_cast<uint8_t *>((reinterpret_cast<uintptr_t>(g->storage.get()) + 63) & ~uintptr_t(63));
    g->worker = std::thread([] { g->drawLoop(); });
    std::unique_lock<std::mutex> lock(g->startLock);
    g->startSignal.wait(lock, [] { return g->startResult >= 0; });
    if (g->startResult == 0)
    {
        lock.unlock();
        g->worker.join();
        g->gs.reset();
        g->textures.reset();
        g->device.reset();
        g->context.reset();
        delete g;
        g = nullptr;
        return 0;
    }
    g->finisher = std::thread([] { g->finishLoop(); });
    return 1;
}

void srgpu_stop(void)
{
    if (!g)
        return;
    g->push(KindStop, 0, 0, 0, nullptr, 0);
    g->worker.join();
    {
        std::lock_guard<std::mutex> lock(g->frameLock);
        g->stopping = true;
    }
    g->frameSignal.notify_all();
    g->finisher.join();
    g->pending.clear();
    g->newest = {};
    for (auto &place : g->places)
        place.reset();
    g->gs.reset();
    g->writePrepared();
    g->textures.reset();
    g->device.reset();
    g->context.reset();
    delete g;
    g = nullptr;
}

void srgpu_configure(uint32_t samples, uint32_t highResolution, uint32_t sampledTextures)
{
    if (g)
        g->ask(KindConfigure, samples, highResolution, sampledTextures);
}

void srgpu_will_read(uint64_t offset, uint32_t bytes)
{
    if (!g)
        return;
    std::lock_guard<std::mutex> user(g->deviceLock);
    if (g->textures)
        g->textures->expect(offset, bytes);
}
void srgpu_use_textures(uint32_t use) { if (g) g->ask(KindTextures, use); }

void srgpu_reflect(uint32_t percent) { if (g) g->ask(KindReflect, percent); }

void srgpu_paint(const uint64_t *names, uint32_t count, const uint8_t *rgba, uint32_t side, uint32_t dull, uint32_t faces)
{
    if (!g || !names || !count || count > 16u || (rgba && (side < 4u || side > 2048u || faces < 1u || faces > 2u)))
        return;
    std::vector<SrTextureName> all(count);
    for (uint32_t i = 0; i < count; ++i)
        all[i].texture = names[i * 3], all[i].palette = names[i * 3 + 1], all[i].bits = uint32_t(names[i * 3 + 2]);
    std::vector<uint8_t> dots;
    if (rgba)
        dots.assign(rgba, rgba + size_t(side) * side * 4u * faces);
    g->askPaint(std::move(all), std::move(dots), side, dull != 0);
}
void srgpu_buttons(const wchar_t *folder) { if (g) g->ask(KindButtons, 0, 0, 0, folder ? folder : L""); }

void srgpu_panel(float squeeze, float shape)
{
    uint32_t bits[2];
    std::memcpy(&bits[0], &squeeze, 4);
    std::memcpy(&bits[1], &shape, 4);
    if (g)
        g->ask(KindPanel, bits[0], bits[1]);
}

float srgpu_weather_cover(void)
{
    static std::atomic<float> last{0.0f};
    if (g)
        if (std::unique_lock<std::mutex> user(g->deviceLock, std::try_to_lock); user && g->gs)
            last = g->gs->weather_cover();
    return last;
}
void srgpu_weather(const void *data, uint32_t bytes) { if (g) g->push(KindWeather, 0, 0, 0, data, bytes); }

void srgpu_reset(void) { if (g) g->push(KindReset, 0, 0, 0, nullptr, 0); }

void srgpu_gif(uint32_t path, const void *data, uint32_t bytes)
{
    const uint8_t *from = static_cast<const uint8_t *>(data);
    while (g && bytes >= 16)
    {
        const uint32_t part = std::min(bytes, 32u << 20);
        g->push(KindGif, path, 0, 0, from, part);
        from += part;
        bytes -= part;
    }
}

void srgpu_register(uint32_t address, uint64_t value) { if (g) g->push(KindRegister, address, value, 0, nullptr, 0); }

void srgpu_notes(const char *path) { ParallelGS::sr_write_notes(path); }

void srgpu_vsync(const uint64_t privileged[15], uint32_t field)
{
    if (!g)
        return;
    {
        const auto t0 = Clock::now();
        std::unique_lock<std::mutex> lock(g->frameLock);
        g->frameSignal.wait(lock, [] { return g->vsyncsQueued < kFramesInFlight; });
        ++g->vsyncsQueued;
        g->producerWait += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t0).count());
    }
    g->push(KindVSync, field, 0, 0, privileged, 15 * 8);
}

uint32_t srgpu_read_transfer(void *out, uint32_t bytes)
{
    if (!g || bytes < 16)
        return 0;
    {
        std::lock_guard<std::mutex> lock(g->readLock);
        g->readDone = false;
    }
    g->push(KindRead, bytes / 16, reinterpret_cast<uint64_t>(out), 0, nullptr, 0);
    std::unique_lock<std::mutex> lock(g->readLock);
    g->readSignal.wait(lock, [] { return g->readDone; });
    return bytes & ~15u;
}

int srgpu_lock_frame(SrGpuFrame *out)
{
    if (!g)
        return 0;
    g->shownLock.lock();
    if (!g->newest.buffer)
    {
        g->shownLock.unlock();
        return 0;
    }
    out->shared = g->newest.shared;
    out->sharedBytes = g->newest.shared ? std::max<uint64_t>(g->newest.buffer->get_create_info().size, g->newest.buffer->get_allocation().get_size()) : 0;
    out->pixels = g->newest.shared ? nullptr : static_cast<const uint8_t *>(g->device->map_host_buffer(*g->newest.buffer, Vulkan::MEMORY_ACCESS_READ_BIT));
    out->width = g->newest.width;
    out->height = g->newest.height;
    out->modeWidth = g->newest.modeWidth;
    out->modeHeight = g->newest.modeHeight;
    out->id = g->newestId;
    return 1;
}

void srgpu_unlock_frame(void) { if (g) g->shownLock.unlock(); }

int srgpu_share(const uint8_t uuid[16])
{
    if (!g)
        return 0;
    std::lock_guard<std::mutex> user(g->deviceLock);
    if (!g->device)
        return 0;
    const auto &ext = g->device->get_device_features();
    const bool same = uuid && ext.supports_external && std::memcmp(uuid, ext.vk11_props.deviceUUID, 16) == 0;
    g->share = same;
    g->say(same ? "[gpu] the picture stays on the card\n" : "[gpu] the picture goes through the memory\n");
    return same;
}

void *srgpu_shared_handle(uint64_t shared) { return g && shared && g->newest.shared == shared ? g->newest.buffer->export_handle().handle : nullptr; }

int srgpu_doing(char *text, uint32_t bytes, uint32_t thread)
{
    uint32_t at = 0;
    for (const auto &slot : Vulkan::sr_compiling)
        if (const uint32_t who = slot.thread.load(); who && (!thread || who == thread) && at + 2 < bytes)
            at = std::min<uint32_t>(bytes - 1, at + uint32_t(std::snprintf(text + at, bytes - at, "%s%s", at ? "; " : "", slot.what)));
    return at != 0;
}

void srgpu_stats(SrGpuStats *out)
{
    *out = {};
    if (!g)
        return;
    out->frames = g->frames;
    out->gifBytes = g->gifBytes;
    out->busyNanos = g->busy;
    out->waitNanos = g->waiting;
    out->producerWaitNanos = g->producerWait;
    std::lock_guard<std::mutex> lock(g->frameLock);
    out->textureFiles = g->textureStats.files;
    out->texturesLooked = g->textureStats.looked;
    out->texturesMatched = g->textureStats.matched;
    out->texturesLoaded = g->textureStats.loaded;
    out->texturesDumped = g->textureStats.dumped;
    out->textureBytes = g->textureStats.memory;
    out->textureNanos = g->textureStats.nanos;
    out->cardUsed = g->cardUsed;
    out->cardRoom = g->cardRoom;
}
}
