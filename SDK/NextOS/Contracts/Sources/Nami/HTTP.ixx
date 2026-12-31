/*
    NextOS - Nami HTTP metadata reader and writer
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Nami.Wire;

export namespace next::nami
{
    inline Bytes Text(char const* Data, u32 Length)
    {
        return {reinterpret_cast<u8 const*>(Data), Length};
    }

    // On HTTP connections, field values are octets (including obs-text).
    // In tag 5 each octet is a single Unicode scalar encoded as UTF-8.
    // Mapping every octet avoids guessing whether a prefix was UTF-8.
    // In particular C3 A9 and E9 must never become indistinguishable.
    inline bool FieldOctets(Bytes Value)
    {
        if (!Value.p && Value.size) return false;
        for (u32 I = 0; I < Value.size; ++I)
        {
            auto C = Value.p[I];
            if (C == 127 || (C < 32 && C != 9)) return false;
        }
        return true;
    }

    inline u32 FieldLength(Bytes Value)
    {
        u32 Length = Value.size;
        for (u32 I = 0; I < Value.size; ++I)
            Length += Value.p[I] >= 128 ? 1 : 0;
        return Length;
    }

    inline void EncodeField(u8* Destination, Bytes Value)
    {
        for (u32 I = 0; I < Value.size; ++I)
        {
            auto C = Value.p[I];
            if (C < 128) *Destination++ = C;
            else
            {
                *Destination++ = u8(192 | (C >> 6));
                *Destination++ = u8(128 | (C & 63));
            }
        }
    }

    inline bool DecodeField(Bytes Value, u8* Data, u32 Capacity, u32& Count)
    {
        u32 At = Count;
        for (u32 I = 0; I < Value.size; ++I)
        {
            auto C = Value.p[I];
            if (C >= 128)
            {
                if ((C != 194 && C != 195) || ++I == Value.size || (Value.p[I] & 192) != 128)
                    return false;
                C = u8(((C & 3) << 6) | (Value.p[I] & 63));
            }
            if (C == 127 || (C < 32 && C != 9) || At >= Capacity) return false;
            Data[At++] = C;
        }
        Count = At;
        return true;
    }

    struct RequestWriter
    {
        u8* Data{};
        u32 Capacity{}, Size{};

        u8* Field(u8 Tag, u32 Length)
        {
            if (!Data || Length > 65528)
                return nullptr;
            auto Count = 8 + ((Length + 7) & ~7u);
            if (Count > Capacity - Size || Count > 65536 - Size)
                return nullptr;
            auto Value = Data + Size;
            Size += Count;
            __builtin_memset(Value, 0, Count);
            Value[0] = Tag;
            Value[4] = u8(Length);
            Value[5] = u8(Length >> 8);
            return Value + 8;
        }

        bool String(u8 Tag, Bytes Value)
        {
            auto Destination = Field(Tag, Value.size);
            if (!Destination || (Value.size && !Value.p))
                return false;
            if (Value.size)
                __builtin_memcpy(Destination, Value.p, Value.size);
            return true;
        }

        bool Start(u8 Protocol, Bytes Method, Bytes URL, u64 Policy = 0)
        {
            Size = 0;
            if (!Method.size || Method.size > 32 || !URL.size || URL.size > 8192)
                return false;
            auto Type = Field(1, 4);
            if (!Type)
                return false;
            Type[0] = Protocol;
            if (Policy)
            {
                auto Value = Field(2, 8);
                if (!Value)
                    return false;
                for (u32 I = 0; I < 8; ++I)
                    Value[I] = u8(Policy >> (I * 8));
            }
            return String(3, Method) && String(4, URL);
        }

        bool Header(Bytes Name, Bytes Value)
        {
            if (!Name.size || !Name.p || Name.size > 65535 || Value.size > 65535 ||
                (Value.size && !Value.p))
                return false;
            auto Start = Field(5, 2 + Name.size + FieldLength(Value));
            if (!Start)
                return false;
            Start[0] = u8(Name.size);
            Start[1] = u8(Name.size >> 8);
            for (u32 I = 0; I < Name.size; ++I)
            {
                auto Code = Name.p[I];
                Start[I + 2] = Code >= 'A' && Code <= 'Z' ? u8(Code + 32) : Code;
            }
            if (Value.size)
                EncodeField(Start + 2 + Name.size, Value);
            return true;
        }

        Status Check() const
        {
            Metadata Fields{};
            return decode(Op::HttpOpen, {Data, Size}, Fields);
        }
    };

    // Validate the complete sequence before exposing any header view.
    // Otherwise a malformed suffix could leave an applied cookie behind.
    template<class Visit>
    Status Headers(Bytes Data, Visit Accept)
    {
        Metadata Fields{};
        auto Code = decode(Op::HttpHead, Data, Fields);
        if (Code != Status::Ok)
            return Code;
        for (u32 Offset = 0; Offset < Data.size;)
        {
            auto Start = Data.p + Offset;
            auto Length = Bytes{Start + 4, 4}.le32();
            u32 Count = Start[8] | (u32(Start[9]) << 8);
            Accept(Bytes{Start + 10, Count},
                   Bytes{Start + 10 + Count, Length - 2 - Count});
            Offset += 8 + ((Length + 7) & ~7u);
        }
        return Status::Ok;
    }
}
