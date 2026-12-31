#pragma once
// Lossless compositor -> StudioShm input queue helper.
// Never drops Key/Text/PointerBtn/Wheel/Focus/Resize/Retry events; coalesces only
// consecutive pure PointerMove events while the shared-memory ring is full or queued.

#include "studio_shm.h"

namespace next::studio {

template <class PushVec = void>
struct InputFifoBuffer;

struct InputFifoEntry {
    shm::InputEvent ev{};
};

// Fixed/growable ring buffer with user-supplied backing storage callbacks so it stays
// freestanding and dependency-free for both compositor wasm32 and host unit tests.
class StudioInputQueue {
public:
    using AllocFn = void* (*)(void* ctx, shm::u32 bytes) noexcept;
    using FreeFn  = void  (*)(void* ctx, void* ptr) noexcept;

    StudioInputQueue() noexcept = default;
    ~StudioInputQueue() { reset(true); }

    StudioInputQueue(StudioInputQueue const&) = delete;
    StudioInputQueue& operator=(StudioInputQueue const&) = delete;

    void set_allocator(void* ctx, AllocFn alloc, FreeFn free_fn) noexcept {
        alloc_ctx_ = ctx;
        alloc_fn_  = alloc;
        free_fn_   = free_fn;
    }

    void reset(bool release_mem = false) noexcept {
        head_ = 0u;
        tail_ = 0u;
        count_ = 0u;
        coalesced_moves_ = 0u;
        dropped_non_motion_ = 0u;
        if (release_mem && buf_) {
            if (free_fn_) free_fn_(alloc_ctx_, buf_);
            buf_ = nullptr;
            cap_ = 0u;
        }
    }

    [[nodiscard]] auto size() const noexcept -> shm::u32 { return count_; }
    [[nodiscard]] auto empty() const noexcept -> bool { return count_ == 0u; }
    [[nodiscard]] auto coalesced_moves() const noexcept -> shm::u64 { return coalesced_moves_; }
    [[nodiscard]] auto dropped_non_motion() const noexcept -> shm::u64 { return dropped_non_motion_; }

    auto enqueue(shm::InputEvent const& ev) noexcept -> bool {
        // Coalesce consecutive pure PointerMove events into the newest position.
        if (ev.kind == static_cast<shm::u32>(shm::InputKind::PointerMove) && count_ > 0u) {
            shm::u32 const back_idx = (head_ + cap_ - 1u) % cap_;
            if (buf_[back_idx].kind == static_cast<shm::u32>(shm::InputKind::PointerMove)) {
                buf_[back_idx] = ev;
                ++coalesced_moves_;
                return true;
            }
        }
        if (count_ == cap_) {
            // Hard safety ceiling (65,536 events = 4 MiB) to prevent unbounded OOM on a dead worker.
            if (cap_ >= 65536u) {
                if (ev.kind == static_cast<shm::u32>(shm::InputKind::PointerMove)) {
                    ++coalesced_moves_;
                    return true;
                }
                ++dropped_non_motion_;
                return false;
            }
            if (!grow()) {
                if (ev.kind == static_cast<shm::u32>(shm::InputKind::PointerMove)) {
                    ++coalesced_moves_;
                    return true;
                }
                ++dropped_non_motion_;
                return false;
            }
        }
        buf_[head_] = ev;
        head_ = (head_ + 1u) % cap_;
        ++count_;
        return true;
    }

    [[nodiscard]] auto front() const noexcept -> shm::InputEvent const* {
        return count_ > 0u ? &buf_[tail_] : nullptr;
    }

    void pop_front() noexcept {
        if (count_ == 0u) return;
        tail_ = (tail_ + 1u) % cap_;
        --count_;
        if (count_ == 0u) {
            head_ = 0u;
            tail_ = 0u;
        }
    }

    // Drain as many queued events as fit into the SHM ring without blocking or dropping.
    template <class LoadTailFn, class WriteEntryFn, class StoreHeadFn>
    auto flush(
        shm::u32& shm_head,
        LoadTailFn&& load_tail,
        WriteEntryFn&& write_entry,
        StoreHeadFn&& store_head
    ) noexcept -> shm::u32 {
        shm::u32 sent = 0u;
        if (count_ == 0u) return 0u;
        shm::u32 tail = load_tail();
        while (count_ > 0u) {
            if (static_cast<shm::u32>(shm_head - tail) >= (shm::kRingCap - 1u)) {
                tail = load_tail();
                if (static_cast<shm::u32>(shm_head - tail) >= (shm::kRingCap - 1u)) {
                    break;
                }
            }
            shm::u32 const off = shm::ring_entry_offset(shm_head);
            shm::InputEvent const& ev = buf_[tail_];
            if (!write_entry(off, ev)) break;
            ++shm_head;
            store_head(shm_head);
            pop_front();
            ++sent;
        }
        return sent;
    }

private:
    auto grow() noexcept -> bool {
        if (!alloc_fn_ || !free_fn_) return false;
        shm::u32 const new_cap = (cap_ == 0u) ? 512u : (cap_ * 2u);
        auto* nbuf = static_cast<shm::InputEvent*>(
            alloc_fn_(alloc_ctx_, new_cap * static_cast<shm::u32>(sizeof(shm::InputEvent))));
        if (!nbuf) return false;
        for (shm::u32 i = 0u; i < count_; ++i) {
            nbuf[i] = buf_[(tail_ + i) % cap_];
        }
        if (buf_) free_fn_(alloc_ctx_, buf_);
        buf_ = nbuf;
        cap_ = new_cap;
        tail_ = 0u;
        head_ = count_;
        return true;
    }

    void*             alloc_ctx_{nullptr};
    AllocFn           alloc_fn_{nullptr};
    FreeFn            free_fn_{nullptr};
    shm::InputEvent*  buf_{nullptr};
    shm::u32          cap_{0u};
    shm::u32          head_{0u};
    shm::u32          tail_{0u};
    shm::u32          count_{0u};
    shm::u64          coalesced_moves_{0u};
    shm::u64          dropped_non_motion_{0u};
};

} // namespace next::studio
