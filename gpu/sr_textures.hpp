// Replaces the game's textures by the ones in a folder. Names are those PCSX2 gives (content hash, palette
// hash, format), so the packs made for it work as they are.
#pragma once
#include "texture_replacer.hpp"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct SrTextureName
{
    uint64_t texture = 0, palette = 0;
    uint32_t bits = 0;
    bool operator==(const SrTextureName &o) const { return texture == o.texture && palette == o.palette && bits == o.bits; }
};
struct SrTextureNameHash
{
    size_t operator()(const SrTextureName &n) const { return size_t(n.texture ^ (n.palette * 0x9E3779B97F4A7C15ull) ^ (uint64_t(n.bits) << 32)); }
};
struct SrTextureLevel { uint32_t width, height; size_t offset, bytes; };
struct SrTextureImage
{
    std::vector<uint8_t> data;
    std::vector<SrTextureLevel> levels;
    VkFormat format = VK_FORMAT_UNDEFINED;
    bool ready = false;
};
uint64_t srHash64(const void *data, size_t bytes);                       // XXH3, 64 bits, no seed
bool srLoadTexture(const std::wstring &path, SrTextureImage &out);       // .dds or .png
bool srSavePng(const std::wstring &path, const uint8_t *rgba, uint32_t width, uint32_t height);

class SrTextures final : public ParallelGS::TextureReplacer
{
public:
    explicit SrTextures(Vulkan::Device &device);
    ~SrTextures() override;
    void open(const std::wstring &folder, const std::wstring &dump, bool use); // drawing thread
    void setUse(bool use);
    // For a weak computer, which draws as few dots as the console did: of each new picture only the smaller sizes, a small part of the memory.
    void setSmall(bool few); // drawing thread
    // The pictures of the buttons, one folder for each kind of controller. They come before those of every pack and
    // change while the game runs: the ones before stay until the new ones are here. Empty: none.
    void setButtons(const std::wstring &folder);
    // A painted car: this picture stands for the one of these names, before every pack and also without any. Empty: as it came.
    void setPlain() { m_plain = true; } // no textures of ours but those of painted cars: no reflections, no other surfaces
    void setPaint(const std::vector<SrTextureName> &names, std::vector<uint8_t> &rgba, uint32_t side, bool dull); // drawing thread
    // The game is about to read this part of its package: the pictures of the files there start to load now,
    // so that they are ready when they are first shown. Any thread. The list comes with the game (texturas.ord).
    void expect(uint64_t offset, uint64_t bytes);
    // The cars reflect the scenery of the frame before. 0: the game's own still picture.
    void setReflect(uint32_t percent) { m_reflect = m_plain ? 0u : percent; ++m_generation; }
    void reflect(Vulkan::CommandBuffer &cmd, const Vulkan::Image &screen); // screen: ready to be sampled
    // Pictures that move (the crowd of the tracks in space): "name.dds", then "name~1.dds" and so on. One picture of the card stays in use and gets the next one written over it.
    void live(Vulkan::CommandBuffer &cmd);
    void keepWithin(uint64_t used, uint64_t room);                              // of the card's memory, all of the game; drawing thread, now and then
    void frame();                                                               // drawing thread, once per picture
    void upload(const ParallelGS::CopyDescriptor &copy) override;
    void move(const ParallelGS::CopyDescriptor &copy) override;
    void palette(uint32_t instance, const ParallelGS::PaletteUploadDescriptor &desc) override;
    int paint(const ParallelGS::TextureDescriptor &desc) override;
    Vulkan::ImageHandle find(const ParallelGS::TextureDescriptor &desc) override;
    uint32_t generation() const override { return m_generation; }
    Vulkan::ImageHandle shadow(int place) override; // sombra1.dds to sombra4.dds
    struct Stats { uint32_t files, looked, matched, loaded, dumped, unknown, hashed, repeated; uint64_t memory, nanos, inUpload, inPalette, inHash, bytes; uint32_t uploads, palettes, same, wrong; } stats = {};

private:
    enum class State { Known, Asked, Loaded, Failed };
    struct Living;
    struct Entry
    {
        std::wstring path;
        size_t folder = 0;              // which folder gave it
        bool space = false;             // of the tracks in space
        bool look = false;              // of the modern look (panel, letters): it stays when the packs are switched off
        State state = State::Known;
        SrTextureImage image;           // between the disk and the card
        Vulkan::ImageHandle texture;
        uint64_t memory = 0, used = 0;
        Entry *same = nullptr;          // another name of a picture that is already here
        double missed = 0.0;            // when it was first needed and not there yet
        std::vector<uint8_t> source;    // a painted car: its dots, instead of a file
        uint32_t side = 0;
        Living *living = nullptr; // it moves
        bool dead = false;              // another one took its place while it was on its way
    };
    struct Living { std::deque<Entry> more; Vulkan::ImageHandle image; int at = -1; uint64_t used = 0, memory = 0; };
    std::unordered_map<SrTextureName, Living, SrTextureNameHash> m_living;
    Entry m_shadows[5];
    struct Palette { uint16_t entry[512]; uint32_t base; };
    // What was found for a piece of video memory, good until the game writes there again.
    struct Memo { uint64_t key = ~0ull, stamp = 0, texture = 0; };
    // The game sends the same pictures again and again. Each block of video memory (256 bytes) carries the
    // name of what was put there, in three parts because some formats only fill a part of each word: colour,
    // and the two halves of the alpha. The bytes themselves are only put in place when somebody reads them.
    static constexpr uint32_t kBlocks = 16384, kParts = 3;
    struct Sent { std::vector<uint8_t> data; uint32_t psm = 0, width = 0, blockWidth = 0, blockHeight = 0, across = 0, left = 0; };
    struct Owner { uint32_t sent = 0, block = 0; }; // sent 0: the bytes are in place
    void fetch(uint32_t block);
public:
    // What the game put into the video memory. It outlives the card: a drawing that starts again gets it back (much of it is sent only once).
    struct Memory
    {
        std::vector<uint8_t> vram;
        std::vector<uint64_t> ids[kParts];
        std::unordered_map<uint64_t, uint64_t> known;
        uint64_t stamp = 0;
    };
    Memory take();
    const std::vector<uint8_t> &give(Memory &&memory);

private:
    template <typename F> void eachBlock(const ParallelGS::TextureDescriptor &desc, uint32_t width, uint32_t height, F &&f);
    void release(Owner &owner);
    uint64_t contentName(const ParallelGS::TextureDescriptor &desc, uint32_t width, uint32_t height, const uint8_t *vram);
    uint64_t newest(const ParallelGS::TextureDescriptor &desc, uint32_t width, uint32_t height) const;
    void touch(uint32_t psm, uint32_t base, uint32_t stride, uint32_t x, uint32_t y, uint32_t width, uint32_t height);

    void readTexels(const ParallelGS::TextureDescriptor &desc, uint32_t width, uint32_t height, const uint8_t *vram);
    void paletteColors(const ParallelGS::TextureDescriptor &desc, uint32_t colors[256]);
    SrTextureName nameOf(const ParallelGS::TextureDescriptor &desc, uint32_t width, uint32_t height, const uint32_t *colors);
    void dump(const ParallelGS::TextureDescriptor &desc, const SrTextureName &name, uint32_t width, uint32_t height, const uint32_t *colors);
    void addFolder(const std::wstring &given);
    void addNames(const std::wstring &folder, size_t before);
    void loadLoop();
    void makeRoom();

    Vulkan::Device &m_device;
    std::vector<uint8_t> m_vram;        // what the game sent; what it drew itself is not here
    std::vector<Palette> m_palettes;
    uint32_t m_lastPalette = ~0u;
    std::vector<uint8_t> m_texels, m_shadow; // m_shadow: SR_TEXCHECK=1 only, everything put in place at once
    std::vector<uint64_t> m_ids[kParts], m_key;
    std::vector<Owner> m_owner[kParts];
    std::vector<uint8_t> m_waiting;
    std::vector<Sent> m_sent;
    std::vector<uint32_t> m_free;
    std::unordered_map<uint64_t, uint64_t> m_known;
    std::vector<Memo> m_memo;
    std::vector<uint8_t> m_shapes = std::vector<uint8_t>(1u << 14); // format and size of the pictures that have a replacement
    uint64_t m_blocks[512] = {}, m_stamp = 0; // when each page last changed
    std::vector<uint32_t> m_pixels;
    std::unordered_map<SrTextureName, Entry, SrTextureNameHash> m_entries;
    std::unordered_set<SrTextureName, SrTextureNameHash> m_dumped;
    using Buttons = std::unordered_map<SrTextureName, Entry, SrTextureNameHash>;
    std::unordered_map<std::wstring, Buttons> m_buttonSets;
    Buttons *m_buttons = nullptr, *m_buttonsBefore = nullptr;
    Vulkan::ImageHandle button(const SrTextureName &name);
    void ask(Entry &entry);
    struct Coat { Entry *shown = nullptr, *coming = nullptr; bool dull = false; }; // of one car
    std::deque<Coat> m_coats;
    std::deque<Entry> m_coatEntries;    // they stay where they are: the loading threads know them by place
    std::unordered_map<SrTextureName, Coat *, SrTextureNameHash> m_painted;
    std::unordered_set<uint64_t> m_dull;
    bool m_plain = false;
    void drop(Entry *&entry);
    Vulkan::ImageHandle coat(const SrTextureName &name);
    std::wstring m_dump;
    bool m_use = false, m_look = false; // the packs are on; there are pictures of the modern look
    uint32_t m_generation = 0;
    std::atomic<bool> m_small{false};
    uint64_t m_frame = 0, m_memory = 0, m_most = 0, m_top = 0; // m_top: the most it may ever keep
    bool m_pressed = false; // the card is full

    uint32_t m_reflect = 0;
    Vulkan::ImageHandle m_mirror[2];    // half as strong for the white car, as in the game
    Vulkan::Program *m_mirrorProgram = nullptr;

    std::vector<std::thread> m_loaders;
    std::mutex m_lock;
    std::condition_variable m_signal;
    std::deque<Entry *> m_wanted, m_arrived;
    struct Part { uint64_t offset, bytes; std::vector<SrTextureName> names; };
    std::vector<Part> m_parts;          // by offset, never changed after open()
    std::atomic<bool> m_partsReady{false};
    std::mutex m_aheadLock;
    std::vector<uint32_t> m_ahead;      // parts to load
    struct Ahead { uint32_t early = 0, late = 0; double waited = 0.0, worst = 0.0; } m_report;
    void readParts();
    void askAhead();
    bool m_stop = false;
};
