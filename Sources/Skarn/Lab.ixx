/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Verify;

export namespace luna::skarn
{
    // The lab ABI is i64(i64, i64). Restrict generated code to total,
    // acyclic arithmetic regions before handing it to the isolated runner.
    auto LabRegion(const Function& f, const Analysis& facts) noexcept -> bool
    {
        if (f.result != Type::I64 || f.inputs != 2 || f.calls || f.blocks > 16 || f.count > 256) return false;
        for (Index i = 0; i < f.count; ++i)
        {
            const auto& n = f.nodes[i];
            if (n.flags || facts.secret[i]) return false;
            if (n.type != Type::I64 && n.type != Type::I1) return false;
            if (i < f.inputs && n.type != Type::I64) return false;
            switch (n.op)
            {
                case Op::Param: case Op::Const:
                case Op::UAddSat: case Op::USubSat: case Op::SAddSat: case Op::SSubSat:
                case Op::Add: case Op::Sub: case Op::Mul:
                case Op::And: case Op::Or: case Op::Xor:
                case Op::Eq: case Op::Ne: case Op::Slt:
                case Op::Sgt: case Op::Ult: case Op::Ugt:
                    break;
                case Op::Shl: case Op::LShr: case Op::AShr:
                    if (f.nodes[n.b].op != Op::Const || f.info[n.b].immediate >= 64) return false;
                    break;
                case Op::UDiv:
                    if (f.nodes[n.b].op != Op::Const || !f.info[n.b].immediate) return false;
                    break;
                default: return false;
            }
        }
        for (Index i = 0; i < f.blocks; ++i)
        {
            const auto& b = f.cfg[i];
            if (b.term == Term::Unreachable) return false;
            if (b.term == Term::Return && f.nodes[b.value].type != Type::I64) return false;
            if (Successors(b.term) && b.yes.target <= i) return false;
            if (b.term == Term::Branch && b.no.target <= i) return false;
        }
        return true;
    }
}
