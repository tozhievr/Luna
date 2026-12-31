export module light.driver.lower;

import std;
export import light.sema;
export import light.cg;
import light.sema.abi;
import light.npabi;
import light.npabi.emit;

export namespace light::driver
{
    namespace cg   = light::codegen;
    namespace sema = light::sema;
    namespace vm   = light::sema::vm;
    namespace nabi = light::sema::abi;
    namespace ne   = light::npabi::emit;

    struct LoweringStats
    {
        std::size_t              functions_lowered  = 0;
        std::size_t              functions_declared = 0;
        std::size_t              vm_instructions    = 0;
        std::size_t              mir_instructions   = 0;
        std::vector<std::string> dllexport_symbols;
        std::vector<std::string> dllimport_symbols;
    };

    namespace detail
    {
        [[nodiscard]] constexpr cg::Type mir_type_for_format(
            sema::IntFormat fmt
        ) noexcept
        {
            if (fmt.boolean || fmt.width <= 8)
            {
                return cg::Type::I8;
            }
            if (fmt.width <= 16)
            {
                return cg::Type::I16;
            }
            if (fmt.width <= 32)
            {
                return cg::Type::I32;
            }
            return cg::Type::I64;
        }

        [[nodiscard]] inline cg::Type mir_type_for_sema(
            sema::Types const& types,
            sema::TypeId       tid
        )
        {
            if (!tid)
            {
                return cg::Type::I64;
            }
            auto const& t = types.get(tid);
            if (t.kind == sema::TypeKind::Builtin)
            {
                switch (t.builtin)
                {
                    case sema::Builtin::Void:
                        return cg::Type::Void;
                    case sema::Builtin::Float:
                        return cg::Type::F32;
                    case sema::Builtin::Double:
                    case sema::Builtin::LongDouble:
                        return cg::Type::F64;
                    default:
                        if (auto it =
                                sema::integer_type(t.builtin, types.target()))
                        {
                            return mir_type_for_format(it->format);
                        }
                        return cg::Type::I64;
                }
            }
            if (t.kind == sema::TypeKind::Enum)
            {
                return mir_type_for_sema(types, t.element);
            }
            // Pointers, references, arrays, records -> 64-bit pointer/slot.
            return cg::Type::Ptr;
        }

        [[nodiscard]] inline bool is_signed_sema_type(
            sema::Types const& types,
            sema::TypeId       tid
        )
        {
            if (!tid)
            {
                return true;
            }
            auto const& t = types.get(tid);
            if (t.kind == sema::TypeKind::Builtin)
            {
                if (auto it = sema::integer_type(t.builtin, types.target()))
                {
                    return it->format.sign;
                }
            }
            if (t.kind == sema::TypeKind::Enum)
            {
                return is_signed_sema_type(types, t.element);
            }
            return false;
        }

        [[nodiscard]] inline cg::ValueId widen_to_i64(
            cg::Builder& b,
            cg::ValueId  v,
            cg::Type     from,
            bool         is_signed
        )
        {
            switch (from)
            {
                case cg::Type::I64:
                    return v;
                case cg::Type::Ptr:
                    return b.cast(cg::Op::Bitcast, cg::Type::I64, v);
                case cg::Type::F32:
                {
                    cg::ValueId bits32 =
                        b.cast(cg::Op::Bitcast, cg::Type::I32, v);
                    return b.cast(cg::Op::ZExt, cg::Type::I64, bits32);
                }
                case cg::Type::F64:
                    return b.cast(cg::Op::Bitcast, cg::Type::I64, v);
                case cg::Type::I1:
                case cg::Type::I8:
                case cg::Type::I16:
                case cg::Type::I32:
                    return b.cast(
                        is_signed ? cg::Op::SExt : cg::Op::ZExt,
                        cg::Type::I64,
                        v
                    );
                default:
                    return b.iconst(cg::Type::I64, 0);
            }
        }

        [[nodiscard]] inline cg::ValueId narrow_from_i64(
            cg::Builder& b,
            cg::ValueId  v64,
            cg::Type     to
        )
        {
            switch (to)
            {
                case cg::Type::I64:
                    return v64;
                case cg::Type::Ptr:
                    return b.cast(cg::Op::Bitcast, cg::Type::Ptr, v64);
                case cg::Type::F32:
                {
                    cg::ValueId bits32 =
                        b.cast(cg::Op::Trunc, cg::Type::I32, v64);
                    return b.cast(cg::Op::Bitcast, cg::Type::F32, bits32);
                }
                case cg::Type::F64:
                    return b.cast(cg::Op::Bitcast, cg::Type::F64, v64);
                case cg::Type::I1:
                case cg::Type::I8:
                case cg::Type::I16:
                case cg::Type::I32:
                    return b.cast(cg::Op::Trunc, to, v64);
                default:
                    return v64;
            }
        }

        // Apply canonical integer format truncation/extension on an i64 slot.
        [[nodiscard]] inline cg::ValueId apply_int_format(
            cg::Builder&    b,
            cg::ValueId     v64,
            sema::IntFormat fmt
        )
        {
            if (fmt.boolean)
            {
                cg::ValueId zero = b.iconst(cg::Type::I64, 0);
                cg::ValueId nz   = b.icmp(cg::ICmp::Ne, v64, zero);
                return b.cast(cg::Op::ZExt, cg::Type::I64, nz);
            }
            if (fmt.width == 64)
            {
                return v64;
            }
            if (fmt.width == 32 || fmt.width == 16 || fmt.width == 8)
            {
                cg::Type const sub = mir_type_for_format(fmt);
                cg::ValueId    tr  = b.cast(cg::Op::Trunc, sub, v64);
                return b.cast(
                    fmt.sign ? cg::Op::SExt : cg::Op::ZExt,
                    cg::Type::I64,
                    tr
                );
            }
            // Arbitrary bit-width < 64: mask or shift-pair.
            if (!fmt.sign)
            {
                std::uint64_t const m = sema::mask(fmt.width);
                cg::ValueId         mc =
                    b.iconst(cg::Type::I64, static_cast<std::int64_t>(m));
                return b.binary(cg::Op::And, v64, mc);
            }
            std::int64_t const sh = static_cast<std::int64_t>(64u - fmt.width);
            cg::ValueId        sv = b.iconst(cg::Type::I64, sh);
            cg::ValueId        up = b.binary(cg::Op::Shl, v64, sv);
            return b.binary(cg::Op::AShr, up, sv);
        }

        // What a Load/Store through an address register reads or writes.
        // Derived by a forward inference over the VM code from allocation sites
        // (format / float width / pointee type tag), parameters and call
        // results, so native memory is byte-addressed with the real element
        // sizes instead of uniform 8-byte cells.
        struct Elem
        {
            enum class Kind : std::uint8_t
            {
                None,
                Int,
                Float,
                Ptr,
                Record,
                Conflict
            };
            Kind          kind    = Kind::None;
            std::uint8_t  bytes   = 0;
            bool          sign    = false;
            std::uint32_t pointee = 0;  // Ptr/Record: type slot (0 = unknown)
            std::uint32_t stride =
                0;  // element byte stride (for Offset/PointerDiff)
            friend bool operator==(Elem const&, Elem const&) = default;

            [[nodiscard]] bool usable() const noexcept
            {
                return kind != Kind::None && kind != Kind::Conflict
                       && kind != Kind::Record && bytes != 0;
            }

            [[nodiscard]] bool has_stride() const noexcept
            {
                return kind != Kind::None && kind != Kind::Conflict
                       && stride != 0;
            }

            [[nodiscard]] bool is_record() const noexcept
            {
                return kind == Kind::Record;
            }
        };

        [[nodiscard]] constexpr std::uint8_t bytes_for_width(
            unsigned width
        ) noexcept
        {
            return width <= 8 ? 1 : width <= 16 ? 2 : width <= 32 ? 4 : 8;
        }

        [[nodiscard]] inline Elem elem_from_format(sema::IntFormat f) noexcept
        {
            std::uint8_t const b =
                f.boolean ? std::uint8_t{1} : bytes_for_width(f.width);
            return {Elem::Kind::Int, b, f.sign, 0, b};
        }

        // Scalar object type -> what is stored there.
        [[nodiscard]] inline Elem elem_from_type(
            sema::Types const& types,
            sema::TypeId       tid
        )
        {
            if (!tid || !types.owns(tid))
            {
                return {};
            }
            auto const& t = types.get(tid);
            switch (t.kind)
            {
                case sema::TypeKind::Pointer:
                case sema::TypeKind::LReference:
                case sema::TypeKind::RReference:
                    return {
                        Elem::Kind::Ptr,
                        8,
                        false,
                        types.unqualified_existing(t.element).slot,
                        8
                    };
                case sema::TypeKind::Array:
                {
                    Elem sub = elem_from_type(types, t.element);
                    if (sub.has_stride()
                        && types.get(t.element).kind == sema::TypeKind::Array)
                    {
                        auto const len = types.get(t.element).extent;
                        sub.stride     = static_cast<std::uint32_t>(
                            std::max<std::uint64_t>(1, len) * sub.stride
                        );
                    }
                    return sub;
                }
                case sema::TypeKind::Record:
                {
                    auto const*         rec = types.record(tid);
                    std::uint32_t const sz =
                        rec ? static_cast<std::uint32_t>(rec->layout.size) : 0u;
                    return {
                        Elem::Kind::Record,
                        0,
                        false,
                        types.unqualified_existing(tid).slot,
                        sz
                    };
                }
                case sema::TypeKind::Builtin:
                case sema::TypeKind::Enum:
                    if (t.kind == sema::TypeKind::Builtin
                        && t.builtin == sema::Builtin::Float)
                    {
                        return {Elem::Kind::Float, 4, true, 0, 4};
                    }
                    if (t.kind == sema::TypeKind::Builtin
                        && t.builtin == sema::Builtin::Double)
                    {
                        return {Elem::Kind::Float, 8, true, 0, 8};
                    }
                    if (t.kind == sema::TypeKind::Builtin
                        && t.builtin == sema::Builtin::Nullptr)
                    {
                        return {Elem::Kind::Ptr, 8, false, 0, 8};
                    }
                    if (auto rep = types.representation(tid))
                    {
                        return elem_from_format(rep->format);
                    }
                    return {};
                default:
                    return {};
            }
        }

        [[nodiscard]] inline std::uint32_t log2_bytes(
            std::uint8_t bytes
        ) noexcept
        {
            return bytes >= 8 ? 3u : bytes >= 4 ? 2u : bytes >= 2 ? 1u : 0u;
        }

        struct LoweredFuncInfo
        {
            std::string           name;
            cg::SymbolId          mir_sym  = cg::invalid_id;
            cg::Func*             mir_func = nullptr;
            cg::Type              ret_type = cg::Type::I64;
            std::vector<cg::Type> param_types;
            std::vector<bool>     param_signed;
            std::vector<sema::TypeId>
                           param_sema;  // invalid for implicit parameters
            sema::TypeId   ret_sema{};
            bool           defined = false;
            sema::SymbolId sema_sym{};
        };
    }  // namespace detail

    // Lower a semantically analyzed `sema::Session` into a `codegen::Module`.
    // Preserves all defined functions (main, runtime functions, constexpr
    // functions, template specializations, special members) and extern
    // declarations so multi-TU linking / LTO works seamlessly.
    [[nodiscard]] inline std::unique_ptr<cg::Module> lower_sema_to_mir(
        sema::Session const& session,
        LoweringStats*       stats = nullptr,
        cg::Diag*            diag  = nullptr
    )
    {
        auto mod = std::make_unique<cg::Module>();

        auto const  vm_funcs = session.functions();
        auto const& fn_ids   = session.function_ids();
        auto const& types    = session.types();
        auto const& scopes   = session.scopes();

        // LIGHT_DUMP_VM=1: print the VM code each function is lowered from
        // (debugging aid).
        if (std::getenv("LIGHT_DUMP_VM") != nullptr)
        {
            constexpr std::
                array<std::string_view, static_cast<std::size_t>(vm::Op::Count)>
                    names{
                        "Const",
                        "Null",
                        "Move",
                        "Cast",
                        "Neg",
                        "BitNot",
                        "Not",
                        "Add",
                        "Sub",
                        "Mul",
                        "Div",
                        "Rem",
                        "And",
                        "Or",
                        "Xor",
                        "Shl",
                        "Shr",
                        "Eq",
                        "Ne",
                        "Lt",
                        "Le",
                        "Gt",
                        "Ge",
                        "Jump",
                        "Branch",
                        "Call",
                        "Return",
                        "Allocate",
                        "Local",
                        "Load",
                        "Store",
                        "Offset",
                        "Destroy",
                        "EndLifetime",
                        "BeginTry",
                        "EndTry",
                        "Throw",
                        "Assert",
                        "NonConstant",
                        "ReturnVoid",
                        "Unsupported",
                        "Reset",
                        "OffsetBack",
                        "PointerDiff",
                        "LocalPointer",
                        "LocalRecord",
                        "Attach",
                        "Project",
                        "CheckRecord",
                        "FloatConst",
                        "FloatCast",
                        "LocalFloat",
                        "ArmCleanup",
                        "DisarmCleanup",
                        "NoexceptBoundary",
                        "MarkLifetime",
                        "RecordRoot",
                        "RecordTag",
                        "RecordCast",
                        "OwnVirtualBase",
                        "LinkVirtualBase",
                        "NewIntegral",
                        "DeleteIntegral",
                        "StaticString",
                        "ReplaceIntegral",
                        "FinishReplaceIntegral",
                        "MetaConst",
                        "MetaQuery",
                        "LocalUnion",
                        "ActivateUnionMember",
                        "Launder",
                        "BumpGeneration",
                        "PtrCast",
                        "FuncAddr",
                        "CallIndirect",
                        "GlobalAddr",
                        "Fence",
                        "AtomicXchg",
                        "AtomicXAdd",
                        "AtomicCas",
                        "IsConsteval",
                        "WithinLifetime",
                        "VAStart",
                        "BitCast"
            };
            for (std::size_t fid = 0; fid < vm_funcs.size(); ++fid)
            {
                auto const& f = vm_funcs[fid];
                std::println(
                    std::cerr,
                    "fn {} (registers {}, parameters {}, owner-params {})",
                    fid,
                    f.registers,
                    f.parameters,
                    session.abi_function_params(static_cast<std::uint32_t>(fid))
                        .size()
                );
                for (std::size_t pc = 0; pc < f.code.size(); ++pc)
                {
                    auto const& i = f.code[pc];
                    std::println(
                        std::cerr,
                        "  {:3} {:<16} dst={} a={} b={} aux={} imm={}",
                        pc,
                        static_cast<std::size_t>(i.op) < names.size()
                            ? names[static_cast<std::size_t>(i.op)]
                            : "?",
                        i.dst,
                        i.a,
                        i.b,
                        i.aux,
                        i.immediate
                    );
                }
            }
        }

        // Build reverse map: vm function index -> sema::SymbolId.
        std::vector<sema::SymbolId> id_to_sym(vm_funcs.size());
        for (auto const& [sym, fid] : fn_ids)
        {
            if (fid < id_to_sym.size())
            {
                id_to_sym[fid] = sym;
            }
        }

        // NPABI: vtables / type_info for every polymorphic class, the symbol
        // each virtual function must carry, and the dispatch thunks that native
        // code replaces with vtable calls.
        auto const              abi_model = nabi::BuildModel(session);
        std::vector<ne::Output> abi_out(abi_model.model.classes.size());
        std::vector<bool> abi_dynamic(abi_model.model.classes.size(), false);
        std::map<std::uint32_t, std::string> fn_symbol;

        struct VirtualCall
        {
            std::uint32_t slot = 0;
            sema::TypeId  signature{};
        };

        std::map<std::uint32_t, VirtualCall> thunk_slot;
        {
            auto const thunks = session.abi_dispatch_thunks();
            for (auto owner : session.abi_polymorphic_records())
            {
                auto cls = abi_model.ClassOf(types, owner);
                if (!cls)
                {
                    continue;
                }
                try
                {
                    abi_out[*cls] = ne::EmitClass(abi_model.model, *cls, {});
                    abi_dynamic[*cls] = !abi_out[*cls].vptrs.empty();
                }
                catch (std::exception const& e)
                {
                    cg::diag_error_code(
                        diag,
                        cg::DiagCode::BackendUnsupportedLowering,
                        "NPABI emission failed: {}",
                        e.what()
                    );
                    return nullptr;
                }
                for (auto const& d : abi_out[*cls].diagnostics)
                {
                    cg::diag_error_code(
                        diag,
                        cg::DiagCode::BackendUnsupportedLowering,
                        "NPABI: {}",
                        d
                    );
                    return nullptr;
                }
                auto const& K = abi_model.model.classes[*cls];
                for (std::size_t v = 0; v < K.virtuals.size(); ++v)
                {
                    if (abi_model.function_ids[*cls][v] != vm::invalid)
                    {
                        fn_symbol[abi_model.function_ids[*cls][v]] =
                            K.virtuals[v].symbol;
                    }
                }
            }
            for (auto const& [fid, owner_index] : thunks)
            {
                auto cls = abi_model.ClassOf(types, owner_index.first);
                if (!cls)
                {
                    continue;
                }
                auto const& K = abi_model.model.classes[*cls];
                if (owner_index.second >= K.virtuals.size())
                {
                    continue;
                }
                auto slot = ne::SlotIndex(
                    abi_model.model,
                    *cls,
                    K.virtuals[owner_index.second].key
                );
                if (!slot)
                {
                    continue;
                }
                auto methods = session.abi_virtual_methods(owner_index.first);
                thunk_slot[fid] = {
                    static_cast<std::uint32_t>(*slot),
                    methods[owner_index.second].signature
                };
            }
        }

        // Refuse VM operations that have no native lowering. Emitting a
        // default return here would turn a valid-looking program into a
        // silently incorrect executable.
        for (std::size_t fid = 0; fid < vm_funcs.size(); ++fid)
        {
            auto const& vmf = vm_funcs[fid];
            if (thunk_slot.contains(static_cast<std::uint32_t>(fid)))
            {
                continue;  // replaced by vtable dispatch
            }
            for (auto const& ins : vmf.code)
            {
                if (ins.op != vm::Op::Unsupported)
                {
                    continue;
                }
                std::string name = std::format("__light_fn_{}", fid);
                if (id_to_sym[fid])
                {
                    name = scopes.get(id_to_sym[fid]).name;
                }
                cg::diag_error_code(
                    diag,
                    cg::DiagCode::BackendUnsupportedLowering,
                    "native lowering does not support this operation in "
                    "function '{}'",
                    name
                );
                return nullptr;
            }
        }

        // First pass: declare/create all MIR functions & signatures so every
        // `vm::Op::Call` has a valid target SymbolId and ABI signature.
        std::vector<detail::LoweredFuncInfo>          infos(vm_funcs.size());
        std::unordered_set<std::string>               used_names;
        std::unordered_map<std::string, cg::SymbolId> c_linkage_syms;

        struct ScopeEntityKey
        {
            std::string   name;
            std::uint32_t type_slot                               = 0;
            bool          operator==(ScopeEntityKey const&) const = default;
        };

        struct ScopeEntityKeyHash
        {
            std::size_t operator()(ScopeEntityKey const& k) const noexcept
            {
                return std::hash<std::string>{}(k.name)
                       ^ (std::size_t{k.type_slot} * 0x9e37'79b9'7f4a'7c15ull);
            }
        };

        std::unordered_map<
            ScopeEntityKey,
            std::pair<cg::SymbolId, std::uint32_t>,
            ScopeEntityKeyHash>
            cross_file_fn_syms;
        std::unordered_map<
            ScopeEntityKey,
            std::pair<cg::SymbolId, std::uint32_t>,
            ScopeEntityKeyHash>
                                 cross_file_global_syms;
        std::vector<bool>        fn_aliased(vm_funcs.size(), false);
        std::vector<cg::Binding> fn_bindings(
            vm_funcs.size(),
            cg::Binding::Global
        );
        std::vector<bool> fn_c_linkage(vm_funcs.size(), false);
        std::vector<bool> fn_variadic(vm_funcs.size(), false);
        std::vector<bool> fn_msabi(vm_funcs.size(), false);

        for (std::size_t fid = 0; fid < vm_funcs.size(); ++fid)
        {
            auto const& vmf  = vm_funcs[fid];
            auto&       info = infos[fid];
            info.sema_sym    = id_to_sym[fid];

            cg::Binding binding = cg::Binding::Global;
            if (info.sema_sym)
            {
                auto const& decl  = scopes.get(info.sema_sym);
                info.name         = decl.name;
                info.defined      = session.function_defined(info.sema_sym);
                fn_c_linkage[fid] = session.symbol_is_c_linkage(info.sema_sym);
                fn_msabi[fid] = decl.type && types.get(decl.type).msabi;
                fn_variadic[fid] =
                    bool(decl.type) && types.get(decl.type).variadic;
                if (session.function_is_immediate(info.sema_sym)
                    || session.function_has_internal_linkage(info.sema_sym))
                {
                    binding = cg::Binding::Local;
                }
                if (auto rt = session.abi_function_return(
                        static_cast<std::uint32_t>(fid)
                    ))
                {
                    info.ret_sema = rt;
                    info.ret_type = detail::mir_type_for_sema(types, rt);
                }
                else if (decl.type)
                {
                    auto const& sig = types.get(decl.type);
                    info.ret_sema   = sig.element;
                    info.ret_type =
                        (types.get(sig.element).kind == sema::TypeKind::Record)
                            ? cg::Type::Void
                            : detail::mir_type_for_sema(types, sig.element);
                }
                if (auto declared = session.abi_function_params(
                        static_cast<std::uint32_t>(fid)
                    );
                    declared.size() == vmf.parameters)
                {
                    info.param_sema.assign(declared.begin(), declared.end());
                    info.param_types.reserve(vmf.parameters);
                    info.param_signed.reserve(vmf.parameters);
                    for (auto pt : declared)
                    {
                        info.param_types.push_back(
                            detail::mir_type_for_sema(types, pt)
                        );
                        info.param_signed.push_back(
                            detail::is_signed_sema_type(types, pt)
                        );
                    }
                }
                else
                {
                    if (decl.type)
                    {
                        auto const& sig = types.get(decl.type);
                        info.param_types.reserve(sig.parameters.size());
                        info.param_signed.reserve(sig.parameters.size());
                        info.param_sema = sig.parameters;
                        for (auto pt : sig.parameters)
                        {
                            info.param_types.push_back(
                                detail::mir_type_for_sema(types, pt)
                            );
                            info.param_signed.push_back(
                                detail::is_signed_sema_type(types, pt)
                            );
                        }
                    }
                    // Match VM parameter count if extra implicit params (e.g.
                    // `this`) exist.
                    while (info.param_types.size() < vmf.parameters)
                    {
                        info.param_types.insert(
                            info.param_types.begin(),
                            cg::Type::Ptr
                        );
                        info.param_signed.insert(
                            info.param_signed.begin(),
                            false
                        );
                        info.param_sema.insert(
                            info.param_sema.begin(),
                            sema::TypeId{}
                        );
                    }
                    if (info.param_types.size() > vmf.parameters)
                    {
                        info.param_types.resize(vmf.parameters);
                        info.param_signed.resize(vmf.parameters);
                        info.param_sema.resize(vmf.parameters);
                    }
                }
            }
            else
            {
                // Synthesized helper (constructor/destructor/internal).
                info.name        = std::format("__light_fn_{}", fid);
                binding          = cg::Binding::Local;
                info.defined     = !vmf.code.empty()
                                   && !(
                                       vmf.code.size() == 1
                                       && vmf.code[0].op == vm::Op::NonConstant
                                   );
                bool has_val_ret = false;
                for (auto const& ins : vmf.code)
                {
                    if (ins.op == vm::Op::Return)
                    {
                        has_val_ret = true;
                        break;
                    }
                }
                if (auto rt = session.abi_function_return(
                        static_cast<std::uint32_t>(fid)
                    ))
                {
                    info.ret_sema = rt;
                    info.ret_type = detail::mir_type_for_sema(types, rt);
                }
                else
                {
                    info.ret_type =
                        has_val_ret ? cg::Type::I64 : cg::Type::Void;
                }
                if (auto declared = session.abi_function_params(
                        static_cast<std::uint32_t>(fid)
                    );
                    declared.size() == vmf.parameters)
                {
                    info.param_sema.assign(declared.begin(), declared.end());
                    info.param_types.reserve(vmf.parameters);
                    info.param_signed.reserve(vmf.parameters);
                    for (auto pt : declared)
                    {
                        info.param_types.push_back(
                            detail::mir_type_for_sema(types, pt)
                        );
                        info.param_signed.push_back(
                            detail::is_signed_sema_type(types, pt)
                        );
                    }
                }
                else
                {
                    info.param_types.assign(vmf.parameters, cg::Type::I64);
                    info.param_signed.assign(vmf.parameters, true);
                }
            }

            if (auto sym = fn_symbol.find(static_cast<std::uint32_t>(fid));
                sym != fn_symbol.end() && info.defined)
            {
                info.name = sym->second;
                binding   = cg::Binding::Weak;
            }
            if (auto th = thunk_slot.find(static_cast<std::uint32_t>(fid));
                th != thunk_slot.end())
            {
                auto const& sig = types.get(th->second.signature);
                info.name       = std::format("__light_vcall_{}", fid);
                info.defined    = false;
                binding         = cg::Binding::Local;
                bool const th_sret =
                    types.get(sig.element).kind == sema::TypeKind::Record;
                info.ret_sema = th_sret ? sema::TypeId{} : sig.element;
                info.ret_type =
                    th_sret ? cg::Type::Void
                            : detail::mir_type_for_sema(types, sig.element);
                info.param_types.assign(1, cg::Type::Ptr);
                info.param_signed.assign(1, false);
                info.param_sema.assign(1, sema::TypeId{});
                for (auto pt : sig.parameters)
                {
                    info.param_types.push_back(
                        detail::mir_type_for_sema(types, pt)
                    );
                    info.param_signed.push_back(
                        detail::is_signed_sema_type(types, pt)
                    );
                    info.param_sema.push_back(pt);
                }
                if (th_sret)
                {
                    info.param_types.push_back(cg::Type::Ptr);
                    info.param_signed.push_back(false);
                    info.param_sema.push_back(sema::TypeId{});
                }
            }
            fn_bindings[fid] = binding;
        }

        // Emit defined functions first so C-linkage forward decls share the
        // defined symbol.
        for (std::size_t pass = 0; pass < 2; ++pass)
        {
            for (std::size_t fid = 0; fid < vm_funcs.size(); ++fid)
            {
                if (session.compile_only_function(static_cast<std::uint32_t>(fid))
                    || (infos[fid].sema_sym && session.function_is_immediate(infos[fid].sema_sym)))
                    continue;
                auto& info = infos[fid];
                if ((pass == 0) != info.defined)
                {
                    continue;
                }

                cg::Binding binding = fn_bindings[fid];
                if (!info.defined && fn_c_linkage[fid])
                {
                    if (auto existing = c_linkage_syms.find(info.name);
                        existing != c_linkage_syms.end())
                    {
                        info.mir_sym = existing->second;
                        continue;
                    }
                }
                if (info.defined && info.sema_sym && !fn_c_linkage[fid]
                    && binding == cg::Binding::Global)
                {
                    auto const& decl = scopes.get(info.sema_sym);
                    if (!scopes.parent(decl.declaring_scope))
                    {
                        ScopeEntityKey key{info.name, decl.type.slot};
                        if (auto it = cross_file_fn_syms.find(key);
                            it != cross_file_fn_syms.end()
                            && it->second.second != decl.file.slot)
                        {
                            info.mir_sym    = it->second.first;
                            fn_aliased[fid] = true;
                            continue;
                        }
                    }
                }
                if (used_names.contains(info.name))
                {
                    if (!info.defined && !fn_c_linkage[fid])
                    {
                        if (auto existing = c_linkage_syms.find(info.name);
                            existing != c_linkage_syms.end())
                        {
                            info.mir_sym = existing->second;
                            continue;
                        }
                    }
                    info.name = std::format("{}__f{}", info.name, fid);
                    binding   = cg::Binding::Local;
                }
                used_names.insert(info.name);

                if (info.defined)
                {
                    info.mir_func = mod->add_function(
                        info.name,
                        info.ret_type,
                        info.param_types,
                        fn_variadic[fid],
                        binding
                    );
                    if (!info.mir_func)
                    {
                        cg::diag_error_code(
                            diag,
                            cg::DiagCode::BackendInvalidIr,
                            "failed to add MIR function '{}'",
                            info.name
                        );
                        return nullptr;
                    }
                    info.mir_func->msabi = fn_msabi[fid];
                    info.mir_sym = info.mir_func->symbol;
                    if (fn_c_linkage[fid] || binding == cg::Binding::Global)
                    {
                        c_linkage_syms.try_emplace(info.name, info.mir_sym);
                    }
                    if (info.sema_sym && !fn_c_linkage[fid]
                        && binding == cg::Binding::Global)
                    {
                        auto const& decl = scopes.get(info.sema_sym);
                        if (!scopes.parent(decl.declaring_scope))
                        {
                            cross_file_fn_syms.try_emplace(
                                ScopeEntityKey{info.name, decl.type.slot},
                                std::pair{info.mir_sym, decl.file.slot}
                            );
                        }
                    }
                    if (stats != nullptr)
                    {
                        ++stats->functions_lowered;
                        if (info.sema_sym
                            && session.symbol_is_dllexport(info.sema_sym))
                        {
                            stats->dllexport_symbols.push_back(info.name);
                        }
                    }
                }
                else
                {
                    info.mir_sym = mod->declare_function(info.name);
                    if (fn_c_linkage[fid])
                    {
                        c_linkage_syms.try_emplace(info.name, info.mir_sym);
                    }
                    if (stats != nullptr)
                    {
                        ++stats->functions_declared;
                        if (info.sema_sym
                            && session.symbol_is_dllimport(info.sema_sym))
                        {
                            stats->dllimport_symbols.push_back(info.name);
                        }
                    }
                }
            }
        }

        // Interned NUL-terminated string literals and static/global data
        // symbols.
        std::map<std::string, cg::SymbolId> interned_strings;
        auto intern_c_string = [&](std::string_view text) -> cg::SymbolId
        {
            std::string key(text);
            if (auto it = interned_strings.find(key);
                it != interned_strings.end())
            {
                return it->second;
            }
            std::string sym_name =
                std::format(".L.str.{}", interned_strings.size());
            std::vector<std::uint8_t> buf(text.begin(), text.end());
            buf.push_back(0);
            cg::SymbolId sym = mod->add_data(
                sym_name,
                static_cast<std::uint32_t>(buf.size()),
                1u,
                buf.data(),
                cg::DataSec::RO,
                cg::Binding::Local
            );
            interned_strings.emplace(std::move(key), sym);
            return sym;
        };

        auto const&               sema_globals = session.globals();
        std::vector<cg::SymbolId> global_mir_syms(
            sema_globals.size(),
            cg::invalid_id
        );
        std::unordered_map<std::string, cg::SymbolId> c_global_syms;
        for (std::size_t pass = 0; pass < 2; ++pass)
        {
            for (std::size_t gi = 0; gi < sema_globals.size(); ++gi)
            {
                auto const& gv = sema_globals[gi];
                if ((pass == 0) != gv.defined)
                {
                    continue;
                }
                std::string gname = gv.name;
                if (!gv.defined && gv.c_linkage)
                {
                    if (auto it = c_global_syms.find(gname);
                        it != c_global_syms.end())
                    {
                        global_mir_syms[gi] = it->second;
                        continue;
                    }
                }
                if (!gv.defined)
                {
                    cg::SymbolId sym    = mod->symbol(gname);
                    global_mir_syms[gi] = sym;
                    if (gv.c_linkage)
                    {
                        c_global_syms.try_emplace(gname, sym);
                    }
                    continue;
                }
                if (!gv.internal_linkage && !gv.c_linkage && gv.symbol)
                {
                    auto const& decl = scopes.get(gv.symbol);
                    if (!scopes.parent(decl.declaring_scope))
                    {
                        ScopeEntityKey key{gname, gv.type.slot};
                        if (auto it = cross_file_global_syms.find(key);
                            it != cross_file_global_syms.end()
                            && it->second.second != decl.file.slot)
                        {
                            global_mir_syms[gi] = it->second.first;
                            continue;
                        }
                    }
                }
                std::string unique_name = gname;
                if (!gv.c_linkage || used_names.contains(unique_name))
                {
                    if (used_names.contains(unique_name) || gv.internal_linkage)
                    {
                        unique_name = std::format("{}__g{}", gname, gi);
                    }
                }
                used_names.insert(unique_name);
                cg::Binding gb = gv.internal_linkage ? cg::Binding::Local
                                                     : cg::Binding::Global;
                cg::DataSec gsec =
                    gv.read_only ? cg::DataSec::RO : cg::DataSec::RW;
                std::uint32_t const sz = static_cast<std::uint32_t>(
                    std::max<std::uint64_t>(1, gv.bytes.size())
                );
                std::uint8_t const zero_byte = 0;
                cg::SymbolId       sym       = mod->add_data(
                    unique_name,
                    sz,
                    gv.align,
                    gv.bytes.empty() ? &zero_byte : gv.bytes.data(),
                    gsec,
                    gb
                );
                global_mir_syms[gi] = sym;
                if (gv.c_linkage || gb == cg::Binding::Global)
                {
                    c_global_syms.try_emplace(unique_name, sym);
                }
                if (!gv.internal_linkage && !gv.c_linkage && gv.symbol)
                {
                    auto const& decl = scopes.get(gv.symbol);
                    if (!scopes.parent(decl.declaring_scope))
                    {
                        cross_file_global_syms.try_emplace(
                            ScopeEntityKey{gname, gv.type.slot},
                            std::pair{sym, decl.file.slot}
                        );
                    }
                }
                if (stats != nullptr && gv.dllexport)
                {
                    stats->dllexport_symbols.push_back(unique_name);
                }
            }
        }
        for (std::size_t gi = 0; gi < sema_globals.size(); ++gi)
        {
            auto const& gv = sema_globals[gi];
            if (!gv.defined || global_mir_syms[gi] == cg::invalid_id)
            {
                continue;
            }
            for (auto const& rel : gv.relocs)
            {
                cg::SymbolId target = cg::invalid_id;
                if (rel.target_func != vm::invalid
                    && rel.target_func < infos.size())
                {
                    target = infos[rel.target_func].mir_sym;
                }
                else if (
                    rel.target_global != vm::invalid
                    && rel.target_global < global_mir_syms.size()
                )
                {
                    target = global_mir_syms[rel.target_global];
                }
                else
                {
                    target = intern_c_string(rel.target_c_string);
                }
                if (target != cg::invalid_id)
                {
                    mod->add_data_reloc(
                        global_mir_syms[gi],
                        static_cast<std::uint32_t>(rel.offset),
                        target,
                        0,
                        false
                    );
                }
            }
        }

        // Emit the vtable / type_info images and the `this`-adjusting thunks
        // they reference.
        std::set<std::string> emitted_abi;
        {
            auto& emitted     = emitted_abi;
            auto  data_symbol = [&](std::string const& name)
            {
                return mod->symbol(name);
            };
            for (auto const& out : abi_out)
            {
                for (auto const& image : out.images)
                {
                    if (!emitted.insert(image.symbol).second)
                    {
                        continue;
                    }
                    auto sym = mod->add_data(
                        image.symbol,
                        static_cast<std::uint32_t>(image.bytes.size()),
                        image.align,
                        image.bytes.data(),
                        image.read_only ? cg::DataSec::RO : cg::DataSec::RW,
                        cg::Binding::Weak
                    );
                    if (sym == cg::invalid_id)
                    {
                        cg::diag_error_code(
                            diag,
                            cg::DiagCode::BackendInvalidIr,
                            "cannot define NPABI image '{}'",
                            image.symbol
                        );
                        return nullptr;
                    }
                    for (auto const& r : image.relocs)
                    {
                        mod->add_data_reloc(
                            sym,
                            r.at,
                            data_symbol(r.symbol),
                            r.addend,
                            true
                        );
                    }
                }
            }
            std::map<std::string, std::size_t> by_name;
            for (std::size_t fid = 0; fid < infos.size(); ++fid)
            {
                if (infos[fid].defined)
                {
                    by_name.emplace(infos[fid].name, fid);
                }
            }
            for (auto const& out : abi_out)
            {
                for (auto const& th : out.thunks)
                {
                    if (!emitted.insert(th.symbol).second)
                    {
                        continue;
                    }
                    auto target = by_name.find(th.target);
                    if (target == by_name.end())
                    {
                        continue;  // pure/deleted/destructor stubs are handled
                                   // below
                    }
                    auto const& ti = infos[target->second];
                    cg::Func*   tf = mod->add_function(
                        th.symbol,
                        ti.ret_type,
                        ti.param_types,
                        false,
                        cg::Binding::Weak
                    );
                    if (tf == nullptr)
                    {
                        cg::diag_error_code(
                            diag,
                            cg::DiagCode::BackendInvalidIr,
                            "cannot define NPABI thunk '{}'",
                            th.symbol
                        );
                        return nullptr;
                    }
                    cg::Builder              tb(*mod, *tf);
                    std::vector<cg::ValueId> targs;
                    for (std::size_t k = 0; k < ti.param_types.size(); ++k)
                    {
                        targs.push_back(
                            tf->param(static_cast<std::uint32_t>(k))
                        );
                    }
                    if (!targs.empty())
                    {
                        bool const  is_ptr = ti.param_types[0] == cg::Type::Ptr;
                        cg::ValueId self   = is_ptr ? tb.cast(
                                                          cg::Op::Bitcast,
                                                          cg::Type::I64,
                                                          targs[0]
                                                      )
                                                    : targs[0];
                        self               = tb.binary(
                            cg::Op::Add,
                            self,
                            tb.iconst(cg::Type::I64, th.delta)
                        );
                        targs[0] =
                            is_ptr
                                ? tb.cast(cg::Op::Bitcast, cg::Type::Ptr, self)
                                : self;
                    }
                    cg::ValueId res = tb.call(ti.mir_sym, ti.ret_type, targs);
                    if (ti.ret_type == cg::Type::Void)
                    {
                        tb.ret();
                    }
                    else
                    {
                        tb.ret(res);
                    }
                }
            }
            // Symbols the images reference but nothing defines (pure/deleted
            // virtual stubs, destructors that the VM never lowers as
            // functions): a bodyless function keeps the link closed; they must
            // never run.
            for (auto const& r : mod->relocs)
            {
                auto& target = mod->symbols[r.target];
                if (target.defined || target.kind == cg::SymKind::Data)
                {
                    continue;
                }
                auto      name = std::string(mod->symbol_name(r.target));
                cg::Func* stub = mod->add_function(
                    name,
                    cg::Type::Void,
                    std::span<cg::Type const>{},
                    false,
                    cg::Binding::Weak
                );
                if (stub == nullptr)
                {
                    continue;
                }
                cg::Builder sb(*mod, *stub);
                sb.ret();
            }
            // Bake vtable pointers into statically allocated polymorphic
            // globals (e.g. `static heap_resource instance;`).
            for (std::size_t gi = 0; gi < sema_globals.size(); ++gi)
            {
                auto const& gv = sema_globals[gi];
                // A read-only image has already been initialized. Running a
                // second constructor would write through a .rodata address.
                if (gv.read_only || !gv.defined || global_mir_syms[gi] == cg::invalid_id)
                {
                    continue;
                }
                auto cls = abi_model.ClassOf(types, gv.type);
                if (cls && abi_dynamic[*cls])
                {
                    for (auto const& vp : abi_out[*cls].vptrs)
                    {
                        auto vsym = mod->symbol(vp.symbol);
                        if (vsym != cg::invalid_id)
                        {
                            mod->add_data_reloc(
                                global_mir_syms[gi],
                                static_cast<std::uint32_t>(vp.offset),
                                vsym,
                                vp.address_point,
                                false
                            );
                        }
                    }
                }
            }
        }

        // Native exception handling & cleanup unwinding runtime state
        // (setjmp/longjmp via ucrtbase.dll).
        cg::SymbolId eh_stack_sym   = cg::invalid_id;
        cg::SymbolId eh_cmark_sym   = cg::invalid_id;
        cg::SymbolId eh_depth_sym   = cg::invalid_id;
        cg::SymbolId eh_val_sym     = cg::invalid_id;
        cg::SymbolId eh_type_sym    = cg::invalid_id;
        cg::SymbolId eh_obj_sym     = cg::invalid_id;
        cg::SymbolId cu_stack_sym   = cg::invalid_id;
        cg::SymbolId cu_depth_sym   = cg::invalid_id;
        cg::SymbolId eh_setjmp_sym  = cg::invalid_id;
        cg::SymbolId eh_longjmp_sym = cg::invalid_id;
        cg::SymbolId eh_memcpy_sym  = cg::invalid_id;
        cg::SymbolId eh_abort_sym   = cg::invalid_id;
        cg::SymbolId crt_malloc_sym = cg::invalid_id;
        cg::SymbolId crt_free_sym   = cg::invalid_id;
        auto         ensure_crt     = [&](std::string_view nm) -> cg::SymbolId
        {
            cg::SymbolId s = mod->symbol(nm);
            if (s == cg::invalid_id)
            {
                s = mod->declare_function(nm);
            }
            if (stats != nullptr
                && std::ranges::find(stats->dllimport_symbols, nm)
                       == stats->dllimport_symbols.end())
            {
                stats->dllimport_symbols.emplace_back(nm);
            }
            return s;
        };
        std::unordered_set<std::uint32_t>               cleanup_fns;
        std::unordered_map<std::uint32_t, cg::SymbolId> cleanup_wrappers;
        std::uint32_t                                   cu_entry_bytes = 24u;
        {
            bool        uses_eh     = false;
            bool        uses_heap   = false;
            std::size_t max_cu_args = 1;
            for (std::size_t fid = 0; fid < vm_funcs.size(); ++fid)
            {
                for (auto const& ins : vm_funcs[fid].code)
                {
                    if (ins.op == vm::Op::BeginTry || ins.op == vm::Op::EndTry
                        || ins.op == vm::Op::Throw
                        || ins.op == vm::Op::ArmCleanup
                        || ins.op == vm::Op::DisarmCleanup)
                    {
                        uses_eh = true;
                    }
                    if (ins.op == vm::Op::Allocate
                        || ins.op == vm::Op::NewIntegral
                        || ins.op == vm::Op::DeleteIntegral
                        || ins.op == vm::Op::Destroy)
                    {
                        uses_heap = true;
                    }
                    if (ins.op == vm::Op::ArmCleanup && ins.aux < infos.size())
                    {
                        cleanup_fns.insert(ins.aux);
                        max_cu_args = std::max(
                            max_cu_args,
                            infos[ins.aux].param_types.size()
                        );
                    }
                }
            }
            if (uses_heap)
            {
                crt_malloc_sym = ensure_crt("malloc");
                crt_free_sym   = ensure_crt("free");
            }
            cu_entry_bytes = static_cast<std::uint32_t>(
                ((2u + max_cu_args) * 8u + 15u) & ~std::size_t{15u}
            );
            if (uses_eh)
            {
                std::vector<std::uint8_t> zeros16k(64 * 256, 0);
                std::vector<std::uint8_t> zeros512(64 * 8, 0);
                std::vector<std::uint8_t> zeros4k(4096, 0);
                std::vector<std::uint8_t> zeros_cu(1024u * cu_entry_bytes, 0);
                std::uint8_t              zeros8[8]{};
                eh_stack_sym = mod->add_data(
                    "__luna_eh_stack",
                    64u * 256u,
                    16u,
                    zeros16k.data(),
                    cg::DataSec::RW,
                    cg::Binding::Local
                );
                eh_cmark_sym = mod->add_data(
                    "__luna_eh_cmark",
                    64u * 8u,
                    8u,
                    zeros512.data(),
                    cg::DataSec::RW,
                    cg::Binding::Local
                );
                eh_depth_sym = mod->add_data(
                    "__luna_eh_depth",
                    8u,
                    8u,
                    zeros8,
                    cg::DataSec::RW,
                    cg::Binding::Local
                );
                eh_val_sym = mod->add_data(
                    "__luna_eh_val",
                    8u,
                    8u,
                    zeros8,
                    cg::DataSec::RW,
                    cg::Binding::Local
                );
                eh_type_sym = mod->add_data(
                    "__luna_eh_type",
                    8u,
                    8u,
                    zeros8,
                    cg::DataSec::RW,
                    cg::Binding::Local
                );
                eh_obj_sym = mod->add_data(
                    "__luna_eh_obj",
                    4096u,
                    16u,
                    zeros4k.data(),
                    cg::DataSec::RW,
                    cg::Binding::Local
                );
                cu_stack_sym = mod->add_data(
                    "__luna_cu_stack",
                    1024u * cu_entry_bytes,
                    16u,
                    zeros_cu.data(),
                    cg::DataSec::RW,
                    cg::Binding::Local
                );
                cu_depth_sym = mod->add_data(
                    "__luna_cu_depth",
                    8u,
                    8u,
                    zeros8,
                    cg::DataSec::RW,
                    cg::Binding::Local
                );
                eh_setjmp_sym  = ensure_crt("setjmp");
                eh_longjmp_sym = ensure_crt("longjmp");
                eh_memcpy_sym  = ensure_crt("memcpy");
                eh_abort_sym   = ensure_crt("abort");

                std::array<cg::Type, 1> wrap_params{cg::Type::Ptr};
                for (std::uint32_t cfid : cleanup_fns)
                {
                    auto const& cinfo = infos[cfid];
                    std::string wname = std::format("__luna_cu_wrap_{}", cfid);
                    cg::Func*   wf    = mod->add_function(
                        wname,
                        cg::Type::Void,
                        wrap_params,
                        false,
                        cg::Binding::Local
                    );
                    if (wf != nullptr)
                    {
                        cg::Builder              wb(*mod, *wf);
                        cg::ValueId              buf = wf->param(0);
                        std::vector<cg::ValueId> cargs;
                        cargs.reserve(cinfo.param_types.size());
                        for (std::size_t k = 0; k < cinfo.param_types.size();
                             ++k)
                        {
                            cg::ValueId a64 = wb.load(
                                cg::Type::I64,
                                buf,
                                static_cast<std::int64_t>(k * 8u)
                            );
                            cargs.push_back(
                                detail::narrow_from_i64(
                                    wb,
                                    a64,
                                    cinfo.param_types[k]
                                )
                            );
                        }
                        (void)wb.call(cinfo.mir_sym, cinfo.ret_type, cargs);
                        wb.ret();
                        cleanup_wrappers.emplace(cfid, wf->symbol);
                    }
                }
            }
        }

        // Object element inference (flow-insensitive fixpoint) FIRST so
        // control-flow block_formats knows the pointed-to element types of
        // float*/double*/struct*/T* parameters and locals.
        auto const type_owner = types.builtin(sema::Builtin::Int).owner;
        std::vector<std::uint32_t> thrown_record_slots;
        for (std::size_t fid = 0; fid < vm_funcs.size(); ++fid)
        {
            for (auto const& ins : vm_funcs[fid].code)
            {
                if (ins.op == vm::Op::Throw && ins.aux == 1u
                    && ins.immediate != 0)
                {
                    std::uint32_t const ts =
                        static_cast<std::uint32_t>(ins.immediate);
                    if (std::ranges::find(thrown_record_slots, ts)
                        == thrown_record_slots.end())
                    {
                        thrown_record_slots.push_back(ts);
                    }
                }
            }
        }
        auto find_base_offset = [&](std::uint32_t derived_slot,
                                    std::uint32_t base_slot,
                                    auto&&        self,
                                    unsigned      depth =
                                        0) -> std::optional<std::int64_t>
        {
            if (depth > 64)
            {
                return std::nullopt;
            }
            if (derived_slot == base_slot)
            {
                return 0;
            }
            auto const* rec =
                types.record(sema::TypeId{type_owner, derived_slot});
            if (rec == nullptr)
            {
                return std::nullopt;
            }
            for (auto const& bs : rec->bases)
            {
                if (bs.is_virtual)
                {
                    continue;
                }
                std::uint32_t const bslot =
                    types.unqualified_existing(bs.type).slot;
                if (auto sub = self(bslot, base_slot, self, depth + 1))
                {
                    return static_cast<std::int64_t>(bs.offset) + *sub;
                }
            }
            return std::nullopt;
        };
        auto elem_of_slot = [&](std::uint32_t slot) -> detail::Elem
        {
            return slot ? detail::elem_from_type(
                              types,
                              sema::TypeId{type_owner, slot}
                          )
                        : detail::Elem{};
        };
        auto pointee_slot_of = [&](sema::TypeId t) -> std::uint32_t
        {
            if (!t || !types.owns(t))
            {
                return 0;
            }
            auto const& ty  = types.get(t);
            bool const  ptr = ty.kind == sema::TypeKind::Pointer
                              || ty.kind == sema::TypeKind::LReference
                              || ty.kind == sema::TypeKind::RReference;
            return ptr ? types.unqualified_existing(ty.element).slot : 0;
        };
        std::vector<std::vector<detail::Elem>> elems(vm_funcs.size());
        for (std::size_t fid = 0; fid < vm_funcs.size(); ++fid)
        {
            auto const& vmf = vm_funcs[fid];
            auto&       pe  = elems[fid];
            pe.assign(vmf.registers, detail::Elem{});
            auto join = [&](std::uint32_t r, detail::Elem e) -> bool
            {
                if (r >= pe.size() || e.kind == detail::Elem::Kind::None)
                {
                    return false;
                }
                auto& c = pe[r];
                if (c.kind == detail::Elem::Kind::None)
                {
                    c = e;
                    return true;
                }
                if (c == e || c.kind == detail::Elem::Kind::Conflict)
                {
                    return false;
                }
                c = detail::Elem{detail::Elem::Kind::Conflict};
                return true;
            };
            for (std::size_t p = 0; p < infos[fid].param_sema.size(); ++p)
            {
                (void)join(
                    static_cast<std::uint32_t>(p),
                    elem_of_slot(pointee_slot_of(infos[fid].param_sema[p]))
                );
            }
            auto slot_elem = [&](detail::Elem  parent,
                                 std::uint32_t slot) -> detail::Elem
            {
                if (!parent.is_record())
                {
                    return {};
                }
                auto const* rec =
                    types.record(sema::TypeId{type_owner, parent.pointee});
                if (rec == nullptr)
                {
                    return {};
                }
                sema::TypeId child{};
                if (slot < rec->bases.size())
                {
                    child = rec->bases[slot].type;
                }
                else if (slot - rec->bases.size() < rec->members.size())
                {
                    child = rec->members[slot - rec->bases.size()].type;
                }
                if (child && types.get(child).kind == sema::TypeKind::Array)
                {
                    child = types.get(child).element;
                }
                return detail::elem_from_type(types, child);
            };
            // Infer caught record type for BeginTry destinations from
            // CheckRecord/Project uses.
            auto infer_catch_record = [&](std::uint32_t reg,
                                          std::size_t start_pc) -> std::uint32_t
            {
                std::optional<std::uint32_t> expected_arity;
                std::vector<std::pair<std::uint32_t, std::uint32_t>> proj_uses;
                for (std::size_t k = start_pc; k < vmf.code.size(); ++k)
                {
                    auto const& ci = vmf.code[k];
                    if (ci.op == vm::Op::CheckRecord && ci.a == reg
                        && !expected_arity)
                    {
                        expected_arity = ci.aux;
                    }
                    else if (ci.op == vm::Op::Project && ci.a == reg)
                    {
                        proj_uses.emplace_back(ci.aux, ci.dst);
                    }
                }
                if (!expected_arity)
                {
                    return 0;
                }
                auto matches_rec = [&](std::uint32_t rslot) -> bool
                {
                    auto const* rec =
                        types.record(sema::TypeId{type_owner, rslot});
                    if (rec == nullptr
                        || rec->bases.size() + rec->members.size()
                               != *expected_arity)
                    {
                        return false;
                    }
                    for (auto [slot, proj_dst] : proj_uses)
                    {
                        sema::TypeId ctid =
                            slot < rec->bases.size()
                                ? rec->bases[slot].type
                                : rec->members[slot - rec->bases.size()].type;
                        bool const child_is_rec =
                            (types.record(ctid) != nullptr);
                        for (std::size_t k = start_pc; k < vmf.code.size(); ++k)
                        {
                            auto const& ci = vmf.code[k];
                            if ((ci.op == vm::Op::Load
                                 || ci.op == vm::Op::Store)
                                && ci.a == proj_dst && child_is_rec)
                            {
                                return false;
                            }
                            if ((ci.op == vm::Op::CheckRecord
                                 || ci.op == vm::Op::Project)
                                && ci.a == proj_dst && !child_is_rec)
                            {
                                return false;
                            }
                        }
                    }
                    return true;
                };
                std::vector<std::uint32_t>        candidates;
                std::unordered_set<std::uint32_t> seen;
                auto push_with_bases = [&](auto&&        self,
                                           std::uint32_t rs) -> void
                {
                    if (!seen.insert(rs).second)
                    {
                        return;
                    }
                    candidates.push_back(rs);
                    if (auto const* rec =
                            types.record(sema::TypeId{type_owner, rs}))
                    {
                        for (auto const& bs : rec->bases)
                        {
                            self(
                                self,
                                types.unqualified_existing(bs.type).slot
                            );
                        }
                    }
                };
                for (std::uint32_t ts : thrown_record_slots)
                {
                    push_with_bases(push_with_bases, ts);
                }
                for (std::uint32_t cand : candidates)
                {
                    if (matches_rec(cand))
                    {
                        return cand;
                    }
                }
                for (std::size_t s = 1; s <= types.size(); ++s)
                {
                    auto const tid =
                        sema::TypeId{type_owner, static_cast<std::uint32_t>(s)};
                    if (types.get(tid).kind == sema::TypeKind::Record
                        && matches_rec(static_cast<std::uint32_t>(s)))
                    {
                        return static_cast<std::uint32_t>(s);
                    }
                }
                return 0;
            };
            for (bool changed = true; changed;)
            {
                changed = false;
                for (std::size_t pc = 0; pc < vmf.code.size(); ++pc)
                {
                    auto const& ins = vmf.code[pc];
                    switch (ins.op)
                    {
                        case vm::Op::BeginTry:
                            if (ins.dst < pe.size()
                                && pe[ins.dst].kind == detail::Elem::Kind::None)
                            {
                                if (auto rslot =
                                        infer_catch_record(ins.dst, ins.aux))
                                {
                                    changed |=
                                        join(ins.dst, elem_of_slot(rslot));
                                }
                            }
                            break;
                        case vm::Op::Local:
                            if (ins.aux == 1 && ins.immediate != 0)
                            {
                                changed |= join(
                                    ins.dst,
                                    elem_of_slot(
                                        static_cast<std::uint32_t>(
                                            ins.immediate
                                        )
                                    )
                                );
                            }
                            else
                            {
                                changed |= join(
                                    ins.dst,
                                    detail::elem_from_format(ins.format)
                                );
                            }
                            break;
                        case vm::Op::Allocate:
                            changed |= join(
                                ins.dst,
                                detail::elem_from_format(ins.format)
                            );
                            break;
                        case vm::Op::NewIntegral:
                        {
                            detail::Elem nel =
                                ins.immediate != 0
                                    ? elem_of_slot(
                                          static_cast<std::uint32_t>(
                                              ins.immediate
                                          )
                                      )
                                    : detail::Elem{};
                            changed |= join(
                                ins.dst,
                                nel.has_stride()
                                    ? nel
                                    : detail::elem_from_format(ins.format)
                            );
                            break;
                        }
                        case vm::Op::LocalFloat:
                        {
                            std::uint8_t const b =
                                static_cast<std::uint8_t>(ins.aux / 8);
                            changed |= join(
                                ins.dst,
                                {detail::Elem::Kind::Float, b, true, 0, b}
                            );
                            break;
                        }
                        case vm::Op::LocalPointer:
                            changed |= join(
                                ins.dst,
                                {detail::Elem::Kind::Ptr,
                                 8,
                                 false,
                                 static_cast<std::uint32_t>(ins.immediate),
                                 8}
                            );
                            break;
                        case vm::Op::LocalRecord:
                        case vm::Op::LocalUnion:
                            changed |= join(
                                ins.dst,
                                elem_of_slot(
                                    static_cast<std::uint32_t>(ins.immediate)
                                )
                            );
                            break;
                        case vm::Op::ActivateUnionMember:
                            changed |=
                                join(ins.dst, slot_elem(pe[ins.a], ins.aux));
                            break;
                        case vm::Op::StaticString:
                            changed |= join(
                                ins.dst,
                                {detail::Elem::Kind::Int,
                                 1,
                                 ins.format.sign,
                                 0,
                                 1}
                            );
                            break;
                        case vm::Op::GlobalAddr:
                        {
                            auto const gi =
                                static_cast<std::size_t>(ins.immediate);
                            if (gi < sema_globals.size())
                            {
                                sema::TypeId gt = sema_globals[gi].type;
                                if (gt && types.owns(gt)
                                    && types.get(gt).kind
                                           == sema::TypeKind::Array)
                                {
                                    gt = types.get(gt).element;
                                }
                                changed |= join(
                                    ins.dst,
                                    detail::elem_from_type(types, gt)
                                );
                            }
                            break;
                        }
                        case vm::Op::VAStart:
                            changed |= join(
                                ins.dst,
                                detail::Elem{detail::Elem::Kind::Int, 1, false}
                            );
                            break;
                        case vm::Op::PtrCast:
                            if (ins.aux == 4)
                            {
                                auto el = elem_of_slot(
                                    static_cast<std::uint32_t>(ins.immediate)
                                );
                                if (el.kind != detail::Elem::Kind::None)
                                {
                                    changed |= join(ins.dst, el);
                                }
                            }
                            else if (ins.aux <= 2)
                            {
                                auto const dst_tid = sema::TypeId{
                                    type_owner,
                                    static_cast<std::uint32_t>(ins.immediate)
                                };
                                auto el =
                                    elem_of_slot(pointee_slot_of(dst_tid));
                                if (el.kind != detail::Elem::Kind::None)
                                {
                                    changed |= join(ins.dst, el);
                                }
                            }
                            break;
                        case vm::Op::Project:
                            if (ins.a < pe.size())
                            {
                                changed |= join(
                                    ins.dst,
                                    slot_elem(pe[ins.a], ins.aux)
                                );
                            }
                            break;
                        case vm::Op::RecordCast:
                            if (ins.immediate != 0)
                            {
                                changed |= join(
                                    ins.dst,
                                    elem_of_slot(
                                        static_cast<std::uint32_t>(
                                            ins.immediate
                                        )
                                    )
                                );
                            }
                            break;
                        case vm::Op::Move:
                        case vm::Op::Launder:
                        case vm::Op::BumpGeneration:
                        case vm::Op::Offset:
                        case vm::Op::OffsetBack:
                            if (ins.a < pe.size())
                            {
                                changed |= join(ins.dst, pe[ins.a]);
                            }
                            break;
                        case vm::Op::Load:
                            if (ins.a < pe.size()
                                && pe[ins.a].kind == detail::Elem::Kind::Ptr)
                            {
                                changed |= join(
                                    ins.dst,
                                    elem_of_slot(pe[ins.a].pointee)
                                );
                            }
                            break;
                        case vm::Op::Call:
                            if (ins.aux < infos.size())
                            {
                                changed |= join(
                                    ins.dst,
                                    elem_of_slot(
                                        pointee_slot_of(infos[ins.aux].ret_sema)
                                    )
                                );
                            }
                            break;
                        case vm::Op::CallIndirect:
                        {
                            auto const ftid = sema::TypeId{
                                type_owner,
                                static_cast<std::uint32_t>(ins.immediate)
                            };
                            if (ftid && types.owns(ftid)
                                && types.get(ftid).kind
                                       == sema::TypeKind::Function)
                            {
                                changed |= join(
                                    ins.dst,
                                    elem_of_slot(
                                        pointee_slot_of(types.get(ftid).element)
                                    )
                                );
                            }
                            break;
                        }
                        default:
                            break;
                    }
                }
            }
        }

        // Propagate VM value formats through control flow before lowering.
        struct RegState
        {
            std::vector<cg::Type>     type;
            std::vector<std::uint8_t> float_width;
        };

        std::vector<std::map<std::size_t, RegState>> block_formats(
            vm_funcs.size()
        );
        auto is_float = [](cg::Type t)
        {
            return t == cg::Type::F32 || t == cg::Type::F64;
        };
        for (std::size_t fid = 0; fid < vm_funcs.size(); ++fid)
        {
            auto const& vmf = vm_funcs[fid];
            auto const& pe  = elems[fid];
            auto const  uses_float =
                std::ranges::any_of(infos[fid].param_types, is_float)
                || std::ranges::any_of(
                    pe,
                    [](detail::Elem const& e)
                    {
                        return e.kind == detail::Elem::Kind::Float;
                    }
                )
                || std::ranges::any_of(
                    vmf.code,
                    [&](vm::Instruction const& ins)
                    {
                        if (ins.op == vm::Op::FloatConst
                            || ins.op == vm::Op::BitCast
                            || ins.op == vm::Op::FloatCast
                            || ins.op == vm::Op::LocalFloat)
                        {
                            return true;
                        }
                        if (ins.op == vm::Op::Call && ins.aux < infos.size()
                            && is_float(infos[ins.aux].ret_type))
                        {
                            return true;
                        }
                        if (ins.op == vm::Op::CallIndirect)
                        {
                            auto const ftid = sema::TypeId{
                                type_owner,
                                static_cast<std::uint32_t>(ins.immediate)
                            };
                            if (ftid && types.owns(ftid)
                                && types.get(ftid).kind
                                       == sema::TypeKind::Function)
                            {
                                return is_float(
                                    detail::mir_type_for_sema(
                                        types,
                                        types.get(ftid).element
                                    )
                                );
                            }
                        }
                        return false;
                    }
                );
            if (vmf.code.empty() || !uses_float)
            {
                continue;
            }
            std::vector<std::uint8_t> leader(vmf.code.size());
            leader[0] = 1;
            for (std::size_t pc = 0; pc < vmf.code.size(); ++pc)
            {
                auto const& ins = vmf.code[pc];
                if (ins.op == vm::Op::Jump && ins.aux < leader.size())
                {
                    leader[ins.aux] = 1;
                }
                if (ins.op == vm::Op::Branch)
                {
                    if (ins.b < leader.size())
                    {
                        leader[ins.b] = 1;
                    }
                    if (ins.aux < leader.size())
                    {
                        leader[ins.aux] = 1;
                    }
                }
                if (ins.op == vm::Op::BeginTry)
                {
                    if (ins.aux < leader.size())
                    {
                        leader[ins.aux] = 1;
                    }
                    if (pc + 1 < leader.size())
                    {
                        leader[pc + 1] = 1;
                    }
                }
                if ((ins.op == vm::Op::Jump || ins.op == vm::Op::Branch
                     || ins.op == vm::Op::Return || ins.op == vm::Op::ReturnVoid
                     || ins.op == vm::Op::Throw || ins.op == vm::Op::NonConstant
                     || ins.op == vm::Op::Unsupported)
                    && pc + 1 < leader.size())
                {
                    leader[pc + 1] = 1;
                }
            }
            std::vector<std::size_t>   starts;
            std::vector<std::uint32_t> pc_block(vmf.code.size());
            for (std::size_t pc = 0; pc < leader.size(); ++pc)
            {
                if (leader[pc])
                {
                    starts.push_back(pc);
                }
            }
            for (std::size_t bi = 0; bi < starts.size(); ++bi)
            {
                for (std::size_t pc = starts[bi];
                     pc
                     < (bi + 1 < starts.size() ? starts[bi + 1]
                                               : vmf.code.size());
                     ++pc)
                {
                    pc_block[pc] = static_cast<std::uint32_t>(bi);
                }
            }
            std::vector<std::optional<RegState>> incoming(starts.size());
            RegState                             entry{
                std::vector<cg::Type>(vmf.registers, cg::Type::Void),
                std::vector<std::uint8_t>(vmf.registers)
            };
            for (std::size_t p = 0;
                 p < infos[fid].param_types.size() && p < entry.type.size();
                 ++p)
            {
                entry.type[p] = is_float(infos[fid].param_types[p])
                                    ? infos[fid].param_types[p]
                                    : cg::Type::I64;
                if (p < pe.size() && pe[p].kind == detail::Elem::Kind::Float)
                {
                    entry.float_width[p] =
                        static_cast<std::uint8_t>(pe[p].bytes * 8u);
                }
            }
            incoming[0] = entry;
            std::deque<std::uint32_t> work{0};
            bool                      type_error = false;
            while (!work.empty() && !type_error)
            {
                auto const bi = work.front();
                work.pop_front();
                RegState   state = *incoming[bi];
                auto const end =
                    bi + 1 < starts.size() ? starts[bi + 1] : vmf.code.size();
                auto set = [&](std::uint32_t r, cg::Type t, std::uint8_t w = 0)
                {
                    if (r >= state.type.size())
                    {
                        return;
                    }
                    state.type[r] = is_float(t) ? t : cg::Type::I64;
                    if (w == 0 && r < pe.size()
                        && pe[r].kind == detail::Elem::Kind::Float)
                    {
                        w = static_cast<std::uint8_t>(pe[r].bytes * 8u);
                    }
                    state.float_width[r] = w;
                };
                auto read_ok = [&](std::uint32_t r)
                {
                    if (r < state.type.size()
                        && state.type[r] == cg::Type::Count)
                    {
                        type_error = true;
                    }
                };
                for (std::size_t pc = starts[bi]; pc < end && !type_error; ++pc)
                {
                    auto const& ins = vmf.code[pc];
                    switch (ins.op)
                    {
                        case vm::Op::Move:
                            read_ok(ins.a);
                            set(ins.dst,
                                ins.a < state.type.size() ? state.type[ins.a]
                                                          : cg::Type::I64,
                                ins.a < state.type.size()
                                    ? state.float_width[ins.a]
                                    : 0);
                            break;
                        case vm::Op::FloatConst:
                            set(ins.dst,
                                ins.aux == 32 ? cg::Type::F32 : cg::Type::F64);
                            break;
                        case vm::Op::BitCast:
                            read_ok(ins.a);
                            set(ins.dst, !ins.aux ? cg::Type::I64
                                       : ins.aux == 32 ? cg::Type::F32
                                                       : cg::Type::F64);
                            break;
                        case vm::Op::FloatCast:
                            read_ok(ins.a);
                            set(ins.dst,
                                ins.aux == 32 ? cg::Type::F32 : cg::Type::F64);
                            break;
                        case vm::Op::LocalFloat:
                            set(ins.dst,
                                cg::Type::I64,
                                static_cast<std::uint8_t>(ins.aux));
                            break;
                        case vm::Op::Offset:
                        case vm::Op::OffsetBack:
                            read_ok(ins.a);
                            set(ins.dst,
                                cg::Type::I64,
                                ins.a < state.float_width.size()
                                    ? state.float_width[ins.a]
                                    : 0);
                            break;
                        case vm::Op::Project:
                        case vm::Op::PtrCast:
                            read_ok(ins.a);
                            set(ins.dst, cg::Type::I64, 0);
                            break;
                        case vm::Op::VAStart:
                        case vm::Op::GlobalAddr:
                            set(ins.dst, cg::Type::I64, 0);
                            break;
                        case vm::Op::Load:
                        {
                            read_ok(ins.a);
                            if (ins.a < pe.size()
                                && pe[ins.a].kind == detail::Elem::Kind::Float)
                            {
                                set(ins.dst,
                                    pe[ins.a].bytes == 4 ? cg::Type::F32
                                                         : cg::Type::F64);
                            }
                            else
                            {
                                if (ins.a < state.float_width.size()
                                    && state.float_width[ins.a] == 255)
                                {
                                    type_error = true;
                                }
                                set(ins.dst,
                                    ins.a < state.float_width.size()
                                            && state.float_width[ins.a] == 32
                                        ? cg::Type::F32
                                    : ins.a < state.float_width.size()
                                            && state.float_width[ins.a] == 64
                                        ? cg::Type::F64
                                        : cg::Type::I64);
                            }
                            break;
                        }
                        case vm::Op::Neg:
                            read_ok(ins.a);
                            set(ins.dst,
                                ins.a < state.type.size()
                                        && is_float(state.type[ins.a])
                                    ? state.type[ins.a]
                                    : cg::Type::I64);
                            break;
                        case vm::Op::Add:
                        case vm::Op::Sub:
                        case vm::Op::Mul:
                        case vm::Op::Div:
                        case vm::Op::Eq:
                        case vm::Op::Ne:
                        case vm::Op::Lt:
                        case vm::Op::Le:
                        case vm::Op::Gt:
                        case vm::Op::Ge:
                        {
                            read_ok(ins.a);
                            read_ok(ins.b);
                            cg::Type   ta = ins.a < state.type.size()
                                                ? state.type[ins.a]
                                                : cg::Type::I64;
                            cg::Type   tb = ins.b < state.type.size()
                                                ? state.type[ins.b]
                                                : cg::Type::I64;
                            bool const fp = is_float(ta) || is_float(tb);
                            if (fp && ta != tb)
                            {
                                type_error = true;
                            }
                            set(ins.dst,
                                fp && ins.op != vm::Op::Eq
                                        && ins.op != vm::Op::Ne
                                        && ins.op != vm::Op::Lt
                                        && ins.op != vm::Op::Le
                                        && ins.op != vm::Op::Gt
                                        && ins.op != vm::Op::Ge
                                    ? ta
                                    : cg::Type::I64);
                            break;
                        }
                        case vm::Op::Branch:
                        case vm::Op::Return:
                        case vm::Op::Not:
                        case vm::Op::Cast:
                            read_ok(ins.a);
                            if (ins.op == vm::Op::Not || ins.op == vm::Op::Cast)
                            {
                                set(ins.dst, cg::Type::I64);
                            }
                            break;
                        case vm::Op::Const:
                        case vm::Op::Null:
                        case vm::Op::Reset:
                        case vm::Op::BitNot:
                        case vm::Op::Rem:
                        case vm::Op::And:
                        case vm::Op::Or:
                        case vm::Op::Xor:
                        case vm::Op::Shl:
                        case vm::Op::Shr:
                        case vm::Op::Local:
                        case vm::Op::LocalPointer:
                        case vm::Op::LocalRecord:
                        case vm::Op::LocalUnion:
                        case vm::Op::ActivateUnionMember:
                        case vm::Op::Allocate:
                        case vm::Op::NewIntegral:
                        case vm::Op::PointerDiff:
                        case vm::Op::StaticString:
                        case vm::Op::FuncAddr:
                            set(ins.dst, cg::Type::I64);
                            break;
                        case vm::Op::AtomicXchg:
                        case vm::Op::AtomicXAdd:
                            read_ok(ins.a);
                            read_ok(ins.b);
                            set(ins.dst, cg::Type::I64);
                            break;
                        case vm::Op::AtomicCas:
                            read_ok(ins.a);
                            read_ok(ins.b);
                            read_ok(ins.aux);
                            set(ins.dst, cg::Type::I64);
                            break;
                        case vm::Op::BeginTry:
                            set(ins.dst, cg::Type::I64, 0);
                            break;
                        case vm::Op::Fence:
                            break;
                        case vm::Op::Call:
                            if (ins.aux < infos.size())
                            {
                                set(ins.dst, infos[ins.aux].ret_type);
                            }
                            break;
                        case vm::Op::CallIndirect:
                        {
                            auto const ftid = sema::TypeId{
                                type_owner,
                                static_cast<std::uint32_t>(ins.immediate)
                            };
                            cg::Type rt = cg::Type::I64;
                            if (ftid && types.owns(ftid)
                                && types.get(ftid).kind
                                       == sema::TypeKind::Function)
                            {
                                rt = detail::mir_type_for_sema(
                                    types,
                                    types.get(ftid).element
                                );
                            }
                            set(ins.dst, rt);
                            break;
                        }
                        default:
                            break;
                    }
                }
                if (type_error)
                {
                    break;
                }
                auto const                   last = vmf.code[end - 1];
                std::array<std::uint32_t, 2> succ{
                    cg::invalid_id,
                    cg::invalid_id
                };
                std::size_t succ_count = 0;
                if (last.op == vm::Op::Jump && last.aux < pc_block.size())
                {
                    succ[succ_count++] = pc_block[last.aux];
                }
                else if (last.op == vm::Op::Branch)
                {
                    if (last.b < pc_block.size())
                    {
                        succ[succ_count++] = pc_block[last.b];
                    }
                    if (last.aux < pc_block.size()
                        && pc_block[last.aux] != succ[0])
                    {
                        succ[succ_count++] = pc_block[last.aux];
                    }
                }
                else if (last.op == vm::Op::BeginTry)
                {
                    if (bi + 1 < starts.size())
                    {
                        succ[succ_count++] = static_cast<std::uint32_t>(bi + 1);
                    }
                    if (last.aux < pc_block.size()
                        && (succ_count == 0 || pc_block[last.aux] != succ[0]))
                    {
                        succ[succ_count++] = pc_block[last.aux];
                    }
                }
                else if (
                    last.op != vm::Op::Return && last.op != vm::Op::ReturnVoid
                    && last.op != vm::Op::Throw
                    && last.op != vm::Op::NonConstant
                    && last.op != vm::Op::Unsupported && bi + 1 < starts.size()
                )
                {
                    succ[succ_count++] = static_cast<std::uint32_t>(bi + 1);
                }
                for (std::size_t si = 0; si < succ_count; ++si)
                {
                    auto& dst     = incoming[succ[si]];
                    bool  changed = false;
                    if (!dst)
                    {
                        dst     = state;
                        changed = true;
                    }
                    else
                    {
                        for (std::size_t r = 0; r < state.type.size(); ++r)
                        {
                            auto&      t = dst->type[r];
                            auto const v = state.type[r];
                            if (t == cg::Type::Void)
                            {
                                if (v != cg::Type::Void)
                                {
                                    t       = v;
                                    changed = true;
                                }
                            }
                            else if (
                                v != cg::Type::Void && t != v
                                && t != cg::Type::Count
                            )
                            {
                                t       = cg::Type::Count;
                                changed = true;
                            }
                            auto&      w  = dst->float_width[r];
                            auto const vw = state.float_width[r];
                            if (!w)
                            {
                                if (vw)
                                {
                                    w       = vw;
                                    changed = true;
                                }
                            }
                            else if (vw && w != vw && w != 255)
                            {
                                w       = 255;
                                changed = true;
                            }
                        }
                    }
                    if (changed)
                    {
                        work.push_back(succ[si]);
                    }
                }
            }
            if (type_error)
            {
                auto const name = id_to_sym[fid]
                                      ? scopes.get(id_to_sym[fid]).name
                                      : std::format("__light_fn_{}", fid);
                cg::diag_error_code(
                    diag,
                    cg::DiagCode::BackendUnsupportedLowering,
                    "native lowering cannot resolve floating register types at "
                    "a control-flow join in function '{}'",
                    name
                );
                return nullptr;
            }
            for (std::size_t bi = 0; bi < starts.size(); ++bi)
            {
                if (incoming[bi])
                {
                    block_formats[fid].emplace(
                        starts[bi],
                        std::move(*incoming[bi])
                    );
                }
            }
        }

        // NPABI RTTI & virtual base runtime helpers (emitted on demand).
        cg::SymbolId luna_dyn_cast_sym     = cg::invalid_id;
        cg::SymbolId luna_rtti_to_slot_sym = cg::invalid_id;
        auto         rtti_sym_for_slot = [&](std::uint32_t slot) -> cg::SymbolId
        {
            if (!slot)
            {
                return cg::invalid_id;
            }
            auto cls = abi_model.ClassOf(types, sema::TypeId{type_owner, slot});
            if (!cls)
            {
                return cg::invalid_id;
            }
            return mod->symbol(ne::TypeInfoSym(abi_model.model.classes[*cls]));
        };
        {
            bool                              uses_rtti       = false;
            bool                              uses_rtti_slots = false;
            std::unordered_set<std::uint32_t> needed_rtti_slots;
            for (std::size_t fid = 0; fid < vm_funcs.size(); ++fid)
            {
                if (thunk_slot.contains(static_cast<std::uint32_t>(fid)))
                {
                    continue;
                }
                auto const& pe = elems[fid];
                for (auto const& ins : vm_funcs[fid].code)
                {
                    if (ins.op == vm::Op::RecordTag)
                    {
                        uses_rtti       = true;
                        uses_rtti_slots = true;
                    }
                    else if (ins.op == vm::Op::RecordCast)
                    {
                        uses_rtti = true;
                        if (ins.a < pe.size() && pe[ins.a].is_record())
                        {
                            needed_rtti_slots.insert(pe[ins.a].pointee);
                        }
                        if (ins.immediate != 0)
                        {
                            needed_rtti_slots.insert(
                                static_cast<std::uint32_t>(ins.immediate)
                            );
                        }
                    }
                    else if (
                        ins.op == vm::Op::Project && ins.a < pe.size()
                        && pe[ins.a].is_record()
                    )
                    {
                        if (auto const* rec = types.record(
                                sema::TypeId{type_owner, pe[ins.a].pointee}
                            ))
                        {
                            if (ins.aux < rec->bases.size()
                                && rec->bases[ins.aux].is_virtual)
                            {
                                uses_rtti = true;
                                needed_rtti_slots.insert(
                                    types
                                        .unqualified_existing(
                                            rec->bases[ins.aux].type
                                        )
                                        .slot
                                );
                            }
                        }
                    }
                }
            }
            if (uses_rtti)
            {
                auto emit_rtti_img = [&](ne::Image const& image)
                {
                    if (!emitted_abi.insert(image.symbol).second)
                    {
                        return;
                    }
                    auto sym = mod->add_data(
                        image.symbol,
                        static_cast<std::uint32_t>(image.bytes.size()),
                        image.align,
                        image.bytes.data(),
                        image.read_only ? cg::DataSec::RO : cg::DataSec::RW,
                        cg::Binding::Weak
                    );
                    if (sym == cg::invalid_id)
                    {
                        return;
                    }
                    for (auto const& r : image.relocs)
                    {
                        mod->add_data_reloc(
                            sym,
                            r.at,
                            mod->symbol(r.symbol),
                            r.addend,
                            true
                        );
                    }
                };
                std::unordered_set<std::uint32_t> seen_cls;
                auto ensure_cls_rtti = [&](auto&& self, std::uint32_t c) -> void
                {
                    if (!seen_cls.insert(c).second)
                    {
                        return;
                    }
                    emit_rtti_img(
                        ne::EmitTypeName(
                            abi_model.model,
                            c,
                            ne::Linkage::Comdat
                        )
                    );
                    emit_rtti_img(
                        ne::EmitTypeInfo(
                            abi_model.model,
                            c,
                            ne::Linkage::Comdat
                        )
                    );
                    for (auto const& bs : abi_model.model.at(c).bases)
                    {
                        self(self, bs.cls);
                    }
                };
                for (std::uint32_t rslot : needed_rtti_slots)
                {
                    if (auto cls = abi_model.ClassOf(
                            types,
                            sema::TypeId{type_owner, rslot}
                        ))
                    {
                        ensure_cls_rtti(ensure_cls_rtti, *cls);
                    }
                }

                auto arr_ptr = [](cg::Builder& hb,
                                  cg::ValueId  base,
                                  cg::ValueId  idx) -> cg::ValueId
                {
                    cg::ValueId off = hb.binary(
                        cg::Op::Mul,
                        idx,
                        hb.iconst(cg::Type::I64, 8)
                    );
                    cg::ValueId ai = hb.binary(
                        cg::Op::Add,
                        hb.cast(cg::Op::Bitcast, cg::Type::I64, base),
                        off
                    );
                    return hb.cast(cg::Op::Bitcast, cg::Type::Ptr, ai);
                };
                auto arr_get = [&](cg::Builder& hb,
                                   cg::ValueId  base,
                                   cg::ValueId  idx) -> cg::ValueId
                {
                    return hb.load(cg::Type::I64, arr_ptr(hb, base, idx));
                };
                auto arr_set = [&](cg::Builder& hb,
                                   cg::ValueId  base,
                                   cg::ValueId  idx,
                                   cg::ValueId  val)
                {
                    hb.store(arr_ptr(hb, base, idx), val);
                };

                // 1. __luna_cstr_eq(Ptr a, Ptr b) -> I64
                std::array<cg::Type, 2> cstr_p{cg::Type::Ptr, cg::Type::Ptr};
                cg::Func*               cstr_fn = mod->add_function(
                    "__luna_cstr_eq",
                    cg::Type::I64,
                    cstr_p,
                    false,
                    cg::Binding::Local
                );
                {
                    cg::Builder hb(*mod, *cstr_fn);
                    cg::ValueId idx_s = hb.alloca_in_entry(8, 8);
                    hb.store(idx_s, hb.iconst(cg::Type::I64, 0));
                    cg::BlockId loop_b = hb.new_block(),
                                next_b = hb.new_block(), eq_b = hb.new_block(),
                                diff_b = hb.new_block();
                    hb.br(loop_b);
                    hb.block       = loop_b;
                    cg::ValueId i  = hb.load(cg::Type::I64, idx_s);
                    cg::ValueId ca = hb.load(
                        cg::Type::I8,
                        hb.cast(
                            cg::Op::Bitcast,
                            cg::Type::Ptr,
                            hb.binary(
                                cg::Op::Add,
                                hb.cast(
                                    cg::Op::Bitcast,
                                    cg::Type::I64,
                                    cstr_fn->param(0)
                                ),
                                i
                            )
                        )
                    );
                    cg::ValueId cb = hb.load(
                        cg::Type::I8,
                        hb.cast(
                            cg::Op::Bitcast,
                            cg::Type::Ptr,
                            hb.binary(
                                cg::Op::Add,
                                hb.cast(
                                    cg::Op::Bitcast,
                                    cg::Type::I64,
                                    cstr_fn->param(1)
                                ),
                                i
                            )
                        )
                    );
                    hb.condbr(hb.icmp(cg::ICmp::Eq, ca, cb), next_b, diff_b);
                    hb.block = next_b;
                    hb.store(
                        idx_s,
                        hb.binary(cg::Op::Add, i, hb.iconst(cg::Type::I64, 1))
                    );
                    hb.condbr(
                        hb.icmp(cg::ICmp::Eq, ca, hb.iconst(cg::Type::I8, 0)),
                        eq_b,
                        loop_b
                    );
                    hb.block = eq_b;
                    hb.ret(hb.iconst(cg::Type::I64, 1));
                    hb.block = diff_b;
                    hb.ret(hb.iconst(cg::Type::I64, 0));
                }

                // 2. __luna_rtti_eq(Ptr a, Ptr b) -> I64
                cg::Func* req_fn = mod->add_function(
                    "__luna_rtti_eq",
                    cg::Type::I64,
                    cstr_p,
                    false,
                    cg::Binding::Local
                );
                {
                    cg::Builder hb(*mod, *req_fn);
                    cg::ValueId pa = hb.cast(
                        cg::Op::Bitcast,
                        cg::Type::I64,
                        req_fn->param(0)
                    );
                    cg::ValueId pb = hb.cast(
                        cg::Op::Bitcast,
                        cg::Type::I64,
                        req_fn->param(1)
                    );
                    cg::BlockId same_b = hb.new_block(),
                                chk_nz = hb.new_block(), chk_h = hb.new_block(),
                                chk_s = hb.new_block(), zero_b = hb.new_block();
                    hb.condbr(hb.icmp(cg::ICmp::Eq, pa, pb), same_b, chk_nz);
                    hb.block = same_b;
                    hb.ret(hb.iconst(cg::Type::I64, 1));
                    hb.block          = chk_nz;
                    cg::BlockId chk_b = hb.new_block();
                    hb.condbr(
                        hb.icmp(cg::ICmp::Ne, pa, hb.iconst(cg::Type::I64, 0)),
                        chk_b,
                        zero_b
                    );
                    hb.block = chk_b;
                    hb.condbr(
                        hb.icmp(cg::ICmp::Ne, pb, hb.iconst(cg::Type::I64, 0)),
                        chk_h,
                        zero_b
                    );
                    hb.block = zero_b;
                    hb.ret(hb.iconst(cg::Type::I64, 0));
                    hb.block = chk_h;
                    cg::ValueId ha =
                        hb.load(cg::Type::I64, req_fn->param(0), 0);
                    cg::ValueId hb_ =
                        hb.load(cg::Type::I64, req_fn->param(1), 0);
                    hb.condbr(hb.icmp(cg::ICmp::Eq, ha, hb_), chk_s, zero_b);
                    hb.block = chk_s;
                    cg::ValueId fa =
                        hb.binary(cg::Op::Add, pa, hb.iconst(cg::Type::I64, 8));
                    cg::ValueId fb =
                        hb.binary(cg::Op::Add, pb, hb.iconst(cg::Type::I64, 8));
                    cg::ValueId ra = hb.cast(
                        cg::Op::SExt,
                        cg::Type::I64,
                        hb.load(
                            cg::Type::I32,
                            hb.cast(cg::Op::Bitcast, cg::Type::Ptr, fa)
                        )
                    );
                    cg::ValueId rb = hb.cast(
                        cg::Op::SExt,
                        cg::Type::I64,
                        hb.load(
                            cg::Type::I32,
                            hb.cast(cg::Op::Bitcast, cg::Type::Ptr, fb)
                        )
                    );
                    std::array<cg::ValueId, 2> sargs{
                        hb.cast(
                            cg::Op::Bitcast,
                            cg::Type::Ptr,
                            hb.binary(cg::Op::Add, fa, ra)
                        ),
                        hb.cast(
                            cg::Op::Bitcast,
                            cg::Type::Ptr,
                            hb.binary(cg::Op::Add, fb, rb)
                        )
                    };
                    hb.ret(hb.call(cstr_fn->symbol, cg::Type::I64, sargs));
                }

                // 3. __luna_rtti_nbases(Ptr rtti) -> I64
                std::array<cg::Type, 1> nbp{cg::Type::Ptr};
                cg::Func*               nbase_fn = mod->add_function(
                    "__luna_rtti_nbases",
                    cg::Type::I64,
                    nbp,
                    false,
                    cg::Binding::Local
                );
                {
                    cg::Builder hb(*mod, *nbase_fn);
                    cg::ValueId k = hb.cast(
                        cg::Op::ZExt,
                        cg::Type::I64,
                        hb.load(cg::Type::I16, nbase_fn->param(0), 12)
                    );
                    cg::BlockId si_b = hb.new_block(), not_si = hb.new_block(),
                                vmi_b = hb.new_block(), zero_b = hb.new_block();
                    hb.condbr(
                        hb.icmp(cg::ICmp::Eq, k, hb.iconst(cg::Type::I64, 3)),
                        si_b,
                        not_si
                    );
                    hb.block = si_b;
                    hb.ret(hb.iconst(cg::Type::I64, 1));
                    hb.block = not_si;
                    hb.condbr(
                        hb.icmp(cg::ICmp::Eq, k, hb.iconst(cg::Type::I64, 4)),
                        vmi_b,
                        zero_b
                    );
                    hb.block = vmi_b;
                    hb.ret(hb.cast(
                        cg::Op::ZExt,
                        cg::Type::I64,
                        hb.load(cg::Type::I32, nbase_fn->param(0), 20)
                    ));
                    hb.block = zero_b;
                    hb.ret(hb.iconst(cg::Type::I64, 0));
                }

                // 4. __luna_resolve_child(Ptr cur_rtti, I64 cur_obj, I64 bi,
                // Ptr vb_rtti, Ptr vb_obj, I64 vb_cnt, Ptr out_obj, Ptr
                // out_pub) -> Ptr
                std::array<cg::Type, 8> rcp{
                    cg::Type::Ptr,
                    cg::Type::I64,
                    cg::Type::I64,
                    cg::Type::Ptr,
                    cg::Type::Ptr,
                    cg::Type::I64,
                    cg::Type::Ptr,
                    cg::Type::Ptr
                };
                cg::Func* rchild_fn = mod->add_function(
                    "__luna_resolve_child",
                    cg::Type::Ptr,
                    rcp,
                    false,
                    cg::Binding::Local
                );
                {
                    cg::Builder hb(*mod, *rchild_fn);
                    cg::ValueId cr   = rchild_fn->param(0),
                                co   = rchild_fn->param(1),
                                bi   = rchild_fn->param(2);
                    cg::ValueId vbr  = rchild_fn->param(3),
                                vbo  = rchild_fn->param(4),
                                vbc  = rchild_fn->param(5);
                    cg::ValueId oobj = rchild_fn->param(6),
                                opub = rchild_fn->param(7);
                    cg::ValueId cr_i =
                        hb.cast(cg::Op::Bitcast, cg::Type::I64, cr);
                    cg::ValueId k = hb.cast(
                        cg::Op::ZExt,
                        cg::Type::I64,
                        hb.load(cg::Type::I16, cr, 12)
                    );
                    cg::BlockId si_b = hb.new_block(), vmi_b = hb.new_block(),
                                nv_b = hb.new_block(), virt_b = hb.new_block();
                    cg::BlockId vloop = hb.new_block(), vchk = hb.new_block(),
                                vhit = hb.new_block(), vmiss = hb.new_block();
                    hb.condbr(
                        hb.icmp(cg::ICmp::Eq, k, hb.iconst(cg::Type::I64, 3)),
                        si_b,
                        vmi_b
                    );
                    hb.block       = si_b;
                    cg::ValueId fa = hb.binary(
                        cg::Op::Add,
                        cr_i,
                        hb.iconst(cg::Type::I64, 16)
                    );
                    cg::ValueId srel = hb.cast(
                        cg::Op::SExt,
                        cg::Type::I64,
                        hb.load(
                            cg::Type::I32,
                            hb.cast(cg::Op::Bitcast, cg::Type::Ptr, fa)
                        )
                    );
                    hb.store(oobj, co);
                    hb.store(opub, hb.iconst(cg::Type::I64, 1));
                    hb.ret(hb.cast(
                        cg::Op::Bitcast,
                        cg::Type::Ptr,
                        hb.binary(cg::Op::Add, fa, srel)
                    ));
                    hb.block       = vmi_b;
                    cg::ValueId at = hb.binary(
                        cg::Op::Add,
                        hb.binary(
                            cg::Op::Add,
                            cr_i,
                            hb.iconst(cg::Type::I64, 24)
                        ),
                        hb.binary(cg::Op::Mul, bi, hb.iconst(cg::Type::I64, 8))
                    );
                    cg::ValueId vrel = hb.cast(
                        cg::Op::SExt,
                        cg::Type::I64,
                        hb.load(
                            cg::Type::I32,
                            hb.cast(cg::Op::Bitcast, cg::Type::Ptr, at)
                        )
                    );
                    cg::ValueId br_i = hb.binary(cg::Op::Add, at, vrel);
                    cg::ValueId of32 = hb.load(
                        cg::Type::I32,
                        hb.cast(
                            cg::Op::Bitcast,
                            cg::Type::Ptr,
                            hb.binary(
                                cg::Op::Add,
                                at,
                                hb.iconst(cg::Type::I64, 4)
                            )
                        )
                    );
                    cg::ValueId of64 =
                        hb.cast(cg::Op::ZExt, cg::Type::I64, of32);
                    cg::ValueId pub = hb.binary(
                        cg::Op::And,
                        hb.binary(
                            cg::Op::LShr,
                            of64,
                            hb.iconst(cg::Type::I64, 1)
                        ),
                        hb.iconst(cg::Type::I64, 1)
                    );
                    hb.store(opub, pub);
                    hb.condbr(
                        hb.icmp(
                            cg::ICmp::Eq,
                            hb.binary(
                                cg::Op::And,
                                of64,
                                hb.iconst(cg::Type::I64, 1)
                            ),
                            hb.iconst(cg::Type::I64, 0)
                        ),
                        nv_b,
                        virt_b
                    );
                    hb.block            = nv_b;
                    cg::ValueId off_i64 = hb.cast(
                        cg::Op::SExt,
                        cg::Type::I64,
                        hb.binary(
                            cg::Op::AShr,
                            of32,
                            hb.iconst(cg::Type::I32, 8)
                        )
                    );
                    hb.store(oobj, hb.binary(cg::Op::Add, co, off_i64));
                    hb.ret(hb.cast(cg::Op::Bitcast, cg::Type::Ptr, br_i));
                    hb.block       = virt_b;
                    cg::ValueId li = hb.alloca_in_entry(8, 8);
                    hb.store(li, hb.iconst(cg::Type::I64, 0));
                    hb.br(vloop);
                    hb.block          = vloop;
                    cg::ValueId cur_i = hb.load(cg::Type::I64, li);
                    hb.condbr(hb.icmp(cg::ICmp::ULt, cur_i, vbc), vchk, vmiss);
                    hb.block = vchk;
                    std::array<cg::ValueId, 2> rargs{
                        hb.cast(cg::Op::Bitcast, cg::Type::Ptr, br_i),
                        hb.cast(
                            cg::Op::Bitcast,
                            cg::Type::Ptr,
                            arr_get(hb, vbr, cur_i)
                        )
                    };
                    cg::ValueId eq =
                        hb.call(req_fn->symbol, cg::Type::I64, rargs);
                    hb.store(
                        li,
                        hb.binary(
                            cg::Op::Add,
                            cur_i,
                            hb.iconst(cg::Type::I64, 1)
                        )
                    );
                    hb.condbr(
                        hb.icmp(cg::ICmp::Ne, eq, hb.iconst(cg::Type::I64, 0)),
                        vhit,
                        vloop
                    );
                    hb.block = vhit;
                    hb.store(oobj, arr_get(hb, vbo, cur_i));
                    hb.ret(hb.cast(cg::Op::Bitcast, cg::Type::Ptr, br_i));
                    hb.block = vmiss;
                    hb.store(oobj, co);
                    hb.ret(hb.cast(cg::Op::Bitcast, cg::Type::Ptr, br_i));
                }

                // 5. __luna_rtti_reaches(Ptr sr, I64 so, Ptr nr, I64 no, Ptr
                // vbr, Ptr vbo, I64 vbc) -> I64
                std::array<cg::Type, 7> rp{
                    cg::Type::Ptr,
                    cg::Type::I64,
                    cg::Type::Ptr,
                    cg::Type::I64,
                    cg::Type::Ptr,
                    cg::Type::Ptr,
                    cg::Type::I64
                };
                cg::Func* reach_fn = mod->add_function(
                    "__luna_rtti_reaches",
                    cg::Type::I64,
                    rp,
                    false,
                    cg::Binding::Local
                );
                {
                    cg::Builder hb(*mod, *reach_fn);
                    cg::ValueId stk_r  = hb.alloca_in_entry(64 * 8, 8);
                    cg::ValueId stk_o  = hb.alloca_in_entry(64 * 8, 8);
                    cg::ValueId sp_s   = hb.alloca_in_entry(8, 8);
                    cg::ValueId bi_s   = hb.alloca_in_entry(8, 8);
                    cg::ValueId oobj_s = hb.alloca_in_entry(8, 8),
                                opub_s = hb.alloca_in_entry(8, 8);
                    arr_set(
                        hb,
                        stk_r,
                        hb.iconst(cg::Type::I64, 0),
                        hb.cast(
                            cg::Op::Bitcast,
                            cg::Type::I64,
                            reach_fn->param(0)
                        )
                    );
                    arr_set(
                        hb,
                        stk_o,
                        hb.iconst(cg::Type::I64, 0),
                        reach_fn->param(1)
                    );
                    hb.store(sp_s, hb.iconst(cg::Type::I64, 1));
                    cg::BlockId loop_b = hb.new_block(), pop_b = hb.new_block(),
                                chk_r    = hb.new_block(),
                                expand_b = hb.new_block();
                    cg::BlockId cloop = hb.new_block(), cbody = hb.new_block(),
                                cpush = hb.new_block(), hit_b = hb.new_block(),
                                fail_b = hb.new_block();
                    hb.br(loop_b);
                    hb.block       = loop_b;
                    cg::ValueId sp = hb.load(cg::Type::I64, sp_s);
                    hb.condbr(
                        hb.icmp(cg::ICmp::UGt, sp, hb.iconst(cg::Type::I64, 0)),
                        pop_b,
                        fail_b
                    );
                    hb.block = pop_b;
                    cg::ValueId nsp =
                        hb.binary(cg::Op::Sub, sp, hb.iconst(cg::Type::I64, 1));
                    hb.store(sp_s, nsp);
                    cg::ValueId cur_r = hb.cast(
                        cg::Op::Bitcast,
                        cg::Type::Ptr,
                        arr_get(hb, stk_r, nsp)
                    );
                    cg::ValueId cur_o = arr_get(hb, stk_o, nsp);
                    hb.condbr(
                        hb.icmp(cg::ICmp::Eq, cur_o, reach_fn->param(3)),
                        chk_r,
                        expand_b
                    );
                    hb.block = chk_r;
                    std::array<cg::ValueId, 2> eq_a{cur_r, reach_fn->param(2)};
                    hb.condbr(
                        hb.icmp(
                            cg::ICmp::Ne,
                            hb.call(req_fn->symbol, cg::Type::I64, eq_a),
                            hb.iconst(cg::Type::I64, 0)
                        ),
                        hit_b,
                        expand_b
                    );
                    hb.block = hit_b;
                    hb.ret(hb.iconst(cg::Type::I64, 1));
                    hb.block = expand_b;
                    std::array<cg::ValueId, 1> nb_a{cur_r};
                    cg::ValueId                nb =
                        hb.call(nbase_fn->symbol, cg::Type::I64, nb_a);
                    hb.store(bi_s, hb.iconst(cg::Type::I64, 0));
                    hb.br(cloop);
                    hb.block       = cloop;
                    cg::ValueId bi = hb.load(cg::Type::I64, bi_s);
                    hb.condbr(hb.icmp(cg::ICmp::ULt, bi, nb), cbody, loop_b);
                    hb.block = cbody;
                    std::array<cg::ValueId, 8> rc_a{
                        cur_r,
                        cur_o,
                        bi,
                        reach_fn->param(4),
                        reach_fn->param(5),
                        reach_fn->param(6),
                        oobj_s,
                        opub_s
                    };
                    cg::ValueId child_r =
                        hb.call(rchild_fn->symbol, cg::Type::Ptr, rc_a);
                    hb.store(
                        bi_s,
                        hb.binary(cg::Op::Add, bi, hb.iconst(cg::Type::I64, 1))
                    );
                    cg::ValueId cpub     = hb.load(cg::Type::I64, opub_s);
                    cg::ValueId cur_sp   = hb.load(cg::Type::I64, sp_s);
                    cg::ValueId can_push = hb.binary(
                        cg::Op::And,
                        hb.cast(
                            cg::Op::ZExt,
                            cg::Type::I64,
                            hb.icmp(
                                cg::ICmp::Ne,
                                cpub,
                                hb.iconst(cg::Type::I64, 0)
                            )
                        ),
                        hb.cast(
                            cg::Op::ZExt,
                            cg::Type::I64,
                            hb.icmp(
                                cg::ICmp::ULt,
                                cur_sp,
                                hb.iconst(cg::Type::I64, 64)
                            )
                        )
                    );
                    hb.condbr(
                        hb.icmp(
                            cg::ICmp::Ne,
                            can_push,
                            hb.iconst(cg::Type::I64, 0)
                        ),
                        cpush,
                        cloop
                    );
                    hb.block = cpush;
                    arr_set(
                        hb,
                        stk_r,
                        cur_sp,
                        hb.cast(cg::Op::Bitcast, cg::Type::I64, child_r)
                    );
                    arr_set(hb, stk_o, cur_sp, hb.load(cg::Type::I64, oobj_s));
                    hb.store(
                        sp_s,
                        hb.binary(
                            cg::Op::Add,
                            cur_sp,
                            hb.iconst(cg::Type::I64, 1)
                        )
                    );
                    hb.br(cloop);
                    hb.block = fail_b;
                    hb.ret(hb.iconst(cg::Type::I64, 0));
                }

                // 6. __luna_dynamic_cast(Ptr subobj, Ptr src_rtti, Ptr
                // dst_rtti, I64 mode) -> Ptr
                std::array<cg::Type, 4> dcp{
                    cg::Type::Ptr,
                    cg::Type::Ptr,
                    cg::Type::Ptr,
                    cg::Type::I64
                };
                cg::Func* dc_fn = mod->add_function(
                    "__luna_dynamic_cast",
                    cg::Type::Ptr,
                    dcp,
                    false,
                    cg::Binding::Local
                );
                luna_dyn_cast_sym = dc_fn->symbol;
                {
                    cg::Builder hb(*mod, *dc_fn);
                    cg::ValueId sub = dc_fn->param(0), sr = dc_fn->param(1),
                                dr = dc_fn->param(2), md = dc_fn->param(3);
                    cg::ValueId dfs_r   = hb.alloca_in_entry(64 * 8, 8),
                                dfs_idx = hb.alloca_in_entry(64 * 8, 8),
                                dfs_isv = hb.alloca_in_entry(64 * 8, 8);
                    cg::ValueId dfs_sp  = hb.alloca_in_entry(8, 8);
                    cg::ValueId vb_r    = hb.alloca_in_entry(64 * 8, 8),
                                vb_o    = hb.alloca_in_entry(64 * 8, 8),
                                vb_cnt  = hb.alloca_in_entry(8, 8);
                    cg::ValueId stk_o   = hb.alloca_in_entry(64 * 8, 8),
                                stk_p   = hb.alloca_in_entry(64 * 8, 8);
                    cg::ValueId cnd_o   = hb.alloca_in_entry(16 * 8, 8),
                                cnd_r   = hb.alloca_in_entry(16 * 8, 8),
                                cnd_p   = hb.alloca_in_entry(16 * 8, 8),
                                cnd_cnt = hb.alloca_in_entry(8, 8);
                    cg::ValueId src_pub = hb.alloca_in_entry(8, 8),
                                li_s    = hb.alloca_in_entry(8, 8);
                    cg::ValueId oobj_s  = hb.alloca_in_entry(8, 8),
                                opub_s  = hb.alloca_in_entry(8, 8);
                    cg::ValueId cnt_a   = hb.alloca_in_entry(8, 8),
                                obj_a   = hb.alloca_in_entry(8, 8);
                    cg::ValueId pcnt_a  = hb.alloca_in_entry(8, 8),
                                pobj_a  = hb.alloca_in_entry(8, 8);

                    cg::ValueId sub_i =
                        hb.cast(cg::Op::Bitcast, cg::Type::I64, sub);
                    cg::BlockId null_b = hb.new_block(), ok_b = hb.new_block();
                    hb.condbr(
                        hb.icmp(
                            cg::ICmp::Eq,
                            sub_i,
                            hb.iconst(cg::Type::I64, 0)
                        ),
                        null_b,
                        ok_b
                    );
                    hb.block = null_b;
                    hb.ret(hb.cast(
                        cg::Op::Bitcast,
                        cg::Type::Ptr,
                        hb.iconst(cg::Type::I64, 0)
                    ));

                    hb.block         = ok_b;
                    cg::ValueId vptr = hb.load(cg::Type::I64, sub, 0);
                    cg::ValueId otop = hb.cast(
                        cg::Op::SExt,
                        cg::Type::I64,
                        hb.load(
                            cg::Type::I32,
                            hb.cast(
                                cg::Op::Bitcast,
                                cg::Type::Ptr,
                                hb.binary(
                                    cg::Op::Sub,
                                    vptr,
                                    hb.iconst(cg::Type::I64, 8)
                                )
                            )
                        )
                    );
                    cg::ValueId comp_i  = hb.binary(cg::Op::Add, sub_i, otop);
                    cg::ValueId comp_vp = hb.load(
                        cg::Type::I64,
                        hb.cast(cg::Op::Bitcast, cg::Type::Ptr, comp_i),
                        0
                    );
                    cg::ValueId rf = hb.binary(
                        cg::Op::Sub,
                        vptr,
                        hb.iconst(cg::Type::I64, 4)
                    );
                    cg::ValueId dr_i = hb.binary(
                        cg::Op::Add,
                        rf,
                        hb.cast(
                            cg::Op::SExt,
                            cg::Type::I64,
                            hb.load(
                                cg::Type::I32,
                                hb.cast(cg::Op::Bitcast, cg::Type::Ptr, rf)
                            )
                        )
                    );

                    // Step 2: collect post-order vbases
                    arr_set(hb, dfs_r, hb.iconst(cg::Type::I64, 0), dr_i);
                    arr_set(
                        hb,
                        dfs_idx,
                        hb.iconst(cg::Type::I64, 0),
                        hb.iconst(cg::Type::I64, 0)
                    );
                    arr_set(
                        hb,
                        dfs_isv,
                        hb.iconst(cg::Type::I64, 0),
                        hb.iconst(cg::Type::I64, 0)
                    );
                    hb.store(dfs_sp, hb.iconst(cg::Type::I64, 1));
                    hb.store(vb_cnt, hb.iconst(cg::Type::I64, 0));

                    cg::BlockId vbh = hb.new_block(), vbs = hb.new_block(),
                                vbc = hb.new_block(), vbps = hb.new_block();
                    cg::BlockId vbm = hb.new_block(), vbdl = hb.new_block(),
                                vbdchk = hb.new_block(), vbadd = hb.new_block(),
                                vbdone = hb.new_block();
                    hb.br(vbh);
                    hb.block       = vbh;
                    cg::ValueId sp = hb.load(cg::Type::I64, dfs_sp);
                    hb.condbr(
                        hb.icmp(cg::ICmp::UGt, sp, hb.iconst(cg::Type::I64, 0)),
                        vbs,
                        vbdone
                    );
                    hb.block = vbs;
                    cg::ValueId top =
                        hb.binary(cg::Op::Sub, sp, hb.iconst(cg::Type::I64, 1));
                    cg::ValueId                cur = arr_get(hb, dfs_r, top);
                    cg::ValueId                bi  = arr_get(hb, dfs_idx, top);
                    std::array<cg::ValueId, 1> nb_a{
                        hb.cast(cg::Op::Bitcast, cg::Type::Ptr, cur)
                    };
                    cg::ValueId nb =
                        hb.call(nbase_fn->symbol, cg::Type::I64, nb_a);
                    hb.condbr(hb.icmp(cg::ICmp::ULt, bi, nb), vbc, vbps);
                    hb.block = vbc;
                    arr_set(
                        hb,
                        dfs_idx,
                        top,
                        hb.binary(cg::Op::Add, bi, hb.iconst(cg::Type::I64, 1))
                    );
                    cg::ValueId k = hb.cast(
                        cg::Op::ZExt,
                        cg::Type::I64,
                        hb.load(
                            cg::Type::I16,
                            hb.cast(cg::Op::Bitcast, cg::Type::Ptr, cur),
                            12
                        )
                    );
                    cg::BlockId vsi = hb.new_block(), vvmi = hb.new_block(),
                                vpush = hb.new_block();
                    hb.condbr(
                        hb.icmp(cg::ICmp::Eq, k, hb.iconst(cg::Type::I64, 3)),
                        vsi,
                        vvmi
                    );
                    hb.block        = vsi;
                    cg::ValueId sfa = hb.binary(
                        cg::Op::Add,
                        cur,
                        hb.iconst(cg::Type::I64, 16)
                    );
                    cg::ValueId scr = hb.binary(
                        cg::Op::Add,
                        sfa,
                        hb.cast(
                            cg::Op::SExt,
                            cg::Type::I64,
                            hb.load(
                                cg::Type::I32,
                                hb.cast(cg::Op::Bitcast, cg::Type::Ptr, sfa)
                            )
                        )
                    );
                    hb.store(oobj_s, scr);
                    hb.store(opub_s, hb.iconst(cg::Type::I64, 0));
                    hb.br(vpush);
                    hb.block        = vvmi;
                    cg::ValueId vat = hb.binary(
                        cg::Op::Add,
                        hb.binary(
                            cg::Op::Add,
                            cur,
                            hb.iconst(cg::Type::I64, 24)
                        ),
                        hb.binary(cg::Op::Mul, bi, hb.iconst(cg::Type::I64, 8))
                    );
                    cg::ValueId vcr = hb.binary(
                        cg::Op::Add,
                        vat,
                        hb.cast(
                            cg::Op::SExt,
                            cg::Type::I64,
                            hb.load(
                                cg::Type::I32,
                                hb.cast(cg::Op::Bitcast, cg::Type::Ptr, vat)
                            )
                        )
                    );
                    cg::ValueId vof = hb.cast(
                        cg::Op::ZExt,
                        cg::Type::I64,
                        hb.load(
                            cg::Type::I32,
                            hb.cast(
                                cg::Op::Bitcast,
                                cg::Type::Ptr,
                                hb.binary(
                                    cg::Op::Add,
                                    vat,
                                    hb.iconst(cg::Type::I64, 4)
                                )
                            )
                        )
                    );
                    hb.store(oobj_s, vcr);
                    hb.store(
                        opub_s,
                        hb.binary(cg::Op::And, vof, hb.iconst(cg::Type::I64, 1))
                    );
                    hb.br(vpush);
                    hb.block = vpush;
                    hb.condbr(
                        hb.icmp(
                            cg::ICmp::ULt,
                            sp,
                            hb.iconst(cg::Type::I64, 64)
                        ),
                        vbm,
                        vbh
                    );
                    hb.block = vbm;
                    arr_set(hb, dfs_r, sp, hb.load(cg::Type::I64, oobj_s));
                    arr_set(hb, dfs_idx, sp, hb.iconst(cg::Type::I64, 0));
                    arr_set(hb, dfs_isv, sp, hb.load(cg::Type::I64, opub_s));
                    hb.store(
                        dfs_sp,
                        hb.binary(cg::Op::Add, sp, hb.iconst(cg::Type::I64, 1))
                    );
                    hb.br(vbh);

                    hb.block = vbps;
                    hb.store(dfs_sp, top);
                    hb.condbr(
                        hb.icmp(
                            cg::ICmp::Ne,
                            arr_get(hb, dfs_isv, top),
                            hb.iconst(cg::Type::I64, 0)
                        ),
                        vbdl,
                        vbh
                    );
                    hb.block = vbdl;
                    hb.store(li_s, hb.iconst(cg::Type::I64, 0));
                    cg::BlockId vbdh = hb.new_block();
                    hb.br(vbdh);
                    hb.block       = vbdh;
                    cg::ValueId ji = hb.load(cg::Type::I64, li_s);
                    cg::ValueId vc = hb.load(cg::Type::I64, vb_cnt);
                    hb.condbr(hb.icmp(cg::ICmp::ULt, ji, vc), vbdchk, vbadd);
                    hb.block = vbdchk;
                    std::array<cg::ValueId, 2> veq_a{
                        hb.cast(cg::Op::Bitcast, cg::Type::Ptr, cur),
                        hb.cast(
                            cg::Op::Bitcast,
                            cg::Type::Ptr,
                            arr_get(hb, vb_r, ji)
                        )
                    };
                    hb.store(
                        li_s,
                        hb.binary(cg::Op::Add, ji, hb.iconst(cg::Type::I64, 1))
                    );
                    hb.condbr(
                        hb.icmp(
                            cg::ICmp::Ne,
                            hb.call(req_fn->symbol, cg::Type::I64, veq_a),
                            hb.iconst(cg::Type::I64, 0)
                        ),
                        vbh,
                        vbdh
                    );
                    hb.block        = vbadd;
                    cg::BlockId vbp = hb.new_block();
                    hb.condbr(
                        hb.icmp(
                            cg::ICmp::ULt,
                            vc,
                            hb.iconst(cg::Type::I64, 64)
                        ),
                        vbp,
                        vbh
                    );
                    hb.block = vbp;
                    arr_set(hb, vb_r, vc, cur);
                    cg::ValueId voff_f = hb.binary(
                        cg::Op::Sub,
                        hb.binary(
                            cg::Op::Sub,
                            comp_vp,
                            hb.iconst(cg::Type::I64, 12)
                        ),
                        hb.binary(cg::Op::Mul, vc, hb.iconst(cg::Type::I64, 4))
                    );
                    cg::ValueId voff = hb.cast(
                        cg::Op::SExt,
                        cg::Type::I64,
                        hb.load(
                            cg::Type::I32,
                            hb.cast(cg::Op::Bitcast, cg::Type::Ptr, voff_f)
                        )
                    );
                    arr_set(hb, vb_o, vc, hb.binary(cg::Op::Add, comp_i, voff));
                    hb.store(
                        vb_cnt,
                        hb.binary(cg::Op::Add, vc, hb.iconst(cg::Type::I64, 1))
                    );
                    hb.br(vbh);

                    // Step 3: mode == 1 virtual base lookup
                    hb.block              = vbdone;
                    cg::ValueId final_vbc = hb.load(cg::Type::I64, vb_cnt);
                    cg::BlockId m1_b = hb.new_block(), m1_chk = hb.new_block(),
                                m1_hit = hb.new_block(), m0_b = hb.new_block();
                    hb.condbr(
                        hb.icmp(cg::ICmp::Ne, md, hb.iconst(cg::Type::I64, 0)),
                        m1_b,
                        m0_b
                    );
                    hb.block = m1_b;
                    hb.store(li_s, hb.iconst(cg::Type::I64, 0));
                    cg::BlockId m1_loop = hb.new_block();
                    hb.br(m1_loop);
                    hb.block       = m1_loop;
                    cg::ValueId mi = hb.load(cg::Type::I64, li_s);
                    hb.condbr(
                        hb.icmp(cg::ICmp::ULt, mi, final_vbc),
                        m1_chk,
                        null_b
                    );
                    hb.block = m1_chk;
                    std::array<cg::ValueId, 2> meq_a{
                        hb.cast(
                            cg::Op::Bitcast,
                            cg::Type::Ptr,
                            arr_get(hb, vb_r, mi)
                        ),
                        dr
                    };
                    hb.store(
                        li_s,
                        hb.binary(cg::Op::Add, mi, hb.iconst(cg::Type::I64, 1))
                    );
                    hb.condbr(
                        hb.icmp(
                            cg::ICmp::Ne,
                            hb.call(req_fn->symbol, cg::Type::I64, meq_a),
                            hb.iconst(cg::Type::I64, 0)
                        ),
                        m1_hit,
                        m1_loop
                    );
                    hb.block = m1_hit;
                    hb.ret(hb.cast(
                        cg::Op::Bitcast,
                        cg::Type::Ptr,
                        arr_get(hb, vb_o, mi)
                    ));

                    // Step 4: mode == 0 dynamic_cast DAG walk
                    hb.block = m0_b;
                    arr_set(hb, dfs_r, hb.iconst(cg::Type::I64, 0), dr_i);
                    arr_set(hb, stk_o, hb.iconst(cg::Type::I64, 0), comp_i);
                    arr_set(
                        hb,
                        stk_p,
                        hb.iconst(cg::Type::I64, 0),
                        hb.iconst(cg::Type::I64, 1)
                    );
                    hb.store(dfs_sp, hb.iconst(cg::Type::I64, 1));
                    hb.store(cnd_cnt, hb.iconst(cg::Type::I64, 0));
                    hb.store(src_pub, hb.iconst(cg::Type::I64, 0));

                    cg::BlockId w_hdr = hb.new_block(), w_pop = hb.new_block(),
                                w_src0  = hb.new_block(),
                                w_src1  = hb.new_block();
                    cg::BlockId w_dst0  = hb.new_block(),
                                w_dedup = hb.new_block(),
                                w_ddchk = hb.new_block(),
                                w_ddhit = hb.new_block(),
                                w_ddadd = hb.new_block();
                    cg::BlockId w_exp = hb.new_block(), w_cl = hb.new_block(),
                                w_cb = hb.new_block(), w_cp = hb.new_block(),
                                w_done = hb.new_block();
                    hb.br(w_hdr);
                    hb.block        = w_hdr;
                    cg::ValueId wsp = hb.load(cg::Type::I64, dfs_sp);
                    hb.condbr(
                        hb.icmp(
                            cg::ICmp::UGt,
                            wsp,
                            hb.iconst(cg::Type::I64, 0)
                        ),
                        w_pop,
                        w_done
                    );
                    hb.block         = w_pop;
                    cg::ValueId wnsp = hb.binary(
                        cg::Op::Sub,
                        wsp,
                        hb.iconst(cg::Type::I64, 1)
                    );
                    hb.store(dfs_sp, wnsp);
                    cg::ValueId wcur_r = hb.cast(
                        cg::Op::Bitcast,
                        cg::Type::Ptr,
                        arr_get(hb, dfs_r, wnsp)
                    );
                    cg::ValueId wcur_o = arr_get(hb, stk_o, wnsp);
                    cg::ValueId wcur_p = arr_get(hb, stk_p, wnsp);
                    cg::ValueId sp_ok  = hb.binary(
                        cg::Op::And,
                        hb.cast(
                            cg::Op::ZExt,
                            cg::Type::I64,
                            hb.icmp(cg::ICmp::Eq, wcur_o, sub_i)
                        ),
                        hb.cast(
                            cg::Op::ZExt,
                            cg::Type::I64,
                            hb.icmp(
                                cg::ICmp::Ne,
                                wcur_p,
                                hb.iconst(cg::Type::I64, 0)
                            )
                        )
                    );
                    hb.condbr(
                        hb.icmp(
                            cg::ICmp::Ne,
                            sp_ok,
                            hb.iconst(cg::Type::I64, 0)
                        ),
                        w_src0,
                        w_dst0
                    );
                    hb.block = w_src0;
                    std::array<cg::ValueId, 2> seq_a{wcur_r, sr};
                    hb.condbr(
                        hb.icmp(
                            cg::ICmp::Ne,
                            hb.call(req_fn->symbol, cg::Type::I64, seq_a),
                            hb.iconst(cg::Type::I64, 0)
                        ),
                        w_src1,
                        w_dst0
                    );
                    hb.block = w_src1;
                    hb.store(src_pub, hb.iconst(cg::Type::I64, 1));
                    hb.br(w_dst0);

                    hb.block = w_dst0;
                    std::array<cg::ValueId, 2> deq_a{wcur_r, dr};
                    hb.condbr(
                        hb.icmp(
                            cg::ICmp::Ne,
                            hb.call(req_fn->symbol, cg::Type::I64, deq_a),
                            hb.iconst(cg::Type::I64, 0)
                        ),
                        w_dedup,
                        w_exp
                    );
                    hb.block = w_dedup;
                    hb.store(li_s, hb.iconst(cg::Type::I64, 0));
                    cg::BlockId w_ddh = hb.new_block();
                    hb.br(w_ddh);
                    hb.block        = w_ddh;
                    cg::ValueId ddi = hb.load(cg::Type::I64, li_s);
                    cg::ValueId cc  = hb.load(cg::Type::I64, cnd_cnt);
                    hb.condbr(
                        hb.icmp(cg::ICmp::ULt, ddi, cc),
                        w_ddchk,
                        w_ddadd
                    );
                    hb.block = w_ddchk;
                    cg::ValueId same_o =
                        hb.icmp(cg::ICmp::Eq, arr_get(hb, cnd_o, ddi), wcur_o);
                    hb.store(
                        li_s,
                        hb.binary(cg::Op::Add, ddi, hb.iconst(cg::Type::I64, 1))
                    );
                    hb.condbr(same_o, w_ddhit, w_ddh);
                    hb.block = w_ddhit;
                    arr_set(
                        hb,
                        cnd_p,
                        ddi,
                        hb.binary(cg::Op::Or, arr_get(hb, cnd_p, ddi), wcur_p)
                    );
                    hb.br(w_exp);
                    hb.block          = w_ddadd;
                    cg::BlockId w_ddp = hb.new_block();
                    hb.condbr(
                        hb.icmp(
                            cg::ICmp::ULt,
                            cc,
                            hb.iconst(cg::Type::I64, 16)
                        ),
                        w_ddp,
                        w_exp
                    );
                    hb.block = w_ddp;
                    arr_set(hb, cnd_o, cc, wcur_o);
                    arr_set(
                        hb,
                        cnd_r,
                        cc,
                        hb.cast(cg::Op::Bitcast, cg::Type::I64, wcur_r)
                    );
                    arr_set(hb, cnd_p, cc, wcur_p);
                    hb.store(
                        cnd_cnt,
                        hb.binary(cg::Op::Add, cc, hb.iconst(cg::Type::I64, 1))
                    );
                    hb.br(w_exp);

                    hb.block = w_exp;
                    std::array<cg::ValueId, 1> wnb_a{wcur_r};
                    cg::ValueId                wnb =
                        hb.call(nbase_fn->symbol, cg::Type::I64, wnb_a);
                    hb.store(li_s, hb.iconst(cg::Type::I64, 0));
                    hb.br(w_cl);
                    hb.block        = w_cl;
                    cg::ValueId wbi = hb.load(cg::Type::I64, li_s);
                    hb.condbr(hb.icmp(cg::ICmp::ULt, wbi, wnb), w_cb, w_hdr);
                    hb.block = w_cb;
                    std::array<cg::ValueId, 8> wrc_a{
                        wcur_r,
                        wcur_o,
                        wbi,
                        vb_r,
                        vb_o,
                        final_vbc,
                        oobj_s,
                        opub_s
                    };
                    cg::ValueId wcr =
                        hb.call(rchild_fn->symbol, cg::Type::Ptr, wrc_a);
                    hb.store(
                        li_s,
                        hb.binary(cg::Op::Add, wbi, hb.iconst(cg::Type::I64, 1))
                    );
                    cg::ValueId wcsp = hb.load(cg::Type::I64, dfs_sp);
                    hb.condbr(
                        hb.icmp(
                            cg::ICmp::ULt,
                            wcsp,
                            hb.iconst(cg::Type::I64, 64)
                        ),
                        w_cp,
                        w_cl
                    );
                    hb.block = w_cp;
                    arr_set(
                        hb,
                        dfs_r,
                        wcsp,
                        hb.cast(cg::Op::Bitcast, cg::Type::I64, wcr)
                    );
                    arr_set(hb, stk_o, wcsp, hb.load(cg::Type::I64, oobj_s));
                    arr_set(
                        hb,
                        stk_p,
                        wcsp,
                        hb.binary(
                            cg::Op::And,
                            wcur_p,
                            hb.load(cg::Type::I64, opub_s)
                        )
                    );
                    hb.store(
                        dfs_sp,
                        hb.binary(
                            cg::Op::Add,
                            wcsp,
                            hb.iconst(cg::Type::I64, 1)
                        )
                    );
                    hb.br(w_cl);

                    // Analyze candidates
                    hb.block = w_done;
                    hb.store(cnt_a, hb.iconst(cg::Type::I64, 0));
                    hb.store(obj_a, hb.iconst(cg::Type::I64, 0));
                    hb.store(pcnt_a, hb.iconst(cg::Type::I64, 0));
                    hb.store(pobj_a, hb.iconst(cg::Type::I64, 0));
                    hb.store(li_s, hb.iconst(cg::Type::I64, 0));
                    cg::ValueId tot_c = hb.load(cg::Type::I64, cnd_cnt);
                    cg::BlockId a_hdr = hb.new_block(), a_body = hb.new_block(),
                                a_chk_c = hb.new_block(),
                                a_inc_c = hb.new_block();
                    cg::BlockId a_chk_p = hb.new_block(),
                                a_inc_p = hb.new_block(),
                                a_end   = hb.new_block();
                    cg::BlockId a_ret_c = hb.new_block(), a_fb = hb.new_block(),
                                a_ret_p = hb.new_block();
                    hb.br(a_hdr);
                    hb.block       = a_hdr;
                    cg::ValueId ai = hb.load(cg::Type::I64, li_s);
                    hb.condbr(hb.icmp(cg::ICmp::ULt, ai, tot_c), a_body, a_end);
                    hb.block = a_body;
                    std::array<cg::ValueId, 7> rch_a{
                        hb.cast(
                            cg::Op::Bitcast,
                            cg::Type::Ptr,
                            arr_get(hb, cnd_r, ai)
                        ),
                        arr_get(hb, cnd_o, ai),
                        sr,
                        sub_i,
                        vb_r,
                        vb_o,
                        final_vbc
                    };
                    cg::ValueId rch =
                        hb.call(reach_fn->symbol, cg::Type::I64, rch_a);
                    hb.condbr(
                        hb.icmp(cg::ICmp::Ne, rch, hb.iconst(cg::Type::I64, 0)),
                        a_inc_c,
                        a_chk_p
                    );
                    hb.block = a_inc_c;
                    hb.store(
                        cnt_a,
                        hb.binary(
                            cg::Op::Add,
                            hb.load(cg::Type::I64, cnt_a),
                            hb.iconst(cg::Type::I64, 1)
                        )
                    );
                    hb.store(obj_a, arr_get(hb, cnd_o, ai));
                    hb.br(a_chk_p);
                    hb.block = a_chk_p;
                    hb.store(
                        li_s,
                        hb.binary(cg::Op::Add, ai, hb.iconst(cg::Type::I64, 1))
                    );
                    hb.condbr(
                        hb.icmp(
                            cg::ICmp::Ne,
                            arr_get(hb, cnd_p, ai),
                            hb.iconst(cg::Type::I64, 0)
                        ),
                        a_inc_p,
                        a_hdr
                    );
                    hb.block = a_inc_p;
                    hb.store(
                        pcnt_a,
                        hb.binary(
                            cg::Op::Add,
                            hb.load(cg::Type::I64, pcnt_a),
                            hb.iconst(cg::Type::I64, 1)
                        )
                    );
                    hb.store(pobj_a, arr_get(hb, cnd_o, ai));
                    hb.br(a_hdr);

                    hb.block           = a_end;
                    cg::ValueId cc_val = hb.load(cg::Type::I64, cnt_a);
                    hb.condbr(
                        hb.icmp(
                            cg::ICmp::Eq,
                            cc_val,
                            hb.iconst(cg::Type::I64, 1)
                        ),
                        a_ret_c,
                        a_chk_c
                    );
                    hb.block = a_ret_c;
                    hb.ret(hb.cast(
                        cg::Op::Bitcast,
                        cg::Type::Ptr,
                        hb.load(cg::Type::I64, obj_a)
                    ));
                    hb.block = a_chk_c;
                    hb.condbr(
                        hb.icmp(
                            cg::ICmp::UGt,
                            cc_val,
                            hb.iconst(cg::Type::I64, 1)
                        ),
                        null_b,
                        a_fb
                    );
                    hb.block             = a_fb;
                    cg::ValueId pc_val   = hb.load(cg::Type::I64, pcnt_a);
                    cg::ValueId sp_val   = hb.load(cg::Type::I64, src_pub);
                    cg::ValueId cross_ok = hb.binary(
                        cg::Op::And,
                        hb.cast(
                            cg::Op::ZExt,
                            cg::Type::I64,
                            hb.icmp(
                                cg::ICmp::Eq,
                                pc_val,
                                hb.iconst(cg::Type::I64, 1)
                            )
                        ),
                        hb.cast(
                            cg::Op::ZExt,
                            cg::Type::I64,
                            hb.icmp(
                                cg::ICmp::Ne,
                                sp_val,
                                hb.iconst(cg::Type::I64, 0)
                            )
                        )
                    );
                    hb.condbr(
                        hb.icmp(
                            cg::ICmp::Ne,
                            cross_ok,
                            hb.iconst(cg::Type::I64, 0)
                        ),
                        a_ret_p,
                        null_b
                    );
                    hb.block = a_ret_p;
                    hb.ret(hb.cast(
                        cg::Op::Bitcast,
                        cg::Type::Ptr,
                        hb.load(cg::Type::I64, pobj_a)
                    ));
                }

                if (uses_rtti_slots)
                {
                    std::vector<std::pair<std::uint64_t, std::uint64_t>>
                        entries;
                    entries.reserve(abi_model.model.classes.size());
                    for (std::size_t c = 0; c < abi_model.model.classes.size();
                         ++c)
                    {
                        if (c < abi_model.types.size())
                        {
                            auto const h = light::npabi::TypeHash(
                                abi_model.model.classes[c].mangled
                            );
                            entries.emplace_back(h, abi_model.types[c].slot);
                        }
                    }
                    std::vector<std::uint8_t> tbytes(
                        entries.size() * 16u + 16u,
                        0
                    );
                    for (std::size_t idx_e = 0; idx_e < entries.size(); ++idx_e)
                    {
                        std::uint64_t const h = entries[idx_e].first;
                        std::uint64_t const s = entries[idx_e].second;
                        for (int k = 0; k < 8; ++k)
                        {
                            tbytes[idx_e * 16u + static_cast<std::size_t>(k)] =
                                static_cast<std::uint8_t>(h >> (8 * k));
                            tbytes
                                [idx_e * 16u + 8u
                                 + static_cast<std::size_t>(k)] =
                                    static_cast<std::uint8_t>(s >> (8 * k));
                        }
                    }
                    cg::SymbolId tbl_sym = mod->add_data(
                        "__luna_rtti_slot_tbl",
                        static_cast<std::uint32_t>(tbytes.size()),
                        8u,
                        tbytes.data(),
                        cg::DataSec::RO,
                        cg::Binding::Local
                    );
                    std::array<cg::Type, 1> rsp{cg::Type::Ptr};
                    cg::Func*               rsf = mod->add_function(
                        "__luna_rtti_to_slot",
                        cg::Type::I64,
                        rsp,
                        false,
                        cg::Binding::Local
                    );
                    luna_rtti_to_slot_sym = rsf->symbol;
                    cg::Builder hb(*mod, *rsf);
                    cg::ValueId rptr = rsf->param(0);
                    cg::BlockId nz_b = hb.new_block(), z_b = hb.new_block(),
                                lp_b  = hb.new_block();
                    cg::BlockId chk_b = hb.new_block(), hit_b = hb.new_block();
                    hb.condbr(
                        hb.icmp(
                            cg::ICmp::Ne,
                            hb.cast(cg::Op::Bitcast, cg::Type::I64, rptr),
                            hb.iconst(cg::Type::I64, 0)
                        ),
                        nz_b,
                        z_b
                    );
                    hb.block = z_b;
                    hb.ret(hb.iconst(cg::Type::I64, 0));
                    hb.block          = nz_b;
                    cg::ValueId h64   = hb.load(cg::Type::I64, rptr, 0);
                    cg::ValueId idx_s = hb.alloca_in_entry(8, 8);
                    hb.store(idx_s, hb.iconst(cg::Type::I64, 0));
                    hb.br(lp_b);
                    hb.block       = lp_b;
                    cg::ValueId ci = hb.load(cg::Type::I64, idx_s);
                    hb.condbr(
                        hb.icmp(
                            cg::ICmp::ULt,
                            ci,
                            hb.iconst(
                                cg::Type::I64,
                                static_cast<std::int64_t>(entries.size())
                            )
                        ),
                        chk_b,
                        z_b
                    );
                    hb.block          = chk_b;
                    cg::ValueId tbase = hb.cast(
                        cg::Op::Bitcast,
                        cg::Type::I64,
                        hb.symaddr(tbl_sym)
                    );
                    cg::ValueId ep = hb.cast(
                        cg::Op::Bitcast,
                        cg::Type::Ptr,
                        hb.binary(
                            cg::Op::Add,
                            tbase,
                            hb.binary(
                                cg::Op::Mul,
                                ci,
                                hb.iconst(cg::Type::I64, 16)
                            )
                        )
                    );
                    cg::ValueId th = hb.load(cg::Type::I64, ep, 0);
                    hb.store(
                        idx_s,
                        hb.binary(cg::Op::Add, ci, hb.iconst(cg::Type::I64, 1))
                    );
                    hb.condbr(hb.icmp(cg::ICmp::Eq, th, h64), hit_b, lp_b);
                    hb.block = hit_b;
                    hb.ret(hb.load(cg::Type::I64, ep, 8));
                }
            }
        }

        // Identify polymorphic constructors/destructors and global
        // constructors.
        std::unordered_map<std::uint32_t, std::uint32_t> poly_ctor_cls;
        std::unordered_map<std::uint32_t, std::uint32_t> poly_dtor_cls;
        {
            std::unordered_set<std::uint32_t> virtual_fids;
            for (auto const& [fid_v, _] : fn_symbol)
            {
                virtual_fids.insert(fid_v);
            }
            for (std::size_t fid = 0; fid < vm_funcs.size(); ++fid)
            {
                auto const& info = infos[fid];
                auto const& vmf  = vm_funcs[fid];
                if (!info.defined || info.sema_sym
                    || info.ret_type != cg::Type::Void
                    || infos[fid].param_sema.empty() || vmf.code.empty()
                    || vmf.code[0].op == vm::Op::RecordRoot)
                {
                    continue;
                }
                std::uint32_t const p0_slot =
                    pointee_slot_of(infos[fid].param_sema[0]);
                if (!p0_slot)
                {
                    continue;
                }
                auto cls =
                    abi_model.ClassOf(types, sema::TypeId{type_owner, p0_slot});
                if (!cls || !abi_dynamic[*cls])
                {
                    continue;
                }
                if (cleanup_fns.contains(static_cast<std::uint32_t>(fid))
                    || vmf.code[0].op == vm::Op::NoexceptBoundary)
                {
                    if (!virtual_fids.contains(static_cast<std::uint32_t>(fid))
                        || cleanup_fns.contains(
                            static_cast<std::uint32_t>(fid)
                        ))
                    {
                        poly_dtor_cls[static_cast<std::uint32_t>(fid)] = *cls;
                    }
                    else
                    {
                        poly_ctor_cls[static_cast<std::uint32_t>(fid)] = *cls;
                    }
                }
                else
                {
                    poly_ctor_cls[static_cast<std::uint32_t>(fid)] = *cls;
                }
            }
        }

        cg::SymbolId global_inits_sym = cg::invalid_id;
        {
            struct GlobalCtorCall
            {
                cg::SymbolId               global_sym = cg::invalid_id;
                std::uint32_t              ctor_fid   = 0;
                sema::TypeId               rec_type{};
                std::vector<std::uint64_t> arg_offsets;
            };

            std::vector<GlobalCtorCall> gctors;
            auto const&                 dyn_gids = session.global_init_gids();
            auto const dyn_inits = session.global_init_functions();
            for (std::size_t gi = 0; gi < sema_globals.size(); ++gi)
            {
                if (dyn_gids.contains(static_cast<std::uint32_t>(gi)))
                {
                    continue;
                }
                auto const& gv = sema_globals[gi];
                // A read-only image has already been initialized. Running a
                // second constructor would write through a .rodata address.
                if (gv.read_only || !gv.defined || global_mir_syms[gi] == cg::invalid_id)
                {
                    continue;
                }
                auto const* rec = types.record(gv.type);
                if (rec == nullptr || rec->is_union
                    || !rec->traits.user_constructor)
                {
                    continue;
                }
                std::uint32_t const gslot =
                    types.unqualified_existing(gv.type).slot;
                bool const        has_vbase_ic   = !rec->virtual_bases.empty();
                std::size_t const expected_arity = 1u + rec->bases.size()
                                                   + rec->members.size()
                                                   + (has_vbase_ic ? 1u : 0u);
                for (std::size_t fid = 0; fid < vm_funcs.size(); ++fid)
                {
                    auto const& cinfo = infos[fid];
                    auto const& vmf   = vm_funcs[fid];
                    if (!cinfo.defined || cinfo.sema_sym
                        || cinfo.ret_type != cg::Type::Void)
                    {
                        continue;
                    }
                    if (cleanup_fns.contains(static_cast<std::uint32_t>(fid)))
                    {
                        continue;
                    }
                    if (vmf.code.empty()
                        || vmf.code[0].op == vm::Op::NoexceptBoundary)
                    {
                        continue;
                    }
                    if (cinfo.param_sema.size() != expected_arity)
                    {
                        continue;
                    }
                    if (pointee_slot_of(cinfo.param_sema[0]) != gslot)
                    {
                        continue;
                    }
                    std::vector<std::uint64_t> offs{0};
                    for (auto const& bs : rec->bases)
                    {
                        if (bs.is_virtual)
                        {
                            std::uint64_t voff = 0;
                            for (auto const& [vtid, vo] :
                                 rec->virtual_base_offsets)
                            {
                                if (types.unqualified_existing(vtid).slot
                                    == types.unqualified_existing(bs.type).slot)
                                {
                                    voff = vo;
                                    break;
                                }
                            }
                            offs.push_back(voff);
                        }
                        else
                        {
                            offs.push_back(bs.offset);
                        }
                    }
                    for (auto const& mb : rec->members)
                    {
                        offs.push_back(mb.offset);
                    }
                    gctors.push_back(
                        {global_mir_syms[gi],
                         static_cast<std::uint32_t>(fid),
                         gv.type,
                         std::move(offs)}
                    );
                    break;
                }
            }
            if (!gctors.empty() || !dyn_inits.empty())
            {
                std::uint8_t zero8[8]{};
                cg::SymbolId done_sym = mod->add_data(
                    "__luna_inits_done",
                    8u,
                    8u,
                    zero8,
                    cg::DataSec::RW,
                    cg::Binding::Local
                );
                cg::Func* init_fn = mod->add_function(
                    "__luna_global_inits",
                    cg::Type::Void,
                    std::span<cg::Type const>{},
                    false,
                    cg::Binding::Local
                );
                if (init_fn != nullptr)
                {
                    global_inits_sym = init_fn->symbol;
                    cg::Builder ib(*mod, *init_fn);
                    cg::BlockId run_bb  = ib.new_block();
                    cg::BlockId done_bb = ib.new_block();
                    cg::ValueId flag =
                        ib.load(cg::Type::I64, ib.symaddr(done_sym));
                    cg::ValueId already = ib.icmp(
                        cg::ICmp::Ne,
                        flag,
                        ib.iconst(cg::Type::I64, 0)
                    );
                    ib.condbr(already, done_bb, run_bb);
                    ib.block = run_bb;
                    ib.store(ib.symaddr(done_sym), ib.iconst(cg::Type::I64, 1));
                    for (auto const& gc : gctors)
                    {
                        auto const& cinfo    = infos[gc.ctor_fid];
                        cg::ValueId base_i64 = ib.cast(
                            cg::Op::Bitcast,
                            cg::Type::I64,
                            ib.symaddr(gc.global_sym)
                        );
                        std::vector<cg::ValueId> cargs;
                        cargs.reserve(gc.arg_offsets.size());
                        for (std::size_t k = 0; k < gc.arg_offsets.size()
                                                && k < cinfo.param_types.size();
                             ++k)
                        {
                            cg::ValueId ptr_i64 =
                                gc.arg_offsets[k] == 0
                                    ? base_i64
                                    : ib.binary(
                                          cg::Op::Add,
                                          base_i64,
                                          ib.iconst(
                                              cg::Type::I64,
                                              static_cast<std::int64_t>(
                                                  gc.arg_offsets[k]
                                              )
                                          )
                                      );
                            cargs.push_back(
                                detail::narrow_from_i64(
                                    ib,
                                    ptr_i64,
                                    cinfo.param_types[k]
                                )
                            );
                        }
                        if (cargs.size() < cinfo.param_types.size())
                        {
                            cargs.push_back(
                                detail::narrow_from_i64(
                                    ib,
                                    ib.iconst(cg::Type::I64, 1),
                                    cinfo.param_types[cargs.size()]
                                )
                            );
                        }
                        auto cls = abi_model.ClassOf(types, gc.rec_type);
                        if (cls && abi_dynamic[*cls])
                        {
                            for (auto const& vp : abi_out[*cls].vptrs)
                            {
                                cg::ValueId table = ib.cast(
                                    cg::Op::Bitcast,
                                    cg::Type::I64,
                                    ib.symaddr(mod->symbol(vp.symbol))
                                );
                                table = ib.binary(
                                    cg::Op::Add,
                                    table,
                                    ib.iconst(cg::Type::I64, vp.address_point)
                                );
                                cg::ValueId where = ib.binary(
                                    cg::Op::Add,
                                    base_i64,
                                    ib.iconst(cg::Type::I64, vp.offset)
                                );
                                ib.store(
                                    ib.cast(
                                        cg::Op::Bitcast,
                                        cg::Type::Ptr,
                                        where
                                    ),
                                    table
                                );
                            }
                        }
                        (void)ib.call(cinfo.mir_sym, cinfo.ret_type, cargs);
                        if (cls && abi_dynamic[*cls])
                        {
                            for (auto const& vp : abi_out[*cls].vptrs)
                            {
                                cg::ValueId table = ib.cast(
                                    cg::Op::Bitcast,
                                    cg::Type::I64,
                                    ib.symaddr(mod->symbol(vp.symbol))
                                );
                                table = ib.binary(
                                    cg::Op::Add,
                                    table,
                                    ib.iconst(cg::Type::I64, vp.address_point)
                                );
                                cg::ValueId where = ib.binary(
                                    cg::Op::Add,
                                    base_i64,
                                    ib.iconst(cg::Type::I64, vp.offset)
                                );
                                ib.store(
                                    ib.cast(
                                        cg::Op::Bitcast,
                                        cg::Type::Ptr,
                                        where
                                    ),
                                    table
                                );
                            }
                        }
                    }
                    for (auto dfid : dyn_inits)
                    {
                        if (dfid < infos.size() && infos[dfid].defined)
                        {
                            for (std::size_t gi : dyn_gids)
                            {
                                if (gi >= sema_globals.size()
                                    || global_mir_syms[gi] == cg::invalid_id)
                                {
                                    continue;
                                }
                                auto cls = abi_model.ClassOf(
                                    types,
                                    sema_globals[gi].type
                                );
                                if (cls && abi_dynamic[*cls])
                                {
                                    cg::ValueId base_i64 = ib.cast(
                                        cg::Op::Bitcast,
                                        cg::Type::I64,
                                        ib.symaddr(global_mir_syms[gi])
                                    );
                                    for (auto const& vp : abi_out[*cls].vptrs)
                                    {
                                        cg::ValueId table = ib.cast(
                                            cg::Op::Bitcast,
                                            cg::Type::I64,
                                            ib.symaddr(mod->symbol(vp.symbol))
                                        );
                                        table = ib.binary(
                                            cg::Op::Add,
                                            table,
                                            ib.iconst(
                                                cg::Type::I64,
                                                vp.address_point
                                            )
                                        );
                                        cg::ValueId where = ib.binary(
                                            cg::Op::Add,
                                            base_i64,
                                            ib.iconst(cg::Type::I64, vp.offset)
                                        );
                                        ib.store(
                                            ib.cast(
                                                cg::Op::Bitcast,
                                                cg::Type::Ptr,
                                                where
                                            ),
                                            table
                                        );
                                    }
                                }
                            }
                            break;
                        }
                    }
                    for (auto dfid : dyn_inits)
                    {
                        if (dfid < infos.size() && infos[dfid].defined)
                        {
                            (void)ib.call(
                                infos[dfid].mir_sym,
                                infos[dfid].ret_type,
                                {}
                            );
                        }
                    }
                    ib.br(done_bb);
                    ib.block = done_bb;
                    ib.ret();
                }
            }
        }

        // Second pass: lower each defined `vm::Function` body into MIR blocks.
        for (std::size_t fid = 0; fid < vm_funcs.size(); ++fid)
        {
            auto const& info = infos[fid];
            if (!info.defined || !info.mir_func)
            {
                continue;
            }
            auto const& vmf = vm_funcs[fid];
            if (stats != nullptr)
            {
                stats->vm_instructions += vmf.code.size();
            }

            cg::Func&   fn = *info.mir_func;
            cg::Builder b(*mod, fn);
            auto const& pe = elems[fid];

            // Children created by Local*/LocalRecord and later Attach-ed to a
            // parent record live inside the parent's storage at the layout
            // offset of their slot.
            struct Placement
            {
                std::uint32_t parent = cg::invalid_id;
                std::uint64_t offset = 0;
                bool          base   = false;
            };

            std::vector<Placement> placed(vmf.registers);
            auto record_offset = [&](detail::Elem   parent,
                                     std::uint32_t  slot,
                                     std::uint64_t& out) -> bool
            {
                if (!parent.is_record())
                {
                    return false;
                }
                auto const* rec =
                    types.record(sema::TypeId{type_owner, parent.pointee});
                if (rec == nullptr)
                {
                    return false;
                }
                if (slot < rec->bases.size())
                {
                    if (rec->bases[slot].is_virtual)
                    {
                        return false;
                    }
                    out = rec->bases[slot].offset;
                    return true;
                }
                if (slot - rec->bases.size() >= rec->members.size())
                {
                    return false;
                }
                out = rec->members[slot - rec->bases.size()].offset;
                return true;
            };
            for (auto const& ins : vmf.code)
            {
                if (ins.op == vm::Op::Attach)
                {
                    std::uint64_t off = 0;
                    if (ins.a >= pe.size() || ins.b >= placed.size()
                        || !record_offset(pe[ins.a], ins.aux, off))
                    {
                        cg::diag_error_code(
                            diag,
                            cg::DiagCode::BackendInvalidIr,
                            "native lowering cannot place a subobject (virtual "
                            "base or unknown record) in function '{}'",
                            info.name
                        );
                        return nullptr;
                    }
                    if (placed[ins.b].parent == cg::invalid_id)
                    {
                        placed[ins.b] = {ins.a, off, ins.immediate != 0};
                    }
                }
                else if (ins.op == vm::Op::OwnVirtualBase)
                {
                    if (ins.a >= pe.size() || ins.b >= placed.size()
                        || !pe[ins.a].is_record() || !pe[ins.b].is_record())
                    {
                        cg::diag_error_code(
                            diag,
                            cg::DiagCode::BackendInvalidIr,
                            "native lowering cannot place a virtual base in "
                            "function '{}'",
                            info.name
                        );
                        return nullptr;
                    }
                    auto const* root_rec = types.record(
                        sema::TypeId{type_owner, pe[ins.a].pointee}
                    );
                    if (root_rec == nullptr)
                    {
                        cg::diag_error_code(
                            diag,
                            cg::DiagCode::BackendInvalidIr,
                            "native lowering cannot resolve virtual base owner "
                            "in function '{}'",
                            info.name
                        );
                        return nullptr;
                    }
                    std::uint64_t off   = 0;
                    bool          found = false;
                    for (auto const& [vtid, voff] :
                         root_rec->virtual_base_offsets)
                    {
                        if (types.unqualified_existing(vtid).slot
                            == pe[ins.b].pointee)
                        {
                            off   = voff;
                            found = true;
                            break;
                        }
                    }
                    if (!found)
                    {
                        cg::diag_error_code(
                            diag,
                            cg::DiagCode::BackendInvalidIr,
                            "native lowering cannot find virtual base offset "
                            "in function '{}'",
                            info.name
                        );
                        return nullptr;
                    }
                    if (placed[ins.b].parent == cg::invalid_id)
                    {
                        placed[ins.b] = {ins.a, off, true};
                    }
                }
            }

            // Track signedness & known constant values for VM registers.
            std::vector<cg::ValueId>  reg_slots(vmf.registers, cg::invalid_id);
            std::vector<bool>         reg_signed(vmf.registers, true);
            std::vector<cg::Type>     reg_types(vmf.registers, cg::Type::I64);
            std::vector<std::uint8_t> address_float_width(vmf.registers, 0);
            std::vector<std::optional<std::int64_t>> reg_const(vmf.registers);
            std::vector<std::uint32_t>               reg_parent(
                vmf.registers,
                cg::invalid_id
            );

            for (std::uint32_t r = 0; r < vmf.registers; ++r)
            {
                reg_slots[r] = b.alloca_in_entry(8, 8);
                if (r < placed.size() && placed[r].parent != cg::invalid_id
                    && placed[r].base)
                {
                    reg_parent[r] = placed[r].parent;
                }
            }
            // Store incoming ABI parameters into register slots
            // 0..parameters-1.
            for (std::uint32_t p = 0; p < vmf.parameters; ++p)
            {
                bool const sgn =
                    p < info.param_signed.size() ? info.param_signed[p] : true;
                reg_signed[p]       = sgn;
                reg_types[p]        = fn.value_type(fn.param(p));
                cg::ValueId widened = detail::widen_to_i64(
                    b,
                    fn.param(p),
                    info.param_types[p],
                    sgn
                );
                b.store(reg_slots[p], widened);
            }

            auto emit_vptrs_for_cls =
                [&](std::uint32_t cls, cg::ValueId obj_i64)
            {
                for (auto const& vp : abi_out[cls].vptrs)
                {
                    cg::ValueId table = b.cast(
                        cg::Op::Bitcast,
                        cg::Type::I64,
                        b.symaddr(mod->symbol(vp.symbol))
                    );
                    table = b.binary(
                        cg::Op::Add,
                        table,
                        b.iconst(cg::Type::I64, vp.address_point)
                    );
                    cg::ValueId where = b.binary(
                        cg::Op::Add,
                        obj_i64,
                        b.iconst(cg::Type::I64, vp.offset)
                    );
                    b.store(
                        b.cast(cg::Op::Bitcast, cg::Type::Ptr, where),
                        table
                    );
                }
            };

            if (global_inits_sym != cg::invalid_id && info.name == "main")
            {
                (void)b.call(global_inits_sym, cg::Type::Void, {});
            }
            if (auto pc = poly_ctor_cls.find(static_cast<std::uint32_t>(fid));
                pc != poly_ctor_cls.end() && vmf.parameters > 0)
            {
                std::uint32_t const p0_s =
                    !info.param_sema.empty()
                        ? pointee_slot_of(info.param_sema[0])
                        : 0u;
                auto const* ctor_rec =
                    p0_s ? types.record(sema::TypeId{type_owner, p0_s})
                         : nullptr;
                if (ctor_rec != nullptr && !ctor_rec->virtual_bases.empty())
                {
                    std::size_t const ic_idx =
                        1u + ctor_rec->bases.size() + ctor_rec->members.size();
                    if (ic_idx < reg_slots.size())
                    {
                        cg::BlockId stamp_bb = b.new_block();
                        cg::BlockId cont_bb  = b.new_block();
                        cg::ValueId ic_v =
                            b.load(cg::Type::I64, reg_slots[ic_idx]);
                        b.condbr(
                            b.icmp(
                                cg::ICmp::Ne,
                                ic_v,
                                b.iconst(cg::Type::I64, 0)
                            ),
                            stamp_bb,
                            cont_bb
                        );
                        b.block = stamp_bb;
                        emit_vptrs_for_cls(
                            pc->second,
                            b.load(cg::Type::I64, reg_slots[0])
                        );
                        b.br(cont_bb);
                        b.block = cont_bb;
                    }
                }
                else
                {
                    emit_vptrs_for_cls(
                        pc->second,
                        b.load(cg::Type::I64, reg_slots[0])
                    );
                }
            }
            else if (
                auto pd = poly_dtor_cls.find(static_cast<std::uint32_t>(fid));
                pd != poly_dtor_cls.end() && vmf.parameters > 0
            )
            {
                std::uint32_t const p0_s =
                    !info.param_sema.empty()
                        ? pointee_slot_of(info.param_sema[0])
                        : 0u;
                auto const* dtor_rec =
                    p0_s ? types.record(sema::TypeId{type_owner, p0_s})
                         : nullptr;
                if (dtor_rec == nullptr || dtor_rec->virtual_bases.empty())
                {
                    emit_vptrs_for_cls(
                        pd->second,
                        b.load(cg::Type::I64, reg_slots[0])
                    );
                }
            }

            if (vmf.code.empty())
            {
                if (info.ret_type == cg::Type::Void)
                {
                    b.ret();
                }
                else
                {
                    cg::ValueId z = b.iconst(cg::Type::I64, 0);
                    b.ret(detail::narrow_from_i64(b, z, info.ret_type));
                }
                continue;
            }

            // Identify basic-block leaders in `vmf.code`.
            std::size_t const         n = vmf.code.size();
            std::vector<std::uint8_t> is_leader(n, 0u);
            is_leader[0] = 1u;
            for (std::size_t pc = 0; pc < n; ++pc)
            {
                auto const& ins = vmf.code[pc];
                switch (ins.op)
                {
                    case vm::Op::Jump:
                        if (ins.aux < n)
                        {
                            is_leader[ins.aux] = 1u;
                        }
                        if (pc + 1 < n)
                        {
                            is_leader[pc + 1] = 1u;
                        }
                        break;
                    case vm::Op::Branch:
                        if (ins.b < n)
                        {
                            is_leader[ins.b] = 1u;
                        }
                        if (ins.aux < n)
                        {
                            is_leader[ins.aux] = 1u;
                        }
                        if (pc + 1 < n)
                        {
                            is_leader[pc + 1] = 1u;
                        }
                        break;
                    case vm::Op::BeginTry:
                        if (ins.aux < n)
                        {
                            is_leader[ins.aux] = 1u;
                        }
                        if (pc + 1 < n)
                        {
                            is_leader[pc + 1] = 1u;
                        }
                        break;
                    case vm::Op::Return:
                    case vm::Op::ReturnVoid:
                    case vm::Op::Throw:
                    case vm::Op::NonConstant:
                    case vm::Op::Unsupported:
                        if (pc + 1 < n)
                        {
                            is_leader[pc + 1] = 1u;
                        }
                        break;
                    default:
                        break;
                }
            }

            // Create MIR blocks for each leader (entry block 0 jumps to pc=0
            // block so entry-block allocas stay cleanly separated from loops
            // that jump back to pc=0).
            std::vector<cg::BlockId> pc_block(n, cg::invalid_id);
            for (std::size_t pc = 0; pc < n; ++pc)
            {
                if (is_leader[pc])
                {
                    pc_block[pc] = static_cast<cg::BlockId>(fn.blocks.size());
                    fn.blocks.emplace_back();
                }
            }
            b.br(pc_block[0]);

            auto load_reg = [&](std::uint32_t r) -> cg::ValueId
            {
                return b.load(cg::Type::I64, reg_slots[r]);
            };
            auto store_reg = [&](std::uint32_t r, cg::ValueId v64)
            {
                b.store(reg_slots[r], v64);
            };
            auto load_typed = [&](std::uint32_t r) -> cg::ValueId
            {
                cg::ValueId bits = load_reg(r);
                if (reg_types[r] == cg::Type::F64)
                {
                    return b.cast(cg::Op::Bitcast, cg::Type::F64, bits);
                }
                if (reg_types[r] == cg::Type::F32)
                {
                    cg::ValueId low =
                        b.cast(cg::Op::Trunc, cg::Type::I32, bits);
                    return b.cast(cg::Op::Bitcast, cg::Type::F32, low);
                }
                return bits;
            };
            auto store_typed = [&](std::uint32_t r, cg::ValueId value)
            {
                auto const type = b.func->value_type(value);
                store_reg(
                    r,
                    detail::widen_to_i64(b, value, type, reg_signed[r])
                );
                reg_types[r] = type;
            };
            auto floating_zero = [&](cg::Type type) -> cg::ValueId
            {
                return b.fconst(type, 0.0);
            };
            auto emit_default_ret = [&]()
            {
                if (info.ret_type == cg::Type::Void)
                {
                    b.ret();
                }
                else
                {
                    cg::ValueId z = b.iconst(cg::Type::I64, 0);
                    b.ret(detail::narrow_from_i64(b, z, info.ret_type));
                }
            };

            bool                       terminated = false;
            std::vector<std::uint32_t> tag_source(
                vmf.registers,
                cg::invalid_id
            );

            struct EqTagHint
            {
                std::uint32_t root_reg = cg::invalid_id;
                std::uint32_t slot     = 0;
            };

            std::vector<std::optional<EqTagHint>> eq_tag_hint(vmf.registers);
            std::unordered_map<
                std::size_t,
                std::unordered_map<std::uint32_t, std::uint32_t>>
                                       block_record_override;
            std::vector<std::uint32_t> cur_reg_record(vmf.registers, 0u);
            for (std::size_t r = 0; r < pe.size(); ++r)
            {
                if (pe[r].is_record())
                {
                    cur_reg_record[r] = pe[r].pointee;
                }
            }
            for (std::size_t pc = 0; pc < n; ++pc)
            {
                if (is_leader[pc])
                {
                    if (pc > 0 && !terminated)
                    {
                        b.br(pc_block[pc]);
                    }
                    b.block                 = pc_block[pc];
                    bool const fell_through = (pc > 0 && !terminated);
                    terminated              = false;
                    // Reset intra-block constant tracking at block boundaries.
                    std::fill(reg_const.begin(), reg_const.end(), std::nullopt);
                    if (!fell_through)
                    {
                        for (std::size_t r = 0; r < pe.size(); ++r)
                        {
                            cur_reg_record[r] =
                                pe[r].is_record() ? pe[r].pointee : 0u;
                        }
                    }
                    if (auto ov = block_record_override.find(pc);
                        ov != block_record_override.end())
                    {
                        for (auto const& [reg, rslot] : ov->second)
                        {
                            cur_reg_record[reg] = rslot;
                        }
                    }
                    if (auto facts = block_formats[fid].find(pc);
                        facts != block_formats[fid].end())
                    {
                        for (std::size_t r = 0; r < reg_types.size(); ++r)
                        {
                            auto type = facts->second.type[r];
                            if (type == cg::Type::F32 || type == cg::Type::F64)
                            {
                                reg_types[r] = type;
                            }
                            else
                            {
                                reg_types[r] = cg::Type::I64;
                            }
                            auto width = facts->second.float_width[r];
                            address_float_width[r] = width == 255 ? 0 : width;
                        }
                    }
                }
                if (terminated)
                {
                    continue;
                }

                auto const& ins = vmf.code[pc];
                switch (ins.op)
                {
                    case vm::Op::Const:
                    {
                        auto const canon =
                            sema::Integer::make(ins.format, ins.immediate);
                        std::int64_t const val =
                            ins.format.sign
                                ? static_cast<std::int64_t>(canon.extended())
                                : static_cast<std::int64_t>(canon.bits);
                        store_reg(ins.dst, b.iconst(cg::Type::I64, val));
                        reg_types[ins.dst]   = cg::Type::I64;
                        reg_signed[ins.dst]  = ins.format.sign;
                        reg_const[ins.dst]   = val;
                        tag_source[ins.dst]  = cg::invalid_id;
                        eq_tag_hint[ins.dst] = std::nullopt;
                        break;
                    }
                    case vm::Op::Null:
                    case vm::Op::Reset:
                    {
                        store_reg(ins.dst, b.iconst(cg::Type::I64, 0));
                        reg_types[ins.dst]  = cg::Type::I64;
                        reg_signed[ins.dst] = false;
                        reg_const[ins.dst]  = 0;
                        break;
                    }
                    case vm::Op::Move:
                    case vm::Op::Launder:
                    case vm::Op::BumpGeneration:
                    {
                        store_reg(ins.dst, load_reg(ins.a));
                        reg_signed[ins.dst] = reg_signed[ins.a];
                        reg_types[ins.dst]  = reg_types[ins.a];
                        address_float_width[ins.dst] =
                            address_float_width[ins.a];
                        reg_const[ins.dst]      = reg_const[ins.a];
                        tag_source[ins.dst]     = tag_source[ins.a];
                        eq_tag_hint[ins.dst]    = eq_tag_hint[ins.a];
                        cur_reg_record[ins.dst] = cur_reg_record[ins.a];
                        if (reg_parent[ins.a] != cg::invalid_id)
                        {
                            reg_parent[ins.dst] = reg_parent[ins.a];
                        }
                        break;
                    }
                    case vm::Op::BitCast:
                    {
                        // VM slots already store IEEE bits. Only the destination
                        // type and the high bits of narrow integers change.
                        auto bits = load_reg(ins.a);
                        if (!ins.aux)
                            bits = detail::apply_int_format(b, bits, ins.format);
                        store_reg(ins.dst, bits);
                        reg_types[ins.dst] = !ins.aux ? cg::Type::I64
                                           : ins.aux == 32 ? cg::Type::F32
                                                           : cg::Type::F64;
                        reg_signed[ins.dst] = !ins.aux && ins.format.sign;
                        reg_const[ins.dst] = std::nullopt;
                        break;
                    }
                    case vm::Op::Cast:
                    {
                        cg::ValueId v = load_reg(ins.a);
                        cg::ValueId r;
                        if (reg_types[ins.a] == cg::Type::F32
                            || reg_types[ins.a] == cg::Type::F64)
                        {
                            if (ins.format.boolean)
                            {
                                auto cmp = b.fcmp(
                                    cg::FCmp::UNe,
                                    load_typed(ins.a),
                                    floating_zero(reg_types[ins.a])
                                );
                                store_reg(
                                    ins.dst,
                                    b.cast(cg::Op::ZExt, cg::Type::I64, cmp)
                                );
                                reg_types[ins.dst]  = cg::Type::I64;
                                reg_signed[ins.dst] = false;
                                reg_const[ins.dst]  = std::nullopt;
                                break;
                            }
                            auto const out_type = ins.format.width == 64
                                                      ? cg::Type::I64
                                                      : cg::Type::I32;
                            if (!ins.format.sign && out_type == cg::Type::I64)
                            {
                                cg::ValueId    fval = load_typed(ins.a);
                                cg::Type const fty  = reg_types[ins.a];
                                cg::ValueId    thresh =
                                    b.fconst(fty, 9223372036854775808.0);
                                cg::ValueId lt_thresh =
                                    b.fcmp(cg::FCmp::OLt, fval, thresh);
                                cg::ValueId lo =
                                    b.cast(cg::Op::FPToSI, cg::Type::I64, fval);
                                cg::ValueId shifted =
                                    b.binary(cg::Op::FSub, fval, thresh);
                                cg::ValueId hi_raw = b.cast(
                                    cg::Op::FPToSI,
                                    cg::Type::I64,
                                    shifted
                                );
                                cg::ValueId hi = b.binary(
                                    cg::Op::Xor,
                                    hi_raw,
                                    b.iconst(
                                        cg::Type::I64,
                                        std::numeric_limits<std::int64_t>::min()
                                    )
                                );
                                r = b.select(lt_thresh, lo, hi);
                            }
                            else
                            {
                                r = b.cast(
                                    ins.format.sign ? cg::Op::FPToSI
                                                    : cg::Op::FPToUI,
                                    out_type,
                                    load_typed(ins.a)
                                );
                                if (out_type != cg::Type::I64)
                                {
                                    r = b.cast(
                                        ins.format.sign ? cg::Op::SExt
                                                        : cg::Op::ZExt,
                                        cg::Type::I64,
                                        r
                                    );
                                }
                                r = detail::apply_int_format(b, r, ins.format);
                            }
                        }
                        else
                        {
                            r = detail::apply_int_format(b, v, ins.format);
                        }
                        store_reg(ins.dst, r);
                        reg_types[ins.dst]  = cg::Type::I64;
                        reg_signed[ins.dst] = ins.format.sign;
                        reg_const[ins.dst]  = std::nullopt;
                        break;
                    }
                    case vm::Op::FloatConst:
                    {
                        cg::Type const type =
                            ins.aux == 32 ? cg::Type::F32 : cg::Type::F64;
                        cg::ValueId value;
                        if (type == cg::Type::F32)
                        {
                            auto bits = b.iconst(
                                cg::Type::I32,
                                static_cast<std::int32_t>(ins.immediate)
                            );
                            value =
                                b.cast(cg::Op::Bitcast, cg::Type::F32, bits);
                        }
                        else
                        {
                            auto bits = b.iconst(
                                cg::Type::I64,
                                static_cast<std::int64_t>(ins.immediate)
                            );
                            value =
                                b.cast(cg::Op::Bitcast, cg::Type::F64, bits);
                        }
                        store_typed(ins.dst, value);
                        reg_const[ins.dst] = std::nullopt;
                        break;
                    }
                    case vm::Op::FloatCast:
                    {
                        cg::Type const to =
                            ins.aux == 32 ? cg::Type::F32 : cg::Type::F64;
                        cg::ValueId    from      = load_typed(ins.a);
                        cg::Type const from_type = reg_types[ins.a];
                        cg::ValueId    result    = from;
                        if (from_type == cg::Type::F32
                            || from_type == cg::Type::F64)
                        {
                            if (from_type != to)
                            {
                                result = b.cast(
                                    to == cg::Type::F64 ? cg::Op::FPExt
                                                        : cg::Op::FPTrunc,
                                    to,
                                    from
                                );
                            }
                        }
                        else
                        {
                            if (reg_signed[ins.a])
                            {
                                result = b.cast(cg::Op::SIToFP, to, from);
                            }
                            else
                            {
                                cg::ValueId is_nonneg = b.icmp(
                                    cg::ICmp::SGe,
                                    from,
                                    b.iconst(cg::Type::I64, 0)
                                );
                                cg::ValueId fp_pos =
                                    b.cast(cg::Op::SIToFP, to, from);
                                cg::ValueId half = b.binary(
                                    cg::Op::LShr,
                                    from,
                                    b.iconst(cg::Type::I64, 1)
                                );
                                cg::ValueId lsb = b.binary(
                                    cg::Op::And,
                                    from,
                                    b.iconst(cg::Type::I64, 1)
                                );
                                cg::ValueId rounded =
                                    b.binary(cg::Op::Or, half, lsb);
                                cg::ValueId fp_half =
                                    b.cast(cg::Op::SIToFP, to, rounded);
                                cg::ValueId fp_neg =
                                    b.binary(cg::Op::FAdd, fp_half, fp_half);
                                result = b.select(is_nonneg, fp_pos, fp_neg);
                            }
                        }
                        store_typed(ins.dst, result);
                        reg_const[ins.dst] = std::nullopt;
                        break;
                    }
                    case vm::Op::Neg:
                    {
                        if (reg_types[ins.a] == cg::Type::F32
                            || reg_types[ins.a] == cg::Type::F64)
                        {
                            store_typed(ins.dst, b.fneg(load_typed(ins.a)));
                            reg_const[ins.dst] = std::nullopt;
                            break;
                        }
                        cg::ValueId z = b.iconst(cg::Type::I64, 0);
                        cg::ValueId r =
                            b.binary(cg::Op::Sub, z, load_reg(ins.a));
                        store_reg(ins.dst, r);
                        reg_types[ins.dst]  = cg::Type::I64;
                        reg_signed[ins.dst] = reg_signed[ins.a];
                        reg_const[ins.dst]  = std::nullopt;
                        break;
                    }
                    case vm::Op::BitNot:
                    {
                        cg::ValueId m1 = b.iconst(cg::Type::I64, -1);
                        cg::ValueId r =
                            b.binary(cg::Op::Xor, load_reg(ins.a), m1);
                        store_reg(ins.dst, r);
                        reg_signed[ins.dst] = reg_signed[ins.a];
                        reg_const[ins.dst]  = std::nullopt;
                        break;
                    }
                    case vm::Op::Not:
                    {
                        if (reg_types[ins.a] == cg::Type::F32
                            || reg_types[ins.a] == cg::Type::F64)
                        {
                            auto cmp = b.fcmp(
                                cg::FCmp::OEq,
                                load_typed(ins.a),
                                floating_zero(reg_types[ins.a])
                            );
                            store_reg(
                                ins.dst,
                                b.cast(cg::Op::ZExt, cg::Type::I64, cmp)
                            );
                            reg_types[ins.dst]  = cg::Type::I64;
                            reg_signed[ins.dst] = false;
                            reg_const[ins.dst]  = std::nullopt;
                            break;
                        }
                        cg::ValueId z = b.iconst(cg::Type::I64, 0);
                        cg::ValueId cmp =
                            b.icmp(cg::ICmp::Eq, load_reg(ins.a), z);
                        store_reg(
                            ins.dst,
                            b.cast(cg::Op::ZExt, cg::Type::I64, cmp)
                        );
                        reg_signed[ins.dst] = false;
                        reg_const[ins.dst]  = std::nullopt;
                        break;
                    }
                    case vm::Op::Add:
                    case vm::Op::Sub:
                    case vm::Op::Mul:
                    case vm::Op::And:
                    case vm::Op::Or:
                    case vm::Op::Xor:
                    case vm::Op::Shl:
                    {
                        if (reg_types[ins.a] == cg::Type::F32
                            || reg_types[ins.a] == cg::Type::F64)
                        {
                            cg::Op mop = ins.op == vm::Op::Add   ? cg::Op::FAdd
                                         : ins.op == vm::Op::Sub ? cg::Op::FSub
                                         : ins.op == vm::Op::Mul
                                             ? cg::Op::FMul
                                             : cg::Op::Count;
                            if (mop == cg::Op::Count
                                || reg_types[ins.a] != reg_types[ins.b])
                            {
                                cg::diag_error_code(
                                    diag,
                                    cg::DiagCode::BackendUnsupportedLowering,
                                    "unsupported floating VM arithmetic in "
                                    "native lowering"
                                );
                                return nullptr;
                            }
                            store_typed(
                                ins.dst,
                                b.binary(
                                    mop,
                                    load_typed(ins.a),
                                    load_typed(ins.b)
                                )
                            );
                            reg_const[ins.dst] = std::nullopt;
                            break;
                        }
                        cg::Op mop = cg::Op::Add;
                        switch (ins.op)
                        {
                            case vm::Op::Add:
                                mop = cg::Op::Add;
                                break;
                            case vm::Op::Sub:
                                mop = cg::Op::Sub;
                                break;
                            case vm::Op::Mul:
                                mop = cg::Op::Mul;
                                break;
                            case vm::Op::And:
                                mop = cg::Op::And;
                                break;
                            case vm::Op::Or:
                                mop = cg::Op::Or;
                                break;
                            case vm::Op::Xor:
                                mop = cg::Op::Xor;
                                break;
                            case vm::Op::Shl:
                                mop = cg::Op::Shl;
                                break;
                            default:
                                break;
                        }
                        cg::ValueId r =
                            b.binary(mop, load_reg(ins.a), load_reg(ins.b));
                        store_reg(ins.dst, r);
                        reg_types[ins.dst]  = cg::Type::I64;
                        reg_signed[ins.dst] = reg_signed[ins.a];
                        reg_const[ins.dst]  = std::nullopt;
                        break;
                    }
                    case vm::Op::Div:
                    {
                        if (reg_types[ins.a] == cg::Type::F32
                            || reg_types[ins.a] == cg::Type::F64)
                        {
                            if (reg_types[ins.a] != reg_types[ins.b])
                            {
                                cg::diag_error_code(
                                    diag,
                                    cg::DiagCode::BackendInvalidIr,
                                    "mixed floating formats in native lowering"
                                );
                                return nullptr;
                            }
                            store_typed(
                                ins.dst,
                                b.binary(
                                    cg::Op::FDiv,
                                    load_typed(ins.a),
                                    load_typed(ins.b)
                                )
                            );
                            reg_const[ins.dst] = std::nullopt;
                            break;
                        }
                        cg::Op const mop =
                            reg_signed[ins.a] ? cg::Op::SDiv : cg::Op::UDiv;
                        cg::ValueId r =
                            b.binary(mop, load_reg(ins.a), load_reg(ins.b));
                        store_reg(ins.dst, r);
                        reg_types[ins.dst]  = cg::Type::I64;
                        reg_signed[ins.dst] = reg_signed[ins.a];
                        reg_const[ins.dst]  = std::nullopt;
                        break;
                    }
                    case vm::Op::Rem:
                    {
                        cg::Op const mop =
                            reg_signed[ins.a] ? cg::Op::SRem : cg::Op::URem;
                        cg::ValueId r =
                            b.binary(mop, load_reg(ins.a), load_reg(ins.b));
                        store_reg(ins.dst, r);
                        reg_signed[ins.dst] = reg_signed[ins.a];
                        reg_const[ins.dst]  = std::nullopt;
                        break;
                    }
                    case vm::Op::Shr:
                    {
                        cg::Op const mop =
                            reg_signed[ins.a] ? cg::Op::AShr : cg::Op::LShr;
                        cg::ValueId r =
                            b.binary(mop, load_reg(ins.a), load_reg(ins.b));
                        store_reg(ins.dst, r);
                        reg_signed[ins.dst] = reg_signed[ins.a];
                        reg_const[ins.dst]  = std::nullopt;
                        break;
                    }
                    case vm::Op::Eq:
                    case vm::Op::Ne:
                    case vm::Op::Lt:
                    case vm::Op::Le:
                    case vm::Op::Gt:
                    case vm::Op::Ge:
                    {
                        if (reg_types[ins.a] == cg::Type::F32
                            || reg_types[ins.a] == cg::Type::F64)
                        {
                            if (reg_types[ins.a] != reg_types[ins.b])
                            {
                                cg::diag_error_code(
                                    diag,
                                    cg::DiagCode::BackendInvalidIr,
                                    "mixed floating formats in native lowering"
                                );
                                return nullptr;
                            }
                            cg::FCmp cc = cg::FCmp::OEq;
                            switch (ins.op)
                            {
                                case vm::Op::Eq:
                                    cc = cg::FCmp::OEq;
                                    break;
                                case vm::Op::Ne:
                                    cc = cg::FCmp::UNe;
                                    break;
                                case vm::Op::Lt:
                                    cc = cg::FCmp::OLt;
                                    break;
                                case vm::Op::Le:
                                    cc = cg::FCmp::OLe;
                                    break;
                                case vm::Op::Gt:
                                    cc = cg::FCmp::OGt;
                                    break;
                                case vm::Op::Ge:
                                    cc = cg::FCmp::OGe;
                                    break;
                                default:
                                    break;
                            }
                            auto cmp = b.fcmp(
                                cc,
                                load_typed(ins.a),
                                load_typed(ins.b)
                            );
                            store_reg(
                                ins.dst,
                                b.cast(cg::Op::ZExt, cg::Type::I64, cmp)
                            );
                            reg_types[ins.dst]  = cg::Type::I64;
                            reg_signed[ins.dst] = false;
                            reg_const[ins.dst]  = std::nullopt;
                            break;
                        }
                        bool const sgn = reg_signed[ins.a];
                        cg::ICmp   cc  = cg::ICmp::Eq;
                        switch (ins.op)
                        {
                            case vm::Op::Eq:
                                cc = cg::ICmp::Eq;
                                break;
                            case vm::Op::Ne:
                                cc = cg::ICmp::Ne;
                                break;
                            case vm::Op::Lt:
                                cc = sgn ? cg::ICmp::SLt : cg::ICmp::ULt;
                                break;
                            case vm::Op::Le:
                                cc = sgn ? cg::ICmp::SLe : cg::ICmp::ULe;
                                break;
                            case vm::Op::Gt:
                                cc = sgn ? cg::ICmp::SGt : cg::ICmp::UGt;
                                break;
                            case vm::Op::Ge:
                                cc = sgn ? cg::ICmp::SGe : cg::ICmp::UGe;
                                break;
                            default:
                                break;
                        }
                        cg::ValueId cmp =
                            b.icmp(cc, load_reg(ins.a), load_reg(ins.b));
                        store_reg(
                            ins.dst,
                            b.cast(cg::Op::ZExt, cg::Type::I64, cmp)
                        );
                        reg_types[ins.dst]  = cg::Type::I64;
                        reg_signed[ins.dst] = false;
                        reg_const[ins.dst]  = std::nullopt;
                        if (ins.op == vm::Op::Eq)
                        {
                            if (ins.a < tag_source.size()
                                && tag_source[ins.a] != cg::invalid_id
                                && reg_const[ins.b].has_value())
                            {
                                eq_tag_hint[ins.dst] = EqTagHint{
                                    tag_source[ins.a],
                                    static_cast<std::uint32_t>(
                                        *reg_const[ins.b]
                                    )
                                };
                            }
                            else if (
                                ins.b < tag_source.size()
                                && tag_source[ins.b] != cg::invalid_id
                                && reg_const[ins.a].has_value()
                            )
                            {
                                eq_tag_hint[ins.dst] = EqTagHint{
                                    tag_source[ins.b],
                                    static_cast<std::uint32_t>(
                                        *reg_const[ins.a]
                                    )
                                };
                            }
                        }
                        break;
                    }
                    case vm::Op::LocalRecord:
                    case vm::Op::LocalUnion:
                    {
                        auto const* rec = types.record(
                            sema::TypeId{
                                type_owner,
                                static_cast<std::uint32_t>(ins.immediate)
                            }
                        );
                        std::uint64_t const array_count =
                            std::max<std::uint64_t>(1u, ins.immediate >> 32);
                        if (rec == nullptr || rec->layout.size == 0
                            || rec->layout.size > 16'777'216u
                            || array_count > 16'777'216u / rec->layout.size)
                        {
                            cg::diag_error_code(
                                diag,
                                cg::DiagCode::BackendUnsupportedLowering,
                                "native lowering cannot allocate this record "
                                "(invalid size) in function '{}'",
                                info.name
                            );
                            return nullptr;
                        }
                        std::uint64_t const total_bytes =
                            rec->layout.size * array_count;
                        cg::ValueId ptr = cg::invalid_id;
                        if (placed[ins.dst].parent != cg::invalid_id)
                        {
                            cg::ValueId off = b.iconst(
                                cg::Type::I64,
                                static_cast<std::int64_t>(
                                    placed[ins.dst].offset
                                )
                            );
                            ptr = b.binary(
                                cg::Op::Add,
                                load_reg(placed[ins.dst].parent),
                                off
                            );
                            store_reg(ins.dst, ptr);
                        }
                        else
                        {
                            cg::ValueId slot = b.alloca_in_entry(
                                static_cast<std::uint32_t>(total_bytes),
                                static_cast<std::uint32_t>(
                                    std::max<std::uint64_t>(
                                        rec->layout.alignment,
                                        1
                                    )
                                )
                            );
                            store_reg(
                                ins.dst,
                                b.cast(cg::Op::Bitcast, cg::Type::I64, slot)
                            );
                        }
                        // A complete object (not a base subobject of something
                        // larger) owns its vptrs.
                        if (array_count == 1
                            && !(placed[ins.dst].parent != cg::invalid_id
                                 && placed[ins.dst].base))
                        {
                            auto cls = abi_model.ClassOf(
                                types,
                                sema::TypeId{
                                    type_owner,
                                    static_cast<std::uint32_t>(ins.immediate)
                                }
                            );
                            if (cls && abi_dynamic[*cls])
                            {
                                for (auto const& vp : abi_out[*cls].vptrs)
                                {
                                    cg::ValueId table = b.cast(
                                        cg::Op::Bitcast,
                                        cg::Type::I64,
                                        b.symaddr(mod->symbol(vp.symbol))
                                    );
                                    table = b.binary(
                                        cg::Op::Add,
                                        table,
                                        b.iconst(
                                            cg::Type::I64,
                                            vp.address_point
                                        )
                                    );
                                    cg::ValueId where = b.binary(
                                        cg::Op::Add,
                                        load_reg(ins.dst),
                                        b.iconst(cg::Type::I64, vp.offset)
                                    );
                                    b.store(
                                        b.cast(
                                            cg::Op::Bitcast,
                                            cg::Type::Ptr,
                                            where
                                        ),
                                        table
                                    );
                                }
                            }
                        }
                        reg_signed[ins.dst]          = false;
                        reg_types[ins.dst]           = cg::Type::I64;
                        address_float_width[ins.dst] = 0;
                        reg_const[ins.dst]           = std::nullopt;
                        break;
                    }
                    case vm::Op::ActivateUnionMember:
                    {
                        store_reg(ins.dst, load_reg(ins.a));
                        reg_signed[ins.dst]          = false;
                        reg_types[ins.dst]           = cg::Type::I64;
                        address_float_width[ins.dst] = 0;
                        reg_const[ins.dst]           = std::nullopt;
                        break;
                    }
                    case vm::Op::Project:
                    {
                        std::uint32_t const parent_slot =
                            (ins.a < cur_reg_record.size()
                             && cur_reg_record[ins.a] != 0)
                                ? cur_reg_record[ins.a]
                                : (ins.a < pe.size() && pe[ins.a].is_record()
                                       ? pe[ins.a].pointee
                                       : 0u);
                        auto const* prec =
                            parent_slot
                                ? types.record(
                                      sema::TypeId{type_owner, parent_slot}
                                  )
                                : nullptr;
                        if (prec != nullptr && ins.aux < prec->bases.size()
                            && prec->bases[ins.aux].is_virtual)
                        {
                            std::uint32_t const vslot =
                                types
                                    .unqualified_existing(
                                        prec->bases[ins.aux].type
                                    )
                                    .slot;
                            cg::SymbolId vrsym = rtti_sym_for_slot(vslot);
                            if (vrsym == cg::invalid_id
                                || luna_dyn_cast_sym == cg::invalid_id)
                            {
                                cg::diag_error_code(
                                    diag,
                                    cg::DiagCode::BackendInvalidIr,
                                    "native lowering cannot resolve virtual "
                                    "base RTTI in function '{}'",
                                    info.name
                                );
                                return nullptr;
                            }
                            reg_parent[ins.dst]     = ins.a;
                            cur_reg_record[ins.dst] = vslot;
                            cg::ValueId sub_p       = b.cast(
                                cg::Op::Bitcast,
                                cg::Type::Ptr,
                                load_reg(ins.a)
                            );
                            cg::ValueId null_p = b.cast(
                                cg::Op::Bitcast,
                                cg::Type::Ptr,
                                b.iconst(cg::Type::I64, 0)
                            );
                            cg::ValueId                vr_p = b.symaddr(vrsym);
                            std::array<cg::ValueId, 4> dargs{
                                sub_p,
                                null_p,
                                vr_p,
                                b.iconst(cg::Type::I64, 1)
                            };
                            cg::ValueId res_p =
                                b.call(luna_dyn_cast_sym, cg::Type::Ptr, dargs);
                            store_reg(
                                ins.dst,
                                b.cast(cg::Op::Bitcast, cg::Type::I64, res_p)
                            );
                            reg_signed[ins.dst]          = false;
                            reg_types[ins.dst]           = cg::Type::I64;
                            address_float_width[ins.dst] = 0;
                            reg_const[ins.dst]           = std::nullopt;
                            break;
                        }
                        detail::Elem pe_eff = parent_slot
                                                  ? elem_of_slot(parent_slot)
                                                  : detail::Elem{};
                        if (!pe_eff.is_record() && ins.a < pe.size())
                        {
                            pe_eff = pe[ins.a];
                        }
                        std::uint64_t off = 0;
                        if (!record_offset(pe_eff, ins.aux, off))
                        {
                            cg::diag_error_code(
                                diag,
                                cg::DiagCode::BackendInvalidIr,
                                "native lowering cannot project a subobject "
                                "(virtual base or unknown record) in function "
                                "'{}'",
                                info.name
                            );
                            return nullptr;
                        }
                        if (prec != nullptr)
                        {
                            if (ins.aux < prec->bases.size())
                            {
                                reg_parent[ins.dst] = ins.a;
                                cur_reg_record[ins.dst] =
                                    types
                                        .unqualified_existing(
                                            prec->bases[ins.aux].type
                                        )
                                        .slot;
                            }
                            else if (
                                ins.aux - prec->bases.size()
                                < prec->members.size()
                            )
                            {
                                auto const mt =
                                    prec->members[ins.aux - prec->bases.size()]
                                        .type;
                                if (types.record(mt) != nullptr)
                                {
                                    cur_reg_record[ins.dst] =
                                        types.unqualified_existing(mt).slot;
                                }
                            }
                        }
                        cg::ValueId c = b.iconst(
                            cg::Type::I64,
                            static_cast<std::int64_t>(off)
                        );
                        store_reg(
                            ins.dst,
                            b.binary(cg::Op::Add, load_reg(ins.a), c)
                        );
                        reg_signed[ins.dst]          = false;
                        reg_types[ins.dst]           = cg::Type::I64;
                        address_float_width[ins.dst] = 0;
                        reg_const[ins.dst]           = std::nullopt;
                        break;
                    }
                    case vm::Op::NewIntegral:
                    case vm::Op::Allocate:
                    {
                        detail::Elem el =
                            (ins.op == vm::Op::NewIntegral
                             && ins.immediate != 0)
                                ? elem_of_slot(
                                      static_cast<std::uint32_t>(ins.immediate)
                                  )
                                : detail::Elem{};
                        if (!el.has_stride())
                        {
                            el = detail::elem_from_format(ins.format);
                        }
                        std::uint32_t const esz =
                            el.stride ? static_cast<std::uint32_t>(el.stride)
                                      : (el.bytes ? el.bytes : 8u);
                        cg::ValueId cnt = load_reg(ins.a);
                        cg::ValueId sz  = b.binary(
                            cg::Op::Mul,
                            cnt,
                            b.iconst(cg::Type::I64, esz)
                        );
                        std::array<cg::ValueId, 1> margs{sz};
                        cg::ValueId                ptr =
                            b.call(crt_malloc_sym, cg::Type::Ptr, margs);
                        store_reg(
                            ins.dst,
                            b.cast(cg::Op::Bitcast, cg::Type::I64, ptr)
                        );
                        if (ins.aux == 1 && el.is_record())
                        {
                            auto cls = abi_model.ClassOf(
                                types,
                                sema::TypeId{type_owner, el.pointee}
                            );
                            if (cls && abi_dynamic[*cls])
                            {
                                cg::BlockId nz_b   = b.new_block(),
                                            done_b = b.new_block();
                                cg::ValueId p64    = load_reg(ins.dst);
                                b.condbr(
                                    b.icmp(
                                        cg::ICmp::Ne,
                                        p64,
                                        b.iconst(cg::Type::I64, 0)
                                    ),
                                    nz_b,
                                    done_b
                                );
                                b.block = nz_b;
                                emit_vptrs_for_cls(*cls, p64);
                                b.br(done_b);
                                b.block = done_b;
                            }
                        }
                        reg_signed[ins.dst]          = false;
                        reg_types[ins.dst]           = cg::Type::I64;
                        address_float_width[ins.dst] = 0;
                        reg_const[ins.dst]           = std::nullopt;
                        break;
                    }
                    case vm::Op::DeleteIntegral:
                    case vm::Op::Destroy:
                    {
                        std::array<cg::ValueId, 1> fargs{b.cast(
                            cg::Op::Bitcast,
                            cg::Type::Ptr,
                            load_reg(ins.a)
                        )};
                        (void)b.call(crt_free_sym, cg::Type::Void, fargs);
                        break;
                    }
                    case vm::Op::Local:
                    case vm::Op::LocalPointer:
                    case vm::Op::LocalFloat:
                    {
                        cg::ValueId ptr = cg::invalid_id;
                        if (placed[ins.dst].parent != cg::invalid_id
                            && ins.op != vm::Op::Allocate)
                        {
                            cg::ValueId off = b.iconst(
                                cg::Type::I64,
                                static_cast<std::int64_t>(
                                    placed[ins.dst].offset
                                )
                            );
                            store_reg(
                                ins.dst,
                                b.binary(
                                    cg::Op::Add,
                                    load_reg(placed[ins.dst].parent),
                                    off
                                )
                            );
                            reg_signed[ins.dst] = false;
                            reg_types[ins.dst]  = cg::Type::I64;
                            address_float_width[ins.dst] =
                                ins.op == vm::Op::LocalFloat
                                    ? static_cast<std::uint8_t>(ins.aux)
                                    : 0;
                            reg_const[ins.dst] = std::nullopt;
                            break;
                        }
                        detail::Elem const el =
                            ins.op == vm::Op::LocalFloat
                                ? detail::
                                      Elem{detail::Elem::Kind::Float, static_cast<std::uint8_t>(ins.aux / 8), true, 0}
                            : ins.op == vm::Op::LocalPointer
                                ? detail::
                                      Elem{detail::Elem::Kind::Ptr, 8, false, 0}
                            : (ins.op == vm::Op::Local && ins.aux == 1
                               && ins.immediate != 0)
                                ? elem_of_slot(
                                      static_cast<std::uint32_t>(ins.immediate)
                                  )
                                : detail::elem_from_format(ins.format);
                        std::uint32_t const esz =
                            el.stride ? static_cast<std::uint32_t>(el.stride)
                                      : (el.bytes ? el.bytes : 8u);
                        if (reg_const[ins.a].has_value()
                            && *reg_const[ins.a] > 0
                            && static_cast<std::uint64_t>(*reg_const[ins.a])
                                       * esz
                                   <= 16'777'216ull)
                        {
                            auto const bytes = static_cast<std::uint32_t>(
                                *reg_const[ins.a] * esz
                            );
                            std::uint32_t const align =
                                (ins.op == vm::Op::Local && ins.aux == 1)
                                    ? 8u
                                    : (esz < 8 ? std::max(esz, 4u) : esz);
                            ptr = b.alloca_in_entry(bytes, align);
                        }
                        else
                        {
                            cg::ValueId cnt = load_reg(ins.a);
                            cg::ValueId c8  = b.iconst(cg::Type::I64, esz);
                            cg::ValueId sz  = b.binary(cg::Op::Mul, cnt, c8);
                            ptr             = b.dynalloca(sz);
                        }
                        store_reg(
                            ins.dst,
                            b.cast(cg::Op::Bitcast, cg::Type::I64, ptr)
                        );
                        reg_signed[ins.dst] = false;
                        reg_types[ins.dst]  = cg::Type::I64;
                        address_float_width[ins.dst] =
                            ins.op == vm::Op::LocalFloat
                                ? static_cast<std::uint8_t>(ins.aux)
                                : 0;
                        reg_const[ins.dst] = std::nullopt;
                        break;
                    }
                    case vm::Op::Load:
                    {
                        cg::ValueId ptr = b.cast(
                            cg::Op::Bitcast,
                            cg::Type::Ptr,
                            load_reg(ins.a)
                        );
                        auto el = pe[ins.a];
                        if (!el.usable() && ins.format.valid()
                            && ins.format.width > 0)
                        {
                            el = detail::elem_from_format(ins.format);
                        }
                        if (!el.usable())
                        {
                            cg::diag_error_code(
                                diag,
                                cg::DiagCode::BackendInvalidIr,
                                "native lowering cannot determine the object "
                                "type of a load in function '{}'",
                                info.name
                            );
                            return nullptr;
                        }
                        std::uint8_t const mflags =
                            ins.aux ? cg::mem_volatile : 0u;
                        cg::ValueId val;
                        switch (el.kind)
                        {
                            case detail::Elem::Kind::Float:
                            {
                                cg::Type const ft = el.bytes == 4
                                                        ? cg::Type::F32
                                                        : cg::Type::F64;
                                val               = detail::widen_to_i64(
                                    b,
                                    b.load(ft, ptr, 0, mflags),
                                    ft,
                                    true
                                );
                                break;
                            }
                            case detail::Elem::Kind::Int:
                            {
                                cg::Type const it =
                                    el.bytes == 1   ? cg::Type::I8
                                    : el.bytes == 2 ? cg::Type::I16
                                    : el.bytes == 4 ? cg::Type::I32
                                                    : cg::Type::I64;
                                val = detail::widen_to_i64(
                                    b,
                                    b.load(it, ptr, 0, mflags),
                                    it,
                                    el.sign
                                );
                                break;
                            }
                            default:
                                val = b.load(cg::Type::I64, ptr, 0, mflags);
                                break;
                        }
                        store_reg(ins.dst, val);
                        reg_signed[ins.dst] =
                            (el.kind == detail::Elem::Kind::Ptr) ? false
                            : el.kind == detail::Elem::Kind::Int
                                ? el.sign
                                : ins.format.sign;
                        reg_types[ins.dst] =
                            el.kind == detail::Elem::Kind::Float
                                ? (el.bytes == 4 ? cg::Type::F32
                                                 : cg::Type::F64)
                                : cg::Type::I64;
                        reg_const[ins.dst] = std::nullopt;
                        break;
                    }
                    case vm::Op::Store:
                    {
                        cg::ValueId ptr = b.cast(
                            cg::Op::Bitcast,
                            cg::Type::Ptr,
                            load_reg(ins.a)
                        );
                        auto el = pe[ins.a];
                        if (!el.usable() && ins.format.valid()
                            && ins.format.width > 0)
                        {
                            el = detail::elem_from_format(ins.format);
                        }
                        if (!el.usable())
                        {
                            cg::diag_error_code(
                                diag,
                                cg::DiagCode::BackendInvalidIr,
                                "native lowering cannot determine the object "
                                "type of a store in function '{}'",
                                info.name
                            );
                            return nullptr;
                        }
                        std::uint8_t const mflags =
                            ins.aux ? cg::mem_volatile : 0u;
                        cg::ValueId v64 = load_reg(ins.b);
                        switch (el.kind)
                        {
                            case detail::Elem::Kind::Float:
                            {
                                cg::Type const ft = el.bytes == 4
                                                        ? cg::Type::F32
                                                        : cg::Type::F64;
                                b.store(
                                    ptr,
                                    detail::narrow_from_i64(b, v64, ft),
                                    0,
                                    mflags
                                );
                                break;
                            }
                            case detail::Elem::Kind::Int:
                            {
                                cg::Type const it =
                                    el.bytes == 1   ? cg::Type::I8
                                    : el.bytes == 2 ? cg::Type::I16
                                    : el.bytes == 4 ? cg::Type::I32
                                                    : cg::Type::I64;
                                b.store(
                                    ptr,
                                    detail::narrow_from_i64(b, v64, it),
                                    0,
                                    mflags
                                );
                                break;
                            }
                            default:
                                b.store(ptr, v64, 0, mflags);
                                break;
                        }
                        break;
                    }
                    case vm::Op::Fence:
                    {
                        b.fence();
                        break;
                    }
                    case vm::Op::AtomicXchg:
                    case vm::Op::AtomicXAdd:
                    {
                        cg::ValueId ptr = b.cast(
                            cg::Op::Bitcast,
                            cg::Type::Ptr,
                            load_reg(ins.a)
                        );
                        cg::Type const it =
                            ins.format.width <= 8    ? cg::Type::I8
                            : ins.format.width <= 16 ? cg::Type::I16
                            : ins.format.width <= 32 ? cg::Type::I32
                                                     : cg::Type::I64;
                        cg::ValueId val =
                            detail::narrow_from_i64(b, load_reg(ins.b), it);
                        cg::ValueId res = (ins.op == vm::Op::AtomicXchg)
                                              ? b.atomic_xchg(ptr, val)
                                              : b.atomic_xadd(ptr, val);
                        store_reg(
                            ins.dst,
                            detail::widen_to_i64(b, res, it, ins.format.sign)
                        );
                        reg_signed[ins.dst] = ins.format.sign;
                        reg_types[ins.dst]  = cg::Type::I64;
                        reg_const[ins.dst]  = std::nullopt;
                        break;
                    }
                    case vm::Op::AtomicCas:
                    {
                        cg::ValueId ptr = b.cast(
                            cg::Op::Bitcast,
                            cg::Type::Ptr,
                            load_reg(ins.a)
                        );
                        cg::Type const it =
                            ins.format.width <= 8    ? cg::Type::I8
                            : ins.format.width <= 16 ? cg::Type::I16
                            : ins.format.width <= 32 ? cg::Type::I32
                                                     : cg::Type::I64;
                        cg::ValueId exp =
                            detail::narrow_from_i64(b, load_reg(ins.b), it);
                        cg::ValueId des =
                            detail::narrow_from_i64(b, load_reg(ins.aux), it);
                        cg::ValueId res = b.atomic_cas(ptr, exp, des);
                        store_reg(
                            ins.dst,
                            detail::widen_to_i64(b, res, it, ins.format.sign)
                        );
                        reg_signed[ins.dst] = ins.format.sign;
                        reg_types[ins.dst]  = cg::Type::I64;
                        reg_const[ins.dst]  = std::nullopt;
                        break;
                    }
                    case vm::Op::Offset:
                    {
                        std::uint32_t const stride =
                            ins.aux != 0
                                ? ins.aux
                                : (ins.a < pe.size() && pe[ins.a].has_stride()
                                       ? pe[ins.a].stride
                                       : 0u);
                        if (stride == 0u)
                        {
                            cg::diag_error_code(
                                diag,
                                cg::DiagCode::BackendInvalidIr,
                                "native lowering cannot determine the element "
                                "size of pointer arithmetic in function '{}'",
                                info.name
                            );
                            return nullptr;
                        }
                        cg::ValueId base = load_reg(ins.a);
                        cg::ValueId idx  = load_reg(ins.b);
                        cg::ValueId c8   = b.iconst(cg::Type::I64, stride);
                        cg::ValueId disp = b.binary(cg::Op::Mul, idx, c8);
                        store_reg(ins.dst, b.binary(cg::Op::Add, base, disp));
                        reg_types[ins.dst]  = cg::Type::I64;
                        reg_signed[ins.dst] = false;
                        address_float_width[ins.dst] =
                            address_float_width[ins.a];
                        reg_const[ins.dst] = std::nullopt;
                        break;
                    }
                    case vm::Op::OffsetBack:
                    {
                        std::uint32_t const stride =
                            ins.aux != 0
                                ? ins.aux
                                : (ins.a < pe.size() && pe[ins.a].has_stride()
                                       ? pe[ins.a].stride
                                       : 0u);
                        if (stride == 0u)
                        {
                            cg::diag_error_code(
                                diag,
                                cg::DiagCode::BackendInvalidIr,
                                "native lowering cannot determine the element "
                                "size of pointer arithmetic in function '{}'",
                                info.name
                            );
                            return nullptr;
                        }
                        cg::ValueId base = load_reg(ins.a);
                        cg::ValueId idx  = load_reg(ins.b);
                        cg::ValueId c8   = b.iconst(cg::Type::I64, stride);
                        cg::ValueId disp = b.binary(cg::Op::Mul, idx, c8);
                        store_reg(ins.dst, b.binary(cg::Op::Sub, base, disp));
                        reg_types[ins.dst]  = cg::Type::I64;
                        reg_signed[ins.dst] = false;
                        address_float_width[ins.dst] =
                            address_float_width[ins.a];
                        reg_const[ins.dst] = std::nullopt;
                        break;
                    }
                    case vm::Op::PointerDiff:
                    {
                        cg::ValueId diff = b.binary(
                            cg::Op::Sub,
                            load_reg(ins.a),
                            load_reg(ins.b)
                        );
                        std::uint32_t const stride =
                            ins.aux != 0
                                ? ins.aux
                                : (ins.a < pe.size() && pe[ins.a].has_stride()
                                       ? pe[ins.a].stride
                                       : 0u);
                        if (stride == 0u)
                        {
                            cg::diag_error_code(
                                diag,
                                cg::DiagCode::BackendInvalidIr,
                                "native lowering cannot determine the element "
                                "size of a pointer difference in function '{}'",
                                info.name
                            );
                            return nullptr;
                        }
                        cg::ValueId scaled = cg::invalid_id;
                        if (std::has_single_bit(stride))
                        {
                            cg::ValueId sh = b.iconst(
                                cg::Type::I64,
                                std::countr_zero(stride)
                            );
                            scaled = b.binary(cg::Op::AShr, diff, sh);
                        }
                        else
                        {
                            cg::ValueId dv = b.iconst(cg::Type::I64, stride);
                            scaled         = b.binary(cg::Op::SDiv, diff, dv);
                        }
                        store_reg(ins.dst, scaled);
                        reg_types[ins.dst]  = cg::Type::I64;
                        reg_signed[ins.dst] = true;
                        reg_const[ins.dst]  = std::nullopt;
                        break;
                    }
                    case vm::Op::StaticString:
                    {
                        std::string text;
                        if (ins.aux > 1)
                        {
                            text.resize(ins.aux - 1, '\0');
                            for (std::uint32_t j = 0; j + 1 < ins.aux; ++j)
                            {
                                std::uint32_t const creg     = ins.a + j;
                                bool                found_ch = false;
                                for (std::size_t k = pc; k > 0; --k)
                                {
                                    auto const& prev = vmf.code[k - 1];
                                    if (prev.dst == creg
                                        && prev.op == vm::Op::Const)
                                    {
                                        text[j] = static_cast<char>(
                                            static_cast<std::uint8_t>(
                                                prev.immediate
                                            )
                                        );
                                        found_ch = true;
                                        break;
                                    }
                                    if (prev.dst == creg)
                                    {
                                        break;
                                    }
                                }
                                if (!found_ch && creg < reg_const.size()
                                    && reg_const[creg].has_value())
                                {
                                    text[j] = static_cast<char>(
                                        static_cast<std::uint8_t>(
                                            *reg_const[creg]
                                        )
                                    );
                                }
                            }
                        }
                        cg::SymbolId ssym = intern_c_string(text);
                        store_reg(
                            ins.dst,
                            b.cast(
                                cg::Op::Bitcast,
                                cg::Type::I64,
                                b.symaddr(ssym)
                            )
                        );
                        reg_types[ins.dst]  = cg::Type::I64;
                        reg_signed[ins.dst] = false;
                        reg_const[ins.dst]  = std::nullopt;
                        break;
                    }
                    case vm::Op::GlobalAddr:
                    {
                        auto const gi = static_cast<std::size_t>(ins.immediate);
                        if (gi >= global_mir_syms.size()
                            || global_mir_syms[gi] == cg::invalid_id)
                        {
                            cg::diag_error_code(
                                diag,
                                cg::DiagCode::BackendInvalidIr,
                                "unknown global variable symbol {} in function "
                                "'{}'",
                                gi,
                                info.name
                            );
                            return nullptr;
                        }
                        store_reg(
                            ins.dst,
                            b.cast(
                                cg::Op::Bitcast,
                                cg::Type::I64,
                                b.symaddr(global_mir_syms[gi])
                            )
                        );
                        reg_types[ins.dst]  = cg::Type::I64;
                        reg_signed[ins.dst] = false;
                        reg_const[ins.dst]  = std::nullopt;
                        break;
                    }
                    case vm::Op::FuncAddr:
                    {
                        if (ins.aux >= infos.size()
                            || infos[ins.aux].mir_sym == cg::invalid_id)
                        {
                            cg::diag_error_code(
                                diag,
                                cg::DiagCode::BackendInvalidIr,
                                "unknown function address target {} in "
                                "function '{}'",
                                ins.aux,
                                info.name
                            );
                            return nullptr;
                        }
                        store_reg(
                            ins.dst,
                            b.cast(
                                cg::Op::Bitcast,
                                cg::Type::I64,
                                b.symaddr(infos[ins.aux].mir_sym)
                            )
                        );
                        reg_types[ins.dst]  = cg::Type::I64;
                        reg_signed[ins.dst] = false;
                        reg_const[ins.dst]  = std::nullopt;
                        break;
                    }
                    case vm::Op::PtrCast:
                    {
                        cg::ValueId v = load_reg(ins.a);
                        if (ins.aux == 3)
                        {
                            v = detail::apply_int_format(b, v, ins.format);
                            store_reg(ins.dst, v);
                            reg_signed[ins.dst] = ins.format.sign;
                        }
                        else
                        {
                            store_reg(ins.dst, v);
                            reg_signed[ins.dst] = false;
                        }
                        reg_types[ins.dst] = cg::Type::I64;
                        reg_const[ins.dst] = std::nullopt;
                        break;
                    }
                    case vm::Op::Jump:
                    {
                        if (ins.aux < n && ins.aux > pc)
                        {
                            for (std::size_t r = 0; r < cur_reg_record.size();
                                 ++r)
                            {
                                std::uint32_t base =
                                    (r < pe.size() && pe[r].is_record())
                                        ? pe[r].pointee
                                        : 0u;
                                if (cur_reg_record[r] != base
                                    && cur_reg_record[r] != 0u)
                                {
                                    block_record_override[ins.aux].try_emplace(
                                        static_cast<std::uint32_t>(r),
                                        cur_reg_record[r]
                                    );
                                }
                            }
                        }
                        b.br(pc_block[ins.aux]);
                        terminated = true;
                        break;
                    }
                    case vm::Op::Branch:
                    {
                        if (ins.a < eq_tag_hint.size()
                            && eq_tag_hint[ins.a].has_value() && ins.b < n)
                        {
                            block_record_override[ins.b][eq_tag_hint[ins.a]
                                                             ->root_reg] =
                                eq_tag_hint[ins.a]->slot;
                        }
                        if (reg_types[ins.a] == cg::Type::F32
                            || reg_types[ins.a] == cg::Type::F64)
                        {
                            auto zero = floating_zero(reg_types[ins.a]);
                            auto cmp =
                                b.fcmp(cg::FCmp::UNe, load_typed(ins.a), zero);
                            b.condbr(cmp, pc_block[ins.b], pc_block[ins.aux]);
                            terminated = true;
                            break;
                        }
                        cg::ValueId z = b.iconst(cg::Type::I64, 0);
                        cg::ValueId cmp =
                            b.icmp(cg::ICmp::Ne, load_reg(ins.a), z);
                        b.condbr(cmp, pc_block[ins.b], pc_block[ins.aux]);
                        terminated = true;
                        break;
                    }
                    case vm::Op::Call:
                    {
                        if (ins.aux >= infos.size())
                        {
                            cg::diag_error_code(
                                diag,
                                cg::DiagCode::BackendInvalidIr,
                                "VM call target {} out of range",
                                ins.aux
                            );
                            return nullptr;
                        }
                        auto const& callee = infos[ins.aux];
                        if ((callee.name == "__builtin_ia32_pause"
                             || callee.name == "__luna_pause")
                            && callee.param_types.empty())
                        {
                            b.pause();
                            break;
                        }
                        if ((callee.name == "__builtin_trap"
                             || callee.name == "__builtin_debugtrap"
                             || callee.name == "__luna_ud2")
                            && callee.param_types.empty())
                        {
                            b.trap();
                            break;
                        }
                        if ((callee.name == "__builtin_readgsqword"
                             || callee.name == "__luna_readgs64")
                            && callee.param_types.size() == 1)
                        {
                            cg::ValueId val = cg::invalid_id;
                            if (ins.a < reg_const.size()
                                && reg_const[ins.a].has_value())
                            {
                                val = b.read_gs64(
                                    static_cast<std::int32_t>(*reg_const[ins.a])
                                );
                            }
                            else
                            {
                                cg::ValueId off   = load_reg(ins.a);
                                cg::ValueId res_s = b.alloca_in_entry(8, 8);
                                b.store(res_s, b.iconst(cg::Type::I64, 0));
                                cg::BlockId end_b = b.new_block();
                                cg::BlockId cur_b = b.block;
                                for (std::int32_t gs_off :
                                     {0x30, 0x40, 0x48, 0x60})
                                {
                                    cg::BlockId hit_b = b.new_block(),
                                                nxt_b = b.new_block();
                                    b.block           = cur_b;
                                    b.condbr(
                                        b.icmp(
                                            cg::ICmp::Eq,
                                            off,
                                            b.iconst(cg::Type::I64, gs_off)
                                        ),
                                        hit_b,
                                        nxt_b
                                    );
                                    b.block = hit_b;
                                    b.store(res_s, b.read_gs64(gs_off));
                                    b.br(end_b);
                                    cur_b = nxt_b;
                                }
                                b.block = cur_b;
                                b.br(end_b);
                                b.block = end_b;
                                val     = b.load(cg::Type::I64, res_s);
                            }
                            store_reg(ins.dst, val);
                            reg_types[ins.dst]  = cg::Type::I64;
                            reg_signed[ins.dst] = false;
                            reg_const[ins.dst]  = std::nullopt;
                            break;
                        }
                        std::vector<cg::ValueId> args;
                        args.reserve(callee.param_types.size());
                        for (std::size_t k = 0; k < callee.param_types.size();
                             ++k)
                        {
                            cg::ValueId a64 =
                                load_reg(ins.a + static_cast<std::uint32_t>(k));
                            args.push_back(
                                detail::narrow_from_i64(
                                    b,
                                    a64,
                                    callee.param_types[k]
                                )
                            );
                        }
                        cg::ValueId res;
                        if (auto vc = thunk_slot.find(ins.aux);
                            vc != thunk_slot.end() && !args.empty())
                        {
                            cg::ValueId self =
                                b.cast(cg::Op::Bitcast, cg::Type::I64, args[0]);
                            cg::ValueId vptr = b.load(
                                cg::Type::I64,
                                b.cast(cg::Op::Bitcast, cg::Type::Ptr, self)
                            );
                            cg::ValueId entry = b.binary(
                                cg::Op::Add,
                                vptr,
                                b.iconst(cg::Type::I64, 4 * vc->second.slot)
                            );
                            cg::ValueId rel = b.cast(
                                cg::Op::SExt,
                                cg::Type::I64,
                                b.load(
                                    cg::Type::I32,
                                    b.cast(
                                        cg::Op::Bitcast,
                                        cg::Type::Ptr,
                                        entry
                                    )
                                )
                            );
                            cg::ValueId fn = b.cast(
                                cg::Op::Bitcast,
                                cg::Type::Ptr,
                                b.binary(cg::Op::Add, entry, rel)
                            );
                            res = b.call_indirect(fn, callee.ret_type, args, fn_variadic[ins.aux], fn_msabi[ins.aux]);
                        }
                        else
                        {
                            res = b.call(callee.mir_sym, callee.ret_type, args, fn_variadic[ins.aux], fn_msabi[ins.aux]);
                        }
                        if ((poly_ctor_cls.contains(ins.aux)
                             || poly_dtor_cls.contains(ins.aux))
                            && !cleanup_fns.contains(ins.aux) && !args.empty()
                            && ins.a < reg_parent.size()
                            && reg_parent[ins.a] != cg::invalid_id)
                        {
                            std::uint32_t const preg = reg_parent[ins.a];
                            if (preg < pe.size() && pe[preg].is_record())
                            {
                                auto const* prec_p = types.record(
                                    sema::TypeId{type_owner, pe[preg].pointee}
                                );
                                auto pcls = abi_model.ClassOf(
                                    types,
                                    sema::TypeId{type_owner, pe[preg].pointee}
                                );
                                if (pcls && abi_dynamic[*pcls])
                                {
                                    if (prec_p != nullptr
                                        && !prec_p->virtual_bases.empty()
                                        && preg == 0)
                                    {
                                        std::size_t const ic_idx =
                                            1u + prec_p->bases.size()
                                            + prec_p->members.size();
                                        if (ic_idx < reg_slots.size())
                                        {
                                            cg::BlockId rs_bb = b.new_block();
                                            cg::BlockId cn_bb = b.new_block();
                                            cg::ValueId ic_v  = b.load(
                                                cg::Type::I64,
                                                reg_slots[ic_idx]
                                            );
                                            b.condbr(
                                                b.icmp(
                                                    cg::ICmp::Ne,
                                                    ic_v,
                                                    b.iconst(cg::Type::I64, 0)
                                                ),
                                                rs_bb,
                                                cn_bb
                                            );
                                            b.block = rs_bb;
                                            emit_vptrs_for_cls(
                                                *pcls,
                                                load_reg(preg)
                                            );
                                            b.br(cn_bb);
                                            b.block = cn_bb;
                                        }
                                    }
                                    else if (
                                        prec_p == nullptr
                                        || prec_p->virtual_bases.empty()
                                    )
                                    {
                                        emit_vptrs_for_cls(
                                            *pcls,
                                            load_reg(preg)
                                        );
                                    }
                                }
                            }
                        }
                        if (callee.ret_type != cg::Type::Void)
                        {
                            bool const r_sgn =
                                callee.ret_sema ? detail::is_signed_sema_type(
                                                      types,
                                                      callee.ret_sema
                                                  )
                                                : true;
                            store_reg(
                                ins.dst,
                                detail::widen_to_i64(
                                    b,
                                    res,
                                    callee.ret_type,
                                    r_sgn
                                )
                            );
                            reg_types[ins.dst]  = callee.ret_type;
                            reg_signed[ins.dst] = r_sgn;
                        }
                        reg_const[ins.dst] = std::nullopt;
                        break;
                    }
                    case vm::Op::CallIndirect:
                    {
                        auto const ftid = sema::TypeId{
                            type_owner,
                            static_cast<std::uint32_t>(ins.immediate)
                        };
                        if (!ftid || !types.owns(ftid)
                            || types.get(ftid).kind != sema::TypeKind::Function)
                        {
                            cg::diag_error_code(
                                diag,
                                cg::DiagCode::BackendInvalidIr,
                                "invalid indirect call signature in function "
                                "'{}'",
                                info.name
                            );
                            return nullptr;
                        }
                        auto const&    sig = types.get(ftid);
                        cg::Type const ret_type =
                            detail::mir_type_for_sema(types, sig.element);
                        bool const r_sgn =
                            detail::is_signed_sema_type(types, sig.element);
                        std::vector<cg::ValueId> args;
                        args.reserve(ins.aux);
                        for (std::uint32_t k = 0;
                             k < ins.aux && k < sig.parameters.size();
                             ++k)
                        {
                            cg::Type const pt = detail::mir_type_for_sema(
                                types,
                                sig.parameters[k]
                            );
                            args.push_back(
                                detail::narrow_from_i64(
                                    b,
                                    load_reg(ins.a + k),
                                    pt
                                )
                            );
                        }
                        cg::ValueId fn_ptr = b.cast(
                            cg::Op::Bitcast,
                            cg::Type::Ptr,
                            load_reg(ins.b)
                        );
                        cg::ValueId res =
                            b.call_indirect(fn_ptr, ret_type, args, sig.variadic, sig.msabi);
                        if (ret_type != cg::Type::Void)
                        {
                            store_reg(
                                ins.dst,
                                detail::widen_to_i64(b, res, ret_type, r_sgn)
                            );
                            reg_types[ins.dst]  = ret_type;
                            reg_signed[ins.dst] = r_sgn;
                        }
                        reg_const[ins.dst] = std::nullopt;
                        break;
                    }
                    case vm::Op::Return:
                    {
                        if (info.ret_type == cg::Type::Void)
                        {
                            b.ret();
                        }
                        else
                        {
                            cg::ValueId v64 = load_reg(ins.a);
                            b.ret(
                                detail::narrow_from_i64(b, v64, info.ret_type)
                            );
                        }
                        terminated = true;
                        break;
                    }
                    case vm::Op::ReturnVoid:
                    {
                        b.ret();
                        terminated = true;
                        break;
                    }
                    case vm::Op::NonConstant:
                    {
                        if (pc + 1 < n)
                        {
                            b.fence();
                            break;
                        }
                        emit_default_ret();
                        terminated = true;
                        break;
                    }
                    case vm::Op::Unsupported:
                    {
                        emit_default_ret();
                        terminated = true;
                        break;
                    }
                    case vm::Op::BeginTry:
                    {
                        cg::ValueId depth_ptr = b.symaddr(eh_depth_sym);
                        cg::ValueId depth = b.load(cg::Type::I64, depth_ptr);
                        cg::ValueId cu_depth =
                            b.load(cg::Type::I64, b.symaddr(cu_depth_sym));
                        cg::ValueId cmark_base = b.cast(
                            cg::Op::Bitcast,
                            cg::Type::I64,
                            b.symaddr(eh_cmark_sym)
                        );
                        cg::ValueId cmark_off = b.binary(
                            cg::Op::Mul,
                            depth,
                            b.iconst(cg::Type::I64, 8)
                        );
                        cg::ValueId cmark_ptr = b.cast(
                            cg::Op::Bitcast,
                            cg::Type::Ptr,
                            b.binary(cg::Op::Add, cmark_base, cmark_off)
                        );
                        b.store(cmark_ptr, cu_depth);
                        cg::ValueId stack_base = b.cast(
                            cg::Op::Bitcast,
                            cg::Type::I64,
                            b.symaddr(eh_stack_sym)
                        );
                        cg::ValueId off = b.binary(
                            cg::Op::Mul,
                            depth,
                            b.iconst(cg::Type::I64, 256)
                        );
                        cg::ValueId buf = b.cast(
                            cg::Op::Bitcast,
                            cg::Type::Ptr,
                            b.binary(cg::Op::Add, stack_base, off)
                        );
                        cg::ValueId next_depth = b.binary(
                            cg::Op::Add,
                            depth,
                            b.iconst(cg::Type::I64, 1)
                        );
                        b.store(depth_ptr, next_depth);
                        cg::ValueId null_frame = b.cast(
                            cg::Op::Bitcast,
                            cg::Type::Ptr,
                            b.iconst(cg::Type::I64, 0)
                        );
                        std::array<cg::ValueId, 2> sj_args{buf, null_frame};
                        cg::ValueId                sj =
                            b.call(eh_setjmp_sym, cg::Type::I32, sj_args);
                        cg::ValueId caught = b.icmp(
                            cg::ICmp::Ne,
                            sj,
                            b.iconst(cg::Type::I32, 0)
                        );
                        cg::BlockId caught_bb =
                            static_cast<cg::BlockId>(fn.blocks.size());
                        fn.blocks.emplace_back();
                        cg::BlockId try_next =
                            (pc + 1 < n && pc_block[pc + 1] != cg::invalid_id)
                                ? pc_block[pc + 1]
                                : pc_block[ins.aux];
                        b.condbr(caught, caught_bb, try_next);
                        b.block = caught_bb;
                        cg::ValueId eval =
                            b.load(cg::Type::I64, b.symaddr(eh_val_sym));
                        if (ins.dst < pe.size() && pe[ins.dst].is_record())
                        {
                            cg::ValueId etype =
                                b.load(cg::Type::I64, b.symaddr(eh_type_sym));
                            for (std::uint32_t tslot : thrown_record_slots)
                            {
                                if (tslot == pe[ins.dst].pointee)
                                {
                                    continue;
                                }
                                if (auto boff = find_base_offset(
                                        tslot,
                                        pe[ins.dst].pointee,
                                        find_base_offset
                                    );
                                    boff && *boff != 0)
                                {
                                    cg::ValueId match = b.icmp(
                                        cg::ICmp::Eq,
                                        etype,
                                        b.iconst(
                                            cg::Type::I64,
                                            static_cast<std::int64_t>(tslot)
                                        )
                                    );
                                    cg::ValueId adj = b.binary(
                                        cg::Op::Add,
                                        eval,
                                        b.iconst(cg::Type::I64, *boff)
                                    );
                                    eval = b.select(match, adj, eval);
                                }
                            }
                        }
                        store_reg(ins.dst, eval);
                        reg_types[ins.dst]  = cg::Type::I64;
                        reg_signed[ins.dst] = false;
                        reg_const[ins.dst]  = std::nullopt;
                        b.br(pc_block[ins.aux]);
                        terminated = true;
                        break;
                    }
                    case vm::Op::EndTry:
                    {
                        cg::ValueId depth_ptr = b.symaddr(eh_depth_sym);
                        cg::ValueId depth = b.load(cg::Type::I64, depth_ptr);
                        cg::ValueId prev_depth = b.binary(
                            cg::Op::Sub,
                            depth,
                            b.iconst(cg::Type::I64, 1)
                        );
                        b.store(depth_ptr, prev_depth);
                        break;
                    }
                    case vm::Op::ArmCleanup:
                    {
                        auto wit = cleanup_wrappers.find(ins.aux);
                        if (wit != cleanup_wrappers.end())
                        {
                            auto const& cinfo        = infos[ins.aux];
                            cg::ValueId cu_depth_ptr = b.symaddr(cu_depth_sym);
                            cg::ValueId idx =
                                b.load(cg::Type::I64, cu_depth_ptr);
                            cg::ValueId cu_base = b.cast(
                                cg::Op::Bitcast,
                                cg::Type::I64,
                                b.symaddr(cu_stack_sym)
                            );
                            cg::ValueId wrap_addr = b.cast(
                                cg::Op::Bitcast,
                                cg::Type::I64,
                                b.symaddr(wit->second)
                            );
                            cg::ValueId root_v =
                                cinfo.param_types.empty()
                                    ? b.iconst(cg::Type::I64, 0)
                                    : load_reg(ins.a);

                            cg::ValueId scan_i = b.alloca_in_entry(8, 8);
                            b.store(scan_i, idx);
                            cg::BlockId s_hdr   = b.new_block(),
                                        s_chk   = b.new_block(),
                                        s_chk2  = b.new_block();
                            cg::BlockId push_bb = b.new_block(),
                                        done_bb = b.new_block();
                            b.br(s_hdr);
                            b.block           = s_hdr;
                            cg::ValueId cur_i = b.load(cg::Type::I64, scan_i);
                            b.condbr(
                                b.icmp(
                                    cg::ICmp::UGt,
                                    cur_i,
                                    b.iconst(cg::Type::I64, 0)
                                ),
                                s_chk,
                                push_bb
                            );
                            b.block            = s_chk;
                            cg::ValueId prev_i = b.binary(
                                cg::Op::Sub,
                                cur_i,
                                b.iconst(cg::Type::I64, 1)
                            );
                            b.store(scan_i, prev_i);
                            cg::ValueId soff = b.binary(
                                cg::Op::Mul,
                                prev_i,
                                b.iconst(cg::Type::I64, cu_entry_bytes)
                            );
                            cg::ValueId sp_ptr = b.cast(
                                cg::Op::Bitcast,
                                cg::Type::Ptr,
                                b.binary(cg::Op::Add, cu_base, soff)
                            );
                            cg::ValueId s_fn = b.load(cg::Type::I64, sp_ptr, 0);
                            b.condbr(
                                b.icmp(cg::ICmp::Eq, s_fn, wrap_addr),
                                s_chk2,
                                s_hdr
                            );
                            b.block          = s_chk2;
                            cg::ValueId s_rt = b.load(cg::Type::I64, sp_ptr, 8);
                            b.condbr(
                                b.icmp(cg::ICmp::Eq, s_rt, root_v),
                                done_bb,
                                s_hdr
                            );

                            b.block              = push_bb;
                            cg::ValueId next_idx = b.binary(
                                cg::Op::Add,
                                idx,
                                b.iconst(cg::Type::I64, 1)
                            );
                            b.store(cu_depth_ptr, next_idx);
                            cg::ValueId eoff = b.binary(
                                cg::Op::Mul,
                                idx,
                                b.iconst(cg::Type::I64, cu_entry_bytes)
                            );
                            cg::ValueId entry_ptr = b.cast(
                                cg::Op::Bitcast,
                                cg::Type::Ptr,
                                b.binary(cg::Op::Add, cu_base, eoff)
                            );
                            b.store(entry_ptr, b.symaddr(wit->second), 0);
                            b.store(entry_ptr, root_v, 8);
                            for (std::size_t k = 0;
                                 k < cinfo.param_types.size();
                                 ++k)
                            {
                                cg::ValueId av = load_reg(
                                    ins.a + static_cast<std::uint32_t>(k)
                                );
                                b.store(
                                    entry_ptr,
                                    av,
                                    static_cast<std::int64_t>(16u + k * 8u)
                                );
                            }
                            b.br(done_bb);
                            b.block    = done_bb;
                            terminated = false;
                        }
                        break;
                    }
                    case vm::Op::DisarmCleanup:
                    {
                        cg::ValueId target_root = load_reg(ins.a);
                        cg::ValueId idx_slot    = b.alloca_in_entry(8, 8);
                        b.store(
                            idx_slot,
                            b.load(cg::Type::I64, b.symaddr(cu_depth_sym))
                        );
                        cg::BlockId hdr_bb  = b.new_block();
                        cg::BlockId chk_bb  = b.new_block();
                        cg::BlockId chk2_bb = b.new_block();
                        cg::BlockId hit_bb  = b.new_block();
                        cg::BlockId done_bb = b.new_block();
                        b.br(hdr_bb);
                        b.block         = hdr_bb;
                        cg::ValueId cur = b.load(cg::Type::I64, idx_slot);
                        cg::ValueId has = b.icmp(
                            cg::ICmp::UGt,
                            cur,
                            b.iconst(cg::Type::I64, 0)
                        );
                        b.condbr(has, chk_bb, done_bb);
                        b.block          = chk_bb;
                        cg::ValueId prev = b.binary(
                            cg::Op::Sub,
                            cur,
                            b.iconst(cg::Type::I64, 1)
                        );
                        b.store(idx_slot, prev);
                        cg::ValueId cu_base = b.cast(
                            cg::Op::Bitcast,
                            cg::Type::I64,
                            b.symaddr(cu_stack_sym)
                        );
                        cg::ValueId eoff = b.binary(
                            cg::Op::Mul,
                            prev,
                            b.iconst(cg::Type::I64, cu_entry_bytes)
                        );
                        cg::ValueId entry_ptr = b.cast(
                            cg::Op::Bitcast,
                            cg::Type::Ptr,
                            b.binary(cg::Op::Add, cu_base, eoff)
                        );
                        cg::ValueId th_bits =
                            b.load(cg::Type::I64, entry_ptr, 0);
                        cg::ValueId ok1 = b.icmp(
                            cg::ICmp::Ne,
                            th_bits,
                            b.iconst(cg::Type::I64, 0)
                        );
                        b.condbr(ok1, chk2_bb, hdr_bb);
                        b.block = chk2_bb;
                        cg::ValueId rt_val =
                            b.load(cg::Type::I64, entry_ptr, 8);
                        cg::ValueId ok2 =
                            b.icmp(cg::ICmp::Eq, rt_val, target_root);
                        b.condbr(ok2, hit_bb, hdr_bb);
                        b.block = hit_bb;
                        b.store(entry_ptr, b.iconst(cg::Type::I64, 0), 0);
                        b.br(done_bb);
                        b.block    = done_bb;
                        terminated = false;
                        break;
                    }
                    case vm::Op::Throw:
                    {
                        if (ins.immediate != 0)
                        {
                            if (ins.aux == 1u)
                            {
                                auto const* rec = types.record(
                                    sema::TypeId{
                                        type_owner,
                                        static_cast<std::uint32_t>(
                                            ins.immediate
                                        )
                                    }
                                );
                                std::uint64_t sz =
                                    rec ? std::min<std::uint64_t>(
                                              rec->layout.size,
                                              4096u
                                          )
                                        : 8u;
                                cg::ValueId dst_buf = b.symaddr(eh_obj_sym);
                                cg::ValueId src_buf = b.cast(
                                    cg::Op::Bitcast,
                                    cg::Type::Ptr,
                                    load_reg(ins.a)
                                );
                                std::array<cg::ValueId, 3> mc_args{
                                    dst_buf,
                                    src_buf,
                                    b.iconst(
                                        cg::Type::I64,
                                        static_cast<std::int64_t>(sz)
                                    )
                                };
                                (void)b.call(
                                    eh_memcpy_sym,
                                    cg::Type::Ptr,
                                    mc_args
                                );
                                b.store(
                                    b.symaddr(eh_val_sym),
                                    b.cast(
                                        cg::Op::Bitcast,
                                        cg::Type::I64,
                                        dst_buf
                                    )
                                );
                            }
                            else
                            {
                                b.store(b.symaddr(eh_val_sym), load_reg(ins.a));
                            }
                            b.store(
                                b.symaddr(eh_type_sym),
                                b.iconst(
                                    cg::Type::I64,
                                    static_cast<std::int64_t>(ins.immediate)
                                )
                            );
                        }
                        cg::ValueId depth_ptr = b.symaddr(eh_depth_sym);
                        cg::ValueId depth = b.load(cg::Type::I64, depth_ptr);
                        cg::ValueId has_handler = b.icmp(
                            cg::ICmp::UGt,
                            depth,
                            b.iconst(cg::Type::I64, 0)
                        );
                        cg::BlockId do_throw_bb =
                            static_cast<cg::BlockId>(fn.blocks.size());
                        fn.blocks.emplace_back();
                        cg::BlockId do_abort_bb =
                            static_cast<cg::BlockId>(fn.blocks.size());
                        fn.blocks.emplace_back();
                        b.condbr(has_handler, do_throw_bb, do_abort_bb);
                        b.block = do_abort_bb;
                        (void)b.call(eh_abort_sym, cg::Type::Void, {});
                        emit_default_ret();
                        b.block               = do_throw_bb;
                        cg::ValueId new_depth = b.binary(
                            cg::Op::Sub,
                            depth,
                            b.iconst(cg::Type::I64, 1)
                        );
                        b.store(depth_ptr, new_depth);
                        cg::ValueId cmark_base = b.cast(
                            cg::Op::Bitcast,
                            cg::Type::I64,
                            b.symaddr(eh_cmark_sym)
                        );
                        cg::ValueId cmark_off = b.binary(
                            cg::Op::Mul,
                            new_depth,
                            b.iconst(cg::Type::I64, 8)
                        );
                        cg::ValueId cmark = b.load(
                            cg::Type::I64,
                            b.cast(
                                cg::Op::Bitcast,
                                cg::Type::Ptr,
                                b.binary(cg::Op::Add, cmark_base, cmark_off)
                            )
                        );
                        cg::BlockId cu_hdr  = b.new_block();
                        cg::BlockId cu_body = b.new_block();
                        cg::BlockId cu_call = b.new_block();
                        cg::BlockId cu_done = b.new_block();
                        b.br(cu_hdr);
                        b.block = cu_hdr;
                        cg::ValueId cur_cu =
                            b.load(cg::Type::I64, b.symaddr(cu_depth_sym));
                        cg::ValueId cu_more =
                            b.icmp(cg::ICmp::UGt, cur_cu, cmark);
                        b.condbr(cu_more, cu_body, cu_done);
                        b.block             = cu_body;
                        cg::ValueId next_cu = b.binary(
                            cg::Op::Sub,
                            cur_cu,
                            b.iconst(cg::Type::I64, 1)
                        );
                        b.store(b.symaddr(cu_depth_sym), next_cu);
                        cg::ValueId cu_base = b.cast(
                            cg::Op::Bitcast,
                            cg::Type::I64,
                            b.symaddr(cu_stack_sym)
                        );
                        cg::ValueId eoff = b.binary(
                            cg::Op::Mul,
                            next_cu,
                            b.iconst(cg::Type::I64, cu_entry_bytes)
                        );
                        cg::ValueId entry_ptr = b.cast(
                            cg::Op::Bitcast,
                            cg::Type::Ptr,
                            b.binary(cg::Op::Add, cu_base, eoff)
                        );
                        cg::ValueId th_ptr =
                            b.load(cg::Type::Ptr, entry_ptr, 0);
                        cg::ValueId th_ok = b.icmp(
                            cg::ICmp::Ne,
                            b.cast(cg::Op::Bitcast, cg::Type::I64, th_ptr),
                            b.iconst(cg::Type::I64, 0)
                        );
                        b.condbr(th_ok, cu_call, cu_hdr);
                        b.block              = cu_call;
                        cg::ValueId args_ptr = b.cast(
                            cg::Op::Bitcast,
                            cg::Type::Ptr,
                            b.binary(
                                cg::Op::Add,
                                b.cast(
                                    cg::Op::Bitcast,
                                    cg::Type::I64,
                                    entry_ptr
                                ),
                                b.iconst(cg::Type::I64, 16)
                            )
                        );
                        std::array<cg::ValueId, 1> cu_args{args_ptr};
                        (void)b.call_indirect(th_ptr, cg::Type::Void, cu_args);
                        b.br(cu_hdr);
                        b.block                = cu_done;
                        cg::ValueId stack_base = b.cast(
                            cg::Op::Bitcast,
                            cg::Type::I64,
                            b.symaddr(eh_stack_sym)
                        );
                        cg::ValueId off = b.binary(
                            cg::Op::Mul,
                            new_depth,
                            b.iconst(cg::Type::I64, 256)
                        );
                        cg::ValueId buf = b.cast(
                            cg::Op::Bitcast,
                            cg::Type::Ptr,
                            b.binary(cg::Op::Add, stack_base, off)
                        );
                        std::array<cg::ValueId, 2> lj_args{
                            buf,
                            b.iconst(cg::Type::I32, 1)
                        };
                        (void)b.call(eh_longjmp_sym, cg::Type::Void, lj_args);
                        emit_default_ret();
                        terminated = true;
                        break;
                    }
                    case vm::Op::RecordRoot:
                    {
                        cg::ValueId ptr_i = load_reg(ins.a);
                        cg::BlockId nz_b = b.new_block(), z_b = b.new_block(),
                                    join_b = b.new_block();
                        cg::ValueId res_s  = b.alloca_in_entry(8, 8);
                        b.condbr(
                            b.icmp(
                                cg::ICmp::Ne,
                                ptr_i,
                                b.iconst(cg::Type::I64, 0)
                            ),
                            nz_b,
                            z_b
                        );
                        b.block = z_b;
                        b.store(res_s, b.iconst(cg::Type::I64, 0));
                        b.br(join_b);
                        b.block        = nz_b;
                        cg::ValueId vp = b.load(
                            cg::Type::I64,
                            b.cast(cg::Op::Bitcast, cg::Type::Ptr, ptr_i),
                            0
                        );
                        cg::ValueId otop = b.cast(
                            cg::Op::SExt,
                            cg::Type::I64,
                            b.load(
                                cg::Type::I32,
                                b.cast(
                                    cg::Op::Bitcast,
                                    cg::Type::Ptr,
                                    b.binary(
                                        cg::Op::Sub,
                                        vp,
                                        b.iconst(cg::Type::I64, 8)
                                    )
                                )
                            )
                        );
                        b.store(res_s, b.binary(cg::Op::Add, ptr_i, otop));
                        b.br(join_b);
                        b.block    = join_b;
                        terminated = false;
                        store_reg(ins.dst, b.load(cg::Type::I64, res_s));
                        reg_signed[ins.dst]          = false;
                        reg_types[ins.dst]           = cg::Type::I64;
                        address_float_width[ins.dst] = 0;
                        reg_const[ins.dst]           = std::nullopt;
                        break;
                    }
                    case vm::Op::RecordTag:
                    {
                        tag_source[ins.dst] = ins.a;
                        cg::ValueId ptr_i   = load_reg(ins.a);
                        cg::BlockId nz_b = b.new_block(), z_b = b.new_block(),
                                    join_b = b.new_block();
                        cg::ValueId res_s  = b.alloca_in_entry(8, 8);
                        b.condbr(
                            b.icmp(
                                cg::ICmp::Ne,
                                ptr_i,
                                b.iconst(cg::Type::I64, 0)
                            ),
                            nz_b,
                            z_b
                        );
                        b.block = z_b;
                        b.store(res_s, b.iconst(cg::Type::I64, 0));
                        b.br(join_b);
                        b.block        = nz_b;
                        cg::ValueId vp = b.load(
                            cg::Type::I64,
                            b.cast(cg::Op::Bitcast, cg::Type::Ptr, ptr_i),
                            0
                        );
                        cg::ValueId rf = b.binary(
                            cg::Op::Sub,
                            vp,
                            b.iconst(cg::Type::I64, 4)
                        );
                        cg::ValueId rt = b.binary(
                            cg::Op::Add,
                            rf,
                            b.cast(
                                cg::Op::SExt,
                                cg::Type::I64,
                                b.load(
                                    cg::Type::I32,
                                    b.cast(cg::Op::Bitcast, cg::Type::Ptr, rf)
                                )
                            )
                        );
                        if (luna_rtti_to_slot_sym != cg::invalid_id)
                        {
                            std::array<cg::ValueId, 1> sargs{
                                b.cast(cg::Op::Bitcast, cg::Type::Ptr, rt)
                            };
                            b.store(
                                res_s,
                                b.call(
                                    luna_rtti_to_slot_sym,
                                    cg::Type::I64,
                                    sargs
                                )
                            );
                        }
                        else
                        {
                            b.store(res_s, b.iconst(cg::Type::I64, 0));
                        }
                        b.br(join_b);
                        b.block    = join_b;
                        terminated = false;
                        store_reg(ins.dst, b.load(cg::Type::I64, res_s));
                        reg_signed[ins.dst] = false;
                        reg_types[ins.dst]  = cg::Type::I64;
                        reg_const[ins.dst]  = std::nullopt;
                        break;
                    }
                    case vm::Op::IsConsteval:
                    {
                        store_reg(ins.dst, b.iconst(cg::Type::I64, 0));
                        reg_signed[ins.dst] = false;
                        reg_types[ins.dst]  = cg::Type::I64;
                        reg_const[ins.dst]  = 0;
                        break;
                    }
                    case vm::Op::VAStart:
                    {
                        cg::ValueId va = b.vaarea();
                        store_reg(
                            ins.dst,
                            b.cast(cg::Op::Bitcast, cg::Type::I64, va)
                        );
                        reg_signed[ins.dst]          = false;
                        reg_types[ins.dst]           = cg::Type::I64;
                        address_float_width[ins.dst] = 0;
                        reg_const[ins.dst]           = std::nullopt;
                        break;
                    }
                    case vm::Op::WithinLifetime:
                    {
                        cg::ValueId nz = b.icmp(
                            cg::ICmp::Ne,
                            load_reg(ins.a),
                            b.iconst(cg::Type::I64, 0)
                        );
                        store_reg(
                            ins.dst,
                            b.cast(cg::Op::ZExt, cg::Type::I64, nz)
                        );
                        reg_signed[ins.dst] = false;
                        reg_types[ins.dst]  = cg::Type::I64;
                        reg_const[ins.dst]  = std::nullopt;
                        break;
                    }
                    case vm::Op::RecordCast:
                    {
                        cg::SymbolId src_rtti =
                            (ins.a < pe.size() && pe[ins.a].is_record())
                                ? rtti_sym_for_slot(pe[ins.a].pointee)
                                : cg::invalid_id;
                        cg::SymbolId dst_rtti = rtti_sym_for_slot(
                            static_cast<std::uint32_t>(ins.immediate)
                        );
                        if (src_rtti == cg::invalid_id
                            || dst_rtti == cg::invalid_id
                            || luna_dyn_cast_sym == cg::invalid_id)
                        {
                            store_reg(ins.dst, b.iconst(cg::Type::I64, 0));
                        }
                        else
                        {
                            std::array<cg::ValueId, 4> dargs{
                                b.cast(
                                    cg::Op::Bitcast,
                                    cg::Type::Ptr,
                                    load_reg(ins.a)
                                ),
                                b.symaddr(src_rtti),
                                b.symaddr(dst_rtti),
                                b.iconst(cg::Type::I64, 0)
                            };
                            cg::ValueId res_p =
                                b.call(luna_dyn_cast_sym, cg::Type::Ptr, dargs);
                            store_reg(
                                ins.dst,
                                b.cast(cg::Op::Bitcast, cg::Type::I64, res_p)
                            );
                        }
                        reg_signed[ins.dst]          = false;
                        reg_types[ins.dst]           = cg::Type::I64;
                        address_float_width[ins.dst] = 0;
                        reg_const[ins.dst]           = std::nullopt;
                        break;
                    }
                    case vm::Op::OwnVirtualBase:
                    case vm::Op::LinkVirtualBase:
                    case vm::Op::Attach:
                    case vm::Op::CheckRecord:
                    case vm::Op::EndLifetime:
                    case vm::Op::Assert:
                    default:
                        break;
                }
            }
            if (!terminated)
            {
                emit_default_ret();
            }
            if (stats != nullptr)
            {
                stats->mir_instructions += fn.insts.size();
            }
        }

        // Expand marked callees before their callers, even at -O0. Splitting
        // a block appends the continuation, which the same walk will visit.
        auto const& forced = session.required_inline_functions();
        if (!forced.empty())
        {
            std::unordered_set<cg::SymbolId> targets;
            for (auto id : forced)
            {
                if (id < infos.size() && infos[id].mir_sym != cg::invalid_id)
                    targets.insert(infos[id].mir_sym);
            }
            std::unordered_set<cg::SymbolId> active, done;
            auto expand = [&](auto& self, cg::Func& caller) -> bool
            {
                if (done.contains(caller.symbol)) return true;
                if (active.size() >= 256 || !active.insert(caller.symbol).second)
                    return false;
                for (cg::BlockId block = 0; block < caller.blocks.size(); ++block)
                {
                    for (std::size_t i = 0; i < caller.blocks[block].insts.size(); ++i)
                    {
                        auto call = caller.insts[caller.blocks[block].insts[i]];
                        if (call.op != cg::Op::Call || call.imm < 0) continue;
                        auto sym = static_cast<cg::SymbolId>(call.imm);
                        if (!targets.contains(sym)) continue;
                        auto* callee = mod->function_of(sym);
                        if (!callee || (call.flags & cg::call_variadic)
                            || !self(self, *callee)
                            || caller.insts.size() + callee->insts.size() > 1000000
                            || !cg::detail::inline_call_site(caller, block, i, *callee))
                            return false;
                        break;
                    }
                }
                active.erase(caller.symbol);
                done.insert(caller.symbol);
                return true;
            };
            for (auto& fn : mod->funcs)
            {
                if (!expand(expand, *fn))
                {
                    cg::diag_error_msg(diag, "luna_always_inline: cannot expand a recursive, variadic, unavailable or oversized call");
                    return nullptr;
                }
            }
        }

        return mod;
    }

}  // namespace light::driver
