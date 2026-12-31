// A verified register machine for the supported constant-expression subset.
// Never treats a target pointer as a host pointer. No host signed UB.
export module light.sema.vm;
import std;
import light.ast.types;
export import light.sema.types;

export namespace light::sema::vm
{
    enum class Op : std::uint8_t
    {
        Const,
        Null,
        Move,
        Cast,
        Neg,
        BitNot,
        Not,
        Add,
        Sub,
        Mul,
        Div,
        Rem,
        And,
        Or,
        Xor,
        Shl,
        Shr,
        Eq,
        Ne,
        Lt,
        Le,
        Gt,
        Ge,
        Jump,
        Branch,
        Call,
        Return,
        Allocate,
        Local,
        Load,
        Store,
        Offset,
        Destroy,
        EndLifetime,
        BeginTry,
        EndTry,
        Throw,
        Assert,
        NonConstant,
        ReturnVoid,
        Unsupported,
        Reset,
        OffsetBack,
        PointerDiff,
        LocalPointer,
        LocalRecord,
        Attach,
        Project,
        CheckRecord,
        FloatConst,
        FloatCast,
        LocalFloat,
        ArmCleanup,
        DisarmCleanup,
        NoexceptBoundary,
        MarkLifetime,
        RecordRoot,
        RecordTag,
        RecordCast,
        OwnVirtualBase,
        LinkVirtualBase,
        NewIntegral,
        DeleteIntegral,
        StaticString,
        ReplaceIntegral,
        FinishReplaceIntegral,
        MetaConst,
        MetaQuery,
        LocalUnion,
        ActivateUnionMember,
        Launder,
        BumpGeneration,
        PtrCast,
        FuncAddr,
        CallIndirect,
        GlobalAddr,
        Fence,
        AtomicXchg,
        AtomicXAdd,
        AtomicCas,
        IsConsteval,
        WithinLifetime,
        VAStart,
        BitCast,
        Count
    };
    inline constexpr std::uint32_t invalid =
        std::numeric_limits<std::uint32_t>::max();

    struct Pointer
    {
        std::uint64_t evaluation                    = 0;
        std::uint32_t object                        = 0;
        std::uint64_t index                         = 0;
        std::uint64_t generation                    = 0;
        friend auto   operator<=>(Pointer, Pointer) = default;
    };

    // An opaque, session-owned reflection identity. Never a target integer or
    // pointer.
    struct MetaValue
    {
        std::uint64_t owner = 0;
        std::uint32_t slot  = 0;

        [[nodiscard]] constexpr bool valid() const noexcept
        {
            return owner && slot;
        }

        friend constexpr auto operator<=>(MetaValue, MetaValue) = default;
    };

    // Immutable sequence of reflection identities for semantic graph consumers.
    // Owner is explicit even for empty sequences; values are never host
    // pointers.
    class MetaSequence final
    {
        std::uint64_t          owner_;
        std::vector<MetaValue> values_;

      public:

        explicit MetaSequence(
            std::uint64_t          owner,
            std::vector<MetaValue> values,
            std::size_t            limit
        )
            : owner_(owner)
            , values_(std::move(values))
        {
            if (!owner_)
            {
                fail(Error::Type, "invalid meta sequence owner");
            }
            if (values_.size() > limit)
            {
                fail(Error::Budget, "meta sequence budget");
            }
            for (auto m : values_)
            {
                if (!m.valid() || m.owner != owner_)
                {
                    fail(Error::Type, "foreign meta sequence element");
                }
            }
        }

        [[nodiscard]] std::uint64_t owner() const noexcept
        {
            return owner_;
        }

        [[nodiscard]] std::size_t size() const noexcept
        {
            return values_.size();
        }

        [[nodiscard]] bool empty() const noexcept
        {
            return values_.empty();
        }

        [[nodiscard]] MetaValue at(std::size_t index) const
        {
            if (index >= values_.size())
            {
                fail(Error::Bounds, "meta sequence index out of bounds");
            }
            return values_[index];
        }

        [[nodiscard]] std::span<MetaValue const> values() const& noexcept
        {
            return values_;
        }

        std::span<MetaValue const> values() const&& = delete;
    };

    using Value =
        std::variant<std::monostate, Integer, Pointer, Floating, MetaValue>;
    // No host address is encoded in bitcode. A trusted semantic session
    // supplies query access for this evaluation only. Standalone VM use fails
    // closed.
    enum class MetaQuery : std::uint32_t
    {
        IsType,
        IsNamespace,
        IsVariable,
        IsFunction,
        IsTypeAlias,
        IsNamespaceAlias,
        IsTemplate,
        IsVoidType,
        IsIntegralType,
        IsFloatingPointType,
        IsPointerType,
        IsArrayType,
        IsLvalueReferenceType,
        IsRvalueReferenceType,
        IsEnumType,
        IsFunctionType,
        IsReflectionType,
        IsClassType,
        IsUnionType,
        TypeOf,
        Dealias,
        IsNullPointerType,
        IsMemberObjectPointerType,
        IsMemberFunctionPointerType,
        IsReferenceType,
        IsArithmeticType,
        IsFundamentalType,
        IsObjectType,
        IsScalarType,
        IsCompoundType,
        IsMemberPointerType,
        IsConstType,
        IsVolatileType,
        IsSignedType,
        IsUnsignedType,
        IsBoundedArrayType,
        IsUnboundedArrayType,
        IsScopedEnumType,
        RemoveConst,
        RemoveVolatile,
        RemoveCV,
        AddConst,
        AddVolatile,
        AddCV,
        RemoveReference,
        AddLvalueReference,
        AddRvalueReference,
        RemoveExtent,
        RemoveAllExtents,
        RemovePointer,
        AddPointer,
        RemoveCVRef,
        Decay,
        IsNonstaticDataMember,
        HasDefaultMemberInitializer,
        IsEnumerator,
        IsClassMember,
        IsPublic,
        IsProtected,
        IsPrivate,
        ParentOf,
        IsBase,
        IsVirtual,
        IsOverride,
        IsFinal,
        IsPolymorphicType,
        IsAbstractType,
        IsEmptyType,
        IsAggregateType,
        HasVirtualDestructor,
        IsCompleteType,
        IsClassTemplate,
        IsFunctionTemplate,
        IsVariableTemplate,
        IsConcept,
        HasTemplateArguments,
        TemplateOf,
        HasIdentifier,
        IsConstructor,
        IsDestructor,
        IsSpecialMemberFunction,
        SizeOf,
        AlignmentOf,
        OffsetOf,
        IsAliasTemplate,
        IsValue,
        IsObject,
        IsBitField,
        IsStaticMember,
        IsNamespaceMember,
        IsConversionFunction,
        IsOperatorFunction,
        IsPureVirtual,
        IsDeleted,
        IsDefaulted,
        IsExplicit,
        IsNoexcept,
        IsConst,
        IsVolatile,
        IsMutableMember,
        HasParent,
        IsTriviallyCopyableType,
        IsStandardLayoutType,
        IsStructuralType,
        IsVarargFunction,
        HasDefaultArgument,
        UnderlyingType,
        ReturnTypeOf,
        MakeSigned,
        MakeUnsigned,
        BitSizeOf,
        Count
    };

    constexpr bool meta_result(MetaQuery q) noexcept
    {
        return q == MetaQuery::TypeOf || q == MetaQuery::Dealias
               || q == MetaQuery::ParentOf || q == MetaQuery::TemplateOf
               || (q >= MetaQuery::RemoveConst && q <= MetaQuery::Decay)
               || q == MetaQuery::UnderlyingType || q == MetaQuery::ReturnTypeOf
               || q == MetaQuery::MakeSigned || q == MetaQuery::MakeUnsigned;
    }

    constexpr bool meta_size_result(MetaQuery q) noexcept
    {
        return q == MetaQuery::SizeOf || q == MetaQuery::AlignmentOf
               || q == MetaQuery::OffsetOf || q == MetaQuery::BitSizeOf;
    }

    struct GlobalData
    {
        enum class Kind : std::uint8_t
        {
            Integer,
            Floating,
            Pointer,
            Record,
            Array,
            Null
        };
        Kind                    kind = Kind::Integer;
        IntFormat               int_fmt{};
        std::uint8_t            float_width = 0;
        std::uint64_t           int_val     = 0;
        std::vector<GlobalData> children;
        std::uint32_t           reloc_global = invalid;
        std::uint32_t           reloc_func   = invalid;
        std::string             reloc_string;
        std::uint32_t           type_tag      = 0;
        bool                    is_union      = false;
        std::uint32_t           active_member = invalid;
        bool                    readonly = false, readable = true;
    };

    struct MetaQueries
    {
        virtual ~MetaQueries()                    = default;
        virtual Value query(MetaQuery, MetaValue) = 0;

        virtual std::optional<GlobalData> global_data(std::uint32_t) const
        {
            return std::nullopt;
        }
    };

    struct Instruction
    {
        Op            op  = Op::Return;
        std::uint32_t dst = 0, a = 0, b = 0, aux = 0;
        std::uint64_t immediate = 0;
        IntFormat     format{};
        friend auto   operator<=>(Instruction const&, Instruction const&) =
            default;
    };

    struct Function
    {
        std::uint32_t            registers = 1, parameters = 0;
        bool                     constant = true;
        std::vector<Instruction> code;
    };

    struct Limits
    {
        std::uint64_t steps = 1'000'000, total_cells = 1'000'000;
        std::size_t   functions = 16'384, instructions = 1'000'000,
                      registers = 65'536, depth = 512, objects = 100'000,
                      cells = 1'000'000, handlers = 1024, trace = 32;
        friend auto   operator<=>(Limits const&, Limits const&) = default;

        void validate() const
        {
            if (!steps || !total_cells || !functions || !instructions
                || !registers || !depth || !objects || objects >= invalid
                || !cells || !handlers || !trace)
            {
                throw std::invalid_argument("invalid VM limits");
            }
        }
    };

    // Verified and immutable; execution additionally checks dynamic
    // register/object types.
    class Program final
    {
        std::vector<Function>      functions_;
        std::size_t                instruction_count_ = 0;
        bool                       meta_queries_      = false;
        std::vector<unsigned char> meta_reachable_;

      public:

        explicit Program(std::vector<Function> fs, Limits l = {})
            : functions_(std::move(fs))
        {
            l.validate();
            if (functions_.empty() || functions_.size() > l.functions
                || functions_.size() >= invalid)
            {
                fail(Error::InvalidBytecode, "function budget");
            }
            std::size_t n = 0;
            for (auto& f : functions_)
            {
                if (!f.registers || f.registers > l.registers
                    || f.parameters > f.registers || f.code.empty()
                    || f.code.size() >= invalid
                    || f.code.size() > l.instructions - n)
                {
                    fail(Error::InvalidBytecode, "function shape");
                }
                n += f.code.size();
                std::size_t pc  = 0;
                auto        reg = [&](std::uint32_t x)
                {
                    if (x >= f.registers)
                    {
                        auto message =
                            "invalid register " + std::to_string(x) + " / "
                            + std::to_string(f.registers) + " at instruction "
                            + std::to_string(pc) + " (opcode "
                            + std::to_string(unsigned(f.code[pc].op)) + ")";
                        fail(Error::InvalidBytecode, message.c_str());
                    }
                };
                auto target = [&](std::uint32_t x)
                {
                    if (x >= f.code.size())
                    {
                        fail(Error::InvalidBytecode, "invalid branch target");
                    }
                };
                auto fmt = [&](IntFormat x)
                {
                    if (!x.valid())
                    {
                        fail(Error::InvalidBytecode, "invalid integer format");
                    }
                };
                for (auto& i : f.code)
                {
                    if (i.op >= Op::Count)
                    {
                        fail(Error::InvalidBytecode, "unknown opcode");
                    }
                    switch (i.op)
                    {
                        case Op::Const:
                            reg(i.dst);
                            fmt(i.format);
                            if (i.immediate & ~mask(i.format.width))
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "noncanonical constant"
                                );
                            }
                            break;
                        case Op::MetaQuery:
                            reg(i.dst);
                            reg(i.a);
                            if (i.aux >= unsigned(MetaQuery::Count) || i.b
                                || i.immediate || i.format != IntFormat{})
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "invalid meta query"
                                );
                            }
                            meta_queries_ = true;
                            break;
                        case Op::MetaConst:
                            reg(i.dst);
                            if (!i.immediate || !i.aux || i.a || i.b
                                || i.format != IntFormat{})
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "invalid reflection constant"
                                );
                            }
                            break;
                        case Op::Null:
                        case Op::Reset:
                            reg(i.dst);
                            break;
                        case Op::FloatConst:
                            reg(i.dst);
                            if ((i.aux != 32 && i.aux != 64)
                                || !Floating{std::uint8_t(i.aux), i.immediate}.valid())
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "noncanonical floating constant"
                                );
                            }
                            break;
                        case Op::BitCast:
                            reg(i.dst);
                            reg(i.a);
                            // aux is the floating destination width, or zero
                            // when the integer destination is given by format.
                            if (i.b || i.immediate
                                || (i.aux ? (i.aux != 32 && i.aux != 64)
                                                || i.format != IntFormat{}
                                          : (i.format.width != 32 && i.format.width != 64)
                                                || !i.format.valid()))
                            {
                                fail(Error::InvalidBytecode, "invalid bit cast");
                            }
                            break;
                        case Op::LocalFloat:
                        case Op::FloatCast:
                            reg(i.dst);
                            reg(i.a);
                            if (i.aux != 32 && i.aux != 64)
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "invalid floating destination"
                                );
                            }
                            break;
                        case Op::LocalRecord:
                        case Op::LocalUnion:
                            reg(i.dst);
                            if (i.aux >= l.cells)
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "record arity budget"
                                );
                            }
                            break;
                        case Op::ActivateUnionMember:
                            reg(i.dst);
                            reg(i.a);
                            if (i.aux >= l.cells)
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "union member slot budget"
                                );
                            }
                            break;
                        case Op::Launder:
                        case Op::BumpGeneration:
                            reg(i.dst);
                            reg(i.a);
                            break;
                        case Op::Attach:
                            reg(i.a);
                            reg(i.b);
                            if (i.immediate > 1)
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "invalid base flag"
                                );
                            }
                            break;
                        case Op::OwnVirtualBase:
                            reg(i.a);
                            reg(i.b);
                            if (i.aux || i.immediate)
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "invalid virtual ownership operands"
                                );
                            }
                            break;
                        case Op::LinkVirtualBase:
                            reg(i.a);
                            reg(i.b);
                            if (i.aux >= l.cells || i.immediate)
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "invalid virtual projection operands"
                                );
                            }
                            break;
                        case Op::RecordRoot:
                        case Op::RecordTag:
                            reg(i.dst);
                            reg(i.a);
                            break;
                        case Op::RecordCast:
                            reg(i.dst);
                            reg(i.a);
                            if (!i.immediate || i.immediate > 0xffffffffu
                                || i.b > 1)
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "invalid record cast"
                                );
                            }
                            break;
                        case Op::Project:
                            reg(i.dst);
                            reg(i.a);
                            break;
                        case Op::CheckRecord:
                            reg(i.a);
                            if (i.aux >= l.cells)
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "record arity budget"
                                );
                            }
                            break;
                        case Op::Move:
                        case Op::Neg:
                        case Op::BitNot:
                        case Op::Not:
                        case Op::Load:
                            reg(i.dst);
                            reg(i.a);
                            break;
                        case Op::Cast:
                            reg(i.dst);
                            reg(i.a);
                            fmt(i.format);
                            break;
                        case Op::Add:
                        case Op::Sub:
                        case Op::Mul:
                        case Op::Div:
                        case Op::Rem:
                        case Op::And:
                        case Op::Or:
                        case Op::Xor:
                        case Op::Shl:
                        case Op::Shr:
                        case Op::Eq:
                        case Op::Ne:
                        case Op::Lt:
                        case Op::Le:
                        case Op::Gt:
                        case Op::Ge:
                        case Op::Offset:
                        case Op::OffsetBack:
                            reg(i.dst);
                            reg(i.a);
                            reg(i.b);
                            break;
                        case Op::PointerDiff:
                            reg(i.dst);
                            reg(i.a);
                            reg(i.b);
                            fmt(i.format);
                            if (!i.format.sign || i.format.boolean)
                            {
                                fail(Error::InvalidBytecode, "ptrdiff format");
                            }
                            break;
                        case Op::Jump:
                            target(i.aux);
                            break;
                        case Op::Branch:
                            reg(i.a);
                            target(i.b);
                            target(i.aux);
                            break;
                        case Op::Call:
                            reg(i.dst);
                            if (i.aux >= functions_.size())
                            {
                                fail(Error::InvalidBytecode, "unknown callee");
                            }
                            if (i.a > f.registers
                                || functions_[i.aux].parameters
                                       > f.registers - i.a)
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "invalid call register window"
                                );
                            }
                            break;
                        case Op::CallIndirect:
                            reg(i.dst);
                            reg(i.b);
                            if (i.a > f.registers || i.aux > f.registers - i.a)
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "invalid indirect call register window"
                                );
                            }
                            break;
                        case Op::FuncAddr:
                            reg(i.dst);
                            if (i.aux >= functions_.size())
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "unknown function address target"
                                );
                            }
                            break;
                        case Op::PtrCast:
                            reg(i.dst);
                            reg(i.a);
                            break;
                        case Op::GlobalAddr:
                            reg(i.dst);
                            meta_queries_ = true;
                            break;
                        case Op::IsConsteval:
                        case Op::VAStart:
                            reg(i.dst);
                            break;
                        case Op::WithinLifetime:
                            reg(i.dst);
                            reg(i.a);
                            break;
                        case Op::Fence:
                            break;
                        case Op::AtomicXchg:
                        case Op::AtomicXAdd:
                            reg(i.dst);
                            reg(i.a);
                            reg(i.b);
                            fmt(i.format);
                            break;
                        case Op::AtomicCas:
                            reg(i.dst);
                            reg(i.a);
                            reg(i.b);
                            reg(i.aux);
                            fmt(i.format);
                            break;
                        case Op::Return:
                        case Op::Destroy:
                        case Op::EndLifetime:
                        case Op::Throw:
                        case Op::Assert:
                            reg(i.a);
                            break;
                        case Op::NewIntegral:
                            reg(i.dst);
                            reg(i.a);
                            fmt(i.format);
                            if (i.aux < 1 || i.aux > 2 || !i.immediate
                                || i.immediate > 0xffffffffu)
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "invalid typed allocation"
                                );
                            }
                            break;
                        case Op::DeleteIntegral:
                            reg(i.a);
                            if (i.aux < 1 || i.aux > 2 || !i.immediate
                                || i.immediate > 0xffffffffu)
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "invalid typed deletion"
                                );
                            }
                            break;
                        case Op::ReplaceIntegral:
                            reg(i.dst);
                            reg(i.a);
                            fmt(i.format);
                            if (!i.immediate || i.immediate > 0xffffffffu || i.b
                                || i.aux)
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "invalid placement replacement"
                                );
                            }
                            break;
                        case Op::FinishReplaceIntegral:
                            reg(i.a);
                            fmt(i.format);
                            if (!i.immediate || i.immediate > 0xffffffffu
                                || i.aux > 1 || i.dst || (!i.aux && i.b))
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "invalid placement initialization"
                                );
                            }
                            if (i.aux)
                            {
                                reg(i.b);
                            }
                            break;
                        case Op::Local:
                            if (i.immediate > 0xffffffffu)
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "invalid local scalar type tag"
                                );
                            }
                            [[fallthrough]];
                        case Op::Allocate:
                            reg(i.dst);
                            reg(i.a);
                            fmt(i.format);
                            break;
                        case Op::LocalPointer:
                            reg(i.dst);
                            reg(i.a);
                            break;
                        case Op::StaticString:
                            reg(i.dst);
                            fmt(i.format);
                            if (i.format.boolean || i.format.width != 8
                                || !i.aux || i.aux > l.cells
                                || i.a > f.registers
                                || i.aux > f.registers - i.a || i.b
                                || i.immediate)
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "invalid static string register window"
                                );
                            }
                            break;
                        case Op::Store:
                            reg(i.a);
                            reg(i.b);
                            break;
                        case Op::BeginTry:
                            reg(i.dst);
                            target(i.aux);
                            break;
                        case Op::ArmCleanup:
                            if (i.aux >= functions_.size()
                                || !functions_[i.aux].parameters || i.b > 1
                                || i.a > f.registers
                                || functions_[i.aux].parameters
                                       > f.registers - i.a)
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "invalid cleanup register window"
                                );
                            }
                            break;
                        case Op::DisarmCleanup:
                        case Op::MarkLifetime:
                            reg(i.a);
                            break;
                        case Op::NoexceptBoundary:
                        case Op::EndTry:
                        case Op::NonConstant:
                        case Op::ReturnVoid:
                        case Op::Unsupported:
                            break;
                        default:
                            fail(Error::InvalidBytecode, "bad opcode");
                    }
                    ++pc;
                }
            }
            instruction_count_ = n;
            if (meta_queries_)
            {
                meta_reachable_.resize(functions_.size());
                std::vector<std::vector<std::uint32_t>> callers(
                    functions_.size()
                );
                std::vector<std::uint32_t> todo;
                for (std::uint32_t id = 0; id < functions_.size(); ++id)
                {
                    for (auto i : functions_[id].code)
                    {
                        if ((i.op == Op::MetaQuery || i.op == Op::GlobalAddr)
                            && !meta_reachable_[id])
                        {
                            meta_reachable_[id] = 1;
                            todo.push_back(id);
                        }
                        else if (i.op == Op::Call || i.op == Op::ArmCleanup)
                        {
                            callers[i.aux].push_back(id);
                        }
                    }
                }
                for (std::size_t i = 0; i < todo.size(); ++i)
                {
                    for (auto caller : callers[todo[i]])
                    {
                        if (!meta_reachable_[caller])
                        {
                            meta_reachable_[caller] = 1;
                            todo.push_back(caller);
                        }
                    }
                }
            }
        }

        [[nodiscard]] Function const& function(std::uint32_t id) const&
        {
            if (id >= functions_.size())
            {
                fail(Error::InvalidBytecode, "unknown function");
            }
            return functions_[id];
        }

        Function const& function(std::uint32_t) const&& = delete;

        [[nodiscard]] std::size_t size() const noexcept
        {
            return functions_.size();
        }

        [[nodiscard]] std::size_t instruction_count() const noexcept
        {
            return instruction_count_;
        }

        [[nodiscard]] bool requires_meta_queries() const noexcept
        {
            return meta_queries_;
        }

        [[nodiscard]] bool requires_meta_queries(
            std::uint32_t entry
        ) const noexcept
        {
            return entry < meta_reachable_.size() && meta_reachable_[entry];
        }
    };

    inline Integer checked_binary(Op op, Integer x, Integer y)
    {
        if (!x.valid() || !y.valid())
        {
            fail(Error::Type, "invalid integer");
        }
        auto f = x.format;
        auto a = x.bits, b = y.bits;
        auto m    = mask(f.width);
        auto sign = std::uint64_t{1} << (f.width - 1);
        if (op == Op::Shl || op == Op::Shr)
        {
            if (f.boolean || y.negative() || b >= f.width)
            {
                fail(Error::Shift, "invalid shift count/type");
            }
            unsigned n = unsigned(b);
            if (op == Op::Shl)
            {
                return Integer::make(f, a << n);
            }
            if (x.negative() && n)
            {
                return Integer::make(f, (a >> n) | (m ^ mask(f.width - n)));
            }
            return Integer::make(f, a >> n);
        }
        if (x.format != y.format)
        {
            fail(Error::Type, "arithmetic requires lowered common type");
        }
        auto less = [&]
        {
            if (x.negative() != y.negative())
            {
                return x.negative();
            }
            return a < b;
        };
        switch (op)
        {
            case Op::Eq:
                return Integer::truth(a == b);
            case Op::Ne:
                return Integer::truth(a != b);
            case Op::Lt:
                return Integer::truth(less());
            case Op::Le:
                return Integer::truth(less() || a == b);
            case Op::Gt:
                return Integer::truth(!less() && a != b);
            case Op::Ge:
                return Integer::truth(!less());
            default:
                break;
        }
        if (f.boolean)
        {
            fail(Error::Type, "bool must be promoted before arithmetic");
        }
        std::uint64_t r = 0;
        switch (op)
        {
            case Op::Add:
                r = (a + b) & m;
                if (f.sign && ((a ^ r) & (b ^ r) & sign))
                {
                    fail(Error::Overflow, "signed addition overflow");
                }
                break;
            case Op::Sub:
                r = (a - b) & m;
                if (f.sign && ((a ^ b) & (a ^ r) & sign))
                {
                    fail(Error::Overflow, "signed subtraction overflow");
                }
                break;
            case Op::Mul:
                if (f.sign)
                {
                    auto ma = x.magnitude(), mb = y.magnitude();
                    auto cap = x.negative() != y.negative() ? sign : sign - 1;
                    if (mb && ma > cap / mb)
                    {
                        fail(Error::Overflow, "signed multiplication overflow");
                    }
                }
                r = a * b;
                break;
            case Op::Div:
            case Op::Rem:
            {
                if (!b)
                {
                    fail(Error::DivisionByZero, "zero divisor");
                }
                if (f.sign && a == sign && b == m)
                {
                    fail(Error::Overflow, "min / -1");
                }
                auto ma = x.magnitude(), mb = y.magnitude();
                r = op == Op::Div ? ma / mb : ma % mb;
                bool neg =
                    op == Op::Div ? x.negative() != y.negative() : x.negative();
                if (neg)
                {
                    r = 0 - r;
                }
                break;
            }
            case Op::And:
                r = a & b;
                break;
            case Op::Or:
                r = a | b;
                break;
            case Op::Xor:
                r = a ^ b;
                break;
            default:
                fail(Error::InvalidBytecode, "not a binary integer opcode");
        }
        return Integer::make(f, r);
    }

    inline Value floating_binary(Op op, Floating x, Floating y)
    {
        switch (op)
        {
            case Op::Add:
                return fp::add(x, y);
            case Op::Sub:
                return fp::add(x, y, true);
            case Op::Mul:
                return fp::multiply(x, y);
            case Op::Div:
                return fp::divide(x, y);
            case Op::Eq:
                return Integer::truth(fp::compare(x, y) == 0);
            case Op::Ne:
                return Integer::truth(fp::compare(x, y) != 0);
            case Op::Lt:
                return Integer::truth(fp::compare(x, y) < 0);
            case Op::Le:
                return Integer::truth(fp::compare(x, y) <= 0);
            case Op::Gt:
                return Integer::truth(fp::compare(x, y) > 0);
            case Op::Ge:
                return Integer::truth(fp::compare(x, y) >= 0);
            default:
                fail(Error::Type, "invalid floating binary operator");
        }
    }

    struct Trace
    {
        std::uint32_t function = 0, pc = 0;
    };

    struct Evaluation
    {
        Status             status = Status::Invalid;
        Error              error  = Error::None;
        Value              value{};
        std::uint64_t      steps       = 0;
        std::size_t        peak_frames = 0, peak_cells = 0;
        std::vector<Trace> trace;
        std::string        message;
    };

    // Shared resource controller across nested constant evaluations.
    struct ResourceQuota
    {
        std::uint64_t              max_steps         = 10'000'000;
        std::uint64_t              max_evaluations   = 4096;
        std::uint32_t              max_nesting_depth = 64;
        std::atomic<std::uint64_t> used_steps{0};
        std::atomic<std::uint64_t> used_evaluations{0};
        std::atomic<std::uint32_t> current_depth{0};
        std::atomic<std::uint32_t> peak_depth{0};

        void enter()
        {
            auto evals =
                used_evaluations.fetch_add(1, std::memory_order_relaxed) + 1;
            if (evals > max_evaluations)
            {
                used_evaluations.fetch_sub(1, std::memory_order_relaxed);
                fail(Error::Budget, "nested evaluation count budget exceeded");
            }
            auto d = current_depth.fetch_add(1, std::memory_order_relaxed) + 1;
            if (d > max_nesting_depth)
            {
                current_depth.fetch_sub(1, std::memory_order_relaxed);
                fail(Error::Budget, "nested evaluation depth budget exceeded");
            }
            auto prev = peak_depth.load(std::memory_order_relaxed);
            while (d > prev
                   && !peak_depth.compare_exchange_weak(
                       prev,
                       d,
                       std::memory_order_relaxed
                   ))
            {
            }
        }

        void leave() noexcept
        {
            current_depth.fetch_sub(1, std::memory_order_relaxed);
        }

        void charge_steps(std::uint64_t n)
        {
            if (!n)
            {
                return;
            }
            auto prev = used_steps.fetch_add(n, std::memory_order_relaxed);
            if (prev > max_steps || n > max_steps - prev)
            {
                fail(
                    Error::Budget,
                    "nested evaluation cumulative step budget exceeded"
                );
            }
        }
    };

    struct QuotaGuard
    {
        ResourceQuota* q = nullptr;

        explicit QuotaGuard(ResourceQuota* quota)
            : q(quota)
        {
            if (q)
            {
                q->enter();
            }
        }

        ~QuotaGuard()
        {
            if (q)
            {
                q->leave();
            }
        }

        QuotaGuard(QuotaGuard const&)            = delete;
        QuotaGuard& operator=(QuotaGuard const&) = delete;
    };

    class Machine final
    {
        Limits limits_;
        using IntegerCells  = std::vector<std::optional<Integer>>;
        using PointerCells  = std::vector<std::optional<Pointer>>;
        using FloatingCells = std::vector<std::optional<Floating>>;
        using MetaCells     = std::vector<std::optional<MetaValue>>;

        // An aggregate identity is not the address of its first member. Child
        // slots are immutable once attached; scalar cells remain typed storage.
        // Logical projection slots and separately owned virtual bases. An alias
        // never owns lifetime; only the complete object owns the shared base.
        struct RecordCells
        {
            std::vector<std::uint32_t> children, virtual_bases;
            bool array = false;
        };

        struct Object
        {
            IntFormat     format;
            bool          live = true, heap = false;
            std::uint64_t frame = 0;
            std::variant<
                IntegerCells,
                PointerCells,
                RecordCells,
                FloatingCells,
                MetaCells>
                          cells;
            std::uint8_t  float_width = 0;
            std::uint32_t parent = 0, type_tag = 0;
            bool          base_subobject = false, virtual_base = false;
            std::uint32_t heap_type = 0;
            std::uint8_t  heap_form = 0;
            bool readonly = false, is_global = false, unreadable_global = false;
            std::uint32_t placement_type = 0, alloc_type = 0;
            bool          replacing     = false;
            std::uint64_t generation    = 1;
            bool          is_union      = false;
            std::uint32_t active_member = invalid;

            // Only allocated after a scalar pseudo-destructor call.
            std::vector<bool> ended;

            [[nodiscard]] std::size_t size() const noexcept
            {
                if (auto r = std::get_if<RecordCells>(&cells))
                {
                    return r->array ? r->children.size() : 1;
                }
                return std::visit(
                    [](auto const& v) -> std::size_t
                    {
                        if constexpr (requires { v.size(); })
                        {
                            return v.size();
                        }
                        else
                        {
                            return 1;
                        }
                    },
                    cells
                );
            }

            [[nodiscard]] std::size_t cost() const noexcept
            {
                if (auto r = std::get_if<RecordCells>(&cells))
                {
                    return 1 + r->children.size() + r->virtual_bases.size();
                }
                return size();
            }

            [[nodiscard]] Value load(std::size_t i) const
            {
                if (!ended.empty() && ended[i])
                {
                    fail(Error::Lifetime, "read after scalar lifetime ended");
                }
                if (replacing)
                {
                    fail(
                        Error::Lifetime,
                        "read before placement initialization completes"
                    );
                }
                if (unreadable_global)
                {
                    fail(
                        Error::NonConstant,
                        "read of non-constexpr global variable"
                    );
                }
                return std::visit(
                    [&](auto const& v) -> Value
                    {
                        if constexpr (requires { v[i]; })
                        {
                            auto& x = v[i];
                            if (!x)
                            {
                                fail(
                                    Error::Uninitialized,
                                    "uninitialized object"
                                );
                            }
                            return *x;
                        }
                        else
                        {
                            fail(
                                Error::Type,
                                "record cannot be loaded as scalar"
                            );
                        }
                    },
                    cells
                );
            }

            void store(std::size_t i, Value const& x)
            {
                if (!ended.empty() && ended[i])
                {
                    fail(Error::Lifetime, "write after scalar lifetime ended");
                }
                if (replacing)
                {
                    fail(
                        Error::Lifetime,
                        "write before placement initialization completes"
                    );
                }
                if (readonly)
                {
                    fail(
                        Error::NotModifiable,
                        "write to immutable string literal"
                    );
                }
                if (auto a = std::get_if<IntegerCells>(&cells))
                {
                    auto v = std::get_if<Integer>(&x);
                    if (!v || !v->valid() || v->format != format)
                    {
                        fail(Error::Type, "integer store format mismatch");
                    }
                    (*a)[i] = *v;
                }
                else if (auto a = std::get_if<PointerCells>(&cells))
                {
                    auto v = std::get_if<Pointer>(&x);
                    if (!v)
                    {
                        fail(Error::Type, "pointer store requires pointer");
                    }
                    (*a)[i] = *v;
                }
                else if (auto a = std::get_if<FloatingCells>(&cells))
                {
                    auto v = std::get_if<Floating>(&x);
                    if (!v || !v->valid() || v->width != float_width)
                    {
                        fail(Error::Type, "floating store format mismatch");
                    }
                    (*a)[i] = *v;
                }
                else if (auto a = std::get_if<MetaCells>(&cells))
                {
                    auto v = std::get_if<MetaValue>(&x);
                    if (!v || !v->valid())
                    {
                        fail(
                            Error::Type,
                            "meta store requires valid reflection"
                        );
                    }
                    (*a)[i] = *v;
                }
                else
                {
                    fail(Error::Type, "record cannot be stored as scalar");
                }
            }

            void clear_values() noexcept
            {
                std::visit(
                    [](auto& v)
                    {
                        if constexpr (requires { v[0].reset(); })
                        {
                            for (auto& c : v)
                            {
                                c.reset();
                            }
                        }
                    },
                    cells
                );
            }

            void release() noexcept
            {
                cells.emplace<IntegerCells>();
            }
        };

        struct Handler
        {
            std::uint32_t pc, dst;
            std::size_t   locals;
            std::uint64_t cleanup_mark;
        };

        struct Cleanup
        {
            std::uint32_t      function, root;
            std::uint64_t      sequence;
            bool               borrowed;
            std::vector<Value> args;
        };

        struct Frame
        {
            std::uint32_t              function, pc = 0, destination = 0;
            std::uint64_t              serial;
            std::vector<Value>         registers;
            std::vector<std::uint32_t> locals;
            std::vector<Handler>       handlers;
            std::list<Cleanup>         cleanups;
            std::map<std::uint32_t, std::list<Cleanup>::iterator> cleanup_index;
            std::uint32_t cleanup_root      = 0;
            bool          noexcept_boundary = false;
        };

        struct Run
        {
            Program const&  program;
            Limits const&   l;
            std::stop_token stop;
            MetaQueries*    queries  = nullptr;
            ResourceQuota*  quota    = nullptr;
            std::uint64_t   identity = ast::identity_detail::allocate_store();
            std::vector<Object> objects;
            std::deque<Frame>   frames;
            Evaluation          out;
            std::uint64_t       total = 0, frame_serial = 0;
            std::size_t         live = 0, registers = 0, handler_count = 0,
                                heap_live = 0, cleanup_args = 0;
            std::uint64_t       cleanup_sequence = 0;

            struct Unwind
            {
                Value value;
                bool  suspended = false;
            };

            std::vector<Unwind> exceptions;
            std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint32_t>
                                                   literals;
            std::map<std::uint32_t, std::uint32_t> globals_map;
            std::map<std::pair<std::uint8_t, std::string>, std::uint32_t>
                string_pool;

            std::uint32_t materialize_global_data(
                GlobalData const& g,
                std::uint32_t     parent_id = 0
            )
            {
                if (objects.size() >= l.objects || live >= l.cells
                    || total >= l.total_cells)
                {
                    fail(Error::Budget, "global allocation budget");
                }
                using K = GlobalData::Kind;
                bool records = g.kind == K::Array && !g.children.empty()
                               && g.children.front().kind == K::Record;
                if (g.kind == K::Record || records)
                {
                    if (g.children.size() >= l.objects - objects.size()
                        || g.children.size() >= l.cells - live
                        || g.children.size() >= l.total_cells - total)
                    {
                        fail(Error::Budget, "global subobject budget");
                    }
                    auto   id = std::uint32_t(objects.size() + 1);
                    Object o{{}, true, false, 0};
                    o.parent        = parent_id;
                    o.type_tag      = g.type_tag;
                    o.is_union      = g.is_union;
                    o.active_member = g.active_member;
                    o.readonly      = g.readonly;
                    o.is_global     = true;
                    auto& rc        = o.cells.emplace<RecordCells>();
                    rc.array = records;
                    rc.children.resize(g.children.size(), 0);
                    objects.push_back(std::move(o));
                    ++live;
                    ++total;
                    for (std::size_t ci = 0; ci < g.children.size(); ++ci)
                    {
                        auto cid = materialize_global_data(g.children[ci], id);
                        std::get<RecordCells>(objects[id - 1].cells)
                            .children[ci] = cid;
                    }
                    out.peak_cells = std::max(out.peak_cells, live);
                    return id;
                }
                if (g.kind == K::Array)
                {
                    std::size_t n = std::max<std::size_t>(1, g.children.size());
                    if (n > l.cells - live || n > l.total_cells - total)
                    {
                        fail(Error::Budget, "global array budget");
                    }
                    auto      id       = std::uint32_t(objects.size() + 1);
                    IntFormat elem_fmt = !g.children.empty()
                                             ? g.children[0].int_fmt
                                             : IntFormat{8, true, false};
                    bool      is_ptr   = !g.children.empty()
                                         && (g.children[0].kind == K::Pointer
                                             || g.children[0].kind == K::Null);
                    bool      is_flt   = !g.children.empty()
                                         && g.children[0].kind == K::Floating;
                    Object    o{elem_fmt, true, false, 0};
                    o.parent            = parent_id;
                    o.readonly          = g.readonly;
                    o.is_global         = true;
                    o.unreadable_global = !g.readable;
                    if (is_flt)
                    {
                        o.float_width = g.children[0].float_width;
                        auto& fc      = o.cells.emplace<FloatingCells>(n);
                        for (std::size_t ci = 0; ci < g.children.size(); ++ci)
                        {
                            fc[ci] = Floating{
                                g.children[ci].float_width,
                                g.children[ci].int_val
                            };
                        }
                    }
                    else if (is_ptr)
                    {
                        o.cells.emplace<PointerCells>(n);
                    }
                    else
                    {
                        auto& ic = o.cells.emplace<IntegerCells>(n);
                        for (std::size_t ci = 0; ci < g.children.size(); ++ci)
                        {
                            ic[ci] = Integer::make(
                                g.children[ci].int_fmt,
                                g.children[ci].int_val
                            );
                        }
                    }
                    objects.push_back(std::move(o));
                    live += n;
                    total += n;
                    out.peak_cells = std::max(out.peak_cells, live);
                    if (is_ptr)
                    {
                        for (std::size_t ci = 0; ci < g.children.size(); ++ci)
                        {
                            Pointer pv{};
                            if (g.children[ci].kind == K::Pointer)
                            {
                                if (g.children[ci].reloc_global != invalid)
                                {
                                    auto tid = materialize_global(
                                        g.children[ci].reloc_global
                                    );
                                    pv = {
                                        identity,
                                        tid,
                                        0,
                                        objects[tid - 1].generation
                                    };
                                }
                                else if (!g.children[ci].reloc_string.empty())
                                {
                                    auto sid = materialize_string(
                                        g.children[ci].reloc_string
                                    );
                                    pv = {
                                        identity,
                                        sid,
                                        0,
                                        objects[sid - 1].generation
                                    };
                                }
                            }
                            std::get<PointerCells>(objects[id - 1].cells)[ci] =
                                pv;
                        }
                    }
                    return id;
                }
                auto   id = std::uint32_t(objects.size() + 1);
                Object o{g.int_fmt, true, false, 0};
                o.parent            = parent_id;
                o.readonly          = g.readonly;
                o.is_global         = true;
                o.unreadable_global = !g.readable;
                if (g.kind == K::Floating)
                {
                    o.float_width = g.float_width;
                    o.cells.emplace<FloatingCells>(1)[0] =
                        Floating{g.float_width, g.int_val};
                    objects.push_back(std::move(o));
                }
                else if (g.kind == K::Pointer || g.kind == K::Null)
                {
                    o.cells.emplace<PointerCells>(1);
                    objects.push_back(std::move(o));
                    Pointer pv{};
                    if (g.kind == K::Pointer)
                    {
                        if (g.reloc_global != invalid)
                        {
                            auto tid = materialize_global(g.reloc_global);
                            pv =
                                {identity, tid, 0, objects[tid - 1].generation};
                        }
                        else if (!g.reloc_string.empty())
                        {
                            auto sid = materialize_string(g.reloc_string);
                            pv =
                                {identity, sid, 0, objects[sid - 1].generation};
                        }
                    }
                    std::get<PointerCells>(objects[id - 1].cells)[0] = pv;
                }
                else
                {
                    o.cells.emplace<IntegerCells>(1)[0] =
                        Integer::make(g.int_fmt, g.int_val);
                    objects.push_back(std::move(o));
                }
                ++live;
                ++total;
                out.peak_cells = std::max(out.peak_cells, live);
                return id;
            }

            std::uint32_t materialize_string(std::string_view s)
            {
                auto pkey = std::pair{std::uint8_t(8), std::string(s)};
                if (auto it = string_pool.find(pkey); it != string_pool.end())
                {
                    return it->second;
                }
                std::size_t count = s.size() + 1;
                if (objects.size() >= l.objects || count > l.cells - live
                    || count > l.total_cells - total)
                {
                    fail(Error::Budget, "global string budget");
                }
                Object o{{8, true, false}, true, false, 0};
                o.readonly  = true;
                o.is_global = true;
                auto& cells = o.cells.emplace<IntegerCells>(count);
                for (std::size_t j = 0; j < s.size(); ++j)
                {
                    cells[j] =
                        Integer::make({8, true, false}, std::uint8_t(s[j]));
                }
                cells[s.size()] = Integer::make({8, true, false}, 0);
                auto id         = std::uint32_t(objects.size() + 1);
                objects.push_back(std::move(o));
                string_pool.emplace(std::move(pkey), id);
                live += count;
                total += count;
                out.peak_cells = std::max(out.peak_cells, live);
                return id;
            }

            std::uint32_t materialize_global(std::uint32_t gid)
            {
                if (auto it = globals_map.find(gid); it != globals_map.end())
                {
                    return it->second;
                }
                if (!queries)
                {
                    fail(Error::NonConstant, "global address requires runtime");
                }
                auto g = queries->global_data(gid);
                if (!g)
                {
                    fail(Error::NonConstant, "global address requires runtime");
                }
                globals_map.emplace(gid, 0u);
                auto id          = materialize_global_data(*g);
                globals_map[gid] = id;
                return id;
            }

            static Integer const& integer(Value const& v)
            {
                auto p = std::get_if<Integer>(&v);
                if (!p || !p->valid())
                {
                    fail(
                        std::holds_alternative<std::monostate>(v)
                            ? Error::Uninitialized
                            : Error::Type,
                        "expected initialized integer"
                    );
                }
                return *p;
            }

            static Pointer const& pointer(Value const& v)
            {
                auto p = std::get_if<Pointer>(&v);
                if (!p)
                {
                    fail(
                        std::holds_alternative<std::monostate>(v)
                            ? Error::Uninitialized
                            : Error::Type,
                        "expected pointer"
                    );
                }
                return *p;
            }

            static Value initialized(Value const& v)
            {
                if (std::holds_alternative<std::monostate>(v))
                {
                    fail(Error::Uninitialized, "uninitialized register");
                }
                return v;
            }

            static bool truth(Value const& v)
            {
                if (auto p = std::get_if<Pointer>(&v))
                {
                    return p->object != 0;
                }
                if (auto f = std::get_if<Floating>(&v))
                {
                    if (!f->valid())
                    {
                        fail(Error::Type, "invalid floating operand");
                    }
                    return f->truth();
                }
                return integer(v).truth();
            }

            Object& object(Pointer p, bool onepast = false)
            {
                if (p.evaluation != identity || !p.object
                    || p.object > objects.size())
                {
                    fail(Error::InvalidPointer, "foreign or null pointer");
                }
                auto& o = objects[p.object - 1];
                if (!o.live)
                {
                    fail(Error::Lifetime, "use after lifetime");
                }
                if (p.generation && p.generation != o.generation)
                {
                    fail(
                        Error::Lifetime,
                        "pointer provenance mismatch (stale object generation)"
                    );
                }
                if (p.index > o.size() || (!onepast && p.index == o.size()))
                {
                    fail(Error::Bounds, "object bounds");
                }
                return o;
            }

            void drop(std::uint32_t i)
            {
                // Explicit iterative destruction; user destructors are emitted
                // by lowering before EndLifetime. Frame unwinding invalidates
                // storage.
                if (!objects[i - 1].live)
                {
                    return;
                }
                std::vector<std::uint32_t> pending;
                auto                       release = [&](std::uint32_t id)
                {
                    auto& o = objects[id - 1];
                    if (!o.live)
                    {
                        return;
                    }
                    if (auto r = std::get_if<RecordCells>(&o.cells))
                    {
                        for (auto child : r->children)
                        {
                            if (child && objects[child - 1].parent == id
                                && objects[child - 1].live
                                && !objects[child - 1].virtual_base)
                            {
                                pending.push_back(child);
                            }
                        }
                        for (auto child : r->virtual_bases)
                        {
                            if (objects[child - 1].live)
                            {
                                pending.push_back(child);
                            }
                        }
                    }
                    live -= o.cost();
                    if (o.heap)
                    {
                        --heap_live;
                    }
                    o.live = false;
                    ++o.generation;
                    o.release();
                };
                release(i);
                while (!pending.empty())
                {
                    auto id = pending.back();
                    pending.pop_back();
                    release(id);
                }
            }

            Pointer local_record(
                std::uint32_t arity,
                std::uint32_t tag,
                bool          is_union = false
            )
            {
                auto cost = std::uint64_t(arity) + 1;
                if (objects.size() >= l.objects || cost > l.cells - live
                    || cost > l.total_cells - total)
                {
                    fail(Error::Budget, "record allocation budget");
                }
                auto&  f  = frames.back();
                auto   id = std::uint32_t(objects.size() + 1);
                Object o{{}, true, false, f.serial};
                o.type_tag = tag;
                o.is_union = is_union;
                o.cells.emplace<RecordCells>(
                    RecordCells{std::vector<std::uint32_t>(arity)}
                );
                auto gen = o.generation;
                objects.push_back(std::move(o));
                try
                {
                    f.locals.push_back(id);
                }
                catch (...)
                {
                    objects.pop_back();
                    throw;
                }
                live += std::size_t(cost);
                total += cost;
                out.peak_cells = std::max(out.peak_cells, live);
                return {identity, id, 0, gen};
            }

            void attach(Pointer p, Pointer c, std::uint32_t slot, bool base)
            {
                auto& parent = object(p);
                auto& child  = object(c);
                auto  r      = std::get_if<RecordCells>(&parent.cells);
                if (!r || slot >= r->children.size() || r->children[slot]
                    || child.parent || p.index || c.index
                    || p.object >= c.object || parent.heap || child.heap
                    || parent.frame != frames.back().serial
                    || child.frame != parent.frame)
                {
                    fail(
                        Error::InvalidPointer,
                        "invalid or duplicate subobject attachment"
                    );
                }
                if (base
                    && (!std::holds_alternative<RecordCells>(child.cells)
                        || !parent.type_tag || !child.type_tag
                        || !std::get<RecordCells>(child.cells)
                                .virtual_bases.empty()))
                {
                    fail(
                        Error::InvalidPointer,
                        "invalid tagged base attachment"
                    );
                }
                r->children[slot]    = c.object;
                child.parent         = p.object;
                child.base_subobject = base;
            }

            void deactivate_subtree(std::uint32_t root_id)
            {
                std::vector<std::uint32_t> stack{root_id};
                while (!stack.empty())
                {
                    record_step();
                    auto id = stack.back();
                    stack.pop_back();
                    auto& o = objects[id - 1];
                    if (!o.live)
                    {
                        continue;
                    }
                    ++o.generation;
                    o.clear_values();
                    if (o.is_union)
                    {
                        o.active_member = invalid;
                    }
                    if (auto r = std::get_if<RecordCells>(&o.cells))
                    {
                        for (auto child : r->children)
                        {
                            if (child && objects[child - 1].parent == id)
                            {
                                stack.push_back(child);
                            }
                        }
                    }
                }
            }

            Pointer activate_union_member(Pointer p, std::uint32_t slot)
            {
                auto& parent = object(p);
                auto  r      = std::get_if<RecordCells>(&parent.cells);
                if (!parent.is_union || !r || slot >= r->children.size()
                    || !r->children[slot])
                {
                    fail(
                        Error::InvalidPointer,
                        "invalid union member activation"
                    );
                }
                if (parent.active_member != invalid
                    && parent.active_member != slot)
                {
                    auto old_child = r->children[parent.active_member];
                    if (old_child)
                    {
                        deactivate_subtree(old_child);
                    }
                }
                parent.active_member = slot;
                auto  child_id       = r->children[slot];
                auto& child          = objects[child_id - 1];
                if (!child.live)
                {
                    fail(Error::Lifetime, "union member storage is dead");
                }
                return {identity, child_id, 0, child.generation};
            }

            Object& record_object(Pointer p)
            {
                auto& o = object(p);
                auto  r = std::get_if<RecordCells>(&o.cells);
                if (!r || !r->array)
                {
                    return o;
                }
                auto id = r->children[p.index];
                return object(Pointer{identity, id, 0, objects[id - 1].generation});
            }

            Pointer project(Pointer p, std::uint32_t slot)
            {
                auto& parent = record_object(p);
                auto  r      = std::get_if<RecordCells>(&parent.cells);
                if (!r || slot >= r->children.size() || !r->children[slot])
                {
                    fail(Error::InvalidPointer, "invalid subobject projection");
                }
                if (parent.is_union && parent.active_member != slot)
                {
                    fail(Error::Lifetime, "access to inactive union member");
                }
                auto    cid = r->children[slot];
                Pointer c{identity, cid, 0, objects[cid - 1].generation};
                object(c);
                return c;
            }

            Pointer launder(Pointer p)
            {
                if (p.evaluation != identity || !p.object
                    || p.object > objects.size())
                {
                    fail(
                        Error::InvalidPointer,
                        "launder on foreign or null pointer"
                    );
                }
                auto& o = objects[p.object - 1];
                if (!o.live)
                {
                    fail(Error::Lifetime, "launder on dead object");
                }
                if (p.index > o.size())
                {
                    fail(Error::Bounds, "launder bounds");
                }
                return {identity, p.object, p.index, o.generation};
            }

            Pointer bump_generation(Pointer p)
            {
                auto& o = object(p, true);
                ++o.generation;
                return {identity, p.object, p.index, o.generation};
            }

            // Only base edges participate in dynamic identity. A field is a
            // separate complete object.
            void record_step()
            {
                if (stop.stop_requested())
                {
                    fail(Error::Cancelled, "record traversal cancelled");
                }
                if (out.steps >= l.steps)
                {
                    fail(Error::Budget, "record traversal budget");
                }
                ++out.steps;
            }

            std::uint32_t record_tag(Pointer p)
            {
                auto& o = object(p);
                if (p.index || !o.type_tag
                    || !std::holds_alternative<RecordCells>(o.cells))
                {
                    fail(Error::Type, "record type tag unavailable");
                }
                return o.type_tag;
            }

            Pointer record_root(Pointer p)
            {
                for (;;)
                {
                    record_step();
                    record_tag(p);
                    auto& o = object(p);
                    if (!o.base_subobject)
                    {
                        return {identity, p.object, 0, o.generation};
                    }
                    p = {
                        identity,
                        o.parent,
                        0,
                        objects[o.parent - 1].generation
                    };
                }
            }

            // Own a canonical virtual base once, without adding a fictitious
            // direct inheritance edge or changing the logical record arity.
            void own_virtual_base(Pointer root, Pointer base)
            {
                auto& r = object(root);
                auto& b = object(base);
                record_tag(root);
                record_tag(base);
                auto& cells = std::get<RecordCells>(r.cells);
                if (root.object >= base.object || r.base_subobject || b.parent
                    || r.heap || b.heap || r.frame != frames.back().serial
                    || b.frame != r.frame || r.type_tag == b.type_tag
                    || !std::get<RecordCells>(b.cells).virtual_bases.empty())
                {
                    fail(Error::InvalidPointer, "invalid virtual base owner");
                }
                for (auto id : cells.virtual_bases)
                {
                    record_step();
                    if (objects[id - 1].type_tag == b.type_tag)
                    {
                        fail(
                            Error::InvalidPointer,
                            "duplicate canonical virtual base type"
                        );
                    }
                }
                if (live >= l.cells || total >= l.total_cells)
                {
                    fail(Error::Budget, "virtual base ownership budget");
                }
                cells.virtual_bases.push_back(base.object);
                b.parent         = root.object;
                b.base_subobject = true;
                b.virtual_base   = true;
                ++live;
                ++total;
                out.peak_cells = std::max(out.peak_cells, live);
            }

            // All projection edges stay inside the same complete object. The
            // target must already be canonical, and the logical DAG acyclic.
            void link_virtual_base(
                Pointer       parent,
                Pointer       base,
                std::uint32_t slot
            )
            {
                auto& p = object(parent);
                auto& b = object(base);
                record_tag(parent);
                record_tag(base);
                auto& cells = std::get<RecordCells>(p.cells);
                if (!b.virtual_base || p.heap || b.heap
                    || p.frame != frames.back().serial || b.frame != p.frame
                    || slot >= cells.children.size() || cells.children[slot]
                    || record_root(parent) != record_root(base))
                {
                    fail(
                        Error::InvalidPointer,
                        "invalid shared virtual base projection"
                    );
                }
                for (auto id : cells.children)
                {
                    record_step();
                    if (id == base.object)
                    {
                        fail(
                            Error::InvalidPointer,
                            "duplicate direct virtual projection"
                        );
                    }
                }
                std::vector<std::uint32_t>        pending{base.object};
                std::unordered_set<std::uint32_t> seen{base.object};
                while (!pending.empty())
                {
                    record_step();
                    auto id = pending.back();
                    pending.pop_back();
                    if (id == parent.object)
                    {
                        fail(
                            Error::InvalidPointer,
                            "cyclic virtual base projection"
                        );
                    }
                    auto& node = object({identity, id, 0});
                    for (auto child :
                         std::get<RecordCells>(node.cells).children)
                    {
                        record_step();
                        if (child && objects[child - 1].base_subobject
                            && seen.insert(child).second)
                        {
                            pending.push_back(child);
                        }
                    }
                }
                cells.children[slot] = base.object;
            }

            Pointer record_cast(Pointer p, std::uint32_t tag, bool reference)
            {
                if (!p.object)
                {
                    if (p != Pointer{} || reference)
                    {
                        fail(Error::InvalidPointer, "null record cast");
                    }
                    return {};
                }
                auto  root = record_root(p);
                auto& roots =
                    std::get<RecordCells>(object(root).cells).virtual_bases;
                if (roots.empty())
                {
                    // Fast path for the existing ownership tree.
                    Pointer enclosing{};
                    auto    x = p;
                    for (;;)
                    {
                        record_step();
                        if (record_tag(x) == tag)
                        {
                            enclosing = x;
                        }
                        if (x.object == root.object)
                        {
                            break;
                        }
                        auto par = object(x).parent;
                        x = {identity, par, 0, objects[par - 1].generation};
                    }
                    std::vector<Pointer> pending{root};
                    Pointer              found{};
                    bool                 ambiguous = false;
                    while (!pending.empty())
                    {
                        record_step();
                        auto q = pending.back();
                        pending.pop_back();
                        auto& o = object(q);
                        if (record_tag(q) == tag)
                        {
                            if (found.object)
                            {
                                ambiguous = true;
                            }
                            found = q;
                        }
                        auto& r = std::get<RecordCells>(o.cells);
                        for (auto id : r.children)
                        {
                            record_step();
                            if (!id)
                            {
                                fail(
                                    Error::InvalidPointer,
                                    "incomplete record cast"
                                );
                            }
                            if (objects[id - 1].base_subobject)
                            {
                                pending.push_back(
                                    {identity,
                                     id,
                                     0,
                                     objects[id - 1].generation}
                                );
                            }
                        }
                    }
                    if (enclosing.object)
                    {
                        found = enclosing;
                    }
                    else if (ambiguous)
                    {
                        found = {};
                    }
                    if (!found.object && reference)
                    {
                        fail(
                            Error::Unsupported,
                            "failed reference dynamic_cast requires typed "
                            "bad_cast"
                        );
                    }
                    return found;
                }
                // A virtual base is reachable through multiple logical paths,
                // but is counted once by identity. Reverse edges find all
                // target objects containing this exact source occurrence.
                std::unordered_map<std::uint32_t, std::vector<std::uint32_t>>
                    parents;
                parents.try_emplace(root.object);
                std::vector<std::uint32_t> pending{root.object};
                std::uint32_t              unique    = 0;
                bool                       ambiguous = false;
                while (!pending.empty())
                {
                    record_step();
                    auto id = pending.back();
                    pending.pop_back();
                    auto  q = Pointer{identity, id, 0};
                    auto& o = object(q);
                    if (record_tag(q) == tag)
                    {
                        if (unique)
                        {
                            ambiguous = true;
                        }
                        unique = id;
                    }
                    for (auto child : std::get<RecordCells>(o.cells).children)
                    {
                        record_step();
                        if (!child)
                        {
                            fail(
                                Error::InvalidPointer,
                                "incomplete record cast"
                            );
                        }
                        if (!objects[child - 1].base_subobject)
                        {
                            continue;
                        }
                        auto [it, inserted] = parents.try_emplace(child);
                        it->second.push_back(id);
                        if (inserted)
                        {
                            pending.push_back(child);
                        }
                    }
                }
                for (auto id : roots)
                {
                    record_step();
                    if (!parents.contains(id))
                    {
                        fail(
                            Error::InvalidPointer,
                            "unlinked canonical virtual base"
                        );
                    }
                }
                if (!parents.contains(p.object))
                {
                    fail(
                        Error::InvalidPointer,
                        "cast source not reachable in complete object"
                    );
                }
                std::uint32_t                     containing = 0;
                bool                              multiple   = false;
                std::unordered_set<std::uint32_t> visited{p.object};
                pending.push_back(p.object);
                while (!pending.empty())
                {
                    record_step();
                    auto id = pending.back();
                    pending.pop_back();
                    if (objects[id - 1].type_tag == tag)
                    {
                        if (containing)
                        {
                            multiple = true;
                        }
                        containing = id;
                    }
                    for (auto parent : parents.at(id))
                    {
                        record_step();
                        if (visited.insert(parent).second)
                        {
                            pending.push_back(parent);
                        }
                    }
                }
                auto target = containing && !multiple ? containing
                              : !ambiguous            ? unique
                                                      : 0u;
                if (!target && reference)
                {
                    fail(
                        Error::Unsupported,
                        "failed reference dynamic_cast requires typed bad_cast"
                    );
                }
                return target
                           ? Pointer{identity, target, 0, objects[target - 1].generation}
                           : Pointer{};
            }

            std::uint32_t complete_storage_root(std::uint32_t id)
            {
                while (objects[id - 1].parent)
                {
                    record_step();
                    id = objects[id - 1].parent;
                }
                return id;
            }

            bool ancestor(std::uint32_t a, std::uint32_t b)
            {
                while (b)
                {
                    if (out.steps >= l.steps)
                    {
                        fail(Error::Budget, "object ancestry budget");
                    }
                    ++out.steps;
                    if (a == b)
                    {
                        return true;
                    }
                    b = objects[b - 1].parent;
                }
                return false;
            }

            void check_record(Pointer p, std::uint32_t arity)
            {
                auto& o = record_object(p);
                auto  r = std::get_if<RecordCells>(&o.cells);
                if (!r || r->children.size() != arity)
                {
                    fail(Error::Type, "record projection shape mismatch");
                }
            }

            void pop()
            {
                auto& f = frames.back();
                for (auto i = f.locals.rbegin(); i != f.locals.rend(); ++i)
                {
                    drop(*i);
                }
                for (auto& c : f.cleanups)
                {
                    cleanup_args -= c.args.size();
                }
                registers -= f.registers.size();
                handler_count -= f.handlers.size();
                frames.pop_back();
            }

            // Capture argument identities at registration, never register
            // numbers. A constructor's completed delegate is borrowed until it
            // returns.
            void erase_cleanup(Frame& f, std::uint32_t root, bool trivial_only)
            {
                auto found = f.cleanup_index.find(root);
                if (found == f.cleanup_index.end())
                {
                    return;
                }
                auto it = found->second;
                if (trivial_only && it->function != invalid)
                {
                    fail(
                        Error::InvalidBytecode,
                        "lifetime ended with armed destructor"
                    );
                }
                cleanup_args -= it->args.size();
                f.cleanups.erase(it);
                f.cleanup_index.erase(found);
            }

            void mark_lifetime(Pointer p)
            {
                auto& f = frames.back();
                auto& o = object(p, true);
                if (p.index || o.heap || o.frame != f.serial)
                {
                    fail(
                        Error::InvalidPointer,
                        "lifetime mark requires local object base"
                    );
                }
                erase_cleanup(f, p.object, true);
                if (cleanup_sequence
                    == std::numeric_limits<std::uint64_t>::max())
                {
                    fail(Error::Budget, "cleanup sequence budget");
                }
                f.cleanups.push_back(
                    {invalid, p.object, ++cleanup_sequence, false, {}}
                );
                f.cleanup_index.emplace(p.object, std::prev(f.cleanups.end()));
            }

            void arm(
                std::uint32_t          fn,
                std::span<Value const> args,
                bool                   borrowed
            )
            {
                auto& f = frames.back();
                auto  p = pointer(args.front());
                auto& o = object(p);
                if (p.index || o.heap
                    || !std::holds_alternative<RecordCells>(o.cells)
                    || (borrowed ? (o.frame == f.serial)
                                 : (o.frame != f.serial)))
                {
                    fail(Error::InvalidPointer, "invalid cleanup owner");
                }
                if (auto it = f.cleanup_index.find(p.object);
                    it != f.cleanup_index.end()
                    && it->second->function != invalid)
                {
                    fail(
                        Error::InvalidBytecode,
                        "duplicate cleanup registration"
                    );
                }
                if (args.size() > l.cells - cleanup_args
                    || cleanup_sequence
                           == std::numeric_limits<std::uint64_t>::max())
                {
                    fail(Error::Budget, "cleanup argument budget");
                }
                for (auto& v : args)
                {
                    auto q = pointer(v);
                    object(q);
                    if (q.index || !ancestor(p.object, q.object))
                    {
                        fail(
                            Error::InvalidPointer,
                            "cleanup argument outside object"
                        );
                    }
                }
                for (auto& v : args)
                {
                    erase_cleanup(f, pointer(v).object, true);
                }
                f.cleanups.push_back(
                    {fn,
                     p.object,
                     ++cleanup_sequence,
                     borrowed,
                     {args.begin(), args.end()}}
                );
                f.cleanup_index.emplace(p.object, std::prev(f.cleanups.end()));
                cleanup_args += args.size();
            }

            void disarm(Pointer p)
            {
                object(p);
                if (p.index)
                {
                    fail(Error::InvalidPointer, "cleanup requires object base");
                }
                auto& f     = frames.back();
                auto  found = f.cleanup_index.find(p.object);
                if (found == f.cleanup_index.end())
                {
                    fail(Error::InvalidBytecode, "cleanup not registered");
                }
                auto it = found->second;
                if (it->function == invalid)
                {
                    fail(
                        Error::InvalidBytecode,
                        "no destructor cleanup registered"
                    );
                }
                cleanup_args -= it->args.size();
                f.cleanups.erase(it);
                f.cleanup_index.erase(found);
            }

            // Iterative exception processing. A destructor executes as an
            // ordinary VM frame; the suspended unwind is resumed after it
            // returns.
            void unwind()
            {
                if (frames.empty())
                {
                    fail(Error::Uncaught, "uncaught evaluation exception");
                }
                auto& f = frames.back();
                if (f.handlers.empty()
                    && (f.noexcept_boundary || f.cleanup_root))
                {
                    fail(
                        Error::Uncaught,
                        "exception escaped noexcept or active cleanup"
                    );
                }
                auto mark =
                    f.handlers.empty() ? 0 : f.handlers.back().cleanup_mark;
                if (!f.cleanups.empty() && f.cleanups.back().sequence > mark)
                {
                    auto action = std::move(f.cleanups.back());
                    f.cleanup_index.erase(action.root);
                    f.cleanups.pop_back();
                    cleanup_args -= action.args.size();
                    if (action.function == invalid)
                    {
                        drop(action.root);
                        return;
                    }
                    object(Pointer{identity, action.root, 0});
                    push(action.function, action.args, 0);
                    frames.back().cleanup_root  = action.root;
                    exceptions.back().suspended = true;
                    return;
                }
                if (f.handlers.empty())
                {
                    pop();
                    return;
                }
                auto handler = f.handlers.back();
                f.handlers.pop_back();
                --handler_count;
                while (f.locals.size() > handler.locals)
                {
                    drop(f.locals.back());
                    f.locals.pop_back();
                }
                f.registers[handler.dst] = exceptions.back().value;
                f.pc                     = handler.pc;
                exceptions.pop_back();
            }

            void push(
                std::uint32_t          id,
                std::span<Value const> args,
                std::uint32_t          dst
            )
            {
                auto& fn = program.function(id);
                if (!fn.constant)
                {
                    fail(Error::NonConstant, "call to non-constexpr function");
                }
                if (args.size() != fn.parameters)
                {
                    fail(Error::InvalidBytecode, "call arity");
                }
                if (frames.size() >= l.depth
                    || fn.registers > l.registers - registers)
                {
                    fail(Error::Budget, "call/register budget");
                }
                Frame f{
                    id,
                    0,
                    dst,
                    ++frame_serial,
                    std::vector<Value>(fn.registers)
                };
                for (std::size_t i = 0; i < args.size(); ++i)
                {
                    f.registers[i] = initialized(args[i]);
                }
                frames.push_back(std::move(f));
                registers += fn.registers;
                out.peak_frames = std::max(out.peak_frames, frames.size());
            }

            // A string literal belongs to the evaluation, not the executing
            // frame. Site-keyed identity and immutable cells survive returns
            // and unwind.
            Pointer static_string(Instruction const& i, Frame& f)
            {
                auto key   = std::pair{f.function, f.pc - 1};
                auto count = i.aux;
                if (count > l.steps - out.steps)
                {
                    fail(Error::Budget, "static string work budget");
                }
                out.steps += count;
                auto units =
                    std::span<Value const>(f.registers).subspan(i.a, count);
                for (auto& v : units)
                {
                    if (integer(v).format != i.format)
                    {
                        fail(Error::Type, "static string code unit format");
                    }
                }
                if (integer(units.back()).bits)
                {
                    fail(
                        Error::InvalidBytecode,
                        "string literal lacks terminator"
                    );
                }
                if (auto found = literals.find(key); found != literals.end())
                {
                    auto& o = objects.at(found->second - 1);
                    for (std::size_t j = 0; j < units.size(); ++j)
                    {
                        if (o.load(j) != units[j])
                        {
                            fail(
                                Error::InvalidBytecode,
                                "inconsistent static string site"
                            );
                        }
                    }
                    return {identity, found->second, 0, o.generation};
                }
                if (i.format.width == 8 && count >= 1)
                {
                    std::string s;
                    s.reserve(count - 1);
                    for (std::size_t j = 0; j + 1 < count; ++j)
                    {
                        s.push_back(char(integer(units[j]).bits & 0xff));
                    }
                    if (auto it =
                            string_pool.find(std::pair{std::uint8_t(8), s});
                        it != string_pool.end())
                    {
                        auto& o = objects.at(it->second - 1);
                        literals.emplace(key, it->second);
                        return {identity, it->second, 0, o.generation};
                    }
                    if (objects.size() >= l.objects || count > l.cells - live
                        || count > l.total_cells - total)
                    {
                        fail(Error::Budget, "static string allocation budget");
                    }
                    Object o{i.format, true, false, 0};
                    o.is_global = true;
                    auto& cells = o.cells.emplace<IntegerCells>(count);
                    for (std::size_t j = 0; j < units.size(); ++j)
                    {
                        cells[j] = integer(units[j]);
                    }
                    o.readonly = true;
                    auto id    = std::uint32_t(objects.size() + 1);
                    auto gen   = o.generation;
                    objects.push_back(std::move(o));
                    literals.emplace(key, id);
                    string_pool.emplace(
                        std::pair{std::uint8_t(8), std::move(s)},
                        id
                    );
                    live += count;
                    total += count;
                    out.peak_cells = std::max(out.peak_cells, live);
                    return {identity, id, 0, gen};
                }
                if (objects.size() >= l.objects || count > l.cells - live
                    || count > l.total_cells - total)
                {
                    fail(Error::Budget, "static string allocation budget");
                }
                Object o{i.format, true, false, 0};
                o.is_global = true;
                auto& cells = o.cells.emplace<IntegerCells>(count);
                for (std::size_t j = 0; j < units.size(); ++j)
                {
                    cells[j] = integer(units[j]);
                }
                o.readonly = true;
                auto id    = std::uint32_t(objects.size() + 1);
                auto gen   = o.generation;
                objects.push_back(std::move(o));
                literals.emplace(key, id);
                live += count;
                total += count;
                out.peak_cells = std::max(out.peak_cells, live);
                return {identity, id, 0, gen};
            }

            Pointer allocate(
                Integer   n,
                IntFormat fmt,
                bool      heap,
                unsigned  pointer_elements = 0,
                unsigned  float_width      = 0
            )
            {
                if (n.negative())
                {
                    fail(Error::Bounds, "negative allocation count");
                }
                auto size = n.bits;
                if (!heap && !size)
                {
                    fail(Error::Bounds, "zero local object count");
                }
                if (objects.size() >= l.objects || size > l.cells - live
                    || size > l.total_cells - total)
                {
                    fail(Error::Budget, "object allocation budget");
                }
                auto&  f  = frames.back();
                auto   id = std::uint32_t(objects.size() + 1);
                Object o{fmt, true, heap, f.serial};
                if (float_width)
                {
                    o.float_width = std::uint8_t(float_width);
                    o.cells.emplace<FloatingCells>(std::size_t(size));
                }
                else if (pointer_elements == 2)
                {
                    o.cells.emplace<MetaCells>(std::size_t(size));
                }
                else if (pointer_elements)
                {
                    o.cells.emplace<PointerCells>(std::size_t(size));
                }
                else
                {
                    o.cells.emplace<IntegerCells>(std::size_t(size));
                }
                auto gen = o.generation;
                objects.push_back(std::move(o));
                if (!heap)
                {
                    try
                    {
                        f.locals.push_back(id);
                    }
                    catch (...)
                    {
                        objects.pop_back();
                        throw;
                    }
                }
                else
                {
                    ++heap_live;
                }
                live += std::size_t(size);
                total += size;
                out.peak_cells = std::max(out.peak_cells, live);
                return {identity, id, 0, gen};
            }

            void execute(std::uint32_t entry, std::span<Value const> args)
            {
                if (program.size() > l.functions
                    || program.instruction_count() > l.instructions)
                {
                    fail(Error::Budget, "program budget");
                }
                for (auto& v : args)
                {
                    if (auto p = std::get_if<Pointer>(&v); p && *p != Pointer{})
                    {
                        fail(
                            Error::InvalidPointer,
                            "foreign VM argument pointer"
                        );
                    }
                    if (auto x = std::get_if<Integer>(&v); x && !x->valid())
                    {
                        fail(Error::Type, "noncanonical argument");
                    }
                    if (auto x = std::get_if<Floating>(&v); x && !x->valid())
                    {
                        fail(Error::Type, "noncanonical floating argument");
                    }
                    if (auto x = std::get_if<MetaValue>(&v); x && !x->valid())
                    {
                        fail(Error::Type, "noncanonical reflection argument");
                    }
                }
                push(entry, args, 0);
                for (;;)
                {
                    if (stop.stop_requested())
                    {
                        fail(Error::Cancelled, "constant evaluation cancelled");
                    }
                    if (out.steps >= l.steps)
                    {
                        fail(Error::Budget, "instruction budget");
                    }
                    ++out.steps;
                    if (!exceptions.empty() && !exceptions.back().suspended)
                    {
                        unwind();
                        continue;
                    }
                    auto& f  = frames.back();
                    auto& fn = program.function(f.function);
                    if (f.pc >= fn.code.size())
                    {
                        fail(Error::InvalidBytecode, "fell off function");
                    }
                    auto  i = fn.code[f.pc++];
                    auto& r = f.registers;
                    switch (i.op)
                    {
                        case Op::MetaQuery:
                        {
                            auto m = std::get_if<MetaValue>(&r[i.a]);
                            if (!m || !m->valid())
                            {
                                fail(
                                    Error::Type,
                                    "meta query requires valid reflection"
                                );
                            }
                            if (!queries)
                            {
                                fail(
                                    Error::Unsupported,
                                    "meta query requires semantic context"
                                );
                            }
                            auto q      = MetaQuery(i.aux);
                            auto result = queries->query(q, *m);
                            if (meta_result(q))
                            {
                                auto v = std::get_if<MetaValue>(&result);
                                if (!v || !v->valid() || v->owner != m->owner)
                                {
                                    fail(
                                        Error::Type,
                                        "invalid meta query result"
                                    );
                                }
                            }
                            else if (meta_size_result(q))
                            {
                                auto v = std::get_if<Integer>(&result);
                                if (!v || !v->valid() || v->format.boolean
                                    || v->format.sign || v->format.width != 64)
                                {
                                    fail(
                                        Error::Type,
                                        "invalid meta size result"
                                    );
                                }
                            }
                            else
                            {
                                auto v = std::get_if<Integer>(&result);
                                if (!v || !v->valid() || !v->format.boolean)
                                {
                                    fail(
                                        Error::Type,
                                        "invalid meta predicate result"
                                    );
                                }
                            }
                            r[i.dst] = std::move(result);
                            break;
                        }
                        case Op::MetaConst:
                            r[i.dst] = MetaValue{i.immediate, i.aux};
                            break;
                        case Op::Const:
                            r[i.dst] = Integer::make(i.format, i.immediate);
                            break;
                        case Op::IsConsteval:
                            r[i.dst] = Integer::truth(true);
                            break;
                        case Op::VAStart:
                            fail(
                                Error::NonConstant,
                                "variadic argument access is not a constant "
                                "expression"
                            );
                            break;
                        case Op::WithinLifetime:
                        {
                            bool alive = false;
                            if (auto p = std::get_if<Pointer>(&r[i.a]);
                                p && p->evaluation == identity && p->object
                                && p->object <= objects.size())
                            {
                                auto& o = objects[p->object - 1];
                                alive   = o.live
                                          && (!p->generation
                                              || p->generation == o.generation)
                                          && p->index < o.size()
                                          && (o.ended.empty() || !o.ended[p->index]);
                                if (alive && o.parent
                                    && o.parent <= objects.size())
                                {
                                    auto& par = objects[o.parent - 1];
                                    if (par.is_union)
                                    {
                                        if (auto rc = std::get_if<RecordCells>(
                                                &par.cells
                                            ))
                                        {
                                            alive =
                                                par.active_member
                                                    < rc->children.size()
                                                && rc->children
                                                           [par.active_member]
                                                       == p->object;
                                        }
                                    }
                                }
                            }
                            r[i.dst] = Integer::truth(alive);
                            break;
                        }
                        case Op::Null:
                            r[i.dst] = Pointer{};
                            break;
                        case Op::Reset:
                            r[i.dst] = std::monostate{};
                            break;
                        case Op::Move:
                            r[i.dst] = initialized(r[i.a]);
                            break;
                        case Op::FloatConst:
                            r[i.dst] =
                                Floating{std::uint8_t(i.aux), i.immediate};
                            break;
                        case Op::BitCast:
                            if (i.aux)
                            {
                                auto const v = integer(r[i.a]);
                                if (v.format.width != i.aux)
                                    fail(Error::Type, "bit cast width mismatch");
                                r[i.dst] = Floating{std::uint8_t(i.aux), v.bits};
                            }
                            else
                            {
                                auto const* v = std::get_if<Floating>(&r[i.a]);
                                if (!v || v->width != i.format.width)
                                    fail(Error::Type, "invalid bit cast operand");
                                r[i.dst] = Integer::make(i.format, v->bits);
                            }
                            break;
                        case Op::FloatCast:
                            if (auto x = std::get_if<Floating>(&r[i.a]))
                            {
                                r[i.dst] = fp::cast(*x, i.aux);
                            }
                            else
                            {
                                r[i.dst] =
                                    fp::from_integer(integer(r[i.a]), i.aux);
                            }
                            break;
                        case Op::Cast:
                            if (auto x = std::get_if<Floating>(&r[i.a]))
                            {
                                r[i.dst] = fp::to_integer(*x, i.format);
                            }
                            else if (
                                auto p = std::get_if<Pointer>(&r[i.a]);
                                p && i.format.boolean
                            )
                            {
                                if (p->object)
                                {
                                    object(*p, true);
                                }
                                r[i.dst] = Integer::truth(p->object != 0);
                            }
                            else
                            {
                                r[i.dst] = integer(r[i.a]).cast(i.format);
                            }
                            break;
                        case Op::Neg:
                        {
                            if (auto v = std::get_if<Floating>(&r[i.a]))
                            {
                                auto x = *v;
                                if (!x.valid())
                                {
                                    fail(
                                        Error::Type,
                                        "invalid floating operand"
                                    );
                                }
                                x.bits ^= std::uint64_t{1} << (x.width - 1);
                                r[i.dst] = x;
                                break;
                            }
                            auto x = integer(r[i.a]);
                            if (x.format.boolean)
                            {
                                fail(
                                    Error::Type,
                                    "bool negation requires promotion"
                                );
                            }
                            if (x.format.sign
                                && x.bits
                                       == (std::uint64_t{1}
                                           << (x.format.width - 1)))
                            {
                                fail(Error::Overflow, "negation overflow");
                            }
                            r[i.dst] = Integer::make(x.format, 0 - x.bits);
                            break;
                        }
                        case Op::BitNot:
                        {
                            auto x = integer(r[i.a]);
                            if (x.format.boolean)
                            {
                                fail(
                                    Error::Type,
                                    "bool complement requires promotion"
                                );
                            }
                            r[i.dst] = Integer::make(x.format, ~x.bits);
                            break;
                        }
                        case Op::Not:
                            if (auto p = std::get_if<Pointer>(&r[i.a]);
                                p && p->object)
                            {
                                object(*p, true);
                            }
                            r[i.dst] = Integer::truth(!truth(r[i.a]));
                            break;
                        case Op::Eq:
                        case Op::Ne:
                        case Op::Lt:
                        case Op::Le:
                        case Op::Gt:
                        case Op::Ge:
                            if (std::holds_alternative<MetaValue>(r[i.a])
                                || std::holds_alternative<MetaValue>(r[i.b]))
                            {
                                auto a = std::get_if<MetaValue>(&r[i.a]),
                                     b = std::get_if<MetaValue>(&r[i.b]);
                                if (!a || !b || !a->valid() || !b->valid()
                                    || a->owner != b->owner)
                                {
                                    fail(
                                        Error::Type,
                                        "reflection comparison requires two "
                                        "values from one session"
                                    );
                                }
                                if (i.op != Op::Eq && i.op != Op::Ne)
                                {
                                    fail(
                                        Error::Type,
                                        "reflection ordering is not supported"
                                    );
                                }
                                r[i.dst] = Integer::truth(
                                    i.op == Op::Eq ? *a == *b : *a != *b
                                );
                                break;
                            }
                            if (std::holds_alternative<Pointer>(r[i.a])
                                || std::holds_alternative<Pointer>(r[i.b]))
                            {
                                auto a = pointer(r[i.a]), b = pointer(r[i.b]);
                                if (a.object)
                                {
                                    object(a, true);
                                }
                                if (b.object)
                                {
                                    object(b, true);
                                }
                                if (i.op != Op::Eq && i.op != Op::Ne)
                                {
                                    if (!a.object || !b.object
                                        || a.object != b.object)
                                    {
                                        fail(
                                            Error::Unsupported,
                                            "unspecified cross-object pointer "
                                            "ordering"
                                        );
                                    }
                                    r[i.dst] = Integer::truth(
                                        i.op == Op::Lt   ? a.index < b.index
                                        : i.op == Op::Le ? a.index <= b.index
                                        : i.op == Op::Gt ? a.index > b.index
                                                         : a.index >= b.index
                                    );
                                    break;
                                }
                                if (a.object != b.object && a.object && b.object
                                    && (objects[a.object - 1].parent
                                        || objects[b.object - 1].parent)
                                    && (ancestor(a.object, b.object)
                                        || ancestor(b.object, a.object)))
                                {
                                    fail(
                                        Error::Unsupported,
                                        "record/subobject address equality "
                                        "needs target layout"
                                    );
                                }
                                if (a.object != b.object && a.object && b.object
                                    && (objects[a.object - 1].base_subobject
                                        || objects[b.object - 1].base_subobject)
                                    && objects[a.object - 1].type_tag
                                           != objects[b.object - 1].type_tag
                                    && complete_storage_root(a.object)
                                           == complete_storage_root(b.object))
                                {
                                    fail(
                                        Error::Unsupported,
                                        "potentially overlapping base "
                                        "addresses require target layout"
                                    );
                                }
                                if (a.object != b.object && a.object && b.object
                                    && (a.index == objects[a.object - 1].size()
                                        || b.index
                                               == objects[b.object - 1].size()))
                                {
                                    fail(
                                        Error::Unsupported,
                                        "unspecified cross-object one-past "
                                        "comparison"
                                    );
                                }
                                r[i.dst] = Integer::truth(
                                    i.op == Op::Eq ? a == b : a != b
                                );
                                break;
                            }
                            [[fallthrough]];
                        case Op::Add:
                        case Op::Sub:
                        case Op::Mul:
                        case Op::Div:
                        case Op::Rem:
                        case Op::And:
                        case Op::Or:
                        case Op::Xor:
                        case Op::Shl:
                        case Op::Shr:
                            if (auto x = std::get_if<Floating>(&r[i.a]))
                            {
                                auto y = std::get_if<Floating>(&r[i.b]);
                                if (!y)
                                {
                                    fail(
                                        Error::Type,
                                        "floating binary requires lowered "
                                        "common type"
                                    );
                                }
                                r[i.dst] = floating_binary(i.op, *x, *y);
                            }
                            else
                            {
                                r[i.dst] = checked_binary(
                                    i.op,
                                    integer(r[i.a]),
                                    integer(r[i.b])
                                );
                            }
                            break;
                        case Op::Jump:
                            f.pc = i.aux;
                            break;
                        case Op::Branch:
                            if (auto p = std::get_if<Pointer>(&r[i.a]);
                                p && p->object)
                            {
                                object(*p, true);
                            }
                            f.pc = truth(r[i.a]) ? i.b : i.aux;
                            break;
                        case Op::Call:
                        {
                            auto arity = program.function(i.aux).parameters;
                            push(
                                i.aux,
                                std::span<Value const>(r).subspan(i.a, arity),
                                i.dst
                            );
                            break;
                        }
                        case Op::CallIndirect:
                            fail(
                                Error::NonConstant,
                                "indirect call requires runtime"
                            );
                        case Op::FuncAddr:
                            fail(
                                Error::NonConstant,
                                "function address requires runtime"
                            );
                        case Op::GlobalAddr:
                        {
                            auto id =
                                materialize_global(std::uint32_t(i.immediate));
                            r[i.dst] = Pointer{
                                identity,
                                id,
                                0,
                                objects[id - 1].generation
                            };
                            break;
                        }
                        case Op::Fence:
                        case Op::AtomicXchg:
                        case Op::AtomicXAdd:
                        case Op::AtomicCas:
                            fail(
                                Error::NonConstant,
                                "atomic/barrier operation requires runtime"
                            );
                        case Op::PtrCast:
                        {
                            if (i.aux == 1
                                && std::holds_alternative<Pointer>(r[i.a]))
                            {
                                r[i.dst] = r[i.a];
                                break;
                            }
                            if (i.aux == 4
                                && std::holds_alternative<Pointer>(r[i.a]))
                            {
                                auto p = pointer(r[i.a]);
                                if (!p.object)
                                {
                                    r[i.dst] = p;
                                    break;
                                }
                                auto&         o = object(p, true);
                                std::uint32_t actual =
                                    o.type_tag
                                        ? o.type_tag
                                        : (o.placement_type ? o.placement_type
                                                            : o.alloc_type);
                                if (actual == i.immediate)
                                {
                                    r[i.dst] = p;
                                    break;
                                }
                                fail(
                                    Error::Type,
                                    "constexpr cast from void* to mismatched "
                                    "pointee type"
                                );
                            }
                            fail(
                                Error::Unsupported,
                                "pointer/reinterpret cast requires runtime"
                            );
                        }
                        case Op::Return:
                        case Op::ReturnVoid:
                        {
                            auto v            = i.op == Op::ReturnVoid
                                                    ? Value{}
                                                    : initialized(r[i.a]);
                            auto dst          = f.destination;
                            auto cleanup_root = f.cleanup_root;
                            if (std::ranges::any_of(
                                    f.cleanups,
                                    [](auto& c)
                                    {
                                        return !c.borrowed
                                               && c.function != invalid;
                                    }
                                ))
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "return with armed local cleanup"
                                );
                            }
                            if (auto p = std::get_if<Pointer>(&v);
                                p && p->object)
                            {
                                auto& o = object(*p, true);
                                if (!o.heap && o.frame == f.serial)
                                {
                                    fail(
                                        Error::Lifetime,
                                        "return of pointer to local"
                                    );
                                }
                            }
                            pop();
                            if (cleanup_root)
                            {
                                if (i.op != Op::ReturnVoid || exceptions.empty()
                                    || !exceptions.back().suspended)
                                {
                                    fail(
                                        Error::InvalidBytecode,
                                        "invalid cleanup return"
                                    );
                                }
                                drop(cleanup_root);
                                exceptions.back().suspended = false;
                                break;
                            }
                            if (frames.empty())
                            {
                                if (heap_live)
                                {
                                    fail(
                                        Error::Leak,
                                        "allocation not deallocated during "
                                        "constant evaluation"
                                    );
                                }
                                if (auto p = std::get_if<Pointer>(&v);
                                    p && p->object
                                    && !objects[p->object - 1].is_global)
                                {
                                    fail(
                                        Error::Lifetime,
                                        "evaluation-local pointer escapes"
                                    );
                                }
                                out.status = Status::Valid;
                                out.value  = std::move(v);
                                return;
                            }
                            frames.back().registers[dst] = std::move(v);
                            break;
                        }
                        case Op::LocalRecord:
                            if ((i.immediate >> 32) != 0)
                            {
                                fail(
                                    Error::Unsupported,
                                    "constexpr local record array"
                                );
                            }
                            r[i.dst] = local_record(
                                i.aux,
                                std::uint32_t(i.immediate),
                                false
                            );
                            break;
                        case Op::LocalUnion:
                            if ((i.immediate >> 32) != 0)
                            {
                                fail(
                                    Error::Unsupported,
                                    "constexpr local union array"
                                );
                            }
                            r[i.dst] = local_record(
                                i.aux,
                                std::uint32_t(i.immediate),
                                true
                            );
                            break;
                        case Op::ActivateUnionMember:
                            r[i.dst] =
                                activate_union_member(pointer(r[i.a]), i.aux);
                            break;
                        case Op::Launder:
                            r[i.dst] = launder(pointer(r[i.a]));
                            break;
                        case Op::BumpGeneration:
                            r[i.dst] = bump_generation(pointer(r[i.a]));
                            break;
                        case Op::Attach:
                            attach(
                                pointer(r[i.a]),
                                pointer(r[i.b]),
                                i.aux,
                                i.immediate != 0
                            );
                            break;
                        case Op::OwnVirtualBase:
                            own_virtual_base(pointer(r[i.a]), pointer(r[i.b]));
                            break;
                        case Op::LinkVirtualBase:
                            link_virtual_base(
                                pointer(r[i.a]),
                                pointer(r[i.b]),
                                i.aux
                            );
                            break;
                        case Op::RecordRoot:
                            r[i.dst] = record_root(pointer(r[i.a]));
                            break;
                        case Op::RecordTag:
                            r[i.dst] = Integer::make(
                                {32, false, false},
                                record_tag(pointer(r[i.a]))
                            );
                            break;
                        case Op::RecordCast:
                            r[i.dst] = record_cast(
                                pointer(r[i.a]),
                                std::uint32_t(i.immediate),
                                i.b != 0
                            );
                            break;
                        case Op::Project:
                            r[i.dst] = project(pointer(r[i.a]), i.aux);
                            break;
                        case Op::CheckRecord:
                            check_record(pointer(r[i.a]), i.aux);
                            break;
                        case Op::Allocate:
                        case Op::Local:
                        case Op::LocalPointer:
                        case Op::LocalFloat:
                        {
                            if (i.op == Op::Local && i.aux == 1)
                            {
                                fail(
                                    Error::NonConstant,
                                    "local record array requires runtime"
                                );
                            }
                            auto count = integer(r[i.a]);
                            if (i.op == Op::Local && i.immediate
                                && (count.negative() || count.bits != 1))
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "tagged scalar local must have one cell"
                                );
                            }
                            auto p = allocate(
                                count,
                                i.format,
                                i.op == Op::Allocate,
                                i.op == Op::LocalPointer
                                    ? (i.aux == 2 ? 2u : 1u)
                                    : 0u,
                                i.op == Op::LocalFloat ? i.aux : 0u
                            );
                            objects.at(p.object - 1).alloc_type =
                                std::uint32_t(i.immediate);
                            if (i.op == Op::Local)
                            {
                                objects.at(p.object - 1).placement_type =
                                    std::uint32_t(i.immediate);
                            }
                            r[i.dst] = p;
                            break;
                        }
                        case Op::ReplaceIntegral:
                        {
                            auto  p     = pointer(r[i.a]);
                            auto& o     = object(p);
                            auto  cells = std::get_if<IntegerCells>(&o.cells);
                            bool valid_local = !o.heap && o.placement_type != 0;
                            bool valid_heap =
                                o.heap && o.heap_form == 1 && o.heap_type != 0;
                            if (p.index || o.parent || o.readonly || !cells
                                || cells->size() != 1
                                || (!valid_local && !valid_heap))
                            {
                                fail(
                                    Error::Unsupported,
                                    "placement replacement outside complete "
                                    "mutable scalar subset"
                                );
                            }
                            bool matching_type =
                                valid_local ? o.placement_type == i.immediate
                                            : o.heap_type == i.immediate;
                            if (!matching_type || o.replacing
                                || o.format != i.format)
                            {
                                fail(
                                    Error::Lifetime,
                                    "placement replacement requires a matching "
                                    "live scalar"
                                );
                            }
                            o.ended.clear();
                            (*cells)[0].reset();
                            o.replacing = true;
                            r[i.dst] =
                                Pointer{identity, p.object, 0, o.generation};
                            break;
                        }
                        case Op::FinishReplaceIntegral:
                        {
                            auto  p = pointer(r[i.a]);
                            auto& o = object(p);
                            bool  valid_type =
                                (!o.heap && o.placement_type == i.immediate)
                                || (o.heap && o.heap_form == 1
                                    && o.heap_type == i.immediate);
                            if (p.index || !o.replacing || !valid_type
                                || o.format != i.format)
                            {
                                fail(
                                    Error::Lifetime,
                                    "placement initialization without matching "
                                    "replacement"
                                );
                            }
                            if (i.aux)
                            {
                                auto value = integer(r[i.b]);
                                if (value.format != i.format)
                                {
                                    fail(
                                        Error::Type,
                                        "placement initializer format mismatch"
                                    );
                                }
                                o.replacing = false;
                                o.store(0, value);
                            }
                            else
                            {
                                o.replacing = false;
                            }
                            break;
                        }
                        case Op::Load:
                        {
                            auto p     = pointer(r[i.a]);
                            auto value = object(p).load(std::size_t(p.index));
                            r[i.dst]   = value;
                            break;
                        }
                        case Op::StaticString:
                        {
                            auto p   = static_string(i, f);
                            r[i.dst] = p;
                            break;
                        }
                        case Op::Store:
                        {
                            auto p = pointer(r[i.a]);
                            auto v = initialized(r[i.b]);
                            if (auto q = std::get_if<Pointer>(&v))
                            {
                                if (q->object)
                                {
                                    object(*q, true);
                                }
                                else if (*q != Pointer{})
                                {
                                    fail(
                                        Error::InvalidPointer,
                                        "noncanonical null pointer"
                                    );
                                }
                            }
                            object(p).store(std::size_t(p.index), v);
                            break;
                        }
                        case Op::Offset:
                        case Op::OffsetBack:
                        {
                            auto  p   = pointer(r[i.a]);
                            auto  n   = integer(r[i.b]);
                            auto& o   = object(p, true);
                            auto  mag = n.magnitude();
                            if (n.negative() != (i.op == Op::OffsetBack))
                            {
                                if (mag > p.index)
                                {
                                    fail(
                                        Error::Bounds,
                                        "negative pointer offset"
                                    );
                                }
                                p.index -= mag;
                            }
                            else
                            {
                                if (mag > o.size() - p.index)
                                {
                                    fail(
                                        Error::Bounds,
                                        "pointer offset past end"
                                    );
                                }
                                p.index += mag;
                            }
                            r[i.dst] = p;
                            break;
                        }
                        case Op::PointerDiff:
                        {
                            auto a = pointer(r[i.a]), b = pointer(r[i.b]);
                            object(a, true);
                            object(b, true);
                            if (a.object != b.object)
                            {
                                fail(
                                    Error::InvalidPointer,
                                    "subtraction of unrelated pointers"
                                );
                            }
                            bool negative = a.index < b.index;
                            auto mag      = negative ? b.index - a.index
                                                     : a.index - b.index;
                            auto cap = std::uint64_t{1} << (i.format.width - 1);
                            if (mag > cap - (!negative))
                            {
                                fail(
                                    Error::Overflow,
                                    "pointer difference overflow"
                                );
                            }
                            r[i.dst] = Integer::make(
                                i.format,
                                negative ? 0 - mag : mag
                            );
                            break;
                        }
                        case Op::NewIntegral:
                        {
                            auto count = integer(r[i.a]);
                            if (i.aux == 1
                                && (count.negative() || count.bits != 1))
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "scalar new requires one cell"
                                );
                            }
                            auto  p     = allocate(count, i.format, true);
                            auto& o     = objects.at(p.object - 1);
                            o.heap_type = std::uint32_t(i.immediate);
                            o.heap_form = std::uint8_t(i.aux);
                            r[i.dst]    = p;
                            break;
                        }
                        case Op::DeleteIntegral:
                        {
                            auto p = pointer(r[i.a]);
                            if (!p.object)
                            {
                                break;
                            }
                            auto& o = object(p, true);
                            if (p.index || !o.heap || o.heap_form != i.aux
                                || o.heap_type != i.immediate)
                            {
                                fail(
                                    Error::InvalidPointer,
                                    "delete type/form or allocation provenance "
                                    "mismatch"
                                );
                            }
                            drop(p.object);
                            break;
                        }
                        case Op::Destroy:
                        {
                            auto p = pointer(r[i.a]);
                            if (!p.object)
                            {
                                break;
                            }
                            auto& o = object(p, true);
                            if (p.index || !o.heap || o.heap_form)
                            {
                                fail(
                                    Error::InvalidPointer,
                                    "raw delete requires raw heap base"
                                );
                            }
                            drop(p.object);
                            break;
                        }
                        case Op::EndLifetime:
                        {
                            auto p = pointer(r[i.a]);
                            // A pseudo-destructor ends one element's lifetime
                            // without releasing the enclosing storage.
                            if (i.aux == 1)
                            {
                                auto& o = object(p);
                                if (o.is_global || std::holds_alternative<RecordCells>(o.cells))
                                    fail(Error::Lifetime, "invalid scalar destruction");
                                if (o.ended.empty())
                                    o.ended.resize(o.size());
                                if (o.ended[p.index])
                                    fail(Error::Lifetime, "repeated scalar destruction");
                                o.ended[p.index] = true;
                                break;
                            }
                            if (p.evaluation != identity || !p.object
                                || p.object > objects.size())
                            {
                                fail(
                                    Error::InvalidPointer,
                                    "foreign or null pointer"
                                );
                            }
                            auto& o = objects[p.object - 1];
                            if (!o.live)
                            {
                                fail(Error::Lifetime, "use after lifetime");
                            }
                            if (p.index || o.heap || o.frame != f.serial)
                            {
                                fail(
                                    Error::InvalidPointer,
                                    "end lifetime requires local base in "
                                    "current frame"
                                );
                            }
                            erase_cleanup(f, p.object, true);
                            drop(p.object);
                            break;
                        }
                        case Op::BeginTry:
                            if (handler_count >= l.handlers)
                            {
                                fail(Error::Budget, "exception handler budget");
                            }
                            f.handlers.push_back(
                                {i.aux,
                                 i.dst,
                                 f.locals.size(),
                                 cleanup_sequence}
                            );
                            ++handler_count;
                            break;
                        case Op::EndTry:
                            if (f.handlers.empty())
                            {
                                fail(
                                    Error::InvalidBytecode,
                                    "unmatched EndTry"
                                );
                            }
                            f.handlers.pop_back();
                            --handler_count;
                            break;
                        case Op::Throw:
                            if (exceptions.size() >= l.depth)
                            {
                                fail(Error::Budget, "nested exception budget");
                            }
                            exceptions.push_back({initialized(r[i.a])});
                            break;
                        case Op::ArmCleanup:
                            arm(i.aux,
                                std::span<Value const>(r).subspan(
                                    i.a,
                                    program.function(i.aux).parameters
                                ),
                                i.b != 0);
                            break;
                        case Op::DisarmCleanup:
                            disarm(pointer(r[i.a]));
                            break;
                        case Op::NoexceptBoundary:
                            f.noexcept_boundary = true;
                            break;
                        case Op::MarkLifetime:
                            mark_lifetime(pointer(r[i.a]));
                            break;
                        case Op::NonConstant:
                            fail(
                                Error::NonConstant,
                                "runtime-only operation in constant evaluation"
                            );
                        case Op::Unsupported:
                            fail(
                                Error::Unsupported,
                                "unsupported constant evaluation operation"
                            );
                        case Op::Assert:
                            if (auto p = std::get_if<Pointer>(&r[i.a]);
                                p && p->object)
                            {
                                object(*p, true);
                            }
                            if (!truth(r[i.a]))
                            {
                                fail(
                                    Error::NonConstant,
                                    "constant assertion false"
                                );
                            }
                            break;
                        default:
                            fail(Error::InvalidBytecode, "unreachable opcode");
                    }
                }
            }
        };

      public:

        explicit Machine(Limits l = {})
            : limits_(l)
        {
            l.validate();
        }

        [[nodiscard]] Evaluation evaluate(
            Program const&         p,
            std::uint32_t          entry   = 0,
            std::span<Value const> args    = {},
            std::stop_token        stop    = {},
            MetaQueries*           queries = nullptr,
            ResourceQuota*         quota   = nullptr
        ) const
        {
            Run r{p, limits_, stop, queries, quota};
            try
            {
                QuotaGuard guard(quota);
                r.execute(entry, args);
                if (quota)
                {
                    quota->charge_steps(r.out.steps);
                }
            }
            catch (Failure const& f)
            {
                if (quota && r.out.steps && f.code() != Error::Budget)
                {
                    try
                    {
                        quota->charge_steps(r.out.steps);
                    }
                    catch (...)
                    {}
                }
                r.out.error = f.code();
                r.out.status =
                    f.code() == Error::Budget || f.code() == Error::Cancelled
                        ? Status::Limit
                    : f.code() == Error::Unsupported ? Status::Unsupported
                                                     : Status::Invalid;
                r.out.message = f.what();
                for (auto i = r.frames.rbegin();
                     i != r.frames.rend() && r.out.trace.size() < limits_.trace;
                     ++i)
                {
                    r.out.trace.push_back({i->function, i->pc ? i->pc - 1 : 0});
                }
            }
            return std::move(r.out);
        }
    };
}  // namespace light::sema::vm
