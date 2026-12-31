/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Reader;
export import Core.RecordTypes;
export import Semantics.Store;

export namespace luna::bridge
{
    enum class Place : unsigned { Scalar, Object, Pointer, Array, Record, RecordPointer };

    struct Storage
    {
        using Access = skarn::Type;
        using Op = skarn::Op;
        static constexpr unsigned scalarBytes = 4;

        // Field masks are independent of the ABI call argument count.
        static constexpr unsigned fieldLimit = 32;

        struct Layout
        {
            Text name;
            unsigned point;
            Text fields[fieldLimit];
            unsigned count;
            unsigned offsets[fieldLimit];
            unsigned initialized;
            skarn::Word defaults[fieldLimit];
            unsigned char widths[fieldLimit];
            unsigned alignment;
            unsigned bytes;
            unsigned unsignedFields;
            unsigned floatingFields;
            unsigned references;
            unsigned units;
            unsigned instance;
            bool generic;
            unsigned booleanFields;
            bool constructed;
            bool destructor;
            bool moveConstructor;
            bool copyConstructor;
            bool copyAssignment;
            bool moveAssignment;

            auto Begin(Text type, unsigned position) noexcept -> void
            {
                name = type;
                point = position;
                instance = skarn::none;
                generic = false;
                alignment = 1;
                bytes = 0;
                unsignedFields = 0;
                floatingFields = 0;
                initialized = 0;
                booleanFields = 0;
                count = 0;
                constructed = false;
                destructor = false;
                moveConstructor = false;
                copyConstructor = false;
                copyAssignment = false;
                moveAssignment = false;
                units = 0;
                references = 0;
            }

            // Native LP64 member offsets are bytes. Only the spill arena
            // rounds an allocation to multiples of a four-byte cell.
            auto Field(Text field, bool reference, sema::Type type = sema::Type::Int) noexcept -> bool
            {
                using T = sema::Type;
                if (count == fieldLimit) return false;
                auto base = sema::Base(type);
                if (sema::Pointer(type) || (reference && base != T::Int && base != T::Bool)) return false;
                unsigned width = 0;
                if (reference || base == T::Long || base == T::ULong || base == T::LongLong
                    || base == T::ULongLong || base == T::Double) width = 8;
                else if (base == T::Int || base == T::UInt || base == T::Float) width = 4;
                else if (base == T::Short || base == T::UShort) width = 2;
                else if (base == T::Bool || base == T::Char || base == T::UChar || base == T::SChar) width = 1;
                if (!width) return false;
                if (reference) references |= 1u << count;
                if (base == T::Bool) booleanFields |= 1u << count;
                if (base == T::UInt || base == T::UShort || base == T::UChar)
                    unsignedFields |= 1u << count;
                if (base == T::Double || base == T::Float) floatingFields |= 1u << count;
                if (width > alignment) alignment = width;
                bytes = (bytes + width - 1) & ~(width - 1);
                defaults[count] = 0;
                offsets[count] = bytes;
                widths[count] = static_cast<unsigned char>(width);
                bytes += width;
                fields[count++] = field;
                return true;
            }

            auto Special(bool assignment, bool copy) noexcept -> Text
            {
                if (assignment)
                {
                    if (copy) copyAssignment = true;
                    else moveAssignment = true;
                    return copy ? text("~copyAssign") : text("~moveAssign");
                }
                if (copy) copyConstructor = true;
                else moveConstructor = true;
                return copy ? text("~copy") : text("~move");
            }

            auto Finish() noexcept -> bool
            {
                if (references && !constructed) return false;
                bytes = (bytes + alignment - 1) & ~(alignment - 1);
                units = (bytes + scalarBytes - 1) / scalarBytes;
                return count != 0;
            }
        };

        RecordTypes tags;
        static constexpr unsigned layoutLimit = WorkspaceBudget::scopes;
        static_assert(layoutLimit < 65536);
        Layout records[layoutLimit];
        unsigned layouts = 0;
        Place kinds[skarn::block_limit];
        unsigned extents[skarn::block_limit];
        unsigned types[skarn::block_limit];
        bool owned[skarn::block_limit];
        bool immutable[skarn::block_limit];
        bool booleans[skarn::block_limit];
        unsigned booleanParameters = 0;
        bool booleanResult = false;
        unsigned temporaries[skarn::call_limit];
        unsigned pending = 0;

        auto Temporary(unsigned base) noexcept -> unsigned
        {
            if (base == skarn::none || !tags.values[base]) return skarn::none;
            if (pending == skarn::call_limit) return skarn::none;
            temporaries[pending++] = base;
            return base;
        }

        // A named result or a lifetime-extended reference takes ownership.
        auto Adopt(unsigned base) noexcept -> bool
        {
            for (unsigned i = 0; i < pending; ++i)
            {
                if (temporaries[i] != base) continue;
                temporaries[i] = skarn::none;
                return true;
            }
            return false;
        }

        bool addressable = false;
        bool referenceCalls = false;
        bool visibleRecords = false;
        bool hasFieldDefaults = false;
        unsigned interfaceEnd = 0;
        // Valid while indexing a template and lowering its pending bodies.
        Text aliases[skarn::signature_limit];
        unsigned aliasCount = 0;
        unsigned booleanAliases = 0;

        auto Find(Text name) const noexcept -> unsigned
        {
            for (unsigned i = 0; i < layouts; ++i)
            {
                if (skarn::Equal(name, records[i].name) && tags.visibility.Allows(tags.point, records[i].point)) return i;
            }
            return skarn::none;
        }

        auto Field(unsigned slot, Text name) const noexcept -> unsigned
        {
            if (kinds[slot] != Place::Record && kinds[slot] != Place::RecordPointer) return skarn::none;
            return Member(types[slot], name);
        }

        auto Member(unsigned type, Text name) const noexcept -> unsigned
        {
            const auto& layout = records[type];
            for (unsigned i = 0; i < layout.count; ++i)
            {
                if (skarn::Equal(name, layout.fields[i])) return i;
            }
            return skarn::none;
        }

        auto BindRecord(unsigned slot, unsigned layout, unsigned base, bool pointer) noexcept -> void
        {
            owned[slot] = !pointer;
            kinds[slot] = pointer ? Place::RecordPointer : Place::Record;
            types[slot] = layout;
            extents[slot] = records[layout].count;
            tags.values[base] = static_cast<unsigned short>(layout + 1);
        }

        // Frame addresses descend from the aligned end of the spill area.
        auto ReserveRecord(skarn::Reader& builder, skarn::Function& f, unsigned layout) noexcept -> unsigned
        {
            if (records[layout].alignment == 8) f.localBytes = (f.localBytes + 7u) & ~7u;
            return Reserve(builder, f, records[layout].units);
        }

        auto FieldAddress(skarn::Reader& builder, skarn::Function& f, unsigned memory,
                          unsigned base, unsigned field, bool raw = false) noexcept -> unsigned
        {
            if (base == skarn::none || !tags.values[base]) return skarn::none;
            const auto& record = records[tags.values[base] - 1];
            if (field >= record.count) return skarn::none;
            skarn::Node constant{Op::Const, 0, Access::I64, skarn::none, skarn::none};
            auto index = builder.Define(f, Text{}, constant, record.offsets[field], skarn::none, false);
            if (index == skarn::none) return skarn::none;
            skarn::Node member{Op::Element, 0, Access::Ptr, base, index};
            auto address = builder.Define(f, Text{}, member, record.bytes, record.widths[field], false);
            if (address == skarn::none) return address;
            if (record.unsignedFields & (1u << field))
                tags.unsignedAddresses[address / 64] |= 1ull << (address % 64);
            if (record.floatingFields & (1u << field))
                tags.floatingAddresses[address / 64] |= 1ull << (address % 64);
            if (!raw && (record.references & (1u << field)))
            {
                if (address == skarn::none || memory == skarn::none) return skarn::none;
                skarn::Node load{Op::Load, 0, Access::Ptr, memory, address};
                address = builder.Define(f, Text{}, load, sizeof(skarn::Word), skarn::none, false);
            }
            if (!raw && address != skarn::none && (record.booleanFields & (1u << field)))
                tags.booleanAddresses[address / 64] |= 1ull << (address % 64);
            return address;
        }

        auto BindReference(skarn::Reader& builder, skarn::Function& f, unsigned& memory,
                           unsigned base, unsigned field, unsigned target) noexcept -> bool
        {
            auto address = FieldAddress(builder, f, memory, base, field, true);
            if (target == skarn::none || address == skarn::none || memory == skarn::none
                || f.nodes[target].type != Access::Ptr) return false;
            skarn::Node store{Op::Store, 0, Access::Memory, memory, address};
            memory = builder.Define(f, Text{}, store, sizeof(skarn::Word), target, false);
            return memory != skarn::none;
        }

        auto Copy(skarn::Reader& builder, skarn::Function& f, unsigned& memory,
                  unsigned destination, unsigned source, unsigned layout) noexcept -> bool
        {
            if (destination == skarn::none || source == skarn::none
                || tags.values[source] != layout + 1) return false;
            if (destination == source) return true;
            tags.values[destination] = static_cast<unsigned short>(layout + 1);
            const auto& record = records[layout];
            for (unsigned i = 0; i < record.count; ++i)
            {
                auto input = FieldAddress(builder, f, memory, source, i);
                if (record.references & (1u << i))
                {
                    if (!BindReference(builder, f, memory, destination, i, input)) return false;
                    continue;
                }
                auto value = Read(builder, f, memory, input, true);
                auto output = FieldAddress(builder, f, memory, destination, i);
                if (!Write(builder, f, memory, output, value, true)) return false;
            }
            return true;
        }

        // Distances are measured down from the end of the spill area.
        // Element zero has the lowest address within its object.
        auto Reserve(skarn::Reader& builder, skarn::Function& f, unsigned count) noexcept -> unsigned
        {
            if (!count || count > (skarn::local_byte_limit - f.localBytes) / scalarBytes)
            {
                builder.error = skarn::Error::Limit;
                return skarn::none;
            }
            f.localBytes += count * scalarBytes;
            skarn::Node node{Op::Frame, 0, Access::Ptr, skarn::none, skarn::none};
            return builder.Define(f, Text{}, node, f.localBytes, count, false);
        }

        auto Element(skarn::Reader& builder, skarn::Function& f, unsigned base,
                     unsigned index, unsigned count) noexcept -> unsigned
        {
            if (base == skarn::none || index == skarn::none || f.nodes[index].type != Access::I64)
                return skarn::none;
            if (f.nodes[index].op == Op::Const && f.info[index].immediate >= count) return skarn::none;
            skarn::Node node{Op::Element, 0, Access::Ptr, base, index};
            return builder.Define(f, Text{}, node, count, skarn::none, false);
        }

        auto Width(const skarn::Function& f, unsigned address) const noexcept -> unsigned
        {
            if (tags.booleanAddresses[address / 64] & (1ull << (address % 64))) return 1;
            if (f.nodes[address].op == Op::Element && f.info[address].extra != skarn::none)
                return f.info[address].extra;
            return scalarBytes;
        }

        // Floating fields can be copied bit-for-bit. Reject arithmetic
        // until the instruction selector has a floating-point operation.
        auto Read(skarn::Reader& builder, skarn::Function& f, unsigned memory,
                  unsigned address, bool copy = false) noexcept -> unsigned
        {
            if (address == skarn::none || memory == skarn::none || f.nodes[address].type != Access::Ptr)
                return skarn::none;
            auto bit = 1ull << (address % 64);
            if (!copy && (tags.floatingAddresses[address / 64] & bit)) return skarn::none;
            skarn::Node node{Op::Load, 0, Access::I64, memory, address};
            unsigned width = Width(f, address);
            auto value = builder.Define(f, Text{}, node, width, skarn::none, false);
            if (copy || value == skarn::none || width == 8 || !(tags.unsignedAddresses[address / 64] & bit))
                return value;
            skarn::Node constant{Op::Const, 0, Access::I64, skarn::none, skarn::none};
            auto mask = builder.Define(f, Text{}, constant, (1ull << (width * 8)) - 1, skarn::none, false);
            if (mask == skarn::none) return mask;
            skarn::Node narrow{Op::And, 0, Access::I64, value, mask};
            return builder.Define(f, Text{}, narrow, 0, skarn::none, false);
        }

        auto Boolean(skarn::Reader& builder, skarn::Function& f, unsigned value) noexcept -> unsigned
        {
            skarn::Node constant{Op::Const, 0, Access::I64, skarn::none, skarn::none};
            if (f.nodes[value].op == Op::Const)
                return builder.Define(f, Text{}, constant, f.info[value].immediate != 0, skarn::none, false);
            auto zero = builder.Define(f, Text{}, constant, 0, skarn::none, false);
            auto shift = builder.Define(f, Text{}, constant, 63, skarn::none, false);
            if (zero == skarn::none || shift == skarn::none) return skarn::none;
            skarn::Node negate{Op::Sub, 0, Access::I64, zero, value};
            auto negative = builder.Define(f, Text{}, negate, 0, skarn::none, false);
            if (negative == skarn::none) return skarn::none;
            skarn::Node merge{Op::Or, 0, Access::I64, negative, value};
            auto bits = builder.Define(f, Text{}, merge, 0, skarn::none, false);
            if (bits == skarn::none) return skarn::none;
            skarn::Node sign{Op::LShr, 0, Access::I64, bits, shift};
            return builder.Define(f, Text{}, sign, 0, skarn::none, false);
        }

        auto Write(skarn::Reader& builder, skarn::Function& f, unsigned& memory,
                   unsigned address, unsigned value, bool copy = false) noexcept -> bool
        {
            if (memory == skarn::none || address == skarn::none || value == skarn::none
                || f.nodes[address].type != Access::Ptr || f.nodes[value].type != Access::I64) return false;
            auto bit = 1ull << (address % 64);
            if (!copy && (tags.floatingAddresses[address / 64] & bit)) return false;
            bool boolean = (tags.booleanAddresses[address / 64] & bit) != 0;
            if (boolean)
            {
                value = Boolean(builder, f, value);
                if (value == skarn::none) return false;
            }
            skarn::Node node{Op::Store, 0, Access::Memory, memory, address};
            memory = builder.Define(f, Text{}, node, Width(f, address), value, false);
            return memory != skarn::none;
        }
    };
}
