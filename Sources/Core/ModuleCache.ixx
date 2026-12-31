/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Core.CacheWire;
import Core.CacheSymbols;
import Core.ModuleImage;
import Core.FunctionPrefix;
import Core.Emitter;

export namespace luna
{
    struct ModuleCache
    {
        using Digest = CacheWire::Digest;
        using Byte = CacheWire::Byte;
        using Hash = next::vela::crypto::Sha256;
        using Symbols = skarn::LocalSymbols;
        char path[4096];
        char temporary[4096];
        unsigned directory = 0;
        unsigned length = 0;
        unsigned first = 0;
        unsigned definitions = 0;
        unsigned emitted = 0;
        CacheSymbols bindings;
        unsigned replay[Symbols::capacity];
        Digest key{};
        Digest scope{};

        auto Set(const char* name, unsigned n) -> bool
        {
            if (!n || name[0] != '/' || n > sizeof(path) - 44) return false;
            for (unsigned i = 0; i < n; ++i) path[i] = name[i];
            directory = n;
            if (name[n - 1] != '/') path[directory++] = '/';
            return true;
        }

        // One replaceable slot per module. Bump the domain on changes to
        // the grammar, semantics, code generator, ABI or disk layout.
        auto Start(Text name, Text source, const ModuleSet& visible,
                   const ModuleSet& dependencies, Session& session, Emitter& emitter) -> void
        {
            first = session.originCount;
            definitions = session.definitionCount;
            emitted = emitter.started ? emitter.program.emitted : 0;
            auto slot = next::vela::crypto::sha256(next::vela::StrView{&name[0], name.size()});
            auto hex = text("0123456789abcdef");
            length = directory;
            for (unsigned i = 0; i < 16; ++i)
            {
                path[length++] = hex[slot.bytes[i] >> 4];
                path[length++] = hex[slot.bytes[i] & 15];
            }
            auto ext = text(".lbmi");
            for (unsigned i = 0; i < ext.size(); ++i) path[length++] = ext[i];
            path[length] = 0;
            for (unsigned i = 0; i < length; ++i) temporary[i] = path[i];
            auto suffix = text(".tmp");
            for (unsigned i = 0; i < suffix.size(); ++i) temporary[length + i] = suffix[i];
            temporary[length + 4] = 0;

            Hash hash{};
            hash.update(next::vela::StrView{"Luna-Vela-BMI-13", 16});
            hash.update(slot.bytes, 32);
            unsigned base = emitter.started ? emitter.program.symbols.count : 0;
            bindings.Bind(session.fileCount, slot, base, dependencies, visible, hash);
            Byte utility = visible.utility ? 1 : 0;
            hash.update(&utility, 1);
            scope = hash.finalize();
            Hash input{};
            input.update(scope.bytes, 32);
            if (source.size()) input.update(next::vela::StrView{&source[0], source.size()});
            key = input.finalize();
        }

        // All offsets in the fingerprint are relative to this interface.
        // Code size and the placement of sibling modules are immaterial.
        auto Advance(Session& s, Emitter& emitter, unsigned begin, unsigned size) -> void
        {
            Hash hash{};
            hash.update(scope.bytes, 32);
            unsigned extent = size - begin;
            unsigned tokens = s.originCount - first;
            unsigned entries = s.definitionCount - definitions;
            hash.update(reinterpret_cast<const Byte*>(&extent), 4);
            hash.update(reinterpret_cast<const Byte*>(&tokens), 4);
            hash.update(reinterpret_cast<const Byte*>(&entries), 4);
            hash.update(next::vela::StrView{s.source + begin, extent});
            for (unsigned i = first; i < s.originCount; ++i)
            {
                auto pos = s.origins[i].position;
                Byte flag = (s.exports[pos / 64] >> (pos % 64)) & 1;
                hash.update(&flag, 1);
            }
            for (unsigned i = definitions; i < s.definitionCount; ++i)
            {
                unsigned offset = s.definitions[i] - begin;
                hash.update(reinterpret_cast<const Byte*>(&offset), 4);
            }
            auto& range = bindings.modules[s.fileCount - 1];
            range.count = emitter.started ? emitter.program.symbols.count - bindings.base : 0;
            unsigned declarations = 0;
            for (unsigned i = 0; i < range.count; ++i)
            {
                unsigned id = range.first + i;
                bindings.keys[id] = emitter.unit.body.cursor.expression.storage.tags.slots.keys[id];
                if (!bindings.keys[id]) ++declarations;
            }
            hash.update(reinterpret_cast<const Byte*>(&declarations), 4);
            range.surface = hash.finalize();
        }

        template <class Reader>
        auto Save(Reader& io, Session& s, Emitter& emitter, unsigned begin, unsigned size) -> void
        {
            CacheWire w{};
            w.bytes.bind(s.messages);
            w.Put(0x42494d42);
            w.Copy(reinterpret_cast<const char*>(key.bytes), 32);
            w.Put(size - begin);
            w.Copy(s.source + begin, size - begin);
            w.Put(s.originCount - first);
            for (unsigned i = first; i < s.originCount; ++i)
            {
                auto origin = s.origins[i];
                auto token = s.tokens[i];
                unsigned pos = origin.position;
                w.Put(pos - begin);
                w.Put((static_cast<unsigned>(token.length) << 16) | static_cast<unsigned>(token.kind));
                w.Put(origin.line);
                unsigned flag = (s.exports[pos / 64] >> (pos % 64)) & 1;
                w.Put(origin.column | (flag << 31));
            }
            w.Put(s.definitionCount - definitions);
            for (unsigned i = definitions; i < s.definitionCount; ++i) w.Put(s.definitions[i] - begin);
            w.Put(s.interfaceBytes);
            if (s.interfaceBytes) w.Copy(&s.InterfaceBuffer()[0], s.interfaceBytes);
            auto& program = emitter.program;
            bindings.Save(w, emitter.unit.body.cursor.expression.storage.tags.slots,
                          program.symbols.count, &emitter.unit.templates.demanded[0]);
            // A consumer must also be usable without the sibling that
            // happened to instantiate its template first. Include those
            // bodies once per consumer BMI and merge on replay.
            unsigned bodyCount = 0;
            unsigned order[Symbols::capacity];
            for (unsigned id = 0; id < program.symbols.count; ++id)
                if (bindings.Shared(id) && emitter.unit.templates.demanded[id] && bindings.Encode(id) < Symbols::capacity)
                    order[bodyCount++] = id;
            unsigned shared = bodyCount;
            for (unsigned i = emitted; i < program.emitted; ++i)
            {
                unsigned id = program.order[i];
                if (bindings.Shared(id) && emitter.unit.templates.demanded[id]) continue;
                if (bodyCount == Symbols::capacity) return;
                order[bodyCount++] = id;
            }
            w.Put(bodyCount);
            for (unsigned i = 0; i < bodyCount; ++i)
            {
                unsigned id = order[i];
                auto& item = program.symbols.items[id];
                unsigned index = bindings.Encode(id);
                if (index == Symbols::capacity) return;
                if (!item.address || !item.length) return;
                w.Put((index << 1) | (i < shared ? 1u : 0u));
                w.Put(item.length);
                w.Put(item.pending ? item.pending - item.address : 0);

                // Include semantic edges even for calls folded by Skarn.
                unsigned mark = w.pos;
                w.Put(0);
                unsigned edges = 0;
                for (unsigned j = 0; j < program.symbols.count; ++j)
                {
                    auto bit = 1ull << (j % 64);
                    if (!(item.direct[j / 64] & bit)) continue;
                    unsigned target = bindings.Encode(j);
                    if (target == Symbols::capacity) return;
                    w.Put((target << 1) | ((item.required[j / 64] & bit) ? 1u : 0u));
                    ++edges;
                }
                w.Patch(mark, edges);

                // Normalize the intrusive relocation list without modifying
                // the live encoder, which still needs global symbol indices.
                unsigned start = w.pos;
                w.Copy(s.output + item.address, item.length);
                unsigned head = item.pending;
                unsigned remaining = skarn::call_limit;
                while (head)
                {
                    if (!remaining-- || head <= item.address || item.length < 4
                        || head - item.address > item.length - 4) return;
                    auto link = next::vela::rd_u32_le(reinterpret_cast<const Byte*>(s.output + head));
                    unsigned target = bindings.Encode(link >> skarn::VelaProgram::linkShift);
                    if (target == Symbols::capacity) return;
                    unsigned slot = start + (head - item.address);
                    head = link & skarn::VelaProgram::linkMask;
                    w.Patch(slot, (target << skarn::VelaProgram::linkShift) | (head ? head - item.address : 0));
                }
            }
            if (w.failed) return;
            auto checksum = w.Hash(w.pos);
            w.Copy(reinterpret_cast<const char*>(checksum.bytes), 32);
            if (!w.failed) io.Store(path, temporary, length, s.messages, w.pos);
        }

        auto Code(CacheWire& w, Session& s, Emitter& emitter, bool apply) -> bool
        {
            auto& program = emitter.program;
            auto& symbols = program.symbols;
            auto& code = emitter.object.code;
            unsigned total = bindings.Load(w, emitter.unit.body.cursor.expression.storage.tags.slots, apply);
            unsigned count = w.Get();
            if (total > Symbols::capacity || count > total || emitted > total) return false;
            if (emitter.started && symbols.count > total) return false;
            unsigned address = emitter.started ? code.out.size : skarn::VelaProgram::page;
            bool seen[Symbols::capacity]{};
            unsigned fresh = emitted;
            unsigned sharedCount = 0;
            unsigned ids[Symbols::capacity];
            if (apply)
            {
                if (!emitter.started)
                {
                    skarn::Writer writer{};
                    writer.bytes.bind(s.output);
                    program.Begin(code, writer);
                    emitter.started = true;
                }
                symbols.Reserve(total);
            }
            for (unsigned i = 0; i < count; ++i)
            {
                if (apply) w.pos = replay[i];
                unsigned offset = w.pos;
                unsigned entry = w.Get();
                unsigned id = bindings.Decode(entry >> 1, total);
                bool shared = (entry & 1) != 0;
                unsigned n = w.Get();
                unsigned head = w.Get();
                if (id >= total || seen[id] || !n || (shared && !bindings.Shared(id))) return false;
                seen[id] = true;
                if (!apply)
                {
                    // The root may visit providers in a different order.
                    // A clean build emits imported instances in declaration
                    // order, followed by the consumer's own definitions.
                    unsigned slot = i;
                    if (shared)
                    {
                        if (sharedCount++ != i) return false;
                        while (slot && bindings.Order(ids[slot - 1]) > bindings.Order(id))
                        {
                            ids[slot] = ids[slot - 1];
                            replay[slot] = replay[slot - 1];
                            --slot;
                        }
                        ids[slot] = id;
                    }
                    replay[slot] = offset;
                }
                auto& item = symbols.items[id];
                bool existing = emitter.started && id < symbols.count && item.address;
                if (existing && (!shared || item.length != n)) return false;
                if (!existing && (++fresh > total || n > sizeof(s.output) - address)) return false;
                bool install = apply && !existing;
                if (install) symbols.current = id;
                unsigned edges = w.Get();
                if (edges > total) return false;
                for (unsigned j = 0; j < edges; ++j)
                {
                    unsigned edge = w.Get();
                    unsigned target = bindings.Decode(edge >> 1, total);
                    if (target >= total) return false;
                    if (install)
                    {
                        // Replay can itself become the source for a newly
                        // built sibling. Keep its complete edge metadata.
                        auto bit = 1ull << (target % 64);
                        item.direct[target / 64] |= bit;
                        if (edge & 1) item.required[target / 64] |= bit;
                        symbols.items[target].used = true;
                        if ((edge & 1) && symbols.Connect(target) != skarn::Error::Ok) return false;
                    }
                }
                auto start = w.Take(n);
                if (w.failed) return false;
                if (install)
                {
                    for (unsigned j = 0; j < n; ++j) s.output[address + j] = w.bytes[start + j];
                    item.address = address;
                    item.length = n;
                    item.pending = head ? address + head : 0;
                    program.order[program.emitted++] = id;
                    code.out.size = address + n;
                }
                // Pending rel32 slots form an intrusive list. Both the
                // head and every predecessor move with the function.
                unsigned remaining = skarn::call_limit;
                while (head)
                {
                    if (!remaining-- || n < 4 || head > n - 4) return false;
                    unsigned offset = head;
                    auto link = next::vela::rd_u32_le(reinterpret_cast<const Byte*>(&w.bytes[start + offset]));
                    unsigned target = bindings.Decode(link >> skarn::VelaProgram::linkShift, total);
                    if (target >= total) return false;
                    head = link & skarn::VelaProgram::linkMask;
                    if (install) code.Patch(address + offset, (target << skarn::VelaProgram::linkShift) | (head ? address + head : 0));
                }
                if (!existing) address += n;
            }
            return !w.failed && (apply || w.pos == w.bytes.size());
        }

        auto Decode(CacheWire& w, Session& s, Emitter& emitter, unsigned begin,
                    unsigned& size, bool apply) -> bool
        {
            w.pos = 36;
            unsigned n = w.Get();
            unsigned start = w.Take(n);
            unsigned count = w.Get();
            if (w.failed || n > size - begin || begin + n > Session::interfaceLimit
                || count > sizeof(s.tokens) / sizeof(s.tokens[0]) - first) return false;
            if (apply)
            {
                for (unsigned i = 0; i < n; ++i) s.source[begin + i] = w.bytes[start + i];
                size = begin + n;
            }
            unsigned end = 0;
            for (unsigned i = 0; i < count; ++i)
            {
                unsigned offset = w.Get();
                unsigned token = w.Get();
                unsigned line = w.Get();
                unsigned column = w.Get();
                if (offset < end || offset >= n || !(token >> 16) || (token >> 16) > n - offset) return false;
                end = offset + (token >> 16);
                if (apply)
                {
                    unsigned pos = begin + offset;
                    auto bit = 1ull << (pos % 64);
                    if (column >> 31) s.exports[pos / 64] |= bit;
                    else s.exports[pos / 64] &= ~bit;
                    auto& t = s.tokens[s.originCount];
                    t.kind = static_cast<lex::Kind>(token & 65535);
                    t.length = static_cast<unsigned short>(token >> 16);
                    s.origins[s.originCount++] = diag::TokenOrigin{pos, line, column & 0x7fffffff};
                }
            }
            unsigned entries = w.Get();
            if (entries > sizeof(s.definitions) / sizeof(s.definitions[0]) - definitions) return false;
            for (unsigned i = 0; i < entries; ++i)
            {
                unsigned offset = w.Get();
                if (offset >= n) return false;
                if (apply) s.definitions[s.definitionCount++] = begin + offset;
            }
            unsigned bytes = w.Get();
            unsigned startInterface = w.Take(bytes);
            if (w.failed || !Code(w, s, emitter, apply)) return false;
            if (apply && bytes)
            {
                FunctionPrefix functions{};
                if (functions.Restore(s, first, w.bytes.sub(startInterface, bytes))) return true;
            }
            ModuleImage image{};
            return !apply || image.Commit(s, first, size);
        }

        template <class Reader>
        auto Load(Reader& io, Session& s, Emitter& emitter, unsigned begin, unsigned& size) -> int
        {
            unsigned n = 0;
            if (io(path, length, s.messages, sizeof(s.messages), n) || n < 72) return 0;
            CacheWire w{};
            w.bytes.bind(s.messages);
            w.bytes = w.bytes.sub(0, n);
            if (w.Get() != 0x42494d42 || !w.Matches(4, key) || !w.Matches(n - 32, w.Hash(n - 32))) return 0;
            w.bytes = w.bytes.sub(0, n - 32);
            // Validate all extents before changing the live compiler state.
            if (!Decode(w, s, emitter, begin, size, false)) return 0;
            return Decode(w, s, emitter, begin, size, true) ? 1 : -1;
        }
    };
}
