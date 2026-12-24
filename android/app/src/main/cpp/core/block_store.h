// Equal blocks of memory for the recorder. Backed by a file, a recording can be many times larger than
// what an app may hold in RAM: the system writes blocks out and reads them back as it sees fit.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace theia {

class BlockStore : public std::enable_shared_from_this<BlockStore> {
public:
    // With a folder the blocks live in a nameless file there, which disappears with the store, however
    // the app ends. Without one, or when no file can be made, they live in RAM.
    static std::shared_ptr<BlockStore> create(size_t blockBytes, size_t blocks, const std::string& folder = {});
    ~BlockStore();

    // A block with undefined content that finds its own way back. Null when all are in use or the
    // storage is full. May outlive every other reference to the store. Any thread.
    std::shared_ptr<uint32_t[]> take();

    // The rest is for blocks of a file and does nothing for others.
    void prefetch(const uint32_t* block) const;  // it is about to be read
    void rest(const uint32_t* block) const;      // it is not needed for a while and may leave RAM
    bool onDisk() const { return file_ >= 0; }

private:
    BlockStore() = default;
    bool grow();
    void giveBack(uint32_t* block);

    char* base_ = nullptr;
    size_t blockBytes_ = 0, blocks_ = 0;  // bytes rounded up to whole pages
    int file_ = -1;
    std::mutex mutex_;
    size_t backed_ = 0;                   // blocks that have storage behind them
    std::vector<uint32_t*> free_;
};

// Storage a recording may take in `folder`: a quarter of what is free there, `most` bytes at most.
size_t storageFor(const std::string& folder, size_t most);

}  // namespace theia
