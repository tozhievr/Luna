/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Linker.Pages;
import pal.task;

export namespace luna::link
{
    constexpr Index chunk = 65536;
    constexpr Index concurrency = 16;

    struct Sources
    {
        char names[1048576];
        Index offsets[slot_limit];
        Index size;

        auto Add(Index id, Text name) noexcept -> bool
        {
            if (id >= slot_limit || name.empty() || name.size() >= 4096 || name.size() >= sizeof(names) - size) return false;
            offsets[id] = size;
            for (Index i = 0; i < name.size(); ++i) names[size++] = name[i];
            names[size++] = 0;
            return true;
        }

        auto Open(Index id, pal::file_handle& file) const noexcept -> bool
        {
            pal::open_flags flags{};
            flags.read = true;
            char path[4096];
            Index pos = offsets[id];
            Index i = 0;
            while (names[pos]) path[i++] = names[pos++];
            path[i] = 0;
            return pal::pal_ok(pal::open_file(path, flags, file));
        }
    };

    struct Work
    {
        const Plan& plan;
        const Sources& sources;
        pal::file_handle output;
        Index lanes;
    };

    struct Lane
    {
        char data[chunk];
        char prior[chunk];
        Index index;
        Index assigned;
        Index written;

        auto size() const noexcept -> Index
        {
            return assigned;
        }

        auto Write(const Work& work, const Slot& s, pal::file_handle file) noexcept -> bool
        {
            bool dirty = false;
            Index next = s.first;
            for (Index start = 0; start < s.capacity; start += chunk)
            {
                Index n = s.capacity - start;
                if (n > chunk) n = chunk;
                Index end = start + n;
                Index bytes = start < s.size ? s.size - start : 0u;
                if (s.source == missing) bytes = 0;
                if (bytes > n) bytes = n;
                Word got = 0;
                if (bytes && (!pal::pal_ok(pal::read_file_at(file, s.source + start, data, bytes, got))
                    || got != bytes)) return false;
                for (Index i = bytes; i < n; ++i) data[i] = 0;
                while (next < s.end)
                {
                    const auto& f = work.plan.fixups[next];
                    if (f.at >= end) break;
                    // A displacement may straddle two chunks.
                    for (Index i = 0; i < f.width; ++i)
                    {
                        if (f.at + i < start || f.at + i >= end) continue;
                        Index bits = i < 4 ? f.instruction : f.second;
                        data[f.at + i - start] = static_cast<char>((bits >> (8 * (i % 4))) & 255);
                    }
                    if (f.at + f.width > end) break;
                    ++next;
                }
                Word offset = s.offset + start;
                if (!pal::pal_ok(pal::read_file_at(work.output, offset, prior, n, got)) || got != n) return false;
                Index same = 0;
                while (same < n && data[same] == prior[same]) ++same;
                if (same == n) continue;
                dirty = true;
                if (!pal::pal_ok(pal::write_file_at(work.output, offset, data, n, got)) || got != n) return false;
            }
            if (dirty) ++written;
            return next == s.end;
        }

        auto flush(Work& work) noexcept -> bool
        {
            written = 0;
            for (Index i = index; i < work.plan.live; i += work.lanes)
            {
                Index id = work.plan.queue[i];
                pal::file_handle file{};
                if (!work.sources.Open(id, file)) return false;
                bool ok = Write(work, work.plan.slots[id], file);
                if (ok && work.plan.data[id].size) ok = Write(work, work.plan.data[id], file);
                if (!pal::pal_ok(pal::close_file(file)) || !ok) return false;
            }
            return true;
        }
    };

    struct Deferred
    {
        Sources sources;
        Lane lanes[concurrency];
        Index written;

        // ELF permits unordered relocations. Establish disjoint, ordered
        // patches before any worker can observe the plan.
        auto Validate(Plan& plan) noexcept -> bool
        {
            for (Index i = 0; i < plan.live; ++i)
            {
                const auto& s = plan.slots[plan.queue[i]];
                for (Index gap = (s.end - s.first) / 2; gap; gap /= 2)
                {
                    for (Index k = s.first + gap; k < s.end; ++k)
                    {
                        Fixup item = plan.fixups[k];
                        Index j = k;
                        while (j >= s.first + gap && plan.fixups[j - gap].at > item.at)
                        {
                            plan.fixups[j] = plan.fixups[j - gap];
                            j -= gap;
                        }
                        plan.fixups[j] = item;
                    }
                }
                Index end = 0;
                for (Index k = s.first; k < s.end; ++k)
                {
                    const auto& f = plan.fixups[k];
                    if (f.at < end || f.at > s.size || f.width > s.size - f.at) return false;
                    end = f.at + f.width;
                }
            }
            return true;
        }

        auto Drain(Work& work, Index i) noexcept -> bool
        {
            auto& lane = lanes[i];
            lane.index = i;
            lane.assigned = (work.plan.live - i + work.lanes - 1) / work.lanes;
            if (i + 1 == work.lanes) return lane.flush(work);
            pal::drain_task<Lane, Work> task(lane, work);
            bool started = task.start();
            bool ok = Drain(work, i + 1);
            bool done = started ? task.join() : lane.flush(work);
            return done && ok;
        }

        auto Run(Plan& plan, char (&path)[4096], Index jobs) noexcept -> bool
        {
            if (!jobs || jobs > concurrency || !plan.live || !Validate(plan)) return false;
            pal::file_handle output{};
            pal::open_flags flags{};
            flags.read = true;
            flags.write = true;
            if (!pal::pal_ok(pal::open_file(path, flags, output))) return false;
            if (jobs > plan.live) jobs = plan.live;
            Work work{plan, sources, output, jobs};
            bool ok = Drain(work, 0);
            if (!pal::pal_ok(pal::close_file(output)) || !ok) return false;
            written = 0;
            for (Index i = 0; i < jobs; ++i) written += lanes[i].written;
            return true;
        }
    };
}
