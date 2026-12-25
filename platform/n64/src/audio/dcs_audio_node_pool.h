#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

// Sound commands and channel loops can outlive a movie. Keep their small
// list nodes out of the heap ranges temporarily lent by the fighter cache.
struct KiDcsAudioNodePool {
    struct alignas(8) Slot {
        unsigned char bytes[32];
    };

    static inline Slot slots[96];
    static inline uint32_t used[3];
};

template <class T> struct KiDcsAudioNodeAllocator : std::allocator<T> {
    template <class U> struct rebind {
        using other = KiDcsAudioNodeAllocator<U>;
    };

    KiDcsAudioNodeAllocator() = default;

    template <class U> KiDcsAudioNodeAllocator(const KiDcsAudioNodeAllocator<U> &) {}

    T *allocate(std::size_t count) {
        using Pool = KiDcsAudioNodePool;
        static_assert(sizeof(T) <= sizeof(Pool::Slot) && alignof(T) <= alignof(Pool::Slot));
        if (count == 1) {
            for (unsigned word = 0; word < 3; ++word) {
                if (~Pool::used[word]) {
                    unsigned bit = __builtin_ctz(~Pool::used[word]);
                    Pool::used[word] |= uint32_t(1) << bit;
                    return reinterpret_cast<T *>(&Pool::slots[word * 32 + bit]);
                }
            }
        }
        return std::allocator<T>::allocate(count);
    }

    void deallocate(T *ptr, std::size_t count) {
        using Pool = KiDcsAudioNodePool;
        const auto offset =
            reinterpret_cast<std::uintptr_t>(ptr) - reinterpret_cast<std::uintptr_t>(Pool::slots);
        if (offset < sizeof(Pool::slots)) {
            unsigned slot = offset / sizeof(Pool::Slot);
            Pool::used[slot / 32] &= ~(uint32_t(1) << (slot % 32));
        } else {
            std::allocator<T>::deallocate(ptr, count);
        }
    }
};
