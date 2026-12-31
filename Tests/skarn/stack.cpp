/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Skarn.Verify;

using namespace luna;
using namespace luna::skarn;

Function function;
Analysis analysis;

int main()
{
    function.name = text("stack");
    function.result = Type::I64;
    function.inputs = 0;
    function.blocks = 1;
    function.count = 3;
    function.localBytes = 16;
    auto& block = function.cfg[0];
    block.term = Term::Return;
    block.value = 1;
    block.end = function.count;

    // The second object occupies just the last eight bytes of the frame.
    function.nodes[0] = Node{Op::Frame, 0, Type::Ptr, none, none};
    function.info[0].immediate = 16;
    function.info[0].extra = 2;
    function.nodes[1] = Node{Op::Const, 0, Type::I64, none, none};
    function.nodes[2] = Node{Op::Element, 0, Type::Ptr, 0, 1};
    function.info[2].extra = none; // Indexed element without a named field width.
    function.info[2].immediate = 2;
    if (analysis.Verify(function) != Error::Ok) return 1;
    function.info[2].immediate = 3;
    if (analysis.Verify(function) != Error::InvalidMachine) return 2;
    function.info[2].immediate = 2;
    function.info[0].extra = 5;
    if (analysis.Verify(function) != Error::InvalidMachine) return 3;
    function.info[0].extra = 2;
    function.nodes[2].a = none;
    if (analysis.Verify(function) != Error::Dominance) return 4;
    return 0;
}
