/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Semantics.Indirection;

using namespace luna;
using namespace luna::sema;

auto main() -> int
{
    auto p = Address(Type::Int, false);
    auto cp = Address(Type::Int, true);
    auto pp = Address(p, false);
    auto cpp = Address(cp, false);
    auto cpcp = Address(cp, true);
    if (Depth(cpcp) != 2 || Element(cpcp).type != cp || !Element(cpcp).readonly) return 1;
    if (GetConversion(p, cp) != Rank::Exact || GetConversion(cp, p) != Rank::Impossible) return 2;
    if (GetConversion(pp, cpp) != Rank::Impossible || GetConversion(pp, cpcp) != Rank::Exact) return 3;
    if (GetConversion(Type::Null, p) != Rank::Conversion || GetConversion(Type::Int, p) != Rank::Impossible) return 4;
    if (GetConversion(cp, Address(Type::Void, false)) != Rank::Impossible) return 5;
    if (GetConversion(cp, Address(Type::Void, true)) != Rank::Conversion) return 6;
    auto l = BindType(Type::Int, true, false);
    auto cl = BindType(Type::Int, true, true);
    auto r = BindType(Type::Int, false, false);
    if (GetConversion(l, r) != Rank::Impossible || GetConversion(r, l) != Rank::Impossible) return 7;
    if (GetConversion(cl, l) != Rank::Impossible || GetConversion(r, cl) != Rank::Exact) return 8;
    if (GetConversion(Type::Int, l) != Rank::Impossible || GetConversion(Type::Int, r) != Rank::Exact) return 9;
    Signature a{};
    Signature b{};
    Signature args{};
    a.count = 1;
    b.count = 1;
    args.count = 1;
    a.types[0] = l;
    b.types[0] = cl;
    args.types[0] = l;
    if (!Better(a, b, args) || Better(b, a, args)) return 10;
    a.types[0] = r;
    args.types[0] = Type::Int;
    if (!Better(a, b, args) || Better(b, a, args)) return 11;
    a.types[0] = p;
    b.types[0] = cp;
    args.types[0] = p;
    if (!Better(a, b, args) || Better(b, a, args)) return 12;
    Type deep = Type::Int;
    for (Id i = 0; i < pointer_limit; ++i) deep = Address(deep, true);
    if (Depth(deep) != pointer_limit || Address(deep, false) != Type::Invalid) return 13;
    if (GetObject(BindType(deep, true, true)) != deep) return 14;
    Signature parameters{};
    parameters.count = 3;
    parameters.types[0] = Type::Int;
    parameters.types[1] = Type::Bool;
    parameters.types[2] = p;
    Signature original = parameters;
    parameters.defaults = 6;
    if (!parameters.Same(original) || !parameters.ValidDefaults() || parameters.AcceptsCount(0)
        || !parameters.AcceptsCount(1) || !parameters.AcceptsCount(2)
        || !parameters.AcceptsCount(3) || parameters.AcceptsCount(4)) return 15;
    parameters.defaults = 5;
    if (parameters.ValidDefaults() || parameters.AcceptsCount(1)) return 16;
    parameters.count = parameter_limit;
    parameters.defaults = (1u << parameter_limit) - 1;
    if (!parameters.AcceptsCount(0) || parameters.AcceptsCount(parameter_limit + 1)) return 17;
    return 0;
}
