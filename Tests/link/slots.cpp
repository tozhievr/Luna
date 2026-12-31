/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Linker.Relocate;
using namespace luna;
using namespace luna::link;

Plan plan;

int main()
{
    plan.count = 3;
    Index root = plan.Intern(text("start"));
    Index first = plan.Intern(text("first"));
    Index second = plan.Intern(text("second"));
    plan.symbols[root].slot = 0;
    plan.symbols[first].slot = 1;
    plan.symbols[second].slot = 2;
    plan.slots[0] = Slot{0, 16, 4096, 64, 0, 2, false};
    plan.slots[1] = Slot{0, 64, 0, 0, 2, 3, false};
    plan.slots[2] = Slot{0, 48, 4224, 64, 3, 3, false};
    plan.fixups[0] = Fixup{0, first, 4, Word(0) - 4, 0, 0, 4};
    plan.fixups[1] = Fixup{8, second, 4, Word(0) - 4, 0, 0, 4};
    plan.fixups[2] = Fixup{0, root, 4, Word(0) - 4, 0, 0, 4};
    if (!plan.GetLayout(text("start")) || plan.live != 3 || plan.length != 4288) return 1;
    if (plan.slots[1].offset != 4160 || plan.slots[1].capacity != 64) return 2;
    if (!Relocate(plan, amd64) || plan.fixups[0].instruction != 60 || plan.fixups[2].instruction != 0xffffffbcu) return 3;
    plan.fixups[0].addend = 0x80000000ull;
    if (Relocate(plan, amd64)) return 4;
    plan.slots[2].offset = 4160;
    if (plan.GetLayout(text("start"))) return 5;
    return 0;
}
