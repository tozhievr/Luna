// Semantic session for the streaming, generalized parser.
// Unsupported language families fail closed. A completed syntax tree alone is
// not a code generation permit. See SEMA.ru.md and semantic-coverage.tsv.
export module light.sema;
import std;
export import light.sema.types;
export import light.sema.rules;
export import light.sema.vm;
export import light.sema.store;
export import light.sema.templates;
export import light.sema.scope;
export import light.sema.bmi;
import light.sema.lowering;
import light.parser.generalized;
import light.ast.streaming;
import light.ast.streaming.diagnostics;
import light.diagnostics.broker;
import light.lexer.rules.unicode;
import light.lexer.rules.literal;
import light.lexer.types;

export namespace light::sema
{
    namespace st  = ast::stream;
    namespace pg  = parser::generalized;
    namespace cfg = parser::cfg;
    using ast::ByteOffset;
    using ast::ByteRange;
    using st::FileId;
    inline constexpr auto SemanticStatus =
        st::Field(st::Facet::Custom, 0x53450000u);
    inline constexpr auto ValueCategory =
        st::Field(st::Facet::Custom, 0x53450001u);
    inline constexpr auto TypeOwner = st::Field(st::Facet::Custom, 0x53450002u);
    inline constexpr auto TypeSlot  = st::Field(st::Facet::Custom, 0x53450003u);
    inline constexpr auto TypeForm  = st::Field(st::Facet::Custom, 0x53450004u);
    inline constexpr auto TypeQualifiers =
        st::Field(st::Facet::Custom, 0x53450005u);
    inline constexpr auto TypeBuiltin =
        st::Field(st::Facet::Custom, 0x53450006u);
    inline constexpr auto TypeExtent =
        st::Field(st::Facet::Custom, 0x53450007u);
    inline constexpr auto TypeElement =
        st::Field(st::Facet::Custom, 0x53450008u);
    inline constexpr auto TypeEntity =
        st::Field(st::Facet::Custom, 0x53450009u);
    inline constexpr auto TypeFlags = st::Field(st::Facet::Custom, 0x5345000au);
    inline constexpr auto TypeParamCount =
        st::Field(st::Facet::Custom, 0x5345000bu);
    inline constexpr auto ConstantFormat =
        st::Field(st::Facet::Custom, 0x5345000cu);

    inline constexpr auto TypeParameter(std::uint32_t i)
    {
        return st::Field(st::Facet::Custom, 0x53500000u + i);
    }

    inline constexpr auto RecordSize =
        st::Field(st::Facet::Custom, 0x5345000du);
    inline constexpr auto RecordAlignment =
        st::Field(st::Facet::Custom, 0x5345000eu);
    inline constexpr auto MemberOffset =
        st::Field(st::Facet::Custom, 0x5345000fu);
    inline constexpr auto MemberAccess =
        st::Field(st::Facet::Custom, 0x53450010u);
    // Instance-specific annotations never overwrite the immutable syntax or
    // another specialization. Custom links keep syntax traversal unchanged.
    inline constexpr auto InstanceOrigin =
        st::Field(st::Facet::Custom, 0x53450011u);
    inline constexpr auto InstanceSyntaxKind =
        st::Field(st::Facet::Custom, 0x53450012u);

    inline constexpr auto InstanceAnnotation(std::uint32_t i)
    {
        return st::Field(st::Facet::Custom, 0x53600000u + i);
    }

    inline constexpr auto TemplateSpecialization(std::uint32_t i)
    {
        return st::Field(st::Facet::Custom, 0x53700000u + i);
    }

    inline constexpr auto BaseOffset =
        st::Field(st::Facet::Custom, 0x53450014u);
    inline constexpr auto BaseAccess =
        st::Field(st::Facet::Custom, 0x53450015u);
    inline constexpr auto PackLength =
        st::Field(st::Facet::Custom, 0x53450013u);

    inline constexpr auto PackElementType(std::uint32_t i)
    {
        return st::Field(st::Facet::Custom, 0x53800000u + i);
    }

    inline constexpr auto ReflectionTarget =
        st::Field(st::Facet::Custom, 0x53450016u);
    inline constexpr auto ReflectionKind =
        st::Field(st::Facet::Custom, 0x53450017u);
    inline constexpr auto AnnotationCount =
        st::Field(st::Facet::Custom, 0x53450018u);

    inline constexpr auto AnnotationItem(std::uint32_t i)
    {
        return st::Field(st::Facet::Custom, 0x53900000u + i);
    }

    inline constexpr auto ExpansionCount =
        st::Field(st::Facet::Custom, 0x53450019u);

    inline constexpr auto ExpansionIteration(std::uint32_t i)
    {
        return st::Field(st::Facet::Custom, 0x53a00000u + i);
    }

    inline constexpr auto MemberPointerTarget =
        st::Field(st::Facet::Custom, 0x5345001au);
    inline constexpr auto ContractControlTarget =
        st::Field(st::Facet::Custom, 0x5345001cu);
    inline constexpr auto DeductionGuideTarget =
        st::Field(st::Facet::Custom, 0x5345001bu);
    inline constexpr auto PlacementAllocationTarget =
        st::Field(st::Facet::Custom, 0x5345001du);
    inline constexpr auto ReflectionAliasTarget =
        st::Field(st::Facet::Custom, 0x5345001eu);
    inline constexpr auto NamedJumpTarget =
        st::Field(st::Facet::Custom, 0x5345001fu);
    inline constexpr auto NativeModuleName =
        st::Field(st::Facet::Custom, 0x53450020u);
    inline constexpr auto NativeMetaQuery =
        st::Field(st::Facet::Custom, 0x53450021u);
    inline constexpr auto MemberSpliceTarget =
        st::Field(st::Facet::Custom, 0x53450022u);
    enum class ContractSemantic : std::uint8_t
    {
        Enforce,
        Observe,
        Ignore,
        QuickEnforce
    };

    struct CoroutineFrameField
    {
        std::string   name;
        TypeId        type{};
        std::uint64_t offset = 0, size = 0, alignment = 1;
        bool          is_promise = false, is_parameter = false;
    };

    struct CoroutineSuspendPoint
    {
        enum class Kind : std::uint8_t
        {
            Initial,
            Await,
            Yield,
            Final
        };
        std::uint32_t state_index = 0;
        Kind          kind        = Kind::Await;
        TypeId        awaiter_type{};
        TypeId        resume_type{};
        bool          has_await_transform   = false;
        bool          has_operator_co_await = false;
    };

    struct CoroutineInfo
    {
        SymbolId      function{};
        TypeId        return_type{};
        TypeId        promise_type{};
        std::uint64_t frame_size = 0, frame_alignment = 8, promise_offset = 0;
        std::vector<CoroutineFrameField>   frame_fields;
        std::vector<CoroutineSuspendPoint> suspend_points;
        bool has_return_void = false, has_return_value = false,
             has_yield_value = false, has_await_transform = false,
             lowered = false;
    };

    struct VTableSlot
    {
        std::string   name;
        TypeId        declaring_record{};
        TypeId        overriding_record{};
        std::uint32_t slot_index      = 0;
        std::uint32_t function_id     = vm::invalid;
        std::int64_t  this_adjustment = 0;
        bool          pure = false, deleted = false, needs_thunk = false;
        std::string   thunk_symbol;
    };

    struct VTableLayout
    {
        TypeId                                       record{};
        std::string                                  vtable_symbol;
        std::uint64_t                                vptr_offset = 0;
        std::vector<std::uint64_t>                   secondary_vptr_offsets;
        std::vector<std::pair<TypeId, std::int64_t>> vbase_offsets;
        std::int64_t                                 offset_to_top = 0;
        std::vector<VTableSlot>                      slots;
    };

    struct RttiBaseEntry
    {
        TypeId        base{};
        std::uint64_t offset     = 0;
        bool          is_virtual = false, is_public = true;
    };

    struct RttiDescriptor
    {
        TypeId                     record{};
        std::string                mangled_name;
        std::string                typeinfo_symbol;
        std::uint64_t              type_hash   = 0;
        std::uint16_t              flags       = 0;
        bool                       is_si_class = false, is_vmi_class = false;
        std::vector<RttiBaseEntry> bases;
    };

    struct AbiCompatibilityReport
    {
        bool                         compatible = true;
        std::array<std::uint8_t, 16> lhs_fingerprint{}, rhs_fingerprint{};
        std::vector<std::string>     mismatches;
    };

    struct Issue
    {
        Status                      status;
        Error                       code;
        st::SourceSpan              span;
        std::string                 message;
        std::uint32_t               diag_code = 0;
        std::vector<DiagTraceEntry> trace{};
    };

    // Luna ABIv1 values exposed to std.platform.
    enum class Platform : std::uint8_t
    {
        Unknown = 0, Windows = 1, Linux = 2, NextOS = 6
    };

    struct Options
    {
        Target                target{};
        Platform              platform = Platform::Unknown;
        ScopeLimits           scopes{};
        templates::Limits     templates{};
        vm::Limits            vm{};
        compute::Limits       computations{};
        lowering::CodeLimits  lowering{};
        std::size_t           max_types = 1'000'000, max_region_nodes = 100'000,
                              depth = 4096, max_functions = 16'384, max_issues = 4096,
                              max_regions = 100'000, max_template_steps = 100'000;
        bool                  deliver_diagnostics = true;
        diagnostics::Language language = diagnostics::Language::English;
        diagnostics::DiagnosticMessageBroker const* broker = nullptr;
        std::string                                 filename;
        ContractSemantic contract_semantic = ContractSemantic::Enforce;
        // Interactive sessions expose expression facts to graph consumers.
        // A batch client can consume the evaluated expressions directly.
        bool publish_expression_facts = true;

        void validate() const
        {
            if (!target.valid() || !max_types || !max_region_nodes || !depth
                || depth > 16'384 || !max_functions
                || max_functions >= vm::invalid || !max_issues || !max_regions
                || !max_template_steps || !lowering.registers
                || lowering.registers > vm.registers || !lowering.instructions
                || lowering.instructions > vm.instructions)
            {
                throw std::invalid_argument("invalid semantic limits");
            }
            vm.validate();
            templates.validate();
        }
    };

    struct Stats
    {
        std::size_t   regions = 0, typed_nodes = 0, symbols = 0, functions = 0,
                      constant_evaluations = 0;
        std::uint64_t vm_steps             = 0;
    };

    struct Progress
    {
        Status      status  = Status::Pending;
        std::size_t regions = 0;
    };

    struct ModuleUnit
    {
        std::string name, partition;
        bool        native_meta = false, native_std = false;
        bool interface_unit = false, implicit = false, global_fragment = false,
             private_fragment = false, imports_closed = false;
        ByteOffset         purview_begin = 0, private_begin = 0;
        NodeId             declaration{};
        std::set<SymbolId> exports;
        std::set<FileId>   imports, reexports;

        [[nodiscard]] bool is_named_module() const noexcept
        {
            return bool(declaration) || implicit;
        }
    };

    // Unary reflection traits operate on canonical target types. No host ABI
    // or host type_traits participates in the production computation.
    namespace meta_detail
    {
        using TraitResult = std::variant<bool, TypeId>;

        inline TraitResult unary_type_trait(
            Types&        types,
            vm::MetaQuery q,
            TypeId        id
        )
        {
            using Q      = vm::MetaQuery;
            using K      = TypeKind;
            auto const t = types.get(id);
            auto const k = t.kind;
            if (k == K::Dependent)
            {
                fail(Error::Unsupported, "dependent reflection type trait");
            }
            auto is_null     = k == K::Builtin && t.builtin == Builtin::Nullptr;
            auto fundamental = k == K::Builtin || k == K::MetaInfo;
            auto integral    = types.integral(id);
            auto is_arithmetic = bool(integral) || types.floating(id);
            auto is_ref        = types.reference(id);
            switch (q)
            {
                case Q::IsNullPointerType:
                    return is_null;
                case Q::IsMemberObjectPointerType:
                    return k == K::MemberPointer
                           && types.get(t.element).kind != K::Function;
                case Q::IsMemberFunctionPointerType:
                    return k == K::MemberPointer
                           && types.get(t.element).kind == K::Function;
                case Q::IsReferenceType:
                    return is_ref;
                case Q::IsArithmeticType:
                    return is_arithmetic;
                case Q::IsFundamentalType:
                    return fundamental;
                case Q::IsObjectType:
                    return !is_ref && k != K::Function && !types.is_void(id);
                case Q::IsScalarType:
                    return is_arithmetic || is_null || k == K::MetaInfo
                           || k == K::Enum || k == K::Pointer
                           || k == K::MemberPointer;
                case Q::IsCompoundType:
                    return !fundamental;
                case Q::IsMemberPointerType:
                    return k == K::MemberPointer;
                case Q::IsConstType:
                    return contains(types.cv_qualifiers(id), CV::Const);
                case Q::IsVolatileType:
                    return contains(types.cv_qualifiers(id), CV::Volatile);
                case Q::IsSignedType:
                    return types.floating(id)
                           || (integral && integral->format.sign);
                case Q::IsUnsignedType:
                    return bool(integral) && !integral->format.sign;
                case Q::IsBoundedArrayType:
                    return k == K::Array && t.extent != 0;
                case Q::IsUnboundedArrayType:
                    return k == K::Array && t.extent == 0;
                case Q::IsScopedEnumType:
                    return k == K::Enum && t.scoped_enum;
                case Q::RemoveConst:
                    return types.remove_cv(id, CV::Const);
                case Q::RemoveVolatile:
                    return types.remove_cv(id, CV::Volatile);
                case Q::RemoveCV:
                    return types.unqualify(id);
                case Q::AddConst:
                    return types.qualify(id, CV::Const);
                case Q::AddVolatile:
                    return types.qualify(id, CV::Volatile);
                case Q::AddCV:
                    return types.qualify(id, CV::ConstVolatile);
                case Q::RemoveReference:
                    return types.remove_reference(id);
                case Q::AddLvalueReference:
                    return types.is_void(id) ? id : types.ref(id, true);
                case Q::AddRvalueReference:
                    return types.is_void(id) ? id : types.ref(id, false);
                case Q::RemoveExtent:
                    return k == K::Array ? t.element : id;
                case Q::RemoveAllExtents:
                {
                    std::size_t fuel = 4096;
                    while (types.get(id).kind == K::Array)
                    {
                        if (!fuel--)
                        {
                            fail(Error::Budget, "reflection array depth");
                        }
                        id = types.get(id).element;
                    }
                    return id;
                }
                case Q::RemovePointer:
                    return k == K::Pointer ? t.element : id;
                case Q::AddPointer:
                    return types.pointer(types.remove_reference(id));
                case Q::RemoveCVRef:
                    return types.unqualify(types.remove_reference(id));
                case Q::Decay:
                {
                    auto u = types.remove_reference(id);
                    auto v = types.get(u);
                    if (v.kind == K::Array)
                    {
                        return types.pointer(v.element);
                    }
                    if (v.kind == K::Function)
                    {
                        return types.pointer(u);
                    }
                    return types.unqualify(u);
                }
                case Q::UnderlyingType:
                    return k == K::Enum ? t.element : id;
                case Q::MakeSigned:
                case Q::MakeUnsigned:
                {
                    bool         want_sign = (q == Q::MakeSigned);
                    std::uint8_t w         = 0;
                    if (integral)
                    {
                        w = integral->format.width;
                        if (integral->format.boolean)
                        {
                            fail(
                                Error::Type,
                                "make_signed/make_unsigned invalid on bool"
                            );
                        }
                    }
                    else if (k == K::Enum)
                    {
                        auto u = types.integral(t.element);
                        if (!u)
                        {
                            fail(
                                Error::Type,
                                "enum missing underlying integer"
                            );
                        }
                        w = u->format.width;
                    }
                    else
                    {
                        fail(
                            Error::Type,
                            "make_signed/make_unsigned requires integral or "
                            "enum type"
                        );
                    }
                    Builtin pb = Builtin::Int;
                    if (w == 8)
                    {
                        pb = want_sign ? Builtin::SChar : Builtin::UChar;
                    }
                    else if (w == 16)
                    {
                        pb = want_sign ? Builtin::Short : Builtin::UShort;
                    }
                    else if (w == 32)
                    {
                        pb = want_sign ? Builtin::Int : Builtin::UInt;
                    }
                    else
                    {
                        pb = want_sign ? Builtin::LongLong : Builtin::ULongLong;
                    }
                    return types.qualify(types.builtin(pb), t.cv);
                }
                case Q::IsTriviallyCopyableType:
                {
                    auto check = [&](auto&& self, TypeId cur) -> bool
                    {
                        auto ct = types.get(cur);
                        if (ct.kind == K::Dependent)
                        {
                            return false;
                        }
                        if (types.reference(cur) || types.is_void(cur)
                            || ct.kind == K::Function)
                        {
                            return false;
                        }
                        if (ct.kind == K::Array)
                        {
                            return self(self, ct.element);
                        }
                        if (ct.kind == K::Record)
                        {
                            auto* rec = types.record(cur);
                            if (!rec || rec->traits.user_constructor
                                || rec->traits.user_destructor
                                || rec->traits.polymorphic
                                || !rec->virtual_bases.empty())
                            {
                                return false;
                            }
                            for (auto& b : rec->bases)
                            {
                                if (!self(self, b.type))
                                {
                                    return false;
                                }
                            }
                            for (auto& m : rec->members)
                            {
                                if (!self(self, m.type))
                                {
                                    return false;
                                }
                            }
                            return true;
                        }
                        return true;
                    };
                    return check(check, id);
                }
                case Q::IsStandardLayoutType:
                {
                    auto check = [&](auto&& self, TypeId cur) -> bool
                    {
                        auto ct = types.get(cur);
                        if (ct.kind == K::Dependent)
                        {
                            return false;
                        }
                        if (types.reference(cur) || types.is_void(cur)
                            || ct.kind == K::Function)
                        {
                            return false;
                        }
                        if (ct.kind == K::Array)
                        {
                            return self(self, ct.element);
                        }
                        if (ct.kind == K::Record)
                        {
                            auto* rec = types.record(cur);
                            if (!rec || rec->traits.polymorphic
                                || !rec->virtual_bases.empty())
                            {
                                return false;
                            }
                            std::optional<Access> field_acc;
                            for (auto& m : rec->members)
                            {
                                if (!self(self, m.type))
                                {
                                    return false;
                                }
                                if (types.reference(m.type))
                                {
                                    return false;
                                }
                                if (!field_acc)
                                {
                                    field_acc = m.access;
                                }
                                else if (*field_acc != m.access)
                                {
                                    return false;
                                }
                            }
                            bool base_has_members = false;
                            for (auto& b : rec->bases)
                            {
                                if (!self(self, b.type))
                                {
                                    return false;
                                }
                                auto* br = types.record(b.type);
                                if (br && !br->members.empty())
                                {
                                    if (base_has_members
                                        || !rec->members.empty())
                                    {
                                        return false;
                                    }
                                    base_has_members = true;
                                }
                            }
                            return true;
                        }
                        return true;
                    };
                    return check(check, id);
                }
                case Q::IsStructuralType:
                {
                    auto check = [&](auto&& self, TypeId cur) -> bool
                    {
                        auto ct = types.get(cur);
                        if (ct.kind == K::Dependent)
                        {
                            return false;
                        }
                        if (ct.kind == K::LReference)
                        {
                            return true;
                        }
                        if (ct.kind == K::RReference || types.is_void(cur)
                            || ct.kind == K::Function || ct.kind == K::Array)
                        {
                            return false;
                        }
                        if (ct.kind == K::Record)
                        {
                            auto* rec = types.record(cur);
                            if (!rec || rec->traits.polymorphic
                                || !rec->virtual_bases.empty())
                            {
                                return false;
                            }
                            for (auto& b : rec->bases)
                            {
                                if (b.access != Access::Public
                                    || !self(self, b.type))
                                {
                                    return false;
                                }
                            }
                            for (auto& m : rec->members)
                            {
                                if (m.access != Access::Public || m.is_mutable
                                    || !self(self, m.type))
                                {
                                    return false;
                                }
                            }
                            return true;
                        }
                        return true;
                    };
                    return check(check, id);
                }
                default:
                    fail(
                        Error::InvalidBytecode,
                        "unknown unary reflection type trait"
                    );
            }
        }
    }  // namespace meta_detail
    enum class AccessMode : std::uint8_t
    {
        Unprivileged,
        Current,
        Unchecked,
        Via
    };

    struct AccessContext
    {
        AccessMode mode = AccessMode::Unprivileged;
        TypeId     via_class{};
        ScopeId    current_scope{};
    };

    struct DataMemberSpec
    {
        std::string   name;
        TypeId        type{};
        Access        access             = Access::Public;
        std::uint64_t explicit_alignment = 0;
        bool          no_unique_address  = false;
    };

    struct StableMetaIdentity
    {
        std::uint64_t hash = 0;
        std::string   canonical_key;
        friend auto   operator<=>(
            StableMetaIdentity const&,
            StableMetaIdentity const&
        ) = default;
    };

    // The entire session is single-owner. Different parsers can publish in
    // parallel to CompilationGraph, but the semantic coordinator serializes
    // lookup/publication; external workers must deliver through versioned APIs.
    class Session final : private vm::MetaQueries
    {
        using Tree    = lowering::Tree;
        using Builder = lowering::Builder;
        enum class LinkageSpec : std::uint8_t
        {
            None,
            Cpp,
            C
        };

        struct ScopeFrame
        {
            ScopeId     prev_scope;
            LinkageSpec prev_linkage  = LinkageSpec::None;
            bool        prev_exported = false, prev_consteval = false;
        };

        struct FileState
        {
            NodeId                  root;
            ScopeId                 scope;
            ScopeId                 file_scope{};
            std::size_t             next   = 0;
            bool                    closed = false, blocked = false;
            Status                  block_status = Status::Pending;
            ModuleUnit              module;
            std::vector<ScopeFrame> scope_stack;
            LinkageSpec             active_linkage  = LinkageSpec::None;
            bool                    active_exported = false, active_consteval = false;
            NodeId                  tried_anchor{};
        };

        struct Spec
        {
            TypeId type{};
            CV     cv        = CV::None;
            bool   automatic = false, decltype_auto = false, constant = false,
                   immediate = false, constinit_ = false, typedef_ = false,
                   external = false, static_ = false, inline_ = false,
                   mutable_ = false, dllimport = false, dllexport = false,
                   c_linkage = false, always_inline = false, prefer_constant = false;
        };

        struct AttrFlags
        {
            bool ray_export = false;
            bool msabi = false;
            bool dllimport = false, dllexport = false;
            bool strict = false, comptime = false, novtable = false, always_inline = false;
        };

        // Only declarations in __luna_consteval_context forbid runtime storage.
        std::set<NodeId> comptime_types_, preferred_types_;
        std::set<SymbolId> preferred_functions_;

        [[nodiscard]] bool prefer_constant(TypeId type) const
        {
            return type && (comptime_type(type)
                            || preferred_types_.contains(types_.get(type).entity));
        }
        std::set<std::uint32_t> required_inline_, compile_only_functions_;
        std::map<SymbolId, std::pair<NodeId, ScopeId>> comptime_initializers_;
        std::map<NodeId, AttrFlags> type_attributes_;

        [[nodiscard]] bool comptime_type(TypeId type) const
        {
            while (type && types_.get(type).kind == TypeKind::Array)
                type = types_.get(type).element;
            return type && comptime_types_.contains(types_.get(type).entity);
        }

        struct Param
        {
            NodeId syntax, name_token;
            TypeId type;
            bool   pack = false;
            NodeId default_expr{};
            bool   explicit_object = false;
        };

        struct Decl
        {
            NodeId               name_token;
            TypeId               type;
            std::vector<Param>   parameters;
            std::optional<Param> expanded_pack;
            NodeId               qualified_name{};
            bool                 decltype_auto = false;
        };

        struct Guide
        {
            NodeId                           syntax;
            std::vector<TypeId>              parameters;
            std::vector<templates::Argument> result;
        };

        std::map<SymbolId, std::vector<Guide>> deduction_guides_;

        struct RecordTemplate
        {
            bool                      is_union = false;
            std::vector<RecordMember> fields;
            AttrFlags attributes{};
        };

        struct RecordSpecialization
        {
            NodeId              origin;
            std::vector<TypeId> patterns;
            std::vector<NodeId> slots;
            RecordTemplate      plan;
        };

        struct RecordFamily
        {
            std::size_t                       type_arity = 0;
            std::vector<RecordSpecialization> specializations;
            std::set<std::vector<TypeId>>     used;
        };

        struct TemplateParameterSource
        {
            NodeId               token, syntax;
            templates::Parameter parameter;
            SymbolId             concept_constraint{};
            bool   concept_template = false, variable_template = false;
            NodeId default_syntax{};
        };

        struct ConceptDefinition
        {
            NodeId                               origin, expression;
            ScopeId                              scope;
            std::vector<TemplateParameterSource> parameters;
        };

        struct FunctionTemplate
        {
            NodeId  origin, syntax, body, head_constraint, tail_constraint;
            ScopeId scope;
            Spec    spec;
            Decl    pattern;
            std::vector<TemplateParameterSource> parameters;
            std::map<NodeId, std::uint32_t>      type_slots;
        };

        struct AstTemplateParam
        {
            NodeId             token{}, syntax{}, default_syntax{};
            templates::ArgKind kind = templates::ArgKind::Type;
            bool               pack = false;
            std::string        name;
            NodeId             type_spec{};
            NodeId             type_constraint{};
        };

        struct AstClassSpec
        {
            NodeId     origin{}, record_node{}, arg_list_node{};
            ScopeId    scope{};
            st::FileId file{};
            std::vector<AstTemplateParam> params;
            bool                          explicit_spec = false;
            NodeId                        requires_clause{};
        };

        struct AstOutOfLineMember
        {
            NodeId                        origin{}, fn_node{};
            ScopeId                       scope{};
            st::FileId                    file{};
            std::vector<AstTemplateParam> params{};
        };

        struct AstClassTemplate
        {
            NodeId                          origin{}, record_node{};
            ScopeId                         scope{};
            st::FileId                      file{};
            std::vector<AstTemplateParam>   params;
            std::vector<AstClassSpec>       specs;
            std::vector<AstOutOfLineMember> out_of_line_members{};
        };

        struct AstAliasTemplate
        {
            NodeId                        origin{}, rhs_node{};
            ScopeId                       scope{};
            st::FileId                    file{};
            std::vector<AstTemplateParam> params;
        };

        struct AstFunctionTemplate
        {
            NodeId origin{}, syntax{}, body{}, head_constraint{},
                tail_constraint{};
            ScopeId                       scope{};
            st::FileId                    file{};
            std::vector<AstTemplateParam> params;
        };

        struct AstDeductionGuide
        {
            NodeId origin{}, guide_node{}, result_id{}, params_clause{},
                head_constraint{}, tail_constraint{};
            ScopeId                       scope{};
            st::FileId                    file{};
            std::vector<AstTemplateParam> params;
        };

        std::map<SymbolId, AstClassTemplate>    ast_class_templates_;
        std::map<SymbolId, AstAliasTemplate>    ast_alias_templates_;
        std::map<SymbolId, AstFunctionTemplate> ast_function_templates_;
        std::map<SymbolId, std::vector<AstDeductionGuide>>
             ast_deduction_guides_;
        bool suppress_template_body_ = false;
        std::map<ScopeId, std::vector<AstFunctionTemplate>> ast_ctor_templates_;
        std::map<std::pair<SymbolId, std::vector<templates::Argument>>, TypeId>
            ast_class_instances_;
        std::
            map<std::pair<SymbolId, std::vector<templates::Argument>>, SymbolId>
                ast_function_instances_;
        std::map<
            std::tuple<NodeId, SymbolId, std::vector<templates::Argument>>,
            std::size_t>
            ast_member_instances_;

        struct AnnotationContext
        {
            NodeId                   root;
            st::SourceSpan           span;
            std::map<NodeId, NodeId> nodes;
            std::set<std::string>    parameter_names;
        };
        enum class ReflectKind : std::uint8_t
        {
            Type,
            Entity,
            GlobalScope,
            Base,
            Method,
            SpecialMethod,
            Parameter
        };

        struct Reflection
        {
            ReflectKind   kind;
            TypeId        type{};
            SymbolId      symbol{};
            bool          identity_known = true;
            std::uint32_t sub_index      = 0;
        };

        struct SpecializationInfo
        {
            SymbolId                         primary{};
            std::vector<templates::Argument> args;
        };

        std::map<TypeId, SpecializationInfo>   record_specialization_info_;
        std::map<SymbolId, SpecializationInfo> function_specialization_info_;
        std::map<SymbolId, Reflection>         reflection_constants_;
        // Addresses of immediate-only objects are symbolic, never host pointers.
        std::map<SymbolId, SymbolId> reflection_pointers_;
        std::set<SymbolId>                     nullptr_constants_;
        // Intern by canonical identity, not spelling or reflected object value.
        std::uint64_t reflection_owner_ =
            ast::identity_detail::allocate_store();
        std::map<
            std::tuple<ReflectKind, TypeId, SymbolId, std::uint32_t>,
            std::uint32_t>
                                reflection_ids_;
        std::vector<Reflection> reflection_values_;
        vm::MetaValue           intern_reflection(Reflection const& r);
        Reflection resolve_reflection(vm::Evaluation const& result);

        struct ReflectedField
        {
            TypeId        owner;
            Access        access;
            bool          has_initializer;
            bool          is_mutable  = false;
            bool          is_bitfield = false;
            std::uint64_t bit_width   = 0;
        };

        std::map<SymbolId, ReflectedField>      reflected_fields_;
        std::map<NodeId, std::vector<SymbolId>> reflected_record_order_,
            reflected_enum_order_;
        std::map<ScopeId, TypeId> reflected_class_scopes_;
        std::set<SymbolId>        type_alias_symbols_;
        enum class NativeMetaSpecial : std::uint8_t
        {
            IdentifierOf,
            DisplayStringOf,
            IsAccessible,
            MembersOf,
            NonstaticDataMembersOf,
            StaticDataMembersOf,
            BasesOf,
            EnumeratorsOf,
            MemberFunctionsOf,
            TemplateArgumentsOf,
            ParametersOf,
            AnnotationsOf,
            DefineAggregate,
            DefineStaticArray,
            DefineStaticObject,
            DefineStaticString,
            DataMemberSpec,
            CanSubstitute,
            Substitute,
            Extract,
            ReflectConstant,
            AccessContextUnchecked,
            AccessContextCurrent,
            AccessContextUnprivileged,
            AccessContextVia,
            AccessContextScope,
            AccessContextDesignator,
            OffsetOfRecord,
            MetaSeqSize,
            MetaSeqAt
        };
        SymbolId                                   native_std_{};
        NodeId                                     native_meta_module_{};
        std::set<ScopeId>                          native_meta_scopes_;
        std::map<SymbolId, vm::MetaQuery>          native_meta_functions_;
        std::map<SymbolId, NativeMetaSpecial>      native_meta_specials_;
        std::map<std::uint32_t, NativeMetaSpecial> native_meta_methods_;
        std::map<SymbolId, NativeMetaSpecial> native_meta_template_specials_;
        TypeId                                native_access_context_type_{};
        TypeId                                native_member_offset_type_{};
        TypeId                                native_info_span_type_{};
        TypeId                               native_data_member_options_type_{};
        std::map<SymbolId, SymbolId>         namespace_alias_targets_;
        std::vector<std::vector<Integer>>    static_arrays_;
        std::vector<std::vector<Reflection>> meta_sequences_;
        std::vector<DataMemberSpec>          data_member_specs_;
        std::map<std::uint64_t, std::uint32_t> data_member_spec_ids_;
        std::map<SymbolId, std::vector<std::pair<TypeId, vm::Value>>>
            symbol_annotations_;
        std::map<std::uint32_t, std::pair<TypeId, vm::Value>>
            reflected_constants_;
        std::map<NodeId, std::vector<std::pair<TypeId, vm::Value>>>
                                          node_annotations_;
        std::map<SymbolId, std::uint32_t> constexpr_info_spans_;
        std::map<SymbolId, Integer>       constexpr_member_offsets_;
        SymbolId                          native_initializer_list_template_{};
        std::map<TypeId, TypeId>          native_initializer_list_elems_;
        std::map<std::uint32_t, std::vector<std::uint64_t>> init_list_literals_;
        // The registry is the only authority for native std.meta operations.
        // No dispatch by text at a call site and no synthetic integer
        // identities.
        static constexpr std::pair<std::string_view, vm::MetaQuery>
            meta_exports_[] = {
                {"is_type", vm::MetaQuery::IsType},
                {"is_namespace", vm::MetaQuery::IsNamespace},
                {"is_variable", vm::MetaQuery::IsVariable},
                {"is_function", vm::MetaQuery::IsFunction},
                {"is_type_alias", vm::MetaQuery::IsTypeAlias},
                {"is_namespace_alias", vm::MetaQuery::IsNamespaceAlias},
                {"is_template", vm::MetaQuery::IsTemplate},
                {"is_void_type", vm::MetaQuery::IsVoidType},
                {"is_integral_type", vm::MetaQuery::IsIntegralType},
                {"is_floating_point_type", vm::MetaQuery::IsFloatingPointType},
                {"is_pointer_type", vm::MetaQuery::IsPointerType},
                {"is_array_type", vm::MetaQuery::IsArrayType},
                {"is_lvalue_reference_type",
                 vm::MetaQuery::IsLvalueReferenceType},
                {"is_rvalue_reference_type",
                 vm::MetaQuery::IsRvalueReferenceType},
                {"is_enum_type", vm::MetaQuery::IsEnumType},
                {"is_function_type", vm::MetaQuery::IsFunctionType},
                {"is_reflection_type", vm::MetaQuery::IsReflectionType},
                {"is_class_type", vm::MetaQuery::IsClassType},
                {"is_union_type", vm::MetaQuery::IsUnionType},
                {"type_of", vm::MetaQuery::TypeOf},
                {"dealias", vm::MetaQuery::Dealias},
                {"is_null_pointer_type", vm::MetaQuery::IsNullPointerType},
                {"is_member_object_pointer_type",
                 vm::MetaQuery::IsMemberObjectPointerType},
                {"is_member_function_pointer_type",
                 vm::MetaQuery::IsMemberFunctionPointerType},
                {"is_reference_type", vm::MetaQuery::IsReferenceType},
                {"is_arithmetic_type", vm::MetaQuery::IsArithmeticType},
                {"is_fundamental_type", vm::MetaQuery::IsFundamentalType},
                {"is_object_type", vm::MetaQuery::IsObjectType},
                {"is_scalar_type", vm::MetaQuery::IsScalarType},
                {"is_compound_type", vm::MetaQuery::IsCompoundType},
                {"is_member_pointer_type", vm::MetaQuery::IsMemberPointerType},
                {"is_const_type", vm::MetaQuery::IsConstType},
                {"is_volatile_type", vm::MetaQuery::IsVolatileType},
                {"is_signed_type", vm::MetaQuery::IsSignedType},
                {"is_unsigned_type", vm::MetaQuery::IsUnsignedType},
                {"is_bounded_array_type", vm::MetaQuery::IsBoundedArrayType},
                {"is_unbounded_array_type",
                 vm::MetaQuery::IsUnboundedArrayType},
                {"is_scoped_enum_type", vm::MetaQuery::IsScopedEnumType},
                {"remove_const", vm::MetaQuery::RemoveConst},
                {"remove_volatile", vm::MetaQuery::RemoveVolatile},
                {"remove_cv", vm::MetaQuery::RemoveCV},
                {"add_const", vm::MetaQuery::AddConst},
                {"add_volatile", vm::MetaQuery::AddVolatile},
                {"add_cv", vm::MetaQuery::AddCV},
                {"remove_reference", vm::MetaQuery::RemoveReference},
                {"add_lvalue_reference", vm::MetaQuery::AddLvalueReference},
                {"add_rvalue_reference", vm::MetaQuery::AddRvalueReference},
                {"remove_extent", vm::MetaQuery::RemoveExtent},
                {"remove_all_extents", vm::MetaQuery::RemoveAllExtents},
                {"remove_pointer", vm::MetaQuery::RemovePointer},
                {"add_pointer", vm::MetaQuery::AddPointer},
                {"remove_cvref", vm::MetaQuery::RemoveCVRef},
                {"decay", vm::MetaQuery::Decay},
                {"is_nonstatic_data_member",
                 vm::MetaQuery::IsNonstaticDataMember},
                {"has_default_member_initializer",
                 vm::MetaQuery::HasDefaultMemberInitializer},
                {"is_enumerator", vm::MetaQuery::IsEnumerator},
                {"is_class_member", vm::MetaQuery::IsClassMember},
                {"is_public", vm::MetaQuery::IsPublic},
                {"is_protected", vm::MetaQuery::IsProtected},
                {"is_private", vm::MetaQuery::IsPrivate},
                {"parent_of", vm::MetaQuery::ParentOf},
                {"is_base", vm::MetaQuery::IsBase},
                {"is_virtual", vm::MetaQuery::IsVirtual},
                {"is_override", vm::MetaQuery::IsOverride},
                {"is_final", vm::MetaQuery::IsFinal},
                {"is_polymorphic_type", vm::MetaQuery::IsPolymorphicType},
                {"is_abstract_type", vm::MetaQuery::IsAbstractType},
                {"is_empty_type", vm::MetaQuery::IsEmptyType},
                {"is_aggregate_type", vm::MetaQuery::IsAggregateType},
                {"has_virtual_destructor", vm::MetaQuery::HasVirtualDestructor},
                {"is_complete_type", vm::MetaQuery::IsCompleteType},
                {"is_class_template", vm::MetaQuery::IsClassTemplate},
                {"is_function_template", vm::MetaQuery::IsFunctionTemplate},
                {"is_variable_template", vm::MetaQuery::IsVariableTemplate},
                {"is_concept", vm::MetaQuery::IsConcept},
                {"has_template_arguments", vm::MetaQuery::HasTemplateArguments},
                {"template_of", vm::MetaQuery::TemplateOf},
                {"has_identifier", vm::MetaQuery::HasIdentifier},
                {"is_constructor", vm::MetaQuery::IsConstructor},
                {"is_destructor", vm::MetaQuery::IsDestructor},
                {"is_special_member_function",
                 vm::MetaQuery::IsSpecialMemberFunction},
                {"size_of", vm::MetaQuery::SizeOf},
                {"alignment_of", vm::MetaQuery::AlignmentOf},
                {"offset_of", vm::MetaQuery::OffsetOf},
                {"is_alias_template", vm::MetaQuery::IsAliasTemplate},
                {"is_value", vm::MetaQuery::IsValue},
                {"is_object", vm::MetaQuery::IsObject},
                {"is_bit_field", vm::MetaQuery::IsBitField},
                {"is_static_member", vm::MetaQuery::IsStaticMember},
                {"is_namespace_member", vm::MetaQuery::IsNamespaceMember},
                {"is_conversion_function", vm::MetaQuery::IsConversionFunction},
                {"is_operator_function", vm::MetaQuery::IsOperatorFunction},
                {"is_pure_virtual", vm::MetaQuery::IsPureVirtual},
                {"is_deleted", vm::MetaQuery::IsDeleted},
                {"is_defaulted", vm::MetaQuery::IsDefaulted},
                {"is_explicit", vm::MetaQuery::IsExplicit},
                {"is_noexcept", vm::MetaQuery::IsNoexcept},
                {"is_const", vm::MetaQuery::IsConst},
                {"is_volatile", vm::MetaQuery::IsVolatile},
                {"is_mutable_member", vm::MetaQuery::IsMutableMember},
                {"has_parent", vm::MetaQuery::HasParent},
                {"is_trivially_copyable_type",
                 vm::MetaQuery::IsTriviallyCopyableType},
                {"is_standard_layout_type",
                 vm::MetaQuery::IsStandardLayoutType},
                {"is_structural_type", vm::MetaQuery::IsStructuralType},
                {"is_vararg_function", vm::MetaQuery::IsVarargFunction},
                {"has_default_argument", vm::MetaQuery::HasDefaultArgument},
                {"underlying_type", vm::MetaQuery::UnderlyingType},
                {"return_type_of", vm::MetaQuery::ReturnTypeOf},
                {"make_signed", vm::MetaQuery::MakeSigned},
                {"make_unsigned", vm::MetaQuery::MakeUnsigned},
                {"bit_size_of", vm::MetaQuery::BitSizeOf},
        };
        [[nodiscard]] bool is_std_meta_intrinsic_scope(
            FileId  file,
            ScopeId scope
        ) const;
        void bind_std_meta_function(
            SymbolId         sym,
            TypeId           signature,
            std::string_view name,
            bool             is_template = false
        );
        [[nodiscard]] std::string reflection_identifier(
            Reflection const& r
        ) const;
        vm::Value query(vm::MetaQuery q, vm::MetaValue value) override;
        std::optional<vm::GlobalData> global_data(
            std::uint32_t gid
        ) const override;
        [[nodiscard]] bool is_derived_from_record(
            TypeId derived,
            TypeId base
        ) const;
        [[nodiscard]] bool is_accessible_reflection(
            Reflection const& r,
            AccessContext     ctx
        ) const;

        struct ReflectedParam
        {
            TypeId        type;
            TypeId        owner;
            SymbolId      fn_sym;
            std::uint32_t method_idx  = 0;
            std::uint32_t param_idx   = 0;
            bool          has_default = false;
            std::string   name;
        };

        std::vector<ReflectedParam>           reflected_parameters_;
        [[nodiscard]] std::vector<Reflection> evaluate_meta_sequence(
            Tree&    tree,
            NodeId   expr_node,
            ScopeId  scope,
            Builder* b = nullptr
        );
        [[nodiscard]] std::vector<Reflection> collect_meta_sequence_internal(
            Reflection const& target,
            NativeMetaSpecial kind,
            AccessContext     ctx
        ) const;
        [[nodiscard]] AccessContext eval_access_context_expr(
            Tree&    tree,
            NodeId   n,
            ScopeId  scope,
            Builder& b
        );

        struct EvalExpr
        {
            Expr          expr;
            std::uint32_t reg = vm::invalid;
            SymbolId      symbol{};
            std::uint32_t address = vm::invalid, object = vm::invalid,
                          temporary_root = vm::invalid;
            std::uint32_t union_owner = vm::invalid, union_slot = 0;
            std::optional<Reflection> reflection;
            SymbolId meta_pointee{};
        };

        [[nodiscard]] EvalExpr make_info_span_expr(
            Builder&                b,
            std::vector<Reflection> seq
        );
        [[nodiscard]] EvalExpr eval_native_meta_method(
            Builder&                  b,
            EvalExpr const&           receiver,
            NativeMetaSpecial         kind,
            std::span<EvalExpr const> values
        );
        [[nodiscard]] std::string canonical_type_key(
            TypeId      id,
            std::size_t depth = 0
        ) const;
        [[nodiscard]] std::string canonical_scope_key(ScopeId s) const;
        [[nodiscard]] std::string canonical_symbol_key(SymbolId sym) const;

        [[nodiscard]] static std::uint64_t fnv1a_64(std::string_view s) noexcept
        {
            std::uint64_t h = 14'695'981'039'346'656'037ull;
            for (unsigned char c : s)
            {
                h ^= c;
                h *= 1'099'511'628'211ull;
            }
            return h;
        }

        [[nodiscard]] StableMetaIdentity compute_stable_identity(
            Reflection const& r
        ) const;

        // Synthetic semantic nodes carry module provenance, not invented source
        // spans.
        NodeId native_meta_node(NodeId origin)
        {
            auto n = graph_->create_annotation();
            raw_publish(n, InstanceOrigin, st::Value::node(origin));
            return n;
        }

        ScopeId native_std_scope_{};
        bool native_std_core_loaded_ = false, native_std_meta_loaded_ = false;
        void ensure_native_std(FileId file, ScopeId scope, NodeId origin);
        void import_std(
            FileId     file,
            ScopeId    scope,
            NodeId     origin,
            ByteOffset point
        );
        void import_std_meta(
            FileId     file,
            ScopeId    scope,
            NodeId     origin,
            ByteOffset point
        );
        ScopeId materialize_merged_namespace(
            ScopeId    scope,
            SymbolId   existing_sym,
            NodeId     syntax,
            FileId     file,
            ByteOffset point
        );
        void import_namespace_members(
            ScopeId    dst_ns,
            ScopeId    src_ns,
            ByteOffset point
        );
        void import_module_symbol(
            ScopeId    scope,
            SymbolId   sym,
            ByteOffset point
        );
        std::uint32_t meta_reg(Builder& b, EvalExpr const& x);

        Reflection evaluate_reflection(Tree& tree, NodeId n, ScopeId scope)
        {
            Builder b(opt_.lowering);
            b.immediate_context = true;
            FullExpression full(*this, b);
            auto           x   = expression(tree, n, scope, b);
            auto           reg = meta_reg(b, x);
            full.finish();
            return resolve_reflection(evaluate(std::move(b), reg));
        }

        struct LoopLabel
        {
            std::string name;
            NodeId      syntax;
        };

        struct Loop
        {
            std::uint32_t              continue_pc;
            std::vector<std::uint32_t> breaks, continues;
            std::size_t                lifetime_depth = 0;
            bool                       switch_        = false;
            std::vector<LoopLabel>     labels;
        };

        struct PendingGoto
        {
            std::uint32_t jump_pc;
            std::size_t   depth;
            std::string   target;
        };

        struct FunctionContext
        {
            TypeId                     result;
            Builder&                   builder;
            std::vector<Loop>          loops;
            bool                       constant;
            std::vector<NodeId>        posts;
            std::uint32_t              result_reg = vm::invalid;
            std::vector<std::uint32_t> post_edges;
            std::vector<LoopLabel>     pending_loop_labels;
            std::uint32_t              sret_object     = vm::invalid;
            bool                       deducing_return = false;
            bool                       decltype_auto   = false;
            TypeId                     deduced_return_type{};
            std::map<std::string, std::pair<std::uint32_t, std::size_t>>
                                     goto_labels;
            std::vector<PendingGoto> pending_gotos;
        };

        // A sealed batch session can relinquish its syntax before lowering.
        // Retain a checked access path for queries that still require syntax
        // (for example exporting a semantic BMI after the handoff).
        struct SyntaxOwner
        {
            std::shared_ptr<st::CompilationGraph> graph;

            st::CompilationGraph* operator->() const
            {
                if (!graph)
                    throw std::logic_error("syntax released for lowering");
                return graph.get();
            }

            st::CompilationGraph& operator*() const
            {
                return *operator->();
            }
        };
        SyntaxOwner graph_;
        Options                               opt_;
        std::stop_token                       stop_;
        Types                                 types_;
        Scopes                                scopes_;
        RuleEngine                            rules_;
        std::shared_ptr<compute::Store>       computations_;
        templates::Engine                     templates_;
        std::map<FileId, FileState>           files_;
        std::map<TypeId, NodeId>              type_nodes_;
        std::map<SymbolId, std::uint32_t>     function_ids_;
        std::set<SymbolId> immediate_functions_, defined_functions_,
            deleted_functions_;
        std::map<SymbolId, std::pair<bool, bool>> function_specifiers_;
        std::map<SymbolId, bool>                  function_internal_linkage_;
        std::map<SymbolId, std::vector<std::optional<vm::Value>>>
                                          function_defaults_;
        std::map<NodeId, ScopeId>         nominal_scopes_;
        std::set<ScopeId>                 namespace_scopes_;
        std::map<ScopeId, ScopeId>        unnamed_namespaces_;
        std::set<NodeId>                  enum_definitions_;
        std::set<SymbolId>                namespace_aliases_, data_members_;
        std::map<NodeId, bool>            record_keys_;
        std::set<NodeId>                  final_records_;
        std::map<SymbolId, std::uint64_t> template_ids_, template_environments_;
        std::map<std::uint64_t, SymbolId> template_symbol_entities_;
        std::map<SymbolId, SymbolId>      bound_type_templates_;
        std::set<SymbolId>                unary_alias_templates_;
        std::map<SymbolId, RecordTemplate>      record_templates_;
        std::map<templates::InstanceId, TypeId> record_instances_;
        std::map<SymbolId, RecordFamily>        record_families_;

        struct OverloadSetInfo
        {
            std::vector<SymbolId>            symbols;
            std::vector<templates::Argument> explicit_args;
            bool                             has_explicit = false;
        };

        std::vector<OverloadSetInfo>           overload_sets_;
        std::vector<std::uint32_t>             global_init_functions_;
        std::set<std::uint32_t>                global_init_gids_;
        std::map<ScopeId, std::vector<TypeId>> record_scope_bases_;

        SymbolId canonical_type_template(SymbolId sym) const
        {
            if (auto it = bound_type_templates_.find(sym);
                it != bound_type_templates_.end())
            {
                return it->second;
            }
            return sym;
        }

        struct TypeTemplateBindings
        {
            Session&              s;
            std::vector<SymbolId> ids;

            explicit TypeTemplateBindings(Session& x)
                : s(x)
            {}

            ~TypeTemplateBindings()
            {
                for (auto id : ids)
                {
                    s.bound_type_templates_.erase(id);
                }
            }

            void add(SymbolId local, SymbolId target)
            {
                ids.push_back(local);
                if (!s.bound_type_templates_.emplace(local, target).second)
                {
                    fail(Error::Conflict, "duplicate type template binding");
                }
            }
        };

        std::uint64_t next_synthetic_template_entity_ = 1ull << 62;

        std::uint64_t alloc_template_entity(std::uint64_t preferred)
        {
            auto id = preferred;
            while (!id || templates_.has_definition(id, 1)
                   || template_symbol_entities_.contains(id)
                   || variable_template_entities_.contains(id)
                   || concept_entities_.contains(id))
            {
                id = next_synthetic_template_entity_++;
            }
            return id;
        }

        void register_template_entity(SymbolId sym, std::uint64_t id)
        {
            template_ids_.try_emplace(sym, id);
            template_symbol_entities_.try_emplace(id, sym);
        }

        std::map<NodeId, Integer>                    default_members_;
        std::map<NodeId, Floating>                   default_float_members_;
        std::map<NodeId, std::pair<NodeId, ScopeId>> default_expr_members_;
        std::set<NodeId>                             zero_default_members_;
        enum class SpecialBody : std::uint8_t
        {
            Compound,
            Defaulted,
            Deleted
        };

        struct SpecialMember
        {
            TypeId        signature;
            std::uint32_t function;
            Access        access;
            NodeId        syntax;
            SpecialBody   body               = SpecialBody::Compound;
            bool          implicitly_deleted = false;
            bool          copy = false, move = false, explicit_ = false,
                          constant = false, is_virtual = false;
            std::uint32_t dispatch = vm::invalid;

            [[nodiscard]] bool deleted() const
            {
                return body == SpecialBody::Deleted || implicitly_deleted;
            }
        };

        std::map<std::uint32_t, std::uint32_t> delegation_edges_;
        std::map<SymbolId, std::vector<std::pair<NodeId, ScopeId>>>
            function_default_exprs_;
        std::map<std::uint32_t, std::vector<std::pair<NodeId, ScopeId>>>
            method_default_exprs_;
        std::map<std::uint32_t, std::vector<std::pair<NodeId, ScopeId>>>
                           ctor_default_exprs_;
        std::set<SymbolId> static_data_members_;

        struct RecordOperations
        {
            std::vector<SpecialMember>   constructors;
            std::optional<SpecialMember> destructor;
        };

        std::map<NodeId, RecordOperations> record_operations_;
        NodeId                             destructor_name_{};

        // A member function has a semantic implicit object parameter. Keep it
        // distinct from the explicit signature and pass only root identity to
        // VM.
        struct ClosureCapture
        {
            std::string name;
            NodeId      syntax{};
            TypeId      field_type{};
            TypeId      var_type{};
            bool        by_ref  = false;
            bool        is_this = false;
        };

        struct ClosurePackCapture
        {
            std::string              name;
            NodeId                   syntax{};
            std::vector<TypeId>      types;
            std::vector<std::size_t> capture_indices;
            std::vector<std::string> field_names;
        };

        struct ClosureInfo
        {
            NodeId                          lambda{};
            st::FileId                      file{};
            ScopeId                         scope{};
            NodeId                          tpl_list{};
            NodeId                          decl{};
            NodeId                          body{};
            bool                            mutable_   = false;
            bool                            is_generic = false;
            bool                            noex       = false;
            bool                            immediate  = false;
            bool                            constant   = false;
            std::vector<ClosureCapture>     captures;
            std::vector<ClosurePackCapture> pack_captures;
            TypeId                          closure_type{};
            TypeId                          this_record{};
            std::set<SymbolId>              outer_locals{};
        };

        std::map<NodeId, ClosureInfo> closure_types_;
        std::map<
            std::pair<NodeId, std::vector<TypeId>>,
            std::pair<std::uint32_t, TypeId>>
            closure_specializations_;
        std::map<NodeId, std::pair<TypeId, std::uint32_t>>
            captureless_lambda_thunks_;

        struct Method
        {
            std::string   name;
            NodeId        syntax, body, name_token;
            Decl          declaration;
            Access        access;
            CV            cv       = CV::None;
            char          ref      = 0;
            bool          constant = false, immediate = false, deleted = false;
            std::uint32_t function   = vm::invalid;
            bool          conversion = false, explicit_ = false;
            std::uint32_t dispatch = vm::invalid;
            bool          final_ = false, pure = false;
            bool          explicit_object = false;
            Param         explicit_self{};
            bool          from_template = false;
        };

        std::map<NodeId, std::vector<Method>> record_methods_;
        std::map<NodeId, std::set<NodeId>>    record_friends_;
        std::map<NodeId, std::set<SymbolId>>  template_friends_;
        std::map<NodeId, std::set<std::pair<ScopeId, std::string>>>
                                        record_friend_functions_;
        std::pair<ScopeId, std::string> active_function_ctx_{};
        std::map<ScopeId, NodeId>       active_record_member_scopes_;
        std::map<std::pair<NodeId, std::string>, std::vector<SymbolId>>
                            hidden_friends_;
        TypeId              active_friend_owner_{};
        std::set<TypeId>    explicit_record_instances_;
        std::set<SymbolId>  contract_functions_;
        std::vector<TypeId> polymorphic_types_;
        bool                virtual_dispatch_dirty_ = false;
        std::map<std::uint32_t, std::vector<TypeId>> function_params_;
        std::map<std::uint32_t, TypeId>              function_returns_;
        NodeId method_name_override_{}, method_qualifiers_{};

        struct MethodDeclaratorContext
        {
            Session& s;
            NodeId   name, qualifiers;

            MethodDeclaratorContext(Session& x, NodeId n, NodeId q)
                : s(x)
                , name(s.method_name_override_)
                , qualifiers(s.method_qualifiers_)
            {
                s.method_name_override_ = n;
                s.method_qualifiers_    = q;
            }

            ~MethodDeclaratorContext()
            {
                s.method_name_override_ = name;
                s.method_qualifiers_    = qualifiers;
            }
        };

        std::map<SymbolId, FunctionTemplate>      function_templates_;
        std::map<templates::InstanceId, SymbolId> function_instances_;
        std::map<SymbolId, std::uint32_t>         specialization_counts_;
        std::map<SymbolId, SymbolId>              instance_primaries_;
        std::set<SymbolId>                        building_instances_;

        struct VariableTemplate
        {
            struct AstVarSpec
            {
                AstClassSpec match;
                NodeId       type_spec{};
                NodeId       init_node{};
                NodeId       expression{};
                bool         is_constexpr = false;
            };

            NodeId                               origin, expression;
            ScopeId                              scope;
            TypeId                               type;
            std::vector<TemplateParameterSource> parameters;
            NodeId                               type_spec{};
            NodeId                               init_node{};
            bool                                 ast_var      = false;
            bool                                 is_constexpr = false;
            std::vector<AstVarSpec>              specs{};
        };

        std::map<SymbolId, VariableTemplate> variable_templates_;
        std::map<std::uint64_t, SymbolId>    variable_template_entities_;
        std::map<SymbolId, SymbolId>         bound_variable_templates_;
        using VariableKey =
            std::pair<SymbolId, std::vector<templates::Argument>>;
        std::map<VariableKey, vm::Value>     variable_template_cache_;
        std::map<VariableKey, SymbolId>      ast_variable_instances_;
        std::set<VariableKey>                building_variable_specializations_;
        std::map<std::uint64_t, std::string> nttp_subobject_names_;
        std::map<std::string, std::uint64_t> nttp_subobject_ids_;

        struct MemberPtrTarget
        {
            TypeId                   owner{};
            TypeId                   field_type{};
            std::vector<std::size_t> path;
            NodeId                   syntax{};
            bool                     is_method = false;
            std::string              method_name{};
        };

        std::vector<MemberPtrTarget>      member_ptrs_;
        std::map<SymbolId, std::uint64_t> member_ptr_constants_;
        std::vector<TypeId>               active_abbreviated_types_;
        std::size_t                       active_abbreviated_index_ = 0;
        std::string                       active_pretty_function_;

        std::uint32_t variable_value_reg(Builder& b, vm::Value const& value)
        {
            if (auto i = std::get_if<Integer>(&value))
            {
                return b.integer(*i);
            }
            if (auto f = std::get_if<Floating>(&value))
            {
                return b.floating(*f);
            }
            fail(
                Error::Conflict,
                "variable template cached value is not arithmetic"
            );
        }

        SymbolId canonical_variable_template(SymbolId sym) const
        {
            if (auto it = bound_variable_templates_.find(sym);
                it != bound_variable_templates_.end())
            {
                return it->second;
            }
            return sym;
        }

        templates::Argument variable_template_argument(SymbolId sym)
        {
            sym = canonical_variable_template(sym);
            if (!variable_templates_.contains(sym))
            {
                fail(Error::Type, "expected a variable template");
            }
            return templates::Argument::template_arg(
                variable_templates_.at(sym).origin.slot
            );
        }

        SymbolId unary_variable_template_argument(templates::Argument a);

        struct VariableTemplateBindings
        {
            Session&              s;
            std::vector<SymbolId> ids;

            explicit VariableTemplateBindings(Session& x)
                : s(x)
            {}

            ~VariableTemplateBindings()
            {
                for (auto id : ids)
                {
                    s.bound_variable_templates_.erase(id);
                }
            }

            void add(SymbolId local, templates::Argument a)
            {
                auto target = s.unary_variable_template_argument(a);
                ids.push_back(local);
                if (!s.bound_variable_templates_.emplace(local, target).second)
                {
                    fail(
                        Error::Conflict,
                        "duplicate variable template binding"
                    );
                }
            }
        };

        std::map<SymbolId, ConceptDefinition> concepts_;
        std::map<std::uint64_t, SymbolId>     concept_entities_;
        std::map<SymbolId, SymbolId>          bound_concepts_;

        SymbolId canonical_concept(SymbolId sym) const
        {
            if (auto it = bound_concepts_.find(sym);
                it != bound_concepts_.end())
            {
                return it->second;
            }
            return sym;
        }

        templates::Argument concept_argument(SymbolId sym)
        {
            sym = canonical_concept(sym);
            if (!concepts_.contains(sym))
            {
                fail(Error::Type, "expected a concept template");
            }
            return templates::Argument::template_arg(
                concepts_.at(sym).origin.slot
            );
        }

        SymbolId unary_concept_argument(templates::Argument a);

        struct ConceptBindings
        {
            Session&              s;
            std::vector<SymbolId> ids;

            explicit ConceptBindings(Session& x)
                : s(x)
            {}

            ~ConceptBindings()
            {
                for (auto id : ids)
                {
                    s.bound_concepts_.erase(id);
                }
            }

            void add(SymbolId local, templates::Argument a)
            {
                auto target = s.unary_concept_argument(a);
                ids.push_back(local);
                if (!s.bound_concepts_.emplace(local, target).second)
                {
                    fail(Error::Conflict, "duplicate concept template binding");
                }
            }
        };

        std::map<std::pair<SymbolId, std::vector<templates::Argument>>, bool>
                              concept_cache_;
        std::size_t           probe_depth_ = 0, constraint_depth_ = 0;
        std::vector<SymbolId> bound_types_, requirement_values_;
        // Owning argument vectors for active parameter packs.
        // Distinct lexical symbols prevent nested instantiations from aliasing.
        std::map<SymbolId, std::vector<templates::Argument>> active_packs_;

        struct RuntimePack
        {
            Builder const*             builder;
            std::uint32_t              first;
            std::vector<TypeId>        types;
            std::vector<std::uint32_t> addresses{};
            std::vector<std::uint32_t> objects{};
            std::vector<std::string>   field_names{};
        };

        struct GlobalSubobject
        {
            std::uint32_t gid = vm::invalid;
            TypeId        type{};
            bool          is_record = false;
            std::size_t   index     = 0;
        };

        std::map<SymbolId, GlobalSubobject> global_subobjects_;

        struct GlobalPack
        {
            std::vector<GlobalSubobject> elements;
            std::vector<std::string>     field_names;
        };

        std::map<SymbolId, GlobalPack>    global_packs_;
        std::map<SymbolId, RuntimePack>   runtime_packs_;
        std::map<SymbolId, CoroutineInfo> coroutines_;
        CoroutineInfo*                    active_coroutine_ = nullptr;
        std::vector<std::uint32_t>        active_coro_return_edges_;

        struct RuntimePackGuard
        {
            Session& s;
            SymbolId id{};

            ~RuntimePackGuard()
            {
                if (id)
                {
                    s.runtime_packs_.erase(id);
                }
            }
        };

        std::set<NodeId> const* allowed_parameter_packs_ = nullptr;

        struct ParameterPackContext
        {
            Session&                s;
            std::set<NodeId> const* old;

            ParameterPackContext(Session& x, std::set<NodeId> const& p)
                : s(x)
                , old(x.allowed_parameter_packs_)
            {
                s.allowed_parameter_packs_ = &p;
            }

            ~ParameterPackContext()
            {
                s.allowed_parameter_packs_ = old;
            }
        };

        struct PackBindings
        {
            Session&              s;
            std::vector<SymbolId> ids;

            explicit PackBindings(Session& x)
                : s(x)
            {}

            ~PackBindings()
            {
                for (auto id : ids)
                {
                    s.active_packs_.erase(id);
                }
            }

            void add(SymbolId id, std::span<templates::Argument const> args)
            {
                ids.push_back(id);
                if (!s.active_packs_
                         .emplace(
                             id,
                             std::vector<templates::Argument>(
                                 args.begin(),
                                 args.end()
                             )
                         )
                         .second)
                {
                    fail(Error::Conflict, "duplicate active pack");
                }
            }
        };

        std::map<
            ScopeId,
            std::vector<std::pair<SymbolId, std::vector<templates::Argument>>>>
            scope_packs_;

        void bind_enclosing_packs(ScopeId sc, PackBindings& pb)
        {
            for (int depth = 0; sc && depth < 128; ++depth)
            {
                if (auto it = scope_packs_.find(sc); it != scope_packs_.end())
                {
                    for (auto const& [sym, args] : it->second)
                    {
                        if (!active_packs_.contains(sym))
                        {
                            pb.add(sym, args);
                        }
                    }
                }
                sc = scopes_.parent(sc);
            }
        }

        struct BoundTypes
        {
            Session&    s;
            std::size_t mark;

            explicit BoundTypes(Session& x)
                : s(x)
                , mark(x.bound_types_.size())
            {}

            ~BoundTypes()
            {
                s.bound_types_.resize(mark);
            }

            void add(SymbolId id)
            {
                s.bound_types_.push_back(id);
            }
        };

        std::unordered_map<std::uint64_t, std::string> file_names_;
        std::vector<DiagTraceEntry>                    diag_stack_;
        std::vector<DiagTraceEntry>                    last_unwind_trace_;
        std::string                                    last_binary_op_failure_;

        [[nodiscard]] static DiagSpan to_diag_span(st::SourceSpan sp) noexcept
        {
            return {sp.file.slot, sp.range.begin, sp.range.length};
        }

        [[nodiscard]] static DiagSpan to_diag_span(
            Tree&  tree,
            NodeId n
        ) noexcept
        {
            return n ? to_diag_span(tree.get(n).span) : DiagSpan{};
        }

        struct DiagFrameGuard
        {
            Session& s;
            bool     pushed   = false;
            int      uncaught = std::uncaught_exceptions();

            DiagFrameGuard(Session& x, DiagSpan sp, std::string msg)
                : s(x)
            {
                if (s.diag_stack_.size() < 32 && (!msg.empty() || sp.valid()))
                {
                    s.diag_stack_.push_back({sp, std::move(msg)});
                    pushed = true;
                }
            }

            DiagFrameGuard(DiagFrameGuard const&)            = delete;
            DiagFrameGuard& operator=(DiagFrameGuard const&) = delete;

            ~DiagFrameGuard()
            {
                if (pushed && !s.diag_stack_.empty())
                {
                    if (std::uncaught_exceptions() > uncaught)
                    {
                        if (s.last_unwind_trace_.size() < 24)
                        {
                            s.last_unwind_trace_.push_back(
                                s.diag_stack_.back()
                            );
                        }
                    }
                    else
                    {
                        s.last_unwind_trace_.clear();
                    }
                    s.diag_stack_.pop_back();
                }
            }
        };

        [[nodiscard]] std::string file_name_of(FileId f) const
        {
            if (auto it = file_names_.find(f.slot);
                it != file_names_.end() && !it->second.empty())
            {
                return it->second;
            }
            return opt_.filename;
        }

        struct ConstraintEval
        {
            Session& s;

            explicit ConstraintEval(Session& x)
                : s(x)
            {
                ++s.constraint_depth_;
            }

            ~ConstraintEval()
            {
                --s.constraint_depth_;
            }
        };

        struct Probe
        {
            Session& s;

            explicit Probe(Session& x)
                : s(x)
            {
                ++s.probe_depth_;
            }

            ~Probe()
            {
                --s.probe_depth_;
            }
        };

        std::size_t suppress_publish_depth_ = 0;

        struct SuppressPublish
        {
            Session& s;

            explicit SuppressPublish(Session& x)
                : s(x)
            {
                ++s.suppress_publish_depth_;
            }

            ~SuppressPublish()
            {
                --s.suppress_publish_depth_;
            }
        };

        std::map<NodeId, TypeId>* active_closure_cache_ = nullptr;

        struct ClosureCacheGuard
        {
            Session&                  s;
            std::map<NodeId, TypeId>* prev;

            ClosureCacheGuard(Session& x, std::map<NodeId, TypeId>& m)
                : s(x)
                , prev(x.active_closure_cache_)
            {
                s.active_closure_cache_ = &m;
            }

            ~ClosureCacheGuard()
            {
                s.active_closure_cache_ = prev;
            }
        };

        AnnotationContext*        annotation_ = nullptr;
        std::optional<ByteOffset> lookup_point_override_;
        std::vector<vm::Function> functions_;
        std::vector<Issue>        issues_;
        Stats                     stats_;
        bool                      sealed_ = false, failed_ = false;
        std::size_t               depth_ = 0;
        std::set<SymbolId>        c_linkage_symbols_, dllimport_symbols_,
            dllexport_symbols_;
        std::map<SymbolId, std::uint32_t> global_var_ids_;
        std::map<std::string, std::pair<SymbolId, std::uint32_t>, std::less<>>
                      synthetic_intrinsics_;
        std::uint32_t emit_backend_intrinsic_call(
            Builder&                       b,
            std::string_view               fn_name,
            TypeId                         ret,
            std::span<TypeId const>        ptypes,
            std::span<std::uint32_t const> args,
            FileId                         file,
            NodeId                         syn
        );

      public:

        struct GlobalVar
        {
            SymbolId                  symbol{};
            std::string               name;
            TypeId                    type{};
            std::uint64_t             size             = 0;
            std::uint32_t             align            = 1;
            bool                      read_only        = false;
            bool                      internal_linkage = false;
            bool                      c_linkage        = false;
            bool                      dllimport        = false;
            bool                      dllexport        = false;
            bool                      defined          = false;
            std::vector<std::uint8_t> bytes;

            struct Reloc
            {
                std::uint64_t offset        = 0;
                std::uint32_t target_global = vm::invalid;
                std::uint32_t target_func   = vm::invalid;
                std::string   target_c_string;
            };

            std::vector<Reloc> relocs;
        };

      private:

        std::vector<GlobalVar> globals_;

        std::optional<std::uint32_t> ensure_constant_global(SymbolId sym)
        {
            if (!sym)
            {
                return std::nullopt;
            }
            if (auto it = global_var_ids_.find(sym);
                it != global_var_ids_.end())
            {
                return it->second;
            }
            auto& sd = scopes_.get(sym);
            if (sd.kind != NameKind::Variable)
            {
                return std::nullopt;
            }
            if (!static_data_members_.contains(sym) && !sd.constant
                && !sd.floating_constant && !nullptr_constants_.contains(sym))
            {
                return std::nullopt;
            }
            auto      lay = object_layout(types_, sd.type);
            GlobalVar gv;
            gv.symbol = sym;
            gv.name   = sd.name;
            gv.type   = sd.type;
            gv.size   = lay.size;
            gv.align = std::uint32_t(std::max<std::uint64_t>(1, lay.alignment));
            gv.read_only = contains(types_.get(sd.type).cv, CV::Const)
                           || bool(sd.constant) || bool(sd.floating_constant)
                           || nullptr_constants_.contains(sym);
            gv.internal_linkage = true;
            gv.defined          = true;
            gv.bytes.assign(std::size_t(lay.size), 0);
            if (sd.constant)
            {
                for (std::size_t bi = 0;
                     bi < std::min<std::size_t>(8, gv.bytes.size());
                     ++bi)
                {
                    gv.bytes[bi] = std::uint8_t(sd.constant->bits >> (8u * bi));
                }
            }
            else if (sd.floating_constant)
            {
                for (std::size_t bi = 0;
                     bi < std::min<std::size_t>(8, gv.bytes.size());
                     ++bi)
                {
                    gv.bytes[bi] =
                        std::uint8_t(sd.floating_constant->bits >> (8u * bi));
                }
            }
            auto gid = std::uint32_t(globals_.size());
            globals_.push_back(std::move(gv));
            global_var_ids_.emplace(sym, gid);
            return gid;
        }

        struct Depth
        {
            Session& s;

            explicit Depth(Session& x)
                : s(x)
            {
                if (x.stop_.stop_requested())
                {
                    fail(Error::Cancelled, "semantic session cancelled");
                }
                if (x.depth_ >= x.opt_.depth)
                {
                    fail(Error::Budget, "semantic traversal depth");
                }
                ++x.depth_;
            }

            ~Depth()
            {
                --s.depth_;
            }
        };

        static std::shared_ptr<st::CompilationGraph> check(
            std::shared_ptr<st::CompilationGraph> g,
            Options const&                        o
        )
        {
            o.validate();
            if (!g)
            {
                throw std::invalid_argument("null semantic graph");
            }
            return g;
        }

        static std::uint64_t profile_key(ast::LanguageProfile p) noexcept
        {
            return (std::uint64_t(p.version) + 1) | (p.features << 8);
        }

        static Status status(Error e)
        {
            switch (e)
            {
                case Error::Budget:
                case Error::Cancelled:
                    return Status::Limit;
                case Error::Unsupported:
                    return Status::Unsupported;
                case Error::Conflict:
                    return Status::Conflict;
                case Error::Missing:
                    return Status::Pending;
                default:
                    return Status::Invalid;
            }
        }

        static void require(Status s, Error e = Error::Type)
        {
            if (s == Status::Valid)
            {
                return;
            }
            if (s == Status::Unsupported)
            {
                fail(
                    Error::Unsupported,
                    "semantic rule not implemented for these operands"
                );
            }
            if (s == Status::Pending)
            {
                fail(Error::Missing, "dependent semantic fact is unavailable");
            }
            if (s == Status::Limit)
            {
                fail(Error::Budget, "semantic rule budget");
            }
            if (s == Status::Conflict)
            {
                fail(Error::Conflict, "conflicting semantic facts");
            }
            fail(e, "semantic rule rejected the construct");
        }

        [[nodiscard]] NodeId type_node(TypeId id);
        bool raw_publish(NodeId n, st::FieldKey key, st::Value value);
        [[nodiscard]] NodeId annotation_node(NodeId n);

        void publish(NodeId n, st::FieldKey key, st::Value value)
        {
            if (probe_depth_ || suppress_publish_depth_)
            {
                return;
            }
            raw_publish(annotation_node(n), key, std::move(value));
        }

        void publish_type(NodeId n, TypeId t)
        {
            if (!opt_.publish_expression_facts) return;
            if (probe_depth_ || suppress_publish_depth_)
            {
                return;
            }
            n = annotation_node(n);
            if (raw_publish(n, st::Field(st::Facet::Type), st::Value::node(type_node(t))))
            {
                ++stats_.typed_nodes;
            }
        }

        void check_template_shadow(std::string_view name)
        {
            if (annotation_
                && annotation_->parameter_names.contains(std::string(name)))
            {
                fail(Error::Type, "declaration shadows template parameter");
            }
        }

        void publish_expr(NodeId n, EvalExpr const& x)
        {
            if (!opt_.publish_expression_facts) return;
            publish_type(n, x.expr.type);
            publish(
                n,
                ValueCategory,
                st::Value::u64(unsigned(x.expr.category))
            );
            if (x.symbol)
            {
                publish(
                    n,
                    st::Field(st::Facet::Binding),
                    st::Value::node(scopes_.get(x.symbol).syntax)
                );
            }
            if (x.reflection)
            {
                publish_reflection(n, *x.reflection);
            }
        }

        void publish_floating(NodeId n, Floating v)
        {
            if (!opt_.publish_expression_facts) return;
            publish(n, st::Field(st::Facet::Constant), st::Value::u64(v.bits));
            publish(n, ConstantFormat, st::Value::u64(v.width | 1024u));
        }

        void publish_integer(NodeId n, Integer v)
        {
            if (!opt_.publish_expression_facts) return;
            publish(n, st::Field(st::Facet::Constant), st::Value::u64(v.bits));
            publish(
                n,
                ConstantFormat,
                st::Value::u64(
                    v.format.width | (v.format.sign ? 256u : 0u)
                    | (v.format.boolean ? 512u : 0u)
                )
            );
        }

        [[nodiscard]] Lookup lookup(
            ScopeId          scope,
            std::string_view name,
            ByteOffset       point
        )
        {
            if (lookup_point_override_)
            {
                point = *lookup_point_override_;
            }
            scopes_.advance_chain(scope, point);
            if (!record_scope_bases_.empty())
            {
                ScopeId outermost_cls{};
                for (auto cs = scope; cs; cs = scopes_.parent(cs))
                {
                    if (record_scope_bases_.contains(cs))
                    {
                        outermost_cls = cs;
                    }
                }
                if (outermost_cls)
                {
                    auto search_bases_of =
                        [&](ScopeId cls_scope, std::vector<SymbolId>& out)
                    {
                        auto bit = record_scope_bases_.find(cls_scope);
                        if (bit == record_scope_bases_.end())
                        {
                            return;
                        }
                        std::set<NodeId> visited_ents;
                        auto visit_base = [&](auto&& self, TypeId bt) -> void
                        {
                            auto ubt = types_.unqualify(bt);
                            if (types_.get(ubt).kind != TypeKind::Record)
                            {
                                return;
                            }
                            auto ent        = types_.get(ubt).entity;
                            auto nit        = nominal_scopes_.find(ent);
                            bool found_here = false;
                            if (nit != nominal_scopes_.end())
                            {
                                for (auto bsym :
                                     scopes_.existing(nit->second, name))
                                {
                                    if (data_members_.contains(bsym))
                                    {
                                        continue;
                                    }
                                    found_here      = true;
                                    auto const& bd  = scopes_.get(bsym);
                                    bool        dup = std::ranges::any_of(
                                        out,
                                        [&](SymbolId es)
                                        {
                                            if (es == bsym)
                                            {
                                                return true;
                                            }
                                            auto const& ed = scopes_.get(es);
                                            return bd.kind == NameKind::Type
                                                   && ed.kind == NameKind::Type
                                                   && bd.type && ed.type
                                                   && bd.type == ed.type;
                                        }
                                    );
                                    if (!dup)
                                    {
                                        out.push_back(bsym);
                                    }
                                }
                            }
                            if (found_here)
                            {
                                return;
                            }
                            if (!visited_ents.insert(ent).second)
                            {
                                return;
                            }
                            if (auto* rec = types_.record(ubt))
                            {
                                for (auto const& sub_b : rec->bases)
                                {
                                    self(self, sub_b.type);
                                }
                            }
                            else if (nit != nominal_scopes_.end())
                            {
                                if (auto sbit =
                                        record_scope_bases_.find(nit->second);
                                    sbit != record_scope_bases_.end())
                                {
                                    for (auto sub_bt : sbit->second)
                                    {
                                        self(self, sub_bt);
                                    }
                                }
                            }
                        };
                        for (auto bt : bit->second)
                        {
                            visit_base(visit_base, bt);
                        }
                    };

                    for (auto cs = scope; cs; cs = scopes_.parent(cs))
                    {
                        auto dr = scopes_.lookup(cs, name, point, true);
                        if (dr.status != Status::Invalid)
                        {
                            return dr;
                        }
                        if (record_scope_bases_.contains(cs))
                        {
                            std::vector<SymbolId> base_syms;
                            search_bases_of(cs, base_syms);
                            if (!base_syms.empty())
                            {
                                return Lookup{
                                    Status::Valid,
                                    std::move(base_syms)
                                };
                            }
                        }
                        if (cs == outermost_cls)
                        {
                            break;
                        }
                    }
                }
            }
            return scopes_.lookup(scope, name, point);
        }

        [[nodiscard]] SymbolId single_name(
            Tree&   tree,
            NodeId  token,
            ScopeId scope
        )
        {
            auto id_sp = tree.identifier(token);
            auto r     = lookup(scope, id_sp, tree.get(token).span.range.begin);
            if (r.status != Status::Valid)
            {
                if (r.status == Status::Invalid)
                {
                    fail_diag(
                        Error::Type,
                        static_cast<std::uint32_t>(
                            diagnostics::ErrorCode::
                                NameLookupUndeclaredIdentifier
                        ),
                        id_sp,
                        to_diag_span(tree, token)
                    );
                }
                require(r.status);
            }
            if (r.symbols.size() != 1)
            {
                if (id_sp == "_")
                {
                    fail(
                        Error::Ambiguous,
                        "ambiguous reference to placeholder '_'"
                    );
                }
                fail(Error::Unsupported, "overloaded name requires context");
            }
            return r.symbols.front();
        }

        [[nodiscard]] Lookup qualified_lookup(
            ScopeId                      scope,
            std::span<std::string const> names,
            ByteOffset                   point,
            bool                         absolute = false
        );
        [[nodiscard]] Lookup lookup_syntax(Tree& tree, NodeId n, ScopeId scope);
        void                 publish_reflection(NodeId n, Reflection const& r);
        Reflection           reflect(Tree& tree, NodeId n, ScopeId scope);
        bool reflection_equal(Reflection const& a, Reflection const& b);
        // Consume immutable reflection values, not integer encodings or runtime
        // registers.
        Reflection splice(Tree& tree, NodeId n, ScopeId scope);
        ScopeId    splice_scope(Tree& tree, NodeId n, ScopeId scope);
        void       associated_namespaces(
            TypeId             type,
            std::set<TypeId>&  visited,
            std::set<ScopeId>& result
        );
        void augment_adl(
            Lookup&               ordinary,
            std::string_view      name,
            ByteOffset            point,
            std::span<Expr const> args
        );

        [[nodiscard]] SymbolId unique_syntax(
            Tree&   tree,
            NodeId  n,
            ScopeId scope
        )
        {
            auto r = lookup_syntax(tree, n, scope);
            if (r.status != Status::Valid)
            {
                if (r.status == Status::Invalid)
                {
                    auto txt = std::string(tree.text(n));
                    fail_diag(
                        Error::Type,
                        static_cast<std::uint32_t>(
                            diagnostics::ErrorCode::
                                NameLookupDependentLookupFailure
                        ),
                        txt.empty() ? std::string("<qualified-name>") : txt,
                        to_diag_span(tree, n)
                    );
                }
                require(r.status);
            }
            if (r.symbols.size() != 1)
            {
                if (!r.symbols.empty()
                    && scopes_.get(r.symbols.front()).name == "_")
                {
                    fail(
                        Error::Ambiguous,
                        "ambiguous reference to placeholder '_'"
                    );
                }
                fail(Error::Unsupported, "overloaded name needs context");
            }
            return r.symbols.front();
        }

        [[nodiscard]] NodeId unwrap_decl(Tree& tree, NodeId n);
        [[nodiscard]] TypeId type_id(Tree& tree, NodeId n, ScopeId scope);
        [[nodiscard]] templates::Argument value_argument(
            Tree&   tree,
            NodeId  n,
            ScopeId scope
        );

        Reflection nttp_reflection(templates::Argument a)
        {
            if (a.kind != templates::ArgKind::Meta
                || a.type != types_.meta_info()
                || a.meta.owner != reflection_owner_ || !a.meta.slot
                || a.meta.slot > reflection_values_.size() || a.entity
                || a.value != Integer{})
            {
                fail(Error::Type, "invalid reflection template argument");
            }
            return reflection_values_[a.meta.slot - 1];
        }

        SymbolId bind_reflection_nttp(
            ScopeId             scope,
            std::string         name,
            NodeId              syntax,
            FileId              file,
            std::uint64_t       point,
            templates::Argument a
        );
        TypeId materialize_record_instance(
            templates::InstanceId                instance,
            RecordTemplate const&                plan,
            std::span<templates::Argument const> results,
            NodeId                               origin,
            SymbolId                             primary   = {},
            std::vector<templates::Argument>     orig_args = {}
        );
        // Structural partial ordering for fixed-arity type argument lists.
        // Keep a single substitution environment across all positions,
        // including repeated parameters. Failed matches never mutate the
        // caller's state.
        [[nodiscard]] std::optional<std::vector<templates::Argument>>
        match_record_pattern(
            RecordSpecialization const& pattern,
            std::span<TypeId const>     actual
        );

        [[nodiscard]] bool more_specialized(
            RecordSpecialization const& a,
            RecordSpecialization const& b
        )
        {
            return bool(match_record_pattern(b, a.patterns))
                   && !match_record_pattern(a, b.patterns);
        }

        [[nodiscard]] std::
            pair<RecordSpecialization const*, std::vector<templates::Argument>>
             choose_record_specialization(
                 RecordFamily const&     f,
                 std::span<TypeId const> args
             );
        void register_record_specialization(
            SymbolId             primary,
            RecordSpecialization candidate
        );

        void reject_unlowered_expansion(Tree& tree, NodeId list)
        {
            while (list)
            {
                Depth guard(*this);
                for (auto c : tree.kids(list))
                {
                    c = tree.unwrap_optional(c);
                    if (c && tree.get(c).leaf()
                        && tree.get(c).token == Token::Ellipsis)
                    {
                        fail(
                            Error::Unsupported,
                            "template argument pack expansion is not lowered"
                        );
                    }
                }
                list = tree.direct(list, "template-argument-list");
            }
        }

        [[nodiscard]] SymbolId type_template_symbol(
            Tree&   tree,
            NodeId  id,
            ScopeId scope,
            NodeId  qualifier = {}
        );
        [[nodiscard]] TypeId instantiate_type(
            Tree&    tree,
            NodeId   n,
            ScopeId  scope,
            NodeId   qualifier = {},
            SymbolId reflected = {}
        );
        [[nodiscard]] TypeId instantiate_type_arguments(
            SymbolId                         sym,
            std::vector<templates::Argument> args
        );
        [[nodiscard]] std::vector<AstTemplateParam> parse_ast_template_params(
            Tree&  tree,
            NodeId head
        );
        void register_ast_template(
            Tree&   tree,
            NodeId  n,
            ScopeId scope,
            bool    explicit_specialization
        );
        [[nodiscard]] TypeId instantiate_ast_class(
            SymbolId                         sym,
            std::vector<templates::Argument> args
        );
        [[nodiscard]] TypeId instantiate_ast_alias(
            SymbolId                         sym,
            std::vector<templates::Argument> args
        );
        [[nodiscard]] std::optional<
            std::vector<std::vector<templates::Argument>>>
        match_ast_class_spec(
            AstClassSpec const&                  spec,
            std::span<templates::Argument const> actual,
            bool                                 check_requires = true
        );

        [[nodiscard]] std::span<templates::Argument const> active_pack(
            Tree&   tree,
            NodeId  token,
            ScopeId scope
        )
        {
            auto id = single_name(tree, token, scope);
            auto it = active_packs_.find(id);
            if (it == active_packs_.end())
            {
                fail(
                    Error::Type,
                    "name does not denote an active parameter pack"
                );
            }
            return it->second;
        }

        [[nodiscard]] std::optional<SymbolId> direct_pack_symbol(
            Tree&   tree,
            NodeId  n,
            ScopeId scope
        );

        [[nodiscard]] std::size_t pack_size(SymbolId id)
        {
            if (auto it = runtime_packs_.find(id); it != runtime_packs_.end())
            {
                return it->second.types.size();
            }
            if (auto it = global_packs_.find(id); it != global_packs_.end())
            {
                return it->second.elements.size();
            }
            return active_packs_.at(id).size();
        }

        [[nodiscard]] EvalExpr global_subobject_expr(
            Builder&               b,
            GlobalSubobject const& gs,
            SymbolId               sym
        );
        [[nodiscard]] EvalExpr pack_element(
            SymbolId    id,
            std::size_t i,
            Builder&    b
        );
        [[nodiscard]] EvalExpr value_pack_index(
            Tree&    tree,
            NodeId   n,
            ScopeId  scope,
            Builder& b
        );

        [[nodiscard]] TypeId size_type()
        {
            auto t = types_.target();
            return types_.builtin(
                t.pointer_bits == t.int_bits    ? Builtin::UInt
                : t.pointer_bits == t.long_bits ? Builtin::ULong
                                                : Builtin::ULongLong
            );
        }

        [[nodiscard]] std::pair<NodeId, NodeId> pack_index_parts(
            Tree&  tree,
            NodeId n
        )
        {
            auto k = tree.kids(n);
            if (k.size() != 5 || tree.spelling(k[1]) != "..."
                || tree.spelling(k[2]) != "[" || tree.spelling(k[4]) != "]")
            {
                fail(Error::Conflict, "pack index syntax");
            }
            auto tok =
                tree.get(k[0]).leaf() ? k[0] : tree.simple_identifier(k[0]);
            return {tok, k[3]};
        }

        [[nodiscard]] templates::Argument indexed_pack(
            Tree&   tree,
            NodeId  n,
            ScopeId scope
        )
        {
            auto [token, index] = pack_index_parts(tree, n);
            auto pack           = active_pack(tree, token, scope);
            auto i              = constant_expression(tree, index, scope);
            if (i.negative() || i.bits >= pack.size())
            {
                fail(Error::Substitution, "pack index out of bounds");
            }
            return pack[std::size_t(i.bits)];
        }

        TypeId             decltype_type(Tree& tree, NodeId n, ScopeId scope);
        [[nodiscard]] Spec specifiers(
            Tree&   tree,
            NodeId  n,
            ScopeId scope,
            bool    member_virtual = false
        );
        [[nodiscard]] std::string literal_operator_name(
            Tree&  tree,
            NodeId node
        );
        [[nodiscard]] Decl declarator(
            Tree&   tree,
            NodeId  n,
            TypeId  base,
            ScopeId scope,
            bool    auto_return       = false,
            bool    infer_array_bound = false,
            bool    allow_defaults    = false
        );

        bool substituted_type_name(Tree& tree, NodeId type, ScopeId scope)
        {
            if (!type)
            {
                return false;
            }
            auto ts = tree.tokens(type, 4096);
            if (ts.size() != 1 || tree.get(ts[0]).token != Token::Identifier)
            {
                return false;
            }
            auto id = single_name(tree, ts[0], scope);
            return scopes_.get(id).kind == NameKind::Type
                   && std::ranges::any_of(
                       bound_types_,
                       [id](SymbolId bound)
                       {
                           return bound == id;
                       }
                   );
        }

        bool requirement_dependent(EvalExpr const& x) const
        {
            return constraint_depth_ && x.symbol
                   && std::ranges::any_of(
                       requirement_values_,
                       [&](SymbolId value)
                       {
                           return value == x.symbol;
                       }
                   );
        }

        void require_binary(
            RuleResult const& r,
            EvalExpr const&   x,
            EvalExpr const&   y
        )
        {
            if (r.status == Status::Invalid
                && (requirement_dependent(x) || requirement_dependent(y)))
            {
                fail(
                    Error::Substitution,
                    "substituted requirement operands reject built-in operator"
                );
            }
            require(r.status, r.error);
        }

        [[nodiscard]] std::uint32_t value_reg(Builder& b, EvalExpr const& x);
        void store_lvalue(Builder& b, EvalExpr const& x, std::uint32_t r);

        [[nodiscard]] unsigned float_width(TypeId type) const
        {
            auto t      = types_.get(type).builtin;
            auto target = types_.target();
            if (t == Builtin::Float && target.float_size == 4)
            {
                return 32;
            }
            if (t == Builtin::Double && target.double_size == 8)
            {
                return 64;
            }
            if (t == Builtin::LongDouble
                && (target.long_double_size == 8
                    || target.long_double_size == 12
                    || target.long_double_size == 16))
            {
                return 64;
            }
            fail(
                Error::Unsupported,
                "target floating format outside binary32/binary64 subset"
            );
        }

        [[nodiscard]] std::uint32_t zero_value(Builder& b, TypeId type)
        {
            if (auto f = types_.representation(type))
            {
                return b.integer(Integer::make(f->format, 0));
            }
            if (types_.floating(type))
            {
                return b.floating(Floating{std::uint8_t(float_width(type)), 0});
            }
            if (types_.get(type).kind == TypeKind::Pointer)
            {
                auto r = b.reg();
                b.emit({.op = vm::Op::Null, .dst = r});
                return r;
            }
            if (types_.get(type).kind == TypeKind::MetaInfo)
            {
                auto m = intern_reflection({ReflectKind::GlobalScope});
                auto r = b.reg();
                b.emit(
                    {.op        = vm::Op::MetaConst,
                     .dst       = r,
                     .aux       = m.slot,
                     .immediate = m.owner}
                );
                return r;
            }
            fail(Error::Unsupported, "no scalar zero representation");
        }

        [[nodiscard]] EvalExpr floating_literal(
            std::string_view spelling,
            Builder&         b
        );

        struct FullExpression
        {
            Session&    session;
            Builder&    builder;
            std::size_t mark;
            bool        old, dummy, active = true;

            FullExpression(Session& s, Builder& b)
                : session(s)
                , builder(b)
                , mark(b.temporaries.size())
                , old(b.temporary_context)
                , dummy(b.object_scopes.empty())
            {
                if (dummy)
                {
                    b.object_scopes.emplace_back();
                }
                b.temporary_context = true;
            }

            void restore()
            {
                builder.temporaries.resize(mark);
                builder.temporary_context = old;
                if (dummy)
                {
                    builder.object_scopes.pop_back();
                }
                active = false;
            }

            ~FullExpression()
            {
                if (active)
                {
                    restore();
                }
            }

            void finish()
            {
                if (!active)
                {
                    fail(Error::Conflict, "full expression already closed");
                }
                for (auto i = builder.temporaries.size(); i > mark; --i)
                {
                    if (builder.temporaries[i - 1] != vm::invalid)
                    {
                        session.destroy_projection(
                            builder,
                            builder.temporaries[i - 1]
                        );
                    }
                }
                restore();
            }
        };

        struct NoTemporary
        {
            Builder& b;
            bool     old;

            explicit NoTemporary(Builder& x)
                : b(x)
                , old(x.temporary_context)
            {
                b.temporary_context = false;
            }

            ~NoTemporary()
            {
                b.temporary_context = old;
            }
        };

        std::uint32_t temporary_object(Builder& b, TypeId type)
        {
            auto id = allocate_object(b, type);
            if (!b.temporary_context && !b.object_scopes.empty())
            {
                b.object_scopes.back().emplace_back(id, true);
            }
            return id;
        }

        void extend_temporary(Builder& b, std::uint32_t root)
        {
            if (root == vm::invalid)
            {
                return;
            }
            auto it = std::ranges::find(b.temporaries, root);
            if (it == b.temporaries.end() || b.object_scopes.empty())
            {
                fail(Error::Conflict, "invalid lifetime extension");
            }
            *it = vm::invalid;
            b.object_scopes.back().emplace_back(root, true);
        }

        // A converting constructor is ranked using only standard conversions
        // for its argument. No chaining of user-defined conversions is allowed.
        struct CtorSelection
        {
            Status               status = Status::Invalid;
            SpecialMember const* member = nullptr;
            Error                error  = Error::NoCandidate;
        };

        CtorSelection implicit_constructor(Expr x, TypeId destination);

        struct ConversionFunction
        {
            Status        status = Status::Invalid;
            Method const* method = nullptr;
            Conversion    standard;
            Error         error = Error::NoCandidate;
        };

        ConversionFunction select_conversion_function(
            Expr   x,
            TypeId to,
            bool   explicit_ok = false
        );

        EvalExpr call_conversion_function(
            Builder&        b,
            EvalExpr const& x,
            TypeId          to,
            bool            explicit_ok = false
        )
        {
            auto c = select_conversion_function(x.expr, to, explicit_ok);
            require(c.status, c.error);
            MethodSet set{types_.unqualify(x.expr.type), {c.method}};
            return invoke_method(b, x, set, {});
        }

        Conversion    conversion_sequence(Expr x, TypeId to);
        std::uint32_t adjust_base(
            Builder&      b,
            std::uint32_t address,
            TypeId        derived,
            TypeId        base,
            bool          nullable
        );
        // Project a source object to a unique accessible base. Keep physical
        // subobject identity; never reinterpret a record's register as a
        // scalar.
        std::uint32_t record_source(Builder& b, EvalExpr const& x, TypeId to);
        std::uint32_t materialize_converting_record(
            Builder&        b,
            EvalExpr const& x,
            TypeId          to
        );
        [[nodiscard]] std::uint32_t bound_argument(
            Builder&        b,
            EvalExpr const& x,
            TypeId          to
        );
        [[nodiscard]] std::uint32_t converted(
            Builder&        b,
            EvalExpr const& x,
            TypeId          to,
            bool            explicit_ok = false
        );

        [[nodiscard]] std::uint32_t arithmetic_cast(
            Builder&        b,
            EvalExpr const& x,
            TypeId          to
        )
        {
            if (types_.floating(to))
            {
                (void)float_width(to);
            }
            if (x.expr.type == to)
            {
                auto r = value_reg(b, x);
                if (r != vm::invalid)
                {
                    return r;
                }
            }
            return converted(b, x, to);
        }

        using SubobjectPath = std::vector<std::uint32_t>;

        struct SubobjectIdentity
        {
            TypeId        anchor{};
            SubobjectPath suffix;
            friend auto   operator<=>(
                SubobjectIdentity const&,
                SubobjectIdentity const&
            ) = default;
        };

        SubobjectIdentity subobject_identity(
            TypeId                         root,
            std::span<std::uint32_t const> path
        )
        {
            SubobjectIdentity id;
            for (auto slot : path)
            {
                auto* r = types_.record(root);
                if (!r || slot >= r->bases.size())
                {
                    fail(Error::Conflict, "invalid base identity path");
                }
                auto& edge = r->bases[slot];
                root       = edge.type;
                if (edge.is_virtual)
                {
                    id.anchor = root;
                    id.suffix.clear();
                }
                else
                {
                    id.suffix.push_back(slot);
                }
            }
            return id;
        }

        TypeId base_at(TypeId root, std::span<std::uint32_t const> path)
        {
            for (auto slot : path)
            {
                auto* r = types_.record(root);
                if (!r || slot >= r->bases.size())
                {
                    fail(Error::Conflict, "invalid base type path");
                }
                root = r->bases[slot].type;
            }
            return types_.unqualify(root);
        }

        struct MemberLookup
        {
            RecordMember const*      member = nullptr;
            std::vector<std::size_t> path;
            bool                     accessible = true;
            bool                     method     = false;
        };

        [[nodiscard]] bool member_access_context(
            Builder& b,
            TypeId   owner,
            Access   member_access        = Access::Private,
            bool     is_base_subobject_op = false,
            TypeId   object_receiver_type = {}
        );
        [[nodiscard]] MemberLookup find_member(
            TypeId           type,
            std::string_view name
        );
        MemberLookup virtual_member_lookup(TypeId root, std::string_view name);

        [[nodiscard]] bool supported_lref(TypeId type)
        {
            auto& r = types_.get(type);
            if (r.kind != TypeKind::LReference)
            {
                return false;
            }
            auto& e = types_.get(r.element);
            return (types_.arithmetic(r.element) || e.kind == TypeKind::Pointer
                    || e.kind == TypeKind::Record || e.kind == TypeKind::Enum)
                   && !contains(e.cv, CV::Volatile);
        }

        [[nodiscard]] std::uint32_t reference_address(
            EvalExpr const& x,
            TypeId          type
        );
        [[nodiscard]] EvalExpr object_expr(
            Builder&      b,
            std::uint32_t id,
            TypeId        type,
            Category      category = Category::LValue
        );
        bool local_member_shadow(
            Builder&         b,
            ScopeId          scope,
            std::string_view name,
            ByteOffset       point
        );
        [[nodiscard]] EvalExpr name_expression(
            Tree&    tree,
            NodeId   n,
            ScopeId  scope,
            Builder& b
        );
        [[nodiscard]] EvalExpr symbol_expression(SymbolId sym, Builder& b);
        [[nodiscard]] SymbolId resolve_overload_address(
            std::uint32_t ov_id,
            TypeId        target_type
        );
        [[nodiscard]] EvalExpr fold_expression(
            Tree&    tree,
            NodeId   n,
            ScopeId  scope,
            Builder& b
        );
        [[nodiscard]] std::vector<EvalExpr> expand_pack_argument(
            Tree&    tree,
            NodeId   pattern_node,
            ScopeId  scope,
            Builder& b
        );
        [[nodiscard]] std::vector<templates::Argument> deduce_ast_template_args(
            AstFunctionTemplate const&           t,
            std::span<Expr const>                values,
            std::span<templates::Argument const> explicit_args
        );
        [[nodiscard]] std::optional<std::size_t> instantiate_member_template(
            TypeId                               owner,
            SymbolId                             primary,
            std::span<Expr const>                values,
            std::span<templates::Argument const> explicit_args
        );
        // Build a literal in evaluation-static storage. No per-frame lifetime
        // and no temporary-object cleanup; VM protects the cells against
        // writes.
        [[nodiscard]] std::uint32_t static_string(
            Builder&         b,
            Builtin          element,
            std::string_view bytes
        );
        [[nodiscard]] EvalExpr cooked_literal(
            Tree&    tree,
            NodeId   n,
            ScopeId  scope,
            Builder& b
        );
        [[nodiscard]] EvalExpr expression(
            Tree&    tree,
            NodeId   n,
            ScopeId  scope,
            Builder& b
        );

        static bool is_binary_level(std::string_view s)
        {
            constexpr std::string_view names[] = {
                "expression",
                "assignment-expression",
                "logical-or-expression",
                "logical-and-expression",
                "inclusive-or-expression",
                "exclusive-or-expression",
                "and-expression",
                "equality-expression",
                "relational-expression",
                "compare-expression",
                "shift-expression",
                "additive-expression",
                "multiplicative-expression",
                "pm-expression"
            };
            return std::ranges::find(names, s) != std::end(names);
        }

        static bool transparent_expression(std::string_view s)
        {
            return is_binary_level(s) || s == "constant-expression"
                   || s == "conditional-expression" || s == "cast-expression"
                   || s == "unary-expression" || s == "postfix-expression"
                   || s == "primary-expression" || s == "literal"
                   || s == "integer-literal" || s == "floating-point-literal"
                   || s == "floating-literal" || s == "character-literal"
                   || s == "boolean-literal" || s == "pointer-literal"
                   || s == "user-defined-literal"
                   || s == "user-defined-integer-literal"
                   || s == "user-defined-character-literal"
                   || s == "user-defined-string-literal"
                   || s == "user-defined-floating-point-literal"
                   || s == "initializer-clause"
                   || s == "expr-or-braced-init-list" || s == "condition"
                   || s == "constraint-expression" || s == "initializer-list"
                   || s == "expression-list";
        }

        // Constraint normalization sees parentheses and logical connectives,
        // not the grammar's precedence wrappers. Other expressions are atomic.
        [[nodiscard]] NodeId constraint_core(Tree& tree, NodeId n);
        [[nodiscard]] bool   satisfies_constraint(
            Tree&   tree,
            NodeId  original,
            ScopeId scope
        );
        bool builtin_noexcept(Tree& tree, NodeId n);
        bool requires_expression(Tree& tree, NodeId n, ScopeId scope);
        void check_independent_constraint(
            Tree&                        tree,
            NodeId                       n,
            ScopeId                      scope,
            std::set<std::string> const& parameters
        );
        void fill_variable_defaults(
            VariableTemplate const&           v,
            std::vector<templates::Argument>& args
        );
        [[nodiscard]] std::pair<TypeId, vm::Value> evaluate_variable_template(
            SymbolId                         sym,
            std::vector<templates::Argument> args
        );
        [[nodiscard]] EvalExpr instantiate_ast_variable(
            SymbolId                         sym,
            std::vector<templates::Argument> args,
            Builder&                         b
        );
        [[nodiscard]] bool evaluate_concept(
            SymbolId                         sym,
            std::vector<templates::Argument> args
        );
        [[nodiscard]] bool evaluate_type_trait(
            std::string_view        trait,
            std::span<TypeId const> args
        );
        bool unary_overload_pattern(FunctionTemplate const& t);

        std::uint32_t add_constraint(
            std::vector<ConstraintNode>& nodes,
            ConstraintNode               n
        )
        {
            if (nodes.size() >= opt_.max_region_nodes
                || nodes.size() >= std::numeric_limits<std::uint32_t>::max())
            {
                fail(Error::Budget, "constraint DAG budget");
            }
            nodes.push_back(n);
            return std::uint32_t(nodes.size() - 1);
        }

        std::uint32_t normalize_constraint(
            Tree&                        tree,
            NodeId                       n,
            ScopeId                      scope,
            std::string_view             param,
            std::vector<ConstraintNode>& nodes
        );
        std::optional<std::uint32_t> normalize_associated(
            FunctionTemplate const&      t,
            std::vector<ConstraintNode>& nodes
        );
        bool     probe_unary_candidate(SymbolId primary, TypeId arg);
        SymbolId select_constrained_overload(
            std::span<SymbolId const>            set,
            std::span<Expr const>                args,
            std::span<templates::Argument const> explicit_args
        );
        [[nodiscard]] bool has_template_slot(
            FunctionTemplate const& t,
            TypeId                  id,
            std::size_t             explicit_count = 0
        );
        void deduce_function_parameter(
            FunctionTemplate const&                       t,
            TypeId                                        pattern,
            TypeId                                        actual,
            std::span<std::optional<templates::Argument>> args,
            std::size_t                                   explicit_count
        );
        [[nodiscard]] std::vector<templates::Argument>
        explicit_template_arguments(Tree& tree, NodeId n, ScopeId scope);
        [[nodiscard]] SymbolId instantiate_function(
            SymbolId                         primary,
            std::span<Expr const>            values,
            std::vector<templates::Argument> explicit_args
        );
        [[nodiscard]] std::vector<std::pair<NodeId, bool>> argument_items(
            Tree&            tree,
            NodeId           list,
            std::string_view list_kind,
            std::string_view item_kind
        );

        struct MethodSet
        {
            TypeId                     owner;
            std::vector<Method const*> methods;
            bool accessible = true, qualified = false, data = false;
        };

        MethodSet method_set(TypeId object, std::string_view name);

        bool has_method(TypeId type, std::string_view name)
        {
            return (types_.record(type) || ensure_complete_record(type))
                   && !method_set(type, name).methods.empty();
        }

        // An ambiguous member name is still not a type-name. The committed
        // semantic lookup will reject it; speculative evidence must not throw.
        bool method_name_evidence(TypeId type, std::string_view name)
        {
            try
            {
                return has_method(type, name);
            }
            catch (Failure const& e)
            {
                return e.code() == Error::Ambiguous;
            }
        }

        EvalExpr method_receiver(
            Tree&    tree,
            NodeId   n,
            ScopeId  scope,
            Builder& b
        );
        [[nodiscard]] bool try_nonmember_binary(
            Builder&         b,
            ScopeId          scope,
            ByteOffset       point,
            std::string_view spelling,
            EvalExpr const&  lhs,
            EvalExpr const&  rhs,
            EvalExpr&        out,
            bool             allow_ne_fallback = true
        );
        [[nodiscard]] bool try_expand_interpolated_string(
            Tree&                  tree,
            NodeId                 arg_node,
            ScopeId                scope,
            Builder&               b,
            std::string&           fmt_out,
            std::vector<EvalExpr>& extra_vals
        );
        [[nodiscard]] std::optional<EvalExpr> invoke_format_string(
            std::string_view      fmt_str,
            std::vector<EvalExpr> extra_vals,
            ScopeId               scope,
            Builder&              b,
            ByteOffset            point
        );

        TypeId method_object_parameter(
            Method const& m,
            TypeId        owner,
            Category      cat
        )
        {
            auto t = types_.qualify(owner, m.cv);
            return types_.ref(
                t,
                m.ref == '&' || (m.ref == 0 && cat == Category::LValue)
            );
        }

        EvalExpr invoke_method(
            Builder&                       b,
            EvalExpr const&                receiver,
            MethodSet const&               set,
            std::span<EvalExpr const>      values,
            std::span<std::uint32_t const> ends           = {},
            std::span<std::size_t const>   temporary_ends = {}
        );
        MethodSet qualified_method_set(
            Tree&   tree,
            NodeId  name,
            ScopeId scope,
            TypeId  receiver
        );
        EvalExpr method_call_args(
            Tree&            tree,
            NodeId           n,
            ScopeId          scope,
            Builder&         b,
            EvalExpr         receiver,
            MethodSet const& set
        );
        // Directly invoked lambda: capture values/address identities are hidden
        // parameters of a fresh VM frame. Capture initialization precedes call
        // arguments; the frame owns copies but never owns referenced objects.
        // Escaping/stored closure objects still require distinct object
        // lowering.
        [[nodiscard]] EvalExpr sequenced_root_expression(
            Tree&    tree,
            NodeId   n,
            ScopeId  scope,
            Builder& b
        );
        [[nodiscard]] EvalExpr lambda_value(
            Tree&    tree,
            NodeId   lambda,
            ScopeId  scope,
            Builder& caller
        );
        std::uint32_t compile_closure_call(
            ClosureInfo const&      ci,
            std::span<TypeId const> arg_types,
            TypeId&                 out_ret,
            std::vector<TypeId>&    out_params
        );
        [[nodiscard]] EvalExpr invoke_closure(
            Tree&           tree,
            NodeId          call_node,
            EvalExpr const& receiver,
            ScopeId         scope,
            Builder&        caller
        );
        [[nodiscard]] EvalExpr lambda_call(
            Tree&    tree,
            NodeId   lambda,
            NodeId   call_node,
            ScopeId  scope,
            Builder& caller
        );
        [[nodiscard]] EvalExpr call(
            Tree&    tree,
            NodeId   n,
            ScopeId  scope,
            Builder& b
        );

        [[nodiscard]] vm::Evaluation evaluate(Builder b, std::uint32_t reg)
        {
            if (reg == vm::invalid)
            {
                fail(Error::Unsupported, "constant expression lacks register");
            }
            for (std::size_t idx = 0; idx < b.code.size(); ++idx)
            {
                if (b.code[idx].op == vm::Op::Branch && b.code[idx].aux == 0)
                {
                    auto next_pc = std::uint32_t(idx + 1);
                    if (b.code[idx].b == 0)
                    {
                        b.code[idx].b = next_pc;
                    }
                    b.code[idx].aux = next_pc;
                }
            }
            b.emit({.op = vm::Op::Return, .a = reg});
            return evaluate_program(std::move(b));
        }

        [[nodiscard]] vm::Evaluation evaluate_program(Builder b);
        [[nodiscard]] Integer        constant_expression(
            Tree&   tree,
            NodeId  n,
            ScopeId scope,
            bool    contextual = false
        );

        struct Init
        {
            NodeId expression{};
            bool   list = false, paren = false, copy = false, pack_expand = false;
        };

        [[nodiscard]] std::pair<TypeId, Init> conversion_initializer(
            Tree&   tree,
            NodeId  n,
            ScopeId scope
        );
        [[nodiscard]] EvalExpr eval_type_conversion(
            Tree&    tree,
            TypeId   type,
            Init     init,
            ScopeId  scope,
            Builder& b
        );
        [[nodiscard]] EvalExpr type_conversion(
            Tree&    tree,
            NodeId   n,
            ScopeId  scope,
            Builder& b
        );
        EvalExpr new_integral_expression(
            Tree&    tree,
            NodeId   n,
            ScopeId  scope,
            Builder& b
        );
        [[nodiscard]] Init initializer_expression(
            Tree&  tree,
            NodeId n,
            bool   record = false
        );
        [[nodiscard]] std::vector<NodeId> list_elements(Tree& tree, NodeId n);
        void                              check_narrowing(
            Tree&   tree,
            NodeId  expr,
            ScopeId scope,
            TypeId  from,
            TypeId  to
        );

        struct StringData
        {
            Builtin     element;
            std::string bytes;
        };

        [[nodiscard]] NodeId direct_string(Tree& tree, NodeId n)
        {
            while (n)
            {
                auto s = tree.get(n).symbol;
                if (s == "string-literal")
                {
                    return n;
                }
                auto k = tree.kids(n);
                if (s == "primary-expression" && k.size() == 3
                    && tree.spelling(k[0]) == "(" && tree.spelling(k[2]) == ")")
                {
                    n = k[1];
                    continue;
                }
                if (!transparent_expression(s) || k.size() != 1)
                {
                    return {};
                }
                n = k.front();
            }
            return {};
        }

        [[nodiscard]] StringData string_data(
            Tree&  tree,
            NodeId n,
            bool   unevaluated = false
        );
        void local_array(
            Tree&       tree,
            NodeId      syntax,
            Decl const& dec,
            Spec        spec,
            TypeId      type,
            SymbolId    symbol,
            Init        init,
            ScopeId     scope,
            Builder&    b
        );

        // Each non-record leaf is an independent VM object. This deliberately
        // preserves subobject pointer provenance instead of flattening a class
        // to a byte array that could permit cross-member pointer arithmetic.
        void mark_lifetime(Builder& b, std::uint32_t id)
        {
            auto& o = b.objects.at(id);
            if (o.owned)
            {
                b.emit({.op = vm::Op::MarkLifetime, .a = o.address});
            }
        }

        struct VirtualAllocation
        {
            std::uint32_t                   root = vm::invalid;
            std::map<TypeId, std::uint32_t> shared;

            struct Link
            {
                std::uint32_t parent, target, slot;
            };

            std::vector<Link> links;
        };

        std::uint32_t allocate_object(
            Builder&           b,
            TypeId             type,
            bool               base_subobject = false,
            VirtualAllocation* graph          = nullptr,
            bool               canonical      = false
        );

        [[nodiscard]] std::uint32_t element_stride(TypeId elem)
        {
            elem = types_.unqualify(elem);
            if (types_.is_void(elem))
            {
                return 0;
            }
            try
            {
                auto sz = object_layout(types_, elem, 4096, true).size;
                return sz <= 0xffffffffu ? std::uint32_t(sz) : 0u;
            }
            catch (...)
            {
                return 0;
            }
        }

        [[nodiscard]] std::uint32_t element_address(
            Builder&      b,
            std::uint32_t ptr,
            std::uint64_t i,
            std::uint32_t stride = 0
        )
        {
            if (!i)
            {
                return ptr;
            }
            return b.binary(
                vm::Op::Offset,
                ptr,
                b.integer(Integer::make({64, false, false}, i)),
                stride
            );
        }

        // Materialize compile-time projection metadata from a run-time root
        // pointer. No scalar load is needed to access a child identity.
        std::uint32_t project_object(
            Builder&      b,
            TypeId        type,
            std::uint32_t address
        );

        void initialize_leaf(Builder& b, std::uint32_t id, EvalExpr x)
        {
            auto& o = b.objects.at(id);
            if (!types_.arithmetic(o.type)
                && types_.get(o.type).kind != TypeKind::Pointer
                && types_.get(o.type).kind != TypeKind::Enum
                && types_.get(o.type).builtin != Builtin::Nullptr
                && types_.get(o.type).kind != TypeKind::MetaInfo)
            {
                fail(Error::Conflict, "invalid leaf initializer");
            }
            auto r = converted(b, x, o.type);
            b.emit({.op = vm::Op::Store, .a = o.address, .b = r});
            mark_lifetime(b, id);
        }

        void fill_array(
            Builder&      b,
            std::uint32_t dst,
            std::uint32_t src,
            std::uint64_t first,
            std::uint64_t count,
            TypeId        type
        );
        void copy_object(Builder& b, std::uint32_t to, std::uint32_t from);
        // With user-defined assignment operators still excluded by the source
        // adapter, these are the supported implicit memberwise assignments.
        void validate_record_assignment(TypeId t);

        [[nodiscard]] Init clause_init(Tree& tree, NodeId n)
        {
            if (!n)
            {
                return {};
            }
            if (tree.get(n).symbol == "braced-init-list")
            {
                return {n, true};
            }
            if (auto braces = tree.direct(n, "braced-init-list"))
            {
                return {braces, true};
            }
            return {n, false};
        }

        void arm_destructor(
            Builder&      b,
            std::uint32_t id,
            bool          borrowed = false
        );
        void copy_initialize_aggregate(
            Builder&      b,
            std::uint32_t to,
            std::uint32_t from,
            bool          root = true
        );

        void initialize_object(
            Tree&         tree,
            std::uint32_t id,
            Init          init,
            ScopeId       scope,
            Builder&      b,
            bool          zero      = false,
            bool          narrowing = false
        )
        {
            initialize_object_impl(tree, id, init, scope, b, zero, narrowing);
            if (types_.record(b.objects.at(id).type))
            {
                arm_destructor(b, id);
            }
            else
            {
                mark_lifetime(b, id);
            }
        }

        // A value record can be folded without storing VM addresses in runtime code.
        [[nodiscard]] bool foldable_record(TypeId type) const;
        [[nodiscard]] std::vector<Integer> record_constants(
            Builder& probe, std::uint32_t object, FullExpression& full);
        void store_constants(Builder& b, std::uint32_t object,
                             std::span<Integer const> values);

        void initialize_object_impl(
            Tree&         tree,
            std::uint32_t id,
            Init          init,
            ScopeId       scope,
            Builder&      b,
            bool          zero      = false,
            bool          narrowing = false
        );

        std::uint32_t hidden_call(
            Builder&                       b,
            std::uint32_t                  function,
            std::span<std::uint32_t const> args
        )
        {
            auto first = b.reg();
            for (std::size_t i = 1; i < args.size(); ++i)
            {
                (void)b.reg();
            }
            for (std::size_t i = 0; i < args.size(); ++i)
            {
                b.move(first + std::uint32_t(i), args[i]);
            }
            auto dst = b.reg();
            b.emit(
                {.op = vm::Op::Call, .dst = dst, .a = first, .aux = function}
            );
            b.calls = true;
            return dst;
        }

        std::vector<std::uint32_t> member_addresses(
            Builder&      b,
            std::uint32_t id
        )
        {
            std::vector<std::uint32_t> args{b.objects.at(id).address};
            if (auto* r = types_.record(b.objects.at(id).type);
                r && r->is_union)
            {
                return args;
            }
            for (auto child : b.objects.at(id).children)
            {
                auto address = b.objects.at(child).address;
                if (address == vm::invalid)
                {
                    fail(
                        Error::Unsupported,
                        "special member on compound subobject"
                    );
                }
                args.push_back(address);
            }
            return args;
        }

        std::vector<std::uint32_t> ctor_addresses(Builder& b, std::uint32_t id)
        {
            auto args = member_addresses(b, id);
            if (auto* r = types_.record(b.objects.at(id).type);
                r && !r->is_union && !r->virtual_bases.empty())
            {
                auto fmt =
                    types_.integral(types_.builtin(Builtin::Int))->format;
                args.push_back(b.integer(
                    Integer::make(
                        fmt,
                        b.objects.at(id).is_base_subobject ? 0u : 1u
                    )
                ));
            }
            return args;
        }

        void copy_or_move_record(
            Builder&                b,
            std::uint32_t           id,
            EvalExpr const&         source,
            RecordOperations const& ops,
            Init                    init
        );
        std::uint32_t construct_record(
            Tree&         tree,
            std::uint32_t id,
            Init          init,
            ScopeId       scope,
            Builder&      b,
            bool          delegating = false
        );
        void destroy_projection_impl(
            Builder&      b,
            std::uint32_t id,
            bool          lifetime,
            bool          base_subobject = false
        );
        void destroy_projection(Builder& b, std::uint32_t id);
        void destroy_heap_projection(Builder& b, std::uint32_t id);
        [[nodiscard]] bool record_needs_destructor(TypeId type);

        void cleanup_one(Builder& b, Builder::Cleanup c)
        {
            if (c.record)
            {
                destroy_projection(b, c.id);
            }
            else
            {
                b.emit({.op = vm::Op::EndLifetime, .a = c.id});
            }
        }

        [[nodiscard]] bool member_has_default(NodeId syntax) const
        {
            return default_members_.contains(syntax)
                   || default_float_members_.contains(syntax)
                   || default_expr_members_.contains(syntax)
                   || zero_default_members_.contains(syntax);
        }

        [[nodiscard]] bool record_has_default(TypeId type)
        {
            Depth guard(*this);
            if (auto r = types_.record(type))
            {
                for (auto& b : r->bases)
                {
                    if (record_has_default(b.type))
                    {
                        return true;
                    }
                }
                for (auto& m : r->members)
                {
                    if (member_has_default(m.syntax))
                    {
                        return true;
                    }
                    auto t = m.type;
                    while (types_.get(t).kind == TypeKind::Array)
                    {
                        t = types_.get(t).element;
                    }
                    if (record_has_default(t))
                    {
                        return true;
                    }
                }
            }
            return false;
        }

        [[nodiscard]] bool const_default_constructible(TypeId type)
        {
            Depth guard(*this);
            while (types_.get(type).kind == TypeKind::Array)
            {
                type = types_.get(type).element;
            }
            (void)ensure_complete_record(type);
            auto* r = types_.record(type);
            if (!r)
            {
                return false;
            }
            if (r->traits.user_constructor)
            {
                return true;
            }
            for (auto& b : r->bases)
            {
                if (!const_default_constructible(b.type))
                {
                    return false;
                }
            }
            if (r->is_union)
            {
                for (auto& m : r->members)
                {
                    if (member_has_default(m.syntax))
                    {
                        return true;
                    }
                }
                return false;
            }
            for (auto& m : r->members)
            {
                if (!member_has_default(m.syntax)
                    && !const_default_constructible(m.type))
                {
                    return false;
                }
            }
            return true;
        }

        void local_record(
            Tree&       tree,
            NodeId      syntax,
            Decl const& dec,
            Spec        spec,
            TypeId      type,
            SymbolId    symbol,
            Init        init,
            ScopeId     scope,
            Builder&    b
        );
        void variable(
            Tree&    tree,
            NodeId   syntax,
            Decl     dec,
            Spec     spec,
            NodeId   init,
            ScopeId  scope,
            Builder* body
        );

        [[nodiscard]] std::uint32_t function_slot(SymbolId sym, bool constant)
        {
            if (functions_.size() >= opt_.max_functions)
            {
                fail(Error::Budget, "function slot budget");
            }
            auto id = std::uint32_t(functions_.size());
            functions_.push_back({1, 0, false, {{.op = vm::Op::NonConstant}}});
            function_ids_.emplace(sym, id);
            (void)constant;
            return id;
        }

        void          require_trivial_parameter(TypeId type);
        bool          body_is_coroutine(Tree& tree, NodeId body) const;
        CoroutineInfo begin_coroutine(
            SymbolId    sym,
            TypeId      return_type,
            Decl const& dec,
            Tree&       tree
        );
        CoroutineSuspendPoint lower_suspend_point(
            Builder&                    b,
            TypeId                      awaitable_type,
            CoroutineSuspendPoint::Kind kind
        );
        void     spill_coroutine_local(std::string_view name, TypeId type);
        void     finish_coroutine(SymbolId sym, CoroutineInfo&& info);
        SymbolId function(
            Tree&                 tree,
            NodeId                syntax,
            Decl                  dec,
            Spec                  spec,
            NodeId                body,
            ScopeId               scope,
            templates::InstanceId instance = {},
            SymbolId              primary  = {}
        );
        void static_assertion(Tree& tree, NodeId n, ScopeId scope);

        struct ObjectScope
        {
            Session& s;
            Builder& b;
            bool     active = true;

            ObjectScope(Session& owner, Builder& x)
                : s(owner)
                , b(x)
            {
                b.object_scopes.emplace_back();
            }

            ~ObjectScope()
            {
                if (active)
                {
                    b.try_scopes.erase(b.object_scopes.size());
                    b.object_scopes.pop_back();
                }
            }

            void close()
            {
                if (!active)
                {
                    fail(Error::Conflict, "lifetime scope already closed");
                }
                for (auto i = b.object_scopes.back().rbegin();
                     i != b.object_scopes.back().rend();
                     ++i)
                {
                    s.cleanup_one(b, *i);
                }
                if (b.try_scopes.erase(b.object_scopes.size()))
                {
                    b.emit({.op = vm::Op::EndTry});
                }
                b.object_scopes.pop_back();
                active = false;
            }
        };

        void cleanup(Builder& b, std::size_t keep)
        {
            if (keep > b.object_scopes.size())
            {
                fail(Error::Conflict, "invalid lifetime scope depth");
            }
            for (auto j = b.object_scopes.size(); j > keep; --j)
            {
                for (auto i = b.object_scopes[j - 1].rbegin();
                     i != b.object_scopes[j - 1].rend();
                     ++i)
                {
                    cleanup_one(b, *i);
                }
                if (b.try_scopes.contains(j))
                {
                    b.emit({.op = vm::Op::EndTry});
                }
            }
        }

        void contract_assertion(
            Tree&    tree,
            NodeId   n,
            ScopeId  scope,
            Builder& b
        );
        void function_return(
            FunctionContext& f,
            std::uint32_t    value = vm::invalid
        );

        void push_loop(FunctionContext& f, Loop frame)
        {
            frame.labels = std::move(f.pending_loop_labels);
            f.pending_loop_labels.clear();
            f.loops.push_back(std::move(frame));
        }

        void scoped_statement(
            Tree&            tree,
            NodeId           n,
            ScopeId          scope,
            FunctionContext& f
        )
        {
            auto        child = scopes_.create(tree.get(n).span.file, scope);
            ObjectScope life(*this, f.builder);
            statement(tree, n, child, f);
            life.close();
            scopes_.close(child);
        }

        void init_statement(
            Tree&            tree,
            NodeId           n,
            ScopeId          scope,
            FunctionContext& f
        )
        {
            if (!n)
            {
                return;
            }
            auto k = tree.kids(n);
            if (k.size() != 1)
            {
                fail(Error::Conflict, "init statement shape");
            }
            if (tree.get(k[0]).symbol == "expression-statement")
            {
                statement(tree, k[0], scope, f);
            }
            else
            {
                analyze_declaration(tree, k[0], scope, &f.builder);
            }
        }

        EvalExpr full_value_expression(
            Tree&    tree,
            NodeId   n,
            ScopeId  scope,
            Builder& b,
            bool     contextual = false
        );
        EvalExpr condition_expression(
            Tree&            tree,
            NodeId           n,
            ScopeId          scope,
            FunctionContext& f,
            bool             contextual = true
        );
        void switch_statement(
            Tree&            tree,
            NodeId           n,
            ScopeId          scope,
            FunctionContext& f
        );
        void try_statement(
            Tree&            tree,
            NodeId           n,
            ScopeId          scope,
            FunctionContext& f
        );
        void range_for_statement(
            Tree&            tree,
            NodeId           n,
            ScopeId          scope,
            FunctionContext& f
        );
        void expansion_statement(
            Tree&            tree,
            NodeId           n,
            ScopeId          scope,
            FunctionContext& f
        );
        void statement(Tree& tree, NodeId n, ScopeId scope, FunctionContext& f);
        // Source adapter for type/integral parameters and symbolic array
        // bounds. Arbitrary dependent expressions, dependent defaults and
        // partial ordering still need the complete substitution/lookup model.
        void alias_template(
            Tree&   tree,
            NodeId  n,
            ScopeId scope,
            bool    explicit_specialization = false
        );
        // Named and nested namespaces are reopened, not cloned. All
        // declarations retain their original point-of-declaration in the
        // translation unit.
        ScopeId open_namespace(
            Tree&   tree,
            NodeId  token,
            ScopeId parent,
            NodeId  syntax
        );
        void namespace_definition(Tree& tree, NodeId n, ScopeId scope);
        void namespace_alias(Tree& tree, NodeId n, ScopeId scope);

        struct Nominal
        {
            TypeId  type;
            ScopeId members;
        };

        Nominal new_nominal(
            Tree&    tree,
            NodeId   syntax,
            NodeId   token,
            ScopeId  scope,
            TypeKind kind,
            TypeId   underlying = {},
            bool     scoped     = false
        );
        TypeId elaborated(Tree& tree, NodeId n, ScopeId scope, bool standalone);

        struct SpecialSource
        {
            NodeId        syntax, dec, body, name;
            Access        access;
            bool          destructor, constant;
            SpecialBody   form;
            bool          explicit_ = false, is_virtual = false;
            Decl          declaration{};
            std::uint32_t function = vm::invalid;
        };

        struct PendingClassCompletion
        {
            TypeId                           pre_type{};
            NodeId                           sel_record{}, origin{};
            ScopeId                          sel_scope{};
            st::FileId                       sel_file{};
            std::vector<AstTemplateParam>    sel_params;
            std::vector<templates::Argument> args;
            std::vector<std::vector<templates::Argument>> spec_args;
            bool                                          chosen_spec = false;
        };

        struct DeferredClassBodies
        {
            TypeId                     type{};
            ScopeId                    members{}, inst_scope{};
            st::FileId                 file{};
            NodeId                     origin{};
            std::vector<std::string>   parameter_names;
            std::vector<SpecialSource> specials;
            std::vector<std::size_t>   method_indices;
        };

        std::size_t active_record_depth_         = 0;
        bool        flushing_deferred_           = false;
        bool        last_record_deferred_        = false;
        bool        last_record_kept_inst_scope_ = false;
        ScopeId     active_ast_inst_scope_{};
        std::vector<PendingClassCompletion>      pending_class_completions_;
        std::map<NodeId, PendingClassCompletion> lazy_ast_classes_;
        std::vector<DeferredClassBodies>         deferred_class_bodies_;
        void                                     flush_deferred_classes();
        void instantiate_pending_class(PendingClassCompletion const& p);
        bool ensure_complete_record(TypeId t);
        SpecialSource special_source(
            Tree&            tree,
            NodeId           n,
            std::string_view class_name,
            Access           access,
            ScopeId          scope = {}
        );
        void register_special(
            Tree&          tree,
            SpecialSource& src,
            TypeId         type,
            ScopeId        members
        );
        void compile_special(
            Tree&                tree,
            SpecialSource const& src,
            TypeId               type,
            ScopeId              members
        );
        bool is_special_definition(
            Tree&            tree,
            NodeId           n,
            std::string_view class_name
        );

        bool same_virtual_signature(Method const& a, Method const& b)
        {
            return a.name == b.name && a.cv == b.cv && a.ref == b.ref
                   && types_.get(a.declaration.type).parameters
                          == types_.get(b.declaration.type).parameters;
        }

        bool covariant_return(TypeId derived, TypeId base);

        struct FinalOverride
        {
            Method const* method;
            SubobjectPath receiver;
        };

        // The slot belongs to a particular occurrence of a base type, not to
        // a type alone. Only classes on that path can override it.
        FinalOverride final_override(
            TypeId                         dynamic,
            TypeId                         owner,
            Method const&                  method,
            std::span<std::uint32_t const> path
        );

        // A bounded depth-first walk visits physical subobject occurrences,
        // including two occurrences of the same nonvirtual base type.
        template <class F>
        void walk_bases(TypeId type, F&& visit, bool include_self = false)
        {
            SubobjectPath path;
            std::size_t   fuel = opt_.max_region_nodes;
            auto          walk = [&](auto&& self, TypeId current) -> void
            {
                if (stop_.stop_requested())
                {
                    fail(Error::Cancelled, "virtual base graph cancelled");
                }
                if (!fuel-- || path.size() >= opt_.depth)
                {
                    fail(Error::Budget, "virtual base graph budget");
                }
                if (include_self || !path.empty())
                {
                    visit(current, std::span<std::uint32_t const>(path));
                }
                auto* rr = types_.record(current);
                if (!rr)
                {
                    fail(Error::Conflict, "missing complete base");
                }
                for (std::size_t i = 0; i < rr->bases.size(); ++i)
                {
                    path.push_back(std::uint32_t(i));
                    self(self, rr->bases[i].type);
                    path.pop_back();
                }
            };
            walk(walk, types_.unqualify(type));
        }

        bool abstract_record(TypeId dynamic);
        // Thunks are refreshed only when the class hierarchy changes. A
        // balanced decision tree selects exact tags; there are no process-local
        // code pointers.
        void build_dispatch_thunks(std::vector<vm::Function>& fs);
        void register_method(
            Tree&   tree,
            NodeId  n,
            TypeId  type,
            ScopeId members,
            Access  access,
            NodeId  declaration_spec = {}
        );
        void compile_method(
            Tree&   tree,
            Method& m,
            TypeId  type,
            ScopeId members
        );
        void compile_out_of_line_member(
            Tree&              tree,
            NodeId             n,
            TypeId             owner_type,
            std::string const& owner_name,
            ScopeId            owner_members,
            bool               cpp_linkage,
            bool               c_linkage
        );
        std::uint64_t explicit_alignment(Tree& tree, NodeId seq, ScopeId scope, bool* packed = nullptr);
        void declare_friends(Tree& tree, NodeId n, ScopeId scope, TypeId owner);
        TypeId record_declaration(
            Tree&   tree,
            NodeId  n,
            ScopeId scope,
            TypeId  predeclared         = {},
            ScopeId predeclared_members = {}
        );
        TypeId enum_declaration(
            Tree&   tree,
            NodeId  n,
            ScopeId scope,
            bool    opaque = false
        );
        void structured_binding(
            Tree&    tree,
            NodeId   n,
            NodeId   init,
            ScopeId  scope,
            Builder* body
        );
        enum class AttrPosition
        {
            Declaration,
            Function,
            Statement,
            Standalone
        };
        AttrFlags attributes(
            Tree&        tree,
            NodeId       seq,
            AttrPosition position,
            ScopeId      scope,
            bool         handles_alignment = false
        );
        [[nodiscard]] std::string module_name(Tree& tree, NodeId node);
        void module_header(Tree& tree, NodeId n, ScopeId scope);
        void module_import(
            Tree&   tree,
            NodeId  n,
            ScopeId scope,
            bool    reexport = false
        );
        void module_fragment(
            Tree&   tree,
            NodeId  n,
            ScopeId scope,
            bool    private_
        );
        void export_functions(Tree& tree, NodeId n, ScopeId scope);
        [[nodiscard]] std::optional<TypeId> deduce_class_template_type(
            Tree&       tree,
            SymbolId    sym,
            ScopeId     scope,
            Init const& init
        );
        void bind_ast_template_arg(
            ScopeId                   inner,
            AstTemplateParam const&   p,
            templates::Argument       a,
            FileId                    file,
            BoundTypes&               bound,
            TypeTemplateBindings&     ttb,
            VariableTemplateBindings& vtb,
            ConceptBindings&          cb
        );
        void register_deduction_guide(Tree& tree, NodeId n, ScopeId scope);
        std::optional<Spec> deduced_class_spec(
            Tree&    tree,
            NodeId   sp,
            NodeId   list,
            ScopeId  scope,
            Builder* body
        );
        void analyze_declaration(
            Tree&       tree,
            NodeId      n,
            ScopeId     scope,
            Builder*    body    = nullptr,
            LinkageSpec linkage = LinkageSpec::None
        );

        static diagnostics::ErrorCode diagnostic(Error e)
        {
            return classify_failure(e, {});
        }

        void issue(st::SourceSpan span, Failure const& f);

        void fatal() noexcept
        {
            failed_ = true;
            graph_->poison_semantics();
        }

        [[nodiscard]] std::optional<NodeId> region(FileState& f)
        {
            if (f.next > std::numeric_limits<std::uint32_t>::max())
            {
                fail(Error::Budget, "region index overflow");
            }
            auto r = graph_->try_read(
                {f.root, st::Child(ast::Role::Item, std::uint32_t(f.next))}
            );
            if (r && r->final())
            {
                if (auto id = r->value.get<NodeId>())
                {
                    return *id;
                }
            }
            return {};
        }

        // Resolve only names for which the enclosing source scope is
        // established. In particular, do not classify a name from the file
        // scope inside an unmaterialized function, namespace, class or
        // requires-expression.
        [[nodiscard]] bool resolve_known(
            pg::StreamingParser& parser,
            FileState&           f,
            NodeId               anchor
        );

      public:

        explicit Session(
            std::shared_ptr<st::CompilationGraph> graph,
            Options                               opt  = {},
            std::stop_token                       stop = {}
        )
            : graph_{check(std::move(graph), opt)}
            , opt_(std::move(opt))
            , stop_(stop)
            , types_(opt_.target, opt_.max_types)
            , scopes_(types_, opt_.scopes)
            , rules_(types_)
            , computations_(
                  std::make_shared<compute::Store>(
                      opt_.target,
                      opt_.computations
                  )
              )
            , templates_(
                  types_,
                  opt_.templates,
                  computations_,
                  profile_key(graph_->profile()),
                  reflection_owner_
              )
        {
            graph_->begin_semantics();
        }

        ~Session()
        {
            if (!sealed_)
            {
                graph_->poison_semantics();
            }
        }

        Session(Session const&)            = delete;
        Session& operator=(Session const&) = delete;

        [[nodiscard]] compute::Store& computations() noexcept
        {
            return *computations_;
        }

        [[nodiscard]] Types& types() noexcept
        {
            return types_;
        }

        [[nodiscard]] Scopes& scopes() noexcept
        {
            return scopes_;
        }

        [[nodiscard]] templates::Engine& instantiations() noexcept
        {
            return templates_;
        }
        // Host-side structural introspection for sealed semantic graphs. This
        // is not the source-language vector<info>/access_context API yet. Only
        // The public projection excludes inherited and nonpublic fields.
        // Trusted tooling can explicitly request all direct declarations, but
        // this is not an access_context for source code. Enum order includes
        // duplicate values.
        enum class MetaSequenceKind
        {
            PublicDataMembers,
            Enumerators,
            DeclaredDataMembers,
            AllMembers,
            Bases,
            MemberFunctions,
            TemplateArguments
        };

        struct ReflectionView
        {
            TypeId        type{};
            SymbolId      symbol{};
            bool          is_type   = false;
            bool          is_global = false;
            bool          is_base   = false;
            bool          is_method = false;
            std::uint32_t sub_index = 0;
        };

        [[nodiscard]] ReflectionView inspect_reflection(vm::MetaValue v) const;

        [[nodiscard]] vm::Value inspect_meta_query(
            vm::MetaQuery q,
            vm::MetaValue v
        )
        {
            if (!sealed_)
            {
                fail(
                    Error::Conflict,
                    "reflection inspection requires sealed semantics"
                );
            }
            return query(q, v);
        }

        [[nodiscard]] vm::MetaValue reflect_type(TypeId t)
        {
            if (!types_.owns(t))
            {
                fail(Error::Type, "foreign type in reflect_type");
            }
            return intern_reflection({ReflectKind::Type, t});
        }

        [[nodiscard]] vm::MetaValue reflect_symbol(SymbolId s)
        {
            auto& d = scopes_.get(s);
            return intern_reflection(
                d.kind == NameKind::Type
                    ? Reflection{ReflectKind::Type, d.type, s}
                    : Reflection{ReflectKind::Entity, {}, s}
            );
        }

        [[nodiscard]] std::string identifier_of(vm::MetaValue v) const
        {
            if (v.owner != reflection_owner_ || !v.slot
                || v.slot > reflection_values_.size())
            {
                fail(Error::Type, "foreign reflection in identifier_of");
            }
            return reflection_identifier(reflection_values_[v.slot - 1]);
        }

        [[nodiscard]] bool is_accessible(
            vm::MetaValue v,
            AccessContext ctx
        ) const
        {
            if (v.owner != reflection_owner_ || !v.slot
                || v.slot > reflection_values_.size())
            {
                fail(Error::Type, "foreign reflection in is_accessible");
            }
            return is_accessible_reflection(
                reflection_values_[v.slot - 1],
                ctx
            );
        }

        [[nodiscard]] vm::MetaSequence members_of(
            vm::MetaValue parent,
            AccessContext ctx = {}
        );
        [[nodiscard]] vm::MetaSequence nonstatic_data_members_of(
            TypeId        type,
            AccessContext ctx = {}
        );
        [[nodiscard]] vm::MetaSequence bases_of(
            TypeId        type,
            AccessContext ctx = {}
        );
        [[nodiscard]] vm::MetaSequence member_functions_of(
            TypeId        type,
            AccessContext ctx = {}
        );
        [[nodiscard]] vm::MetaSequence template_arguments_of(
            vm::MetaValue spec
        );
        [[nodiscard]] vm::MetaValue define_aggregate(
            TypeId                          incomplete_record,
            std::span<DataMemberSpec const> specs
        );
        [[nodiscard]] std::size_t define_static_array(
            TypeId                   element_type,
            std::span<Integer const> values
        );

        [[nodiscard]] std::span<Integer const> static_array_data(
            std::size_t id
        ) const
        {
            return static_arrays_.at(id);
        }

        [[nodiscard]] StableMetaIdentity stable_identity(vm::MetaValue v) const
        {
            if (v.owner != reflection_owner_ || !v.slot
                || v.slot > reflection_values_.size())
            {
                fail(Error::Type, "foreign reflection in stable_identity");
            }
            return compute_stable_identity(reflection_values_[v.slot - 1]);
        }

        [[nodiscard]] std::optional<vm::MetaValue> find_by_stable_identity(
            std::uint64_t hash
        ) const
        {
            for (std::uint32_t i = 0; i < reflection_values_.size(); ++i)
            {
                if (compute_stable_identity(reflection_values_[i]).hash == hash)
                {
                    return vm::MetaValue{reflection_owner_, i + 1};
                }
            }
            return std::nullopt;
        }

        [[nodiscard]] vm::MetaSequence inspect_sequence(
            TypeId           type,
            MetaSequenceKind kind
        );

        [[nodiscard]] std::span<Issue const> issues() const& noexcept
        {
            return issues_;
        }

        std::span<Issue const> issues() const&& = delete;

        [[nodiscard]] Stats stats() const noexcept
        {
            auto s    = stats_;
            s.symbols = scopes_.size();
            return s;
        }

        [[nodiscard]] std::string RayInterface(FileId File) const;

        [[nodiscard]] ScopeId file_scope(FileId f) const
        {
            return files_.at(f).scope;
        }

        [[nodiscard]] ModuleUnit const& module_unit(FileId f) const&
        {
            return files_.at(f).module;
        }

        [[nodiscard]] Types const& types() const noexcept
        {
            return types_;
        }

        [[nodiscard]] Scopes const& scopes() const noexcept
        {
            return scopes_;
        }

        // Read-only view of a record's own virtual member functions for the
        // NPABI emitter (declaration order; destructors are reported separately
        // by abi_has_virtual_destructor).
        struct AbiVirtual
        {
            std::string   name;
            TypeId        signature;
            CV            cv   = CV::None;
            char          ref  = 0;
            bool          pure = false, deleted = false, final_ = false;
            std::uint32_t function = vm::invalid, dispatch = vm::invalid;
        };

        [[nodiscard]] VTableLayout   compute_vtable_layout(TypeId record) const;
        [[nodiscard]] RttiDescriptor compute_rtti_descriptor(
            TypeId record
        ) const;
        [[nodiscard]] std::array<std::uint8_t, 16> abi_record_fingerprint(
            TypeId record
        ) const;
        [[nodiscard]] static AbiCompatibilityReport check_cross_module_abi(
            Session const& a,
            TypeId         ra,
            Session const& b,
            TypeId         rb
        );
        [[nodiscard]] std::vector<AbiVirtual> abi_virtual_methods(
            TypeId record
        ) const;

        // Types of the VM parameter registers of a member function/special
        // member (this, member addresses, declared parameters), so native
        // lowering knows what each address parameter points at. Empty for free
        // functions.
        [[nodiscard]] std::span<TypeId const> abi_function_params(
            std::uint32_t function
        ) const
        {
            auto it = function_params_.find(function);
            return it == function_params_.end()
                       ? std::span<TypeId const>{}
                       : std::span<TypeId const>(it->second);
        }

        [[nodiscard]] TypeId abi_function_return(std::uint32_t function) const
        {
            auto it = function_returns_.find(function);
            return it == function_returns_.end() ? TypeId{} : it->second;
        }

        [[nodiscard]] std::vector<ScopeId> abi_file_scopes() const
        {
            std::vector<ScopeId> out;
            for (auto& [id, state] : files_)
            {
                out.push_back(state.scope);
            }
            return out;
        }

        [[nodiscard]] std::span<TypeId const>
        abi_polymorphic_records() const noexcept
        {
            return polymorphic_types_;
        }

        // VM dispatch-thunk function -> (declaring record, index among that
        // record's abi_virtual_methods). Native code replaces calls to these
        // thunks with vtable dispatch.
        [[nodiscard]] std::map<std::uint32_t, std::pair<TypeId, std::uint32_t>>
        abi_dispatch_thunks() const;

        [[nodiscard]] bool abi_has_virtual_destructor(TypeId record) const
        {
            auto  it  = record_operations_.find(types_.get(record).entity);
            auto* def = types_.record(record);
            return it != record_operations_.end()
                   && it->second.destructor.has_value()
                   && it->second.destructor->is_virtual;
        }

        [[nodiscard]] std::map<SymbolId, CoroutineInfo> const&
        coroutines() const& noexcept
        {
            return coroutines_;
        }

        [[nodiscard]] CoroutineInfo const* coroutine_info(
            SymbolId sym
        ) const noexcept
        {
            auto it = coroutines_.find(sym);
            return it == coroutines_.end() ? nullptr : &it->second;
        }

        [[nodiscard]] std::span<vm::Function const> functions() const& noexcept
        {
            return functions_;
        }

        std::span<vm::Function const> functions() const&& = delete;

        [[nodiscard]] auto const& function_ids() const& noexcept
        {
            return function_ids_;
        }

        std::map<SymbolId, std::uint32_t> const& function_ids() const&& =
            delete;

        [[nodiscard]] std::vector<GlobalVar> const& globals() const& noexcept
        {
            return globals_;
        }

        [[nodiscard]] std::span<std::uint32_t const>
        global_init_functions() const& noexcept
        {
            return global_init_functions_;
        }

        [[nodiscard]] std::set<std::uint32_t> const&
        global_init_gids() const& noexcept
        {
            return global_init_gids_;
        }

        [[nodiscard]] std::uint32_t global_var_id(SymbolId s) const
        {
            auto i = global_var_ids_.find(s);
            return i == global_var_ids_.end() ? vm::invalid : i->second;
        }

        [[nodiscard]] bool symbol_is_c_linkage(SymbolId s) const
        {
            return c_linkage_symbols_.contains(s);
        }

        [[nodiscard]] bool symbol_is_dllimport(SymbolId s) const
        {
            return dllimport_symbols_.contains(s);
        }

        [[nodiscard]] bool symbol_is_dllexport(SymbolId s) const
        {
            return dllexport_symbols_.contains(s);
        }

        [[nodiscard]] bool function_defined(SymbolId s) const
        {
            return defined_functions_.contains(s);
        }

        [[nodiscard]] bool compile_only_function(std::uint32_t id) const
        {
            return compile_only_functions_.contains(id);
        }

        [[nodiscard]] auto const& required_inline_functions() const noexcept
        {
            return required_inline_;
        }

        [[nodiscard]] bool function_is_immediate(SymbolId s) const
        {
            return immediate_functions_.contains(s);
        }

        [[nodiscard]] bool function_has_internal_linkage(SymbolId s) const
        {
            auto i = function_internal_linkage_.find(s);
            return i != function_internal_linkage_.end() && i->second;
        }

        [[nodiscard]] vm::Function const& function_code(SymbolId s) const&
        {
            return functions_.at(function_ids_.at(s));
        }

        [[nodiscard]] std::optional<NodeId> canonical_type_node(TypeId t) const
        {
            auto i = type_nodes_.find(t);
            return i == type_nodes_.end() ? std::nullopt
                                          : std::optional<NodeId>{i->second};
        }

        // Register a file-based implicit module interface (`std.ixx` -> "std",
        // etc.) before calling advance().
        void register_file_name(FileId file, std::string name)
        {
            if (file && !name.empty())
            {
                file_names_[file.slot] = std::move(name);
            }
        }

        [[nodiscard]] static diagnostics::ErrorCode classify_failure(
            Error            e,
            std::string_view msg,
            std::uint32_t    explicit_code = 0
        ) noexcept
        {
            using D     = diagnostics::ErrorCode;
            auto usable = [](D code) noexcept
            {
                auto const* d = diagnostics::FindDescriptor(code);
                return d
                       && (d->default_severity == diagnostics::Severity::Error
                           || d->default_severity
                                  == diagnostics::Severity::Fatal);
            };
            if (explicit_code != 0)
            {
                auto ec = static_cast<D>(explicit_code);
                if (usable(ec))
                {
                    return ec;
                }
            }
            auto has = [&](std::string_view s) noexcept
            {
                return msg.find(s) != std::string_view::npos;
            };
            switch (e)
            {
                case Error::Overflow:
                    return D::ConstantEvaluationOverflow;
                case Error::DivisionByZero:
                    return D::ConstantEvaluationDivisionByZero;
                case Error::Shift:
                    return D::ConstantEvaluationUndefinedBehavior;
                case Error::Uninitialized:
                    return D::ConstantEvaluationIndeterminateRead;
                case Error::Bounds:
                    return D::ConstantEvaluationOutOfBounds;
                case Error::Lifetime:
                    return D::ConstantEvaluationLifetimeViolation;
                case Error::InvalidPointer:
                    return D::ConstantEvaluationInvalidPointer;
                case Error::Leak:
                    return D::ConstantEvaluationAllocationEscapes;
                case Error::NonConstant:
                    return D::ConstantEvaluationNotConstantExpression;
                case Error::Uncaught:
                    return D::ConstantEvaluationUncaughtException;
                case Error::Cycle:
                    return D::TemplateInstantiationCycle;
                case Error::Substitution:
                    return D::TemplateDeductionFailed;
                case Error::Deleted:
                    return D::OverloadDeletedFunction;
                case Error::NoCandidate:
                    return has("operator") ? D::OverloadNoMatchingOperator
                                           : D::OverloadNoViableFunction;
                case Error::NotModifiable:
                    return D::ConversionModifiableLvalueRequired;
                case Error::Ambiguous:
                    return (has("overload") || has("call"))
                               ? D::OverloadAmbiguousCall
                               : D::NameLookupAmbiguousName;
                case Error::Budget:
                    if (has("template"))
                    {
                        return D::TemplateInstantiationDepthExceeded;
                    }
                    if (has("step") || has("vm"))
                    {
                        return D::ConstantEvaluationStepLimit;
                    }
                    return D::InternalResourceExhausted;
                case Error::Cancelled:
                    return D::InternalResourceExhausted;
                case Error::Missing:
                    if (has("module"))
                    {
                        return D::ModuleModuleNotFound;
                    }
                    if (has("template"))
                    {
                        return D::TemplateUndefinedTemplate;
                    }
                    return D::NameLookupUndeclaredIdentifier;
                case Error::Unsupported:
                    if (has("thread_local"))
                    {
                        return D::DeclarationInvalidThreadLocal;
                    }
                    return D::InternalNotImplemented;
                case Error::Conversion:
                    if (has("qualif") || has("const") || has("volatile"))
                    {
                        return D::ConversionDiscardedQualifiers;
                    }
                    if (has("lvalue"))
                    {
                        return D::ConversionLvalueRequired;
                    }
                    return D::DeclarationConflictingDeclaration;
                case Error::InvalidBytecode:
                    return D::InternalInvariantViolation;
                case Error::Conflict:
                    if (has("duplicate") || has("redefinition")
                        || has("conflicting"))
                    {
                        return D::DeclarationConflictingDeclaration;
                    }
                    return D::InternalInvariantViolation;
                case Error::Type:
                    if (has("static_assert") || has("static assertion"))
                    {
                        return D::DeclarationStaticAssertionFailed;
                    }
                    if (has("undeclared identifier") || has("unknown name"))
                    {
                        return D::NameLookupUndeclaredIdentifier;
                    }
                    if (has("undeclared qualified") || has("dependent lookup"))
                    {
                        return D::NameLookupDependentLookupFailure;
                    }
                    if (has("unknown namespace"))
                    {
                        return D::NameLookupUnknownNamespace;
                    }
                    if (has("not a type") || has("must name a class")
                        || has("does not designate a type"))
                    {
                        return D::NameLookupNotAType;
                    }
                    if (has("not a template"))
                    {
                        return D::NameLookupNotATemplate;
                    }
                    if (has("unknown type") || has("undeclared"))
                    {
                        return D::NameLookupUnknownType;
                    }
                    if (has("ambiguous"))
                    {
                        return D::NameLookupAmbiguousName;
                    }
                    if (has("duplicate") || has("redefinition"))
                    {
                        return D::DeclarationRedefinition;
                    }
                    if (has("redeclaration") || has("conflicting"))
                    {
                        return D::DeclarationConflictingDeclaration;
                    }
                    if (has("incomplete"))
                    {
                        return D::DeclarationIncompleteDefinition;
                    }
                    if (has("auto") || has("deduc"))
                    {
                        return D::TypeSystemAutoDeductionFailed;
                    }
                    if (has("pack"))
                    {
                        return D::TemplateUnexpandedPack;
                    }
                    if (has("constraint") || has("requires"))
                    {
                        return D::ConstraintUnsatisfied;
                    }
                    if (has("template") || has("specialization"))
                    {
                        return D::TemplateInvalidSpecialization;
                    }
                    if (has("foreign") || has("internal"))
                    {
                        return D::InternalInvariantViolation;
                    }
                    return D::DeclarationConflictingDeclaration;
                default:
                    return D::InternalInvariantViolation;
            }
        }

        static void populate_request(
            diagnostics::DiagnosticsEngineRequest& req,
            diagnostics::ErrorCode                 code,
            std::string_view                       detail
        )
        {
            auto const* desc = diagnostics::FindDescriptor(code);
            if (!desc)
            {
                code    = diagnostics::ErrorCode::InternalInvariantViolation;
                req.msg = diagnostics::DiagnosticEngineMessageProps::Make(
                    code,
                    req.msg.lang_id
                );
                desc = diagnostics::FindDescriptor(code);
            }
            req.arguments.clear();
            if (!desc)
            {
                return;
            }
            std::string msg_text = detail.empty()
                                       ? std::string(desc->symbolic_name)
                                       : std::string(detail);
            if (desc->argument_count == 0)
            {
                if (!detail.empty())
                {
                    req.note = std::string(detail);
                }
            }
            else if (desc->argument_count == 1)
            {
                req.arguments.push_back(std::move(msg_text));
            }
            else
            {
                auto fb =
                    (desc->error_class() == diagnostics::ErrorClass::TypeSystem
                     || desc->error_class()
                            == diagnostics::ErrorClass::Declaration)
                        ? diagnostics::ErrorCode::
                              DeclarationConflictingDeclaration
                        : diagnostics::ErrorCode::InternalInvariantViolation;
                req.msg = diagnostics::DiagnosticEngineMessageProps::Make(
                    fb,
                    req.msg.lang_id
                );
                req.arguments.push_back(std::move(msg_text));
            }
        }

        void register_implicit_module_interface(FileId file, std::string name);
        // Accept actual registered parser roots. A caller may advance after
        // each token, or after parse_source(); previous committed regions are
        // not replayed.
        Progress advance(FileId file, pg::StreamingParser& parser);
        [[nodiscard]] bmi::Linkage    symbol_linkage(SymbolId sym) const;
        [[nodiscard]] bmi::Visibility symbol_visibility(SymbolId sym) const;
        [[nodiscard]] bmi::BmiModule  export_bmi(FileId file) const;
        // A missing selection imports the full public interface. An explicit
        // list includes all overloads of each name and their reachable types.
        void import_bmi(
            FileId file, bmi::BmiModule const& mod,
            std::optional<std::span<std::string_view const>> names = std::nullopt
        );
        void restore_alias_interface(FileId file, bmi::BmiModule const& mod);
        [[nodiscard]] Status finalize();

        [[nodiscard]] bool codegen_ready() const
        {
            return sealed_ && (!graph_.graph || graph_->semantic_sealed());
        }

        // Optional terminal transition for batch drivers. Syntax-dependent
        // exports must be complete. Other graph owners keep their own views.
        void release_syntax_for_lowering()
        {
            if (!codegen_ready())
                throw std::logic_error("cannot release unsealed semantic graph");
            graph_.graph.reset();
        }
    };
}  // namespace light::sema
