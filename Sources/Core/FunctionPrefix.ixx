/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Core.RecordPrefix;

export namespace luna
{
    struct FunctionPrefix
    {
        // Cold compilation and disk replay must reconstruct identical
        // scopes. Use one codec for both, backed by diagnostic scratch.
        auto Capture(Session& session, unsigned first, unsigned definitions) noexcept -> bool
        {
            if (first && !session.retained.symbols) return false;
            RecordPrefix records{};
            records.codec.first = first;
            records.codec.wire.bytes = session.InterfaceBuffer();
            if (!records.Encode(session, definitions)) return false;
            unsigned size = records.codec.wire.pos;
            if (!Restore(session, first, records.codec.wire.bytes.sub(0, size))) return false;
            session.interfaceBytes = size;
            return true;
        }

        auto Restore(Session& session, unsigned first, Buffer bytes) noexcept -> bool
        {
            if ((first && !session.retained.symbols)
                || session.originCount >= sizeof(session.positions) / sizeof(session.positions[0])) return false;
            RecordPrefix records{};
            records.codec.first = first;
            records.codec.wire.bytes = bytes;
            auto table = session.retained;
            if (!records.Decode(session, table)) return false;
            session.retained = table;
            return true;
        }
    };
}
