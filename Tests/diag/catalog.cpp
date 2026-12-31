/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Diagnostics.Broker;

using namespace luna;
using namespace luna::diag;

auto main() -> int
{
    static_assert(diagnostic_count == 743);
    Descriptor d{};
    if (Find(ErrorCode::Unknown, d)) return 1;
    unsigned total = 0;
    char buffer[2048];
    Text values[3];
    values[0] = text("x");
    values[1] = text("y");
    values[2] = text("z");
    Arguments args{};
    slice<const Text> all{};
    all.bind(values);
    for (unsigned group = 1; group <= 38; ++group)
    {
        for (unsigned index = 1; index < 65536; ++index)
        {
            auto code = static_cast<ErrorCode>(group * 65536u + index);
            if (!Find(code, d)) break;
            if (static_cast<unsigned>(d.GetErrorClass()) != group || d.name.empty()) return 2;
            if (d.argument_count > 3) return 3;
            args.values = all.sub(0, d.argument_count);
            if (!Format(d, Language::English, args, luna::buffer(buffer)) || !buffer[0]) return 4;
            if (!Format(d, Language::Russian, args, luna::buffer(buffer)) || !buffer[0]) return 5;
            ++total;
        }
    }
    if (total != diagnostic_count) return 6;
    if (!Find(ErrorCode::LexerUnexpectedToken, d)) return 7;
    args.values = all.sub(0, 1);
    if (!Format(d, Language::Russian, args, luna::buffer(buffer))) return 8;
    if (!EqualText(content(luna::buffer(buffer)), text("Неожиданная лексема x."))) return 9;
    if (Format(d, Language::English, args, luna::buffer(buffer).sub(0, 3)) || buffer[0]) return 10;
    if (!Find(ErrorCode::LexerOctalPrefixRequiresCpp29, d)) return 11;
    FeatureProfile profile{};
    if (!profile.Allows(d)) return 12;
    profile.revision = DiagnosticLanguageRevision::Cpp26;
    return profile.Allows(d) ? 13 : 0;
}
