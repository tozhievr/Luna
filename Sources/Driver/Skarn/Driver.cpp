/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Codegen.Elf;
import Skarn.Jit;
using namespace luna;
using namespace luna::skarn;

extern "C" int getchar();
extern "C" int putchar(int c);

Function f;
LowerDriver driver;
Machine machine;
ElfObject object;
char input[1048576];
char output[1048576];
Word args[signature_limit];
Word data[65536];

auto Run(Reader& r, Writer& w, bool profile) -> Error
{
    auto count = r.Number();
    if (count > signature_limit) return Error::Limit;
    for (unsigned i = 0; i < count; ++i) args[i] = r.Number();
    auto size = r.Number();
    if (size > 65536) return Error::Limit;
    for (unsigned i = 0; i < size; ++i) data[i] = r.Number();
    if (r.error != Error::Ok) return r.error;
    auto source = r.input.sub(r.pos, r.input.size() - r.pos);
    auto error = r.Read(source, f);
    if (error != Error::Ok) return error;
    slice<Word> a;
    slice<Word> m;
    a.bind(args);
    m.bind(data);
    error = machine.Run(f, a.sub(0, count), m.sub(0, size));
    if (error != Error::Ok) return error;
    w.Number(machine.result.bits);
    w.Put(10);
    if (profile)
    {
        for (unsigned i = 0; i < f.blocks; ++i)
        {
            w.Emit(f.cfg[i].label);
            w.Put(' ');
            w.Number(machine.visits[i]);
            w.Put(' ');
            w.Number(machine.taken[i]);
            w.Put(10);
        }
    }
    return Error::Ok;
}

auto Witnesses(Writer& w) -> Error
{
    auto status = driver.analysis.Verify(f);
    if (status != Error::Ok) return status;
    const auto& entry = f.cfg[0];
    if (entry.term != Term::Branch || f.calls) return Error::Unsupported;
    for (Index i = 0; i < f.inputs; ++i)
        if (f.nodes[i].type != Type::I64 || driver.analysis.secret[i]) return Error::Unsupported;
    auto& engine = driver.version.symbolic;
    engine.Build(f, driver.analysis, 65536);
    for (Index i = 0; i < 2; ++i)
    {
        bool take = i == 0;
        w.Emit(take ? text("true ") : text("false "));
        InputSet sample{};
        auto verdict = engine.InputsFor(f.nodes[entry.value], take, sample);
        if (verdict == Verdict::Sat)
        {
            slice<Word> values;
            values.bind(sample.args);
            auto result = machine.Run(f, values.sub(0, f.inputs), slice<Word>{}, 65536);
            if (result != Error::Ok || machine.visits[0] != 1 || (machine.taken[0] != 0) != take)
                verdict = Verdict::Unknown;
        }
        if (verdict == Verdict::Unsat) w.Emit(text("unsat"));
        else if (verdict == Verdict::Unknown) w.Emit(text("unknown"));
        else
        {
            w.Emit(text("sat"));
            for (Index j = 0; j < f.inputs; ++j)
            {
                w.Put(' ');
                w.Number(sample.args[j]);
            }
        }
        w.Put(10);
    }
    return Error::Ok;
}

auto ImportProfile(Reader& r) -> Error
{
    auto& p = driver.profile;
    p.key = r.Number();
    Word count = r.Number();
    if (!count || count > block_limit) return Error::Limit;
    p.blocks = static_cast<unsigned>(count);
    for (Index i = 0; i < p.blocks; ++i)
    {
        p.edges[i].total = r.Number();
        p.edges[i].hits = r.Number();
    }
    if (r.error != Error::Ok) return r.error;
    auto status = r.Read(r.input.sub(r.pos, r.input.size() - r.pos), f);
    if (status != Error::Ok) return status;
    status = driver.analysis.Verify(f);
    if (status != Error::Ok) return status;
    return p.Consistent(f) ? Error::Ok : Error::Syntax;
}

auto ExportProfile(Writer& w) -> void
{
    const auto& p = driver.profile;
    w.size = 0;
    w.Number(p.key);
    w.Put(32);
    w.Number(p.blocks);
    for (Index i = 0; i < p.blocks; ++i)
    {
        w.Put(32);
        w.Number(p.edges[i].total);
        w.Put(32);
        w.Number(p.edges[i].hits);
    }
    w.Put(10);
}

auto main() -> int
{
    int command = getchar();
    if (command == '!')
    {
        int isa = getchar() - 48;
        char name[16];
        unsigned length = 0;
        int ch = getchar();
        while (ch != 10)
        {
            if (ch < 0 || length == sizeof(name)) return 64;
            name[length++] = static_cast<char>(ch);
            ch = getchar();
        }
        if (!driver.tuning.Configure(written(buffer(name), length), static_cast<unsigned>(isa))) return 66;
        command = getchar();
    }
    bool record = command == '+';
    if (record) command = getchar();
    bool model = command == '@';
    if (model) command = getchar();
    bool frozen = command == '~';
    if (frozen) command = getchar();
    int level = getchar() - 48;
    if (level < 0 || level > 3) return 64;
    int c = getchar();
    unsigned n = 0;
    while (c != -1)
    {
        if (n == sizeof(input)) return 65;
        input[n++] = static_cast<char>(c);
        c = getchar();
    }
    Reader reader{};
    reader.input = written(buffer(input), n);
    if (model)
    {
        auto& policy = driver.strategy;
        Word replay = reader.Number();
        Word samples = reader.Number();
        if (replay > 2 || samples > 1000000 || (replay && samples)) return 67;
        policy.replay = static_cast<unsigned>(replay);
        policy.snapshot.samples = samples;
        for (Index i = 0; i < 4; ++i)
        {
            Word w = reader.Number();
            if (w > 8192 || (!samples && w != 4096)) return 67;
            policy.snapshot.weight[i] = static_cast<int>(w) - 4096;
        }
        if (reader.error != Error::Ok) return 67;
        reader.input = reader.input.sub(reader.pos, reader.input.size() - reader.pos);
        reader.pos = 0;
    }
    Writer writer{};
    writer.bytes.bind(output);
    Error error = Error::Ok;
    if (command == 'b')
    {
        PromotionTest test{};
        Word pairs = reader.Number();
        if (!pairs || pairs > 512) return 65;
        for (Index i = 0; i < pairs; ++i)
        {
            Word base = reader.Number();
            Word candidate = reader.Number();
            if (reader.error != Error::Ok || test.Observe(base, candidate) == PromotionResult::Invalid) return 65;
        }
        writer.Number(static_cast<unsigned>(test.verdict));
        writer.Put(32);
        writer.Number(test.trials);
        writer.Put(10);
    }
    else if (command == 'k')
    {
        error = Run(reader, writer, false);
        if (error == Error::Ok && !driver.profile.Capture(f, machine)) error = Error::Limit;
        if (error == Error::Ok) ExportProfile(writer);
    }
    else if (command == 'r' || command == 'f') error = Run(reader, writer, command == 'f');
    else
    {
        if (frozen) error = ImportProfile(reader);
        else if (command == 'O' || command == 'S' || command == 'A' || command == 'V' || command == 'E' || command == 'H' || command == 'I' || command == 'W' || command == 'D')
        {
            command += 32;
            error = Run(reader, writer, false);
            if (error == Error::Ok && !driver.profile.Capture(f, machine)) error = Error::Limit;
            writer.size = 0;
        }
        else
        {
            auto source = reader.input;
            error = reader.Read(source, f);
        }
        if (error == Error::Ok)
        {
            auto tier = static_cast<Tier>(level);
            if (command == 's') error = driver.Compile(f, tier, writer);
            else if (command == 'l' || command == 'j')
            {
                error = driver.analysis.Verify(f);
                if (error == Error::Ok && !LabRegion(f, driver.analysis)) error = Error::Unsupported;
                if (error == Error::Ok)
                {
                    EntryPlan plan{};
                    if (command == 'j')
                    {
                        plan.Select(driver.profile);
                        tier = plan.tier;
                        object.code.instrument = plan.instrument;
                    }
                    error = driver.Prepare(f, tier);
                    if (error == Error::Ok) error = object.Write(f, driver, writer, true);
                    if (error == Error::Ok && command == 'j')
                    {
                        putchar(static_cast<int>(tier));
                        for (unsigned i = 0; i < 4; ++i) putchar((plan.calls >> (8 * i)) & 255);
                    }
                }
            }
            else if (command == 'u' && frozen) ExportProfile(writer);
            else if (command == 'o' || command == 'g')
            {
                object.code.instrument = command == 'g';
                error = driver.Prepare(f, tier);
                if (error == Error::Ok) error = object.Write(f, driver, writer);
            }
            else if (command == 'w') error = driver.Compile(f, tier, writer, Target::Win64);
            else if (command == 'a') error = driver.Compile(f, tier, writer, Target::AArch64);
            else if (command == 'v') error = driver.Compile(f, tier, writer, Target::RV64);
            else if (command == 'e' || command == 'h' || command == 'i' || command == 'd')
            {
                auto target = Target::X86_64;
                if (command == 'd') target = Target::Win64;
                if (command == 'h') target = Target::AArch64;
                if (command == 'i') target = Target::RV64;
                error = driver.Prepare(f, tier, target);
                if (error == Error::Ok) driver.Explain(f, writer);
            }
            else if (command == 'q') error = Witnesses(writer);
            else if (command == 'p')
            {
                error = driver.analysis.Verify(f);
                if (error == Error::Ok) writer.Print(f);
            }
            else return 64;
        }
    }
    if (error != Error::Ok)
    {
        writer.size = 0;
        writer.Emit(text("error "));
        writer.Number(static_cast<unsigned>(error));
        writer.Emit(text(" byte "));
        writer.Number(reader.pos);
        writer.Put(10);
    }
    if (writer.full) return 65;
    if (record && error == Error::Ok) putchar(static_cast<int>(driver.strategy.decision));
    for (unsigned i = 0; i < writer.size; ++i) putchar(static_cast<unsigned char>(output[i]));
    return static_cast<int>(error);
}
