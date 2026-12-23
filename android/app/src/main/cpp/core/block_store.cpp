#include "core/block_store.h"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <cstdlib>

#include "core/log.h"

namespace theia {
namespace {

constexpr size_t kGrowBytes = size_t(32) << 20;

int namelessFile(const std::string& folder) {
    std::string path = folder + "/recording-XXXXXX";
    const int file = mkstemp(path.data());
    if (file >= 0) unlink(path.c_str());
    return file;
}

}  // namespace

std::shared_ptr<BlockStore> BlockStore::create(size_t blockBytes, size_t blocks, const std::string& folder) {
    std::shared_ptr<BlockStore> s(new BlockStore);
    const size_t page = size_t(sysconf(_SC_PAGESIZE));
    s->blockBytes_ = (std::max<size_t>(blockBytes, 1) + page - 1) / page * page;
    s->blocks_ = blocks;
    if (!folder.empty() && (s->file_ = namelessFile(folder)) < 0) THEIA_LOGE("No recording file in %s", folder.c_str());
    const int flags = s->onDisk() ? MAP_SHARED : MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE;
    void* map = mmap(nullptr, s->blockBytes_ * blocks, PROT_READ | PROT_WRITE, flags, s->file_, 0);
    if (map != MAP_FAILED) s->base_ = static_cast<char*>(map);
    else THEIA_LOGE("No room for %zu recorded moments", blocks);
    return s;
}

BlockStore::~BlockStore() {
    if (base_) munmap(base_, blockBytes_ * blocks_);
    if (file_ >= 0) close(file_);
}

// Storage is claimed before it is written to: running out while writing to a mapped file would end the app.
bool BlockStore::grow() {
    if (!base_ || backed_ == blocks_) return false;
    const size_t more = onDisk() ? std::min(blocks_ - backed_, std::max<size_t>(kGrowBytes / blockBytes_, 1)) : 1;
    if (onDisk() && fallocate(file_, 0, off_t(backed_ * blockBytes_), off_t(more * blockBytes_)) != 0) return false;
    for (size_t i = more; i-- > 0;) free_.push_back(reinterpret_cast<uint32_t*>(base_ + (backed_ + i) * blockBytes_));
    backed_ += more;
    return true;
}

std::shared_ptr<uint32_t[]> BlockStore::take() {
    std::lock_guard lock(mutex_);
    if (free_.empty() && !grow()) return nullptr;
    uint32_t* block = free_.back();
    free_.pop_back();
    return {block, [self = shared_from_this()](uint32_t* b) { self->giveBack(b); }};
}

void BlockStore::giveBack(uint32_t* block) {
    std::lock_guard lock(mutex_);
    free_.push_back(block);
}

void BlockStore::prefetch(const uint32_t* block) const {
    if (onDisk()) madvise(const_cast<uint32_t*>(block), blockBytes_, MADV_WILLNEED);
}

void BlockStore::rest(const uint32_t* block) const {
    if (onDisk()) madvise(const_cast<uint32_t*>(block), blockBytes_, MADV_DONTNEED);  // the file keeps the content
}

size_t storageFor(const std::string& folder, size_t most) {
    struct statvfs v{};
    if (folder.empty() || statvfs(folder.c_str(), &v) != 0) return 0;
    return std::min(most, size_t(v.f_bavail) * size_t(v.f_frsize) / 4);
}

}  // namespace theia
