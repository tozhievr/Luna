/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Diagnostics.Source;

using namespace luna;
using namespace luna::diag;

auto main() -> int
{
    Edit edits[2];
    for (unsigned i = 0; i < 2; ++i)
    {
        edits[i].range.filename = text("a.cpp");
        edits[i].range.begin = i + 1;
        edits[i].range.end = i + 2;
        edits[i].range.document_version = 7;
        edits[i].replacement = text("a");
    }
    FixGroup group{};
    group.edits.bind(edits);
    if (!group.Valid()) return 1;
    edits[1].range.document_version = 8;
    if (group.Valid()) return 2;
    edits[1].range.document_version = 7;
    edits[1].range.begin = 1;
    if (group.Valid()) return 3;
    edits[1].range.begin = 2;
    edits[1].range.end = 2;
    return group.Valid() ? 4 : 0;
}
