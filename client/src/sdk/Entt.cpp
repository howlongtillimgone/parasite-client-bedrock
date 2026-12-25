#include "pch.hpp"
#include "sdk/Entt.hpp"

// Layout (1.26.70.3 and 1.26.71.1, see tools/re/FINDINGS.md):
//   registry +0x48/+0x50  bucket vector (size_t, power of two)
//   registry +0x68/+0x70  node vector, node = { u64 next; u32 key; ...; void* pool @+0x10 }  (0x20 bytes)
//   pool +0x08/+0x10      sparse pages (u32*, 2048 per page)
//   pool +0x20/+0x28      packed entity ids
//   pool +0x50/+0x58      payload pages (T*, 128 per page)
// These functions use SEH, so they must not create C++ objects that need unwinding.

namespace pc::sdk::entt {

bool safeRead(const void* src, void* dst, size_t n) {
    __try {
        memcpy(dst, src, n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uintptr_t findPool(uintptr_t reg, uint32_t id) {
    if (!reg) return 0;
    __try {
        const auto bBegin = *reinterpret_cast<const uint64_t* const*>(reg + 0x48);
        const auto bEnd = *reinterpret_cast<const uint64_t* const*>(reg + 0x50);
        const auto nBegin = *reinterpret_cast<const uint8_t* const*>(reg + 0x68);
        const auto nEnd = *reinterpret_cast<const uint8_t* const*>(reg + 0x70);
        const size_t buckets = static_cast<size_t>(bEnd - bBegin);
        if (!bBegin || buckets == 0 || (buckets & (buckets - 1)) != 0 || buckets > (1u << 20)) return 0;
        const size_t nodes = static_cast<size_t>(nEnd - nBegin) / 0x20;
        uint64_t idx = bBegin[id & (buckets - 1)];
        for (int guard = 0; idx != ~0ull && guard < 4096; ++guard) {
            if (idx >= nodes) return 0;
            const uint8_t* node = nBegin + idx * 0x20;
            if (*reinterpret_cast<const uint32_t*>(node + 8) == id)
                return *reinterpret_cast<const uintptr_t*>(node + 0x10);
            idx = *reinterpret_cast<const uint64_t*>(node);
        }
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

static bool sparseSlot(uintptr_t pool, uint32_t e, uint32_t& slot) {
    const auto pBegin = *reinterpret_cast<const uint32_t* const* const*>(pool + 0x08);
    const auto pEnd = *reinterpret_cast<const uint32_t* const* const*>(pool + 0x10);
    const size_t pages = static_cast<size_t>(pEnd - pBegin);
    const uint32_t index = e & kIndexMask;
    const size_t page = index >> 11;
    if (page >= pages) return false;
    const uint32_t* p = pBegin[page];
    if (!p) return false;
    const uint32_t v = p[index & 0x7FF];
    if ((v ^ (e & kVersionMask)) >= kIndexMask) return false;
    slot = v & kIndexMask;
    return true;
}

bool contains(uintptr_t pool, uint32_t e) {
    if (!pool) return false;
    __try {
        uint32_t slot;
        return sparseSlot(pool, e, slot);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* get(uintptr_t pool, uint32_t e, size_t size) {
    if (!pool || !size) return nullptr;
    __try {
        uint32_t slot;
        if (!sparseSlot(pool, e, slot)) return nullptr;
        const auto pgBegin = *reinterpret_cast<uint8_t* const* const*>(pool + 0x50);
        const auto pgEnd = *reinterpret_cast<uint8_t* const* const*>(pool + 0x58);
        const size_t pages = static_cast<size_t>(pgEnd - pgBegin);
        const size_t page = slot >> 7;
        if (page >= pages || !pgBegin[page]) return nullptr;
        return pgBegin[page] + (slot & 0x7F) * size;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

int liveCount(uintptr_t pool) {
    if (!pool) return -1;
    __try {
        const auto b = *reinterpret_cast<const uint32_t* const*>(pool + 0x20);
        const auto en = *reinterpret_cast<const uint32_t* const*>(pool + 0x28);
        const ptrdiff_t n = en - b;
        if (n < 0 || n > 1'000'000) return -1;
        int live = 0;
        for (ptrdiff_t i = 0; i < n; ++i)
            if ((b[i] & kIndexMask) != kIndexMask) ++live;
        return live;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

int entities(uintptr_t pool, uint32_t* out, int max) {
    if (!pool) return 0;
    __try {
        const auto b = *reinterpret_cast<const uint32_t* const*>(pool + 0x20);
        const auto en = *reinterpret_cast<const uint32_t* const*>(pool + 0x28);
        const ptrdiff_t n = en - b;
        if (n < 0 || n > 1'000'000) return 0;
        int k = 0;
        for (ptrdiff_t i = 0; i < n && k < max; ++i)
            if ((b[i] & kIndexMask) != kIndexMask) out[k++] = b[i];
        return k;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

} // namespace pc::sdk::entt
