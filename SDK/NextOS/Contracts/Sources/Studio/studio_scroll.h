#pragma once
#include "studio_shm.h"

namespace next::studio {

// Holds only wheel deltas not yet incorporated in the displayed frame.
// The worker owns the actual DOM offset and may reject any input.
struct ScrollPreview {
    shm::ScrollInfo layer{};
    struct Pending { shm::u32 id; float dy; };
    Pending pending[64]{};
    shm::u32 count{};
    float shift{};

    void recompute() noexcept {
        float pos = layer.offset;
        for (shm::u32 i = 0; i < count; ++i) {
            pos += pending[i].dy;
            pos = pos < 0 ? 0 : pos > layer.limit ? layer.limit : pos;
        }
        // Never expose content beyond Sonata's retained margin.
        float dy = layer.offset - pos;
        shift = dy < -192.f ? -192.f : dy > 192.f ? 192.f : dy;
    }

    void wheel(shm::InputEvent const& event) noexcept {
        if (!layer.node || event.f0 != layer.x || event.f1 != layer.y || count == 64) return;
        pending[count++] = {event.wheel_seq, -100.f * static_cast<float>(static_cast<shm::i32>(event.a0))};
        recompute();
    }

    // Called only on a validated local copy of a slot.
    void accept(shm::u8 const* bytes, shm::SlotHeader const& hdr) noexcept {
        shm::ScrollInfo next{};
        if (hdr.cmds_off == sizeof(hdr) + sizeof(next))
            __builtin_memcpy(&next, bytes + sizeof(hdr), sizeof(next));
        if (next.tag != shm::ScrollInfo{}.tag || !next.node || !next.begin ||
            next.begin >= next.end || next.end >= hdr.cmd_count ||
            !__builtin_isfinite(next.limit) || !(next.offset >= 0 && next.offset <= next.limit)) {
            *this = {};
            return;
        }
        auto const* cmds = reinterpret_cast<shm::RawCmd const*>(bytes + hdr.cmds_off);
        auto const& clip = cmds[next.begin - 1];
        if (clip.op != 3 || clip.a != next.node || clip.b != next.end || cmds[next.end].op != 4) {
            *this = {};
            return;
        }
        if (layer.node != next.node || layer.generation != next.generation ||
            layer.x != next.x || layer.y != next.y) count = 0;
        shm::u32 keep = 0;
        for (shm::u32 i = 0; i < count; ++i)
            if (static_cast<shm::i32>(pending[i].id - next.ack) > 0) pending[keep++] = pending[i];
        count = keep;
        layer = next;
        recompute();
    }

    auto translation(shm::u32 index) const noexcept -> float {
        return index >= layer.begin && index < layer.end ? shift : 0.f;
    }
};

} // namespace next::studio
