/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Skarn.Learn;
import Skarn.Printer;
using namespace luna;
using namespace luna::skarn;

extern "C" int getchar();
extern "C" int putchar(int c);

OnlineRidge learner;
char line[256];

int main()
{
    for (;;)
    {
        Index size = 0;
        int c = getchar();
        if (c < 0) break;
        while (c != 10 && c >= 0)
        {
            if (size == sizeof(line)) return 1;
            line[size++] = static_cast<char>(c);
            c = getchar();
        }
        Reader r{};
        r.input = written(buffer(line), size);
        r.Skip();
        if (r.pos == size) continue;
        Features x{};
        for (Index i = 0; i < 4; ++i)
        {
            Word n = r.Number();
            if (n > 65536) return 2;
            x.count[i] = static_cast<unsigned>(n);
        }
        Word measured = r.Number();
        Word analytic = r.Number();
        Word weight = r.Number();
        r.Skip();
        if (r.error != Error::Ok || r.pos != size || measured > 1000000 || analytic > 1000000
            || weight > 4096 || learner.samples >= 1000000) return 2;
        if (!learner.Observe(x, static_cast<unsigned>(measured), static_cast<unsigned>(analytic),
                             static_cast<unsigned>(weight))) return 2;
    }
    auto snapshot = learner.Freeze();
    if (!snapshot.samples) return 3;
    Writer w{};
    w.bytes.bind(line);
    w.Number(snapshot.samples);
    for (Index i = 0; i < 4; ++i)
    {
        w.Put(32);
        w.Number(static_cast<unsigned>(4096 + snapshot.weight[i]));
    }
    w.Put(10);
    for (Index i = 0; i < w.size; ++i) putchar(line[i]);
    return 0;
}
