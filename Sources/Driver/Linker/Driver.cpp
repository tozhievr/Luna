/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Linker.Pe;
import Linker.Write;
import Linker.Index;
using namespace luna;
using namespace luna::link;

extern "C" int getchar();
extern "C" int putchar(int c);

Plan plan;
Deferred deferred;
Coff coff;
Pe pe;
Object file;
ObjectIndex record;
char path[4096];
char entry[1024];

auto Number() -> Index
{
    Index v = 0;
    for (unsigned i = 0; i < 4; ++i)
    {
        int c = getchar();
        if (c < 0) return missing;
        v |= static_cast<Index>(c) << (8 * i);
    }
    return v;
}

auto ReadBytes(Buffer dest, unsigned size) -> bool
{
    if (size > dest.size()) return false;
    for (unsigned i = 0; i < size; ++i)
    {
        int c = getchar();
        if (c < 0) return false;
        dest[i] = static_cast<char>(c);
    }
    return true;
}

auto Emit(Word x, unsigned n = 4) -> void
{
    for (unsigned i = 0; i < n; ++i)
    {
        putchar(static_cast<int>(x & 255));
        x >>= 8;
    }
}

int main()
{
    Index machine = Number();
    if (machine != amd64 && machine != arm64 && machine != rv64 && machine != win64) return 1;
    Index len = Number();
    if (!ReadBytes(buffer(entry), len)) return 2;
    Index count = Number();
    if (count > slot_limit) return 2;
    for (Index i = 0; i < count; ++i)
    {
        auto& slot = plan.slots[i];
        slot.offset = Number();
        slot.capacity = Number();
        Index size = Number();
        if (size >= sizeof(path) || !ReadBytes(buffer(path), size)) return 2;
        path[size] = 0;
        if (!deferred.sources.Add(i, written(buffer(path), size))) return 2;
        Index file_size = Number();
        Index cached = Number();
        if (cached)
        {
            if (!ReadBytes(buffer(record.data), cached)
                || !record.Load(plan, coff.unwind[i], machine, cached, file_size)) return 8;
            Emit(0);
            continue;
        }
        Index first = plan.defined;
        if (!file.bytes.Open(path)) return 6;
        file.machine = machine;
        bool ok = machine == win64 ? coff.Scan(file.bytes, plan) : file.Scan(plan);
        if (!file.bytes.Close() || !ok || file.bytes.length != file_size) return 3;
        Index bytes = record.Save(plan, coff.unwind[i], first);
        Emit(bytes);
        for (Index j = 0; j < bytes; ++j) putchar(static_cast<unsigned char>(record.data[j]));
    }
    if (!plan.GetLayout(written(buffer(entry), len))) return 4;
    if (!Relocate(plan, machine)) return 5;
    Index jobs = Number();
    Index n = Number();
    if (n >= sizeof(path) || !ReadBytes(buffer(path), n)) return 2;
    path[n] = 0;
    if (!deferred.Run(plan, path, jobs)) return 7;
    Emit(deferred.written);
    Emit(plan.length);
    Emit(plan.live);
    Image image{};
    if (machine == win64) pe.Build(plan, coff, image);
    else image.Build(plan, machine);
    Emit(image.size); Emit(pe.size);
    for (unsigned i = 0; i < pe.size; ++i) putchar(static_cast<unsigned char>(pe.tail[i]));
    for (unsigned i = 0; i < image.size; ++i) putchar(static_cast<unsigned char>(image.bytes[i]));
    for (Index i = 0; i < plan.live; ++i)
    {
        Index id = plan.queue[i];
        const auto& slot = plan.slots[id];
        Emit(id); Emit(slot.offset); Emit(slot.capacity);
    }
    return 0;
}
