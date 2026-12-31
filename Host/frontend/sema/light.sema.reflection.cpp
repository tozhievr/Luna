// light::sema::Session - reflection values, meta queries and stable identities.
// Member definitions moved verbatim out of light.sema.cppm by
// tools/split_sema.py; the class (state + declarations) lives in the primary
// interface.
module light.sema;
import std;
import light.sema.types;
import light.sema.rules;
import light.sema.vm;
import light.sema.store;
import light.sema.templates;
import light.sema.scope;
import light.sema.lowering;
import light.parser.generalized;
import light.ast.streaming;
import light.ast.streaming.diagnostics;
import light.diagnostics.broker;
import light.lexer.rules.unicode;
import light.lexer.rules.literal;
import light.lexer.types;

namespace light::sema
{
    namespace st  = ast::stream;
    namespace pg  = parser::generalized;
    namespace cfg = parser::cfg;
    using ast::ByteOffset;
    using ast::ByteRange;
    using st::FileId;

    // The public binding is independent of AST slots and physical offsets.
    // Report offsets only for the local encoder, never as persistent IDs.
    std::string Session::RayInterface(FileId File) const
    {
        auto Scalar = [&](TypeId Id) -> std::string_view
        {
            auto const& T = types_.get(Id);
            if (T.kind != TypeKind::Builtin || T.cv != CV::None)
                return "unsupported";
            switch (T.builtin)
            {
            case Builtin::Void: return "void";
            case Builtin::Int: return "i32";
            case Builtin::UInt: return "u32";
            case Builtin::LongLong: return "i64";
            case Builtin::ULongLong: return "u64";
            default: return "unsupported";
            }
        };
        std::string Result;
        std::string Functions;
        for (auto Symbol : files_.at(File).module.exports)
        {
            auto const& D = scopes_.get(Symbol);
            if (D.file == File && D.kind == NameKind::Function)
            {
                auto Mark = type_attributes_.find(D.syntax);
                if (Mark == type_attributes_.end() || !Mark->second.ray_export
                    || immediate_functions_.contains(Symbol))
                    continue;
                auto const& F = types_.get(D.type);
                if (F.variadic || Scalar(F.element) == "unsupported")
                    return {};
                Functions += std::format("method {} {} false {}", D.name,
                                         Scalar(F.element), F.noexcept_);
                for (auto Param : F.parameters)
                {
                    if (Scalar(Param) == "unsupported")
                        return {};
                    Functions += std::format(" {}", Scalar(Param));
                }
                Functions += '\n';
                continue;
            }
            if (D.file != File || D.kind != NameKind::Type
                || types_.get(D.type).kind != TypeKind::Record)
                continue;
            auto Entity = types_.get(D.type).entity;
            auto Attr = type_attributes_.find(Entity);
            if (Attr == type_attributes_.end() || !Attr->second.ray_export
                || Attr->second.strict || Attr->second.comptime)
                continue;
            auto const& Name = D.name;
            auto const* R = types_.record(D.type);
            if (!R || !R->abi_known || R->is_union || R->has_vptr
                || !R->bases.empty()
                || R->traits.user_destructor || R->traits.polymorphic)
                return {};
            auto Text = std::format("class {} {} {}\n", Name, R->layout.size,
                                    R->layout.alignment);
            for (auto const& Field : R->members)
            {
                // The default constructor must define every byte we encode.
                if ((!R->traits.user_constructor
                     && !default_members_.contains(Field.syntax)
                     && !default_expr_members_.contains(Field.syntax)
                     && !zero_default_members_.contains(Field.syntax))
                    || Field.is_bitfield || Field.no_unique_address
                    || Field.is_mutable || Scalar(Field.type) == "unsupported")
                    return {};
                Text += std::format("field {} {} {}\n", Field.name,
                                    Scalar(Field.type), Field.offset);
            }
            if (R->traits.user_constructor)
            {
                auto Ops = record_operations_.find(Entity);
                if (Ops == record_operations_.end())
                    return {};
                bool Available = false;
                for (auto const& C : Ops->second.constructors)
                {
                    if (C.access != Access::Public || C.constant
                        || C.deleted() || C.copy
                        || C.move || compile_only_functions_.contains(C.function))
                        continue;
                    auto const& F = types_.get(C.signature);
                    if (F.variadic)
                        return {};
                    Text += "constructor";
                    for (auto Param : F.parameters)
                    {
                        if (Scalar(Param) == "unsupported")
                            return {};
                        Text += std::format(" {}", Scalar(Param));
                    }
                    Text += '\n';
                    Available = true;
                }
                if (!Available)
                    return {};
            }
            auto It = record_methods_.find(Entity);
            if (It == record_methods_.end())
                return {};
            for (auto const& M : It->second)
            {
                if (M.access != Access::Public || M.immediate || M.constant
                    || M.deleted || compile_only_functions_.contains(M.function))
                    continue;
                if (M.ref || M.conversion
                    || M.explicit_object || M.from_template
                    || (M.cv != CV::None && M.cv != CV::Const))
                    return {};
                auto const& F = types_.get(M.declaration.type);
                if (F.kind != TypeKind::Function || F.variadic
                    || Scalar(F.element) == "unsupported")
                    return {};
                Text += std::format("method {} {} {} {}", M.name,
                                    Scalar(F.element), M.cv == CV::Const,
                                    F.noexcept_);
                for (auto Param : F.parameters)
                {
                    if (Scalar(Param) == "unsupported")
                        return {};
                    Text += std::format(" {}", Scalar(Param));
                }
                Text += '\n';
            }
            if (!Text.contains("method "))
                return {};
            Result += Text;
        }
        if (!Functions.empty())
            Result += "functions Functions 1 1\n" + Functions;
        return Result;
    }

    vm::MetaValue Session::intern_reflection(Reflection const& r)
    {
        if (!r.identity_known)
        {
            fail(
                Error::Unsupported,
                "reflection VM value requires complete identity"
            );
        }
        auto sym = r.symbol;
        if (r.kind == ReflectKind::Type
            && (!sym || !type_alias_symbols_.contains(sym)))
        {
            sym = {};
        }
        auto sub = (r.kind == ReflectKind::Base || r.kind == ReflectKind::Method
                    || r.kind == ReflectKind::SpecialMethod
                    || r.kind == ReflectKind::Parameter)
                       ? r.sub_index
                       : 0u;
        auto key = std::tuple{r.kind, r.type, sym, sub};
        if (auto it = reflection_ids_.find(key); it != reflection_ids_.end())
        {
            return {reflection_owner_, it->second};
        }
        if (reflection_values_.size() >= opt_.max_types
            || reflection_values_.size() >= vm::invalid - 1)
        {
            fail(Error::Budget, "reflection identity budget");
        }
        auto slot = std::uint32_t(reflection_values_.size() + 1);
        // Store normalized type identity, preserving alias symbols only.
        auto value      = r;
        value.symbol    = sym;
        value.sub_index = sub;
        reflection_values_.push_back(value);
        try
        {
            reflection_ids_.emplace(key, slot);
        }
        catch (...)
        {
            reflection_values_.pop_back();
            throw;
        }
        return {reflection_owner_, slot};
    }

    Session::Reflection Session::resolve_reflection(
        vm::Evaluation const& result
    )
    {
        if (result.status != Status::Valid)
        {
            fail(result.error, result.message.c_str());
        }
        auto value = std::get_if<vm::MetaValue>(&result.value);
        if (!value || value->owner != reflection_owner_ || !value->slot
            || value->slot > reflection_values_.size())
        {
            fail(Error::Type, "foreign or missing reflection result");
        }
        return reflection_values_[value->slot - 1];
    }

    std::string Session::reflection_identifier(Reflection const& r) const
    {
        if (r.kind == ReflectKind::GlobalScope)
        {
            return {};
        }
        if (r.kind == ReflectKind::Base)
        {
            auto* rec = types_.record(r.type);
            if (!rec || r.sub_index >= rec->bases.size())
            {
                return {};
            }
            auto bt = rec->bases[r.sub_index].type;
            if (auto it = nominal_scopes_.find(types_.get(bt).entity);
                it != nominal_scopes_.end())
            {
                auto p = scopes_.parent(it->second);
                if (p)
                {
                    for (auto sym : scopes_.declarations(p))
                    {
                        if (scopes_.get(sym).kind == NameKind::Type
                            && scopes_.get(sym).type == bt)
                        {
                            return scopes_.get(sym).name;
                        }
                    }
                }
            }
            return {};
        }
        if (r.kind == ReflectKind::Method)
        {
            auto it = record_methods_.find(types_.get(r.type).entity);
            if (it != record_methods_.end() && r.sub_index < it->second.size())
            {
                return it->second[r.sub_index].name;
            }
            return {};
        }
        if (r.kind == ReflectKind::SpecialMethod)
        {
            auto cname = reflection_identifier({ReflectKind::Type, r.type});
            if (cname.empty())
            {
                return {};
            }
            return r.sub_index == 0 ? "~" + cname : cname;
        }
        if (r.kind == ReflectKind::Parameter)
        {
            if (r.sub_index < reflected_parameters_.size())
            {
                return reflected_parameters_[r.sub_index].name;
            }
            return {};
        }
        if (r.symbol)
        {
            return (reflected_constants_.contains(r.symbol.slot)
                    || data_member_spec_ids_.contains(r.symbol.slot))
                       ? std::string{}
                       : scopes_.get(r.symbol).name;
        }
        if (r.kind == ReflectKind::Type)
        {
            auto& t = types_.get(r.type);
            if (t.kind == TypeKind::Record || t.kind == TypeKind::Enum)
            {
                if (auto sit = record_specialization_info_.find(r.type);
                    sit != record_specialization_info_.end())
                {
                    return scopes_.get(sit->second.primary).name;
                }
                if (auto it = nominal_scopes_.find(t.entity);
                    it != nominal_scopes_.end())
                {
                    auto p = scopes_.parent(it->second);
                    if (p)
                    {
                        for (auto sym : scopes_.declarations(p))
                        {
                            if (scopes_.get(sym).kind == NameKind::Type
                                && scopes_.get(sym).type == r.type)
                            {
                                return scopes_.get(sym).name;
                            }
                        }
                    }
                }
            }
        }
        return {};
    }

    vm::Value Session::query(vm::MetaQuery q, vm::MetaValue value)
    {
        if (value.owner != reflection_owner_ || !value.slot
            || value.slot > reflection_values_.size())
        {
            fail(Error::Type, "foreign reflection in std.meta query");
        }
        auto r      = reflection_values_[value.slot - 1];
        auto d      = (r.symbol && !reflected_constants_.contains(r.symbol.slot)
                       && !data_member_spec_ids_.contains(r.symbol.slot))
                          ? &scopes_.get(r.symbol)
                          : nullptr;
        auto type   = r.kind == ReflectKind::Type;
        auto entity = r.kind == ReflectKind::Entity;
        auto is_base                     = r.kind == ReflectKind::Base;
        auto is_method                   = r.kind == ReflectKind::Method;
        auto is_special                  = r.kind == ReflectKind::SpecialMethod;
        SpecialMember const* special_ptr = nullptr;
        if (is_special)
        {
            auto oit = record_operations_.find(types_.get(r.type).entity);
            if (oit != record_operations_.end())
            {
                if (r.sub_index == 0 && oit->second.destructor)
                {
                    special_ptr = &*oit->second.destructor;
                }
                else if (
                    r.sub_index > 0
                    && r.sub_index - 1 < oit->second.constructors.size()
                )
                {
                    special_ptr = &oit->second.constructors[r.sub_index - 1];
                }
            }
        }
        auto k    = type ? types_.get(r.type).kind : TypeKind::Dependent;
        using Q   = vm::MetaQuery;
        using K   = TypeKind;
        auto pred = [](bool x) -> vm::Value
        {
            return Integer::truth(x);
        };
        auto sz = [](std::uint64_t x) -> vm::Value
        {
            return Integer::make({64, false, false}, x);
        };
        if ((q >= Q::IsNullPointerType && q <= Q::Decay)
            || q == Q::IsTriviallyCopyableType || q == Q::IsStandardLayoutType
            || q == Q::IsStructuralType || q == Q::UnderlyingType
            || q == Q::MakeSigned || q == Q::MakeUnsigned)
        {
            if (!type)
            {
                fail(
                    Error::Type,
                    "std.meta type trait requires reflected type"
                );
            }
            auto result = meta_detail::unary_type_trait(types_, q, r.type);
            if (auto t = std::get_if<TypeId>(&result))
            {
                return intern_reflection({ReflectKind::Type, *t});
            }
            return pred(std::get<bool>(result));
        }
        switch (q)
        {
            case Q::IsNonstaticDataMember:
                return pred(entity && d && data_members_.contains(r.symbol));
            case Q::HasDefaultMemberInitializer:
            {
                auto it = reflected_fields_.find(r.symbol);
                if (entity && data_members_.contains(r.symbol)
                    && it == reflected_fields_.end())
                {
                    fail(Error::Unsupported, "unindexed reflected field");
                }
                return pred(
                    entity && it != reflected_fields_.end()
                    && it->second.has_initializer
                );
            }
            case Q::IsEnumerator:
                return pred(entity && d && d->kind == NameKind::Enumerator);
            case Q::IsClassMember:
            case Q::IsPublic:
            case Q::IsProtected:
            case Q::IsPrivate:
            {
                auto                  field = reflected_fields_.find(r.symbol);
                std::optional<Access> access;
                if (entity && field != reflected_fields_.end())
                {
                    access = field->second.access;
                }
                else if (is_base)
                {
                    auto* rec = types_.record(r.type);
                    if (rec && r.sub_index < rec->bases.size())
                    {
                        access = rec->bases[r.sub_index].access;
                    }
                }
                else if (is_method)
                {
                    auto it = record_methods_.find(types_.get(r.type).entity);
                    if (it != record_methods_.end()
                        && r.sub_index < it->second.size())
                    {
                        access = it->second[r.sub_index].access;
                    }
                }
                else if (is_special && special_ptr)
                {
                    access = special_ptr->access;
                }
                else if (entity && static_data_members_.contains(r.symbol))
                {
                    access = Access::Public;
                }
                else if (
                    d && type && type_alias_symbols_.contains(r.symbol)
                    && reflected_class_scopes_.contains(d->declaring_scope)
                )
                {
                    access = Access::Public;
                }
                else if (entity && data_members_.contains(r.symbol))
                {
                    fail(Error::Unsupported, "unindexed reflected field");
                }
                else if (
                    d && reflected_class_scopes_.contains(d->declaring_scope)
                )
                {
                    access = Access::Public;
                }
                return pred(
                    access
                    && ((q == Q::IsClassMember && !is_base)
                        || (q == Q::IsPublic && *access == Access::Public)
                        || (q == Q::IsProtected && *access == Access::Protected)
                        || (q == Q::IsPrivate && *access == Access::Private))
                );
            }
            case Q::ParentOf:
            {
                auto field = reflected_fields_.find(r.symbol);
                if (entity && field != reflected_fields_.end())
                {
                    return intern_reflection(
                        {ReflectKind::Type, field->second.owner}
                    );
                }
                if (is_base || is_method || is_special)
                {
                    return intern_reflection({ReflectKind::Type, r.type});
                }
                if (entity && d && d->kind == NameKind::Enumerator)
                {
                    return intern_reflection({ReflectKind::Type, d->type});
                }
                if (type && d && type_alias_symbols_.contains(r.symbol))
                {
                    auto it = reflected_class_scopes_.find(d->declaring_scope);
                    if (it != reflected_class_scopes_.end())
                    {
                        return intern_reflection(
                            {ReflectKind::Type, it->second}
                        );
                    }
                }
                if (d && d->declaring_scope)
                {
                    if (auto it =
                            reflected_class_scopes_.find(d->declaring_scope);
                        it != reflected_class_scopes_.end())
                    {
                        return intern_reflection(
                            {ReflectKind::Type, it->second}
                        );
                    }
                    if (!scopes_.parent(d->declaring_scope))
                    {
                        return intern_reflection({ReflectKind::GlobalScope});
                    }
                    for (auto p = scopes_.parent(d->declaring_scope); p;
                         p      = scopes_.parent(p))
                    {
                        for (auto s : scopes_.declarations(p))
                        {
                            if (scopes_.get(s).kind == NameKind::Namespace
                                && scopes_.get(s).member_scope
                                       == d->declaring_scope)
                            {
                                return intern_reflection(
                                    {ReflectKind::Entity, {}, s}
                                );
                            }
                        }
                    }
                }
                fail(
                    Error::Unsupported,
                    "parent_of outside indexed class/enum member subset"
                );
            }
            case Q::IsBase:
                return pred(is_base);
            case Q::IsVirtual:
            {
                if (is_base)
                {
                    auto* rec = types_.record(r.type);
                    return pred(
                        rec && r.sub_index < rec->bases.size()
                        && rec->bases[r.sub_index].is_virtual
                    );
                }
                if (is_method)
                {
                    auto it = record_methods_.find(types_.get(r.type).entity);
                    return pred(
                        it != record_methods_.end()
                        && r.sub_index < it->second.size()
                        && it->second[r.sub_index].dispatch != vm::invalid
                    );
                }
                return pred(false);
            }
            case Q::IsOverride:
            {
                if (!is_method)
                {
                    return pred(false);
                }
                auto it = record_methods_.find(types_.get(r.type).entity);
                if (it == record_methods_.end()
                    || r.sub_index >= it->second.size()
                    || it->second[r.sub_index].dispatch == vm::invalid)
                {
                    return pred(false);
                }
                auto& m   = it->second[r.sub_index];
                auto* rec = types_.record(r.type);
                if (!rec)
                {
                    return pred(false);
                }
                bool overrides = false;
                for (auto& b : rec->bases)
                {
                    if (auto bit =
                            record_methods_.find(types_.get(b.type).entity);
                        bit != record_methods_.end())
                    {
                        for (auto& bm : bit->second)
                        {
                            if (bm.dispatch != vm::invalid && bm.name == m.name
                                && bm.declaration.type == m.declaration.type
                                && bm.cv == m.cv && bm.ref == m.ref)
                            {
                                overrides = true;
                            }
                        }
                    }
                }
                return pred(overrides);
            }
            case Q::IsFinal:
            {
                if (type && k == K::Record)
                {
                    return pred(
                        final_records_.contains(types_.get(r.type).entity)
                    );
                }
                if (is_method)
                {
                    auto it = record_methods_.find(types_.get(r.type).entity);
                    return pred(
                        it != record_methods_.end()
                        && r.sub_index < it->second.size()
                        && it->second[r.sub_index].final_
                    );
                }
                return pred(false);
            }
            case Q::IsPolymorphicType:
            {
                if (!type || k != K::Record)
                {
                    return pred(false);
                }
                auto* rec = types_.record(r.type);
                return pred(rec && rec->traits.polymorphic);
            }
            case Q::IsAbstractType:
            {
                if (!type || k != K::Record)
                {
                    return pred(false);
                }
                return pred(abstract_record(r.type));
            }
            case Q::IsEmptyType:
            {
                if (!type || k != K::Record)
                {
                    return pred(false);
                }
                auto* rec = types_.record(r.type);
                if (!rec || rec->is_union || rec->traits.polymorphic
                    || !rec->members.empty())
                {
                    return pred(false);
                }
                for (auto& b : rec->bases)
                {
                    auto* br = types_.record(b.type);
                    if (!br || !br->members.empty() || br->traits.polymorphic)
                    {
                        return pred(false);
                    }
                }
                return pred(true);
            }
            case Q::IsAggregateType:
            {
                if (!type)
                {
                    return pred(false);
                }
                if (k == K::Array)
                {
                    return pred(true);
                }
                if (k != K::Record)
                {
                    return pred(false);
                }
                auto* rec = types_.record(r.type);
                return pred(rec && rec->aggregate);
            }
            case Q::HasVirtualDestructor:
            {
                if (!type || k != K::Record)
                {
                    return pred(false);
                }
                auto it = record_operations_.find(types_.get(r.type).entity);
                return pred(
                    it != record_operations_.end()
                    && it->second.destructor.has_value()
                    && it->second.destructor->is_virtual
                );
            }
            case Q::IsCompleteType:
            {
                if (!type)
                {
                    return pred(false);
                }
                if (types_.is_void(r.type))
                {
                    return pred(false);
                }
                if (k == K::Array)
                {
                    return pred(types_.get(r.type).extent != 0);
                }
                if (k == K::Record)
                {
                    return pred(types_.record(r.type) != nullptr);
                }
                if (k == K::Dependent)
                {
                    return pred(false);
                }
                return pred(true);
            }
            case Q::IsClassTemplate:
                return pred(
                    entity && d
                    && (record_templates_.contains(r.symbol)
                        || ast_class_templates_.contains(r.symbol))
                );
            case Q::IsFunctionTemplate:
                return pred(
                    entity && d
                    && (function_templates_.contains(r.symbol)
                        || ast_function_templates_.contains(r.symbol))
                );
            case Q::IsVariableTemplate:
                return pred(
                    entity && d && variable_templates_.contains(r.symbol)
                );
            case Q::IsAliasTemplate:
                return pred(
                    entity && d
                    && (unary_alias_templates_.contains(r.symbol)
                        || ast_alias_templates_.contains(r.symbol))
                );
            case Q::IsConcept:
                return pred(entity && d && d->kind == NameKind::Concept);
            case Q::HasTemplateArguments:
            {
                if (type)
                {
                    return pred(record_specialization_info_.contains(r.type));
                }
                if (entity && r.symbol)
                {
                    return pred(
                        function_specialization_info_.contains(r.symbol)
                        || instance_primaries_.contains(r.symbol)
                    );
                }
                return pred(false);
            }
            case Q::TemplateOf:
            {
                if (type)
                {
                    auto it = record_specialization_info_.find(r.type);
                    if (it != record_specialization_info_.end())
                    {
                        return intern_reflection(
                            {ReflectKind::Entity, {}, it->second.primary}
                        );
                    }
                }
                if (entity && r.symbol)
                {
                    if (auto it = function_specialization_info_.find(r.symbol);
                        it != function_specialization_info_.end())
                    {
                        return intern_reflection(
                            {ReflectKind::Entity, {}, it->second.primary}
                        );
                    }
                    if (auto it = instance_primaries_.find(r.symbol);
                        it != instance_primaries_.end())
                    {
                        return intern_reflection(
                            {ReflectKind::Entity, {}, it->second}
                        );
                    }
                }
                fail(
                    Error::Type,
                    "template_of requires a template specialization"
                );
            }
            case Q::HasIdentifier:
                return pred(!reflection_identifier(r).empty());
            case Q::IsConstructor:
                return pred(is_special && r.sub_index > 0);
            case Q::IsDestructor:
                return pred(is_special && r.sub_index == 0);
            case Q::IsSpecialMemberFunction:
                return pred(
                    is_special
                    || (is_method
                        && record_methods_.contains(types_.get(r.type).entity)
                        && record_methods_
                                   .at(types_.get(r.type).entity)[r.sub_index]
                                   .name
                               == "operator=")
                );
            case Q::SizeOf:
            {
                if (type)
                {
                    return sz(object_layout(types_, r.type, 4096, true).size);
                }
                if (entity && d && data_members_.contains(r.symbol))
                {
                    return sz(object_layout(types_, d->type, 4096, true).size);
                }
                if (is_base)
                {
                    auto* rec = types_.record(r.type);
                    if (rec && r.sub_index < rec->bases.size())
                    {
                        return sz(object_layout(
                                      types_,
                                      rec->bases[r.sub_index].type,
                                      4096,
                                      true
                        )
                                      .size);
                    }
                }
                fail(
                    Error::Type,
                    "size_of requires a complete type, data member, or base"
                );
            }
            case Q::AlignmentOf:
            {
                if (type)
                {
                    return sz(
                        object_layout(types_, r.type, 4096, true).alignment
                    );
                }
                if (entity && d && data_members_.contains(r.symbol))
                {
                    return sz(
                        object_layout(types_, d->type, 4096, true).alignment
                    );
                }
                if (is_base)
                {
                    auto* rec = types_.record(r.type);
                    if (rec && r.sub_index < rec->bases.size())
                    {
                        return sz(object_layout(
                                      types_,
                                      rec->bases[r.sub_index].type,
                                      4096,
                                      true
                        )
                                      .alignment);
                    }
                }
                fail(
                    Error::Type,
                    "alignment_of requires a complete type, data member, or "
                    "base"
                );
            }
            case Q::OffsetOf:
            {
                if (entity && d && data_members_.contains(r.symbol))
                {
                    auto fit = reflected_fields_.find(r.symbol);
                    if (fit != reflected_fields_.end())
                    {
                        auto* rec = types_.record(fit->second.owner);
                        if (rec)
                        {
                            for (auto& m : rec->members)
                            {
                                if (m.name == d->name)
                                {
                                    return sz(m.offset);
                                }
                            }
                        }
                    }
                }
                if (is_base)
                {
                    auto* rec = types_.record(r.type);
                    if (rec && r.sub_index < rec->bases.size())
                    {
                        return sz(rec->bases[r.sub_index].offset);
                    }
                }
                fail(
                    Error::Type,
                    "offset_of requires a non-static data member or base"
                );
            }
            case Q::IsType:
                return pred(type);
            case Q::IsNamespace:
                return pred(
                    r.kind == ReflectKind::GlobalScope
                    || (entity && d && d->kind == NameKind::Namespace)
                );
            case Q::IsVariable:
                return pred(
                    entity && d && d->kind == NameKind::Variable
                    && !data_members_.contains(r.symbol)
                );
            case Q::IsFunction:
                return pred(
                    (entity && d && d->kind == NameKind::Function) || is_method
                    || is_special
                );
            case Q::IsTypeAlias:
                return pred(
                    type && r.symbol && type_alias_symbols_.contains(r.symbol)
                );
            case Q::IsNamespaceAlias:
                return pred(
                    entity && r.symbol && namespace_aliases_.contains(r.symbol)
                );
            case Q::IsTemplate:
                return pred(
                    entity && d
                    && (d->kind == NameKind::Template
                        || d->kind == NameKind::Concept)
                );
            case Q::IsValue:
                return pred(
                    entity
                    && ((d && d->kind == NameKind::Enumerator)
                        || (r.symbol
                            && reflected_constants_.contains(r.symbol.slot)))
                );
            case Q::IsObject:
                return pred(
                    entity && d && d->kind == NameKind::Variable
                    && !data_members_.contains(r.symbol)
                );
            case Q::IsBitField:
                return pred(
                    entity && data_members_.contains(r.symbol)
                    && reflected_fields_.contains(r.symbol)
                    && reflected_fields_.at(r.symbol).is_bitfield
                );
            case Q::IsStaticMember:
                return pred(
                    entity && d
                    && (static_data_members_.contains(r.symbol)
                        || (d->kind == NameKind::Function && d->declaring_scope
                            && reflected_class_scopes_.contains(
                                d->declaring_scope
                            )))
                );
            case Q::IsNamespaceMember:
                return pred(
                    entity && d && d->declaring_scope
                    && (!scopes_.parent(d->declaring_scope)
                        || namespace_scopes_.contains(d->declaring_scope))
                );
            case Q::IsConversionFunction:
                return pred(
                    is_method
                    && record_methods_.contains(types_.get(r.type).entity)
                    && record_methods_
                           .at(types_.get(r.type).entity)[r.sub_index]
                           .conversion
                );
            case Q::IsOperatorFunction:
                return pred(
                    (is_method
                     && record_methods_.contains(types_.get(r.type).entity)
                     && record_methods_
                            .at(types_.get(r.type).entity)[r.sub_index]
                            .name.starts_with("operator"))
                    || (entity && d && d->kind == NameKind::Function
                        && d->name.starts_with("operator"))
                );
            case Q::IsPureVirtual:
                return pred(
                    is_method
                    && record_methods_.contains(types_.get(r.type).entity)
                    && record_methods_
                           .at(types_.get(r.type).entity)[r.sub_index]
                           .pure
                );
            case Q::IsDeleted:
                return pred(
                    (is_method
                     && record_methods_.contains(types_.get(r.type).entity)
                     && record_methods_
                            .at(types_.get(r.type).entity)[r.sub_index]
                            .deleted)
                    || (is_special && special_ptr
                        && special_ptr->body == SpecialBody::Deleted)
                );
            case Q::IsDefaulted:
                return pred(
                    (is_special && special_ptr
                     && special_ptr->body == SpecialBody::Defaulted)
                    || (is_method
                        && record_methods_.contains(types_.get(r.type).entity)
                        && !record_methods_
                                .at(types_.get(r.type).entity)[r.sub_index]
                                .body
                        && !record_methods_
                                .at(types_.get(r.type).entity)[r.sub_index]
                                .deleted)
                );
            case Q::IsExplicit:
                return pred(
                    (is_method
                     && record_methods_.contains(types_.get(r.type).entity)
                     && record_methods_
                            .at(types_.get(r.type).entity)[r.sub_index]
                            .explicit_)
                    || (is_special && special_ptr && special_ptr->explicit_)
                );
            case Q::IsNoexcept:
            {
                TypeId fn_t{};
                if (is_method)
                {
                    auto it = record_methods_.find(types_.get(r.type).entity);
                    if (it != record_methods_.end()
                        && r.sub_index < it->second.size())
                    {
                        fn_t = it->second[r.sub_index].declaration.type;
                    }
                }
                else if (is_special && special_ptr)
                {
                    fn_t = special_ptr->signature;
                }
                else if (entity && d && d->kind == NameKind::Function)
                {
                    fn_t = d->type;
                }
                return pred(
                    fn_t && types_.get(fn_t).kind == TypeKind::Function
                    && types_.get(fn_t).noexcept_
                );
            }
            case Q::IsConst:
                return pred(
                    is_method
                    && record_methods_.contains(types_.get(r.type).entity)
                    && contains(
                        record_methods_
                            .at(types_.get(r.type).entity)[r.sub_index]
                            .cv,
                        CV::Const
                    )
                );
            case Q::IsVolatile:
                return pred(
                    is_method
                    && record_methods_.contains(types_.get(r.type).entity)
                    && contains(
                        record_methods_
                            .at(types_.get(r.type).entity)[r.sub_index]
                            .cv,
                        CV::Volatile
                    )
                );
            case Q::IsMutableMember:
                return pred(
                    entity && data_members_.contains(r.symbol)
                    && reflected_fields_.contains(r.symbol)
                    && reflected_fields_.at(r.symbol).is_mutable
                );
            case Q::HasParent:
                return pred(
                    r.kind != ReflectKind::GlobalScope
                    && (!type || (d && type_alias_symbols_.contains(r.symbol)))
                    && (!r.symbol
                        || (!reflected_constants_.contains(r.symbol.slot)
                            && !data_member_spec_ids_.contains(r.symbol.slot)))
                );
            case Q::IsVarargFunction:
            {
                TypeId fn_t{};
                if (is_method)
                {
                    auto it = record_methods_.find(types_.get(r.type).entity);
                    if (it != record_methods_.end()
                        && r.sub_index < it->second.size())
                    {
                        fn_t = it->second[r.sub_index].declaration.type;
                    }
                }
                else if (is_special && special_ptr)
                {
                    fn_t = special_ptr->signature;
                }
                else if (entity && d && d->kind == NameKind::Function)
                {
                    fn_t = d->type;
                }
                return pred(
                    fn_t && types_.get(fn_t).kind == TypeKind::Function
                    && types_.get(fn_t).variadic
                );
            }
            case Q::HasDefaultArgument:
            {
                if (r.kind == ReflectKind::Parameter
                    && r.sub_index < reflected_parameters_.size())
                {
                    return pred(reflected_parameters_[r.sub_index].has_default);
                }
                return pred(false);
            }
            case Q::BitSizeOf:
            {
                if (entity && data_members_.contains(r.symbol))
                {
                    auto fit = reflected_fields_.find(r.symbol);
                    if (fit != reflected_fields_.end()
                        && fit->second.is_bitfield)
                    {
                        return sz(fit->second.bit_width);
                    }
                    return sz(
                        object_layout(types_, d->type, 4096, true).size * 8
                    );
                }
                if (type)
                {
                    return sz(
                        object_layout(types_, r.type, 4096, true).size * 8
                    );
                }
                fail(
                    Error::Type,
                    "bit_size_of requires a type, data member, or bit-field"
                );
            }
            case Q::ReturnTypeOf:
            {
                TypeId fn_t{};
                if (is_method)
                {
                    auto it = record_methods_.find(types_.get(r.type).entity);
                    if (it != record_methods_.end()
                        && r.sub_index < it->second.size())
                    {
                        fn_t = it->second[r.sub_index].declaration.type;
                    }
                }
                else if (entity && d && d->kind == NameKind::Function)
                {
                    fn_t = d->type;
                }
                if (!fn_t || types_.get(fn_t).kind != TypeKind::Function)
                {
                    fail(Error::Type, "return_type_of requires a function");
                }
                return intern_reflection(
                    {ReflectKind::Type, types_.get(fn_t).element}
                );
            }
            case Q::IsVoidType:
                return pred(type && types_.is_void(r.type));
            case Q::IsIntegralType:
                return pred(type && bool(types_.integral(r.type)));
            case Q::IsFloatingPointType:
                return pred(type && types_.floating(r.type));
            case Q::IsPointerType:
                return pred(k == K::Pointer);
            case Q::IsArrayType:
                return pred(k == K::Array);
            case Q::IsLvalueReferenceType:
                return pred(k == K::LReference);
            case Q::IsRvalueReferenceType:
                return pred(k == K::RReference);
            case Q::IsEnumType:
                return pred(k == K::Enum);
            case Q::IsFunctionType:
                return pred(k == K::Function);
            case Q::IsReflectionType:
                return pred(k == K::MetaInfo);
            case Q::IsClassType:
            case Q::IsUnionType:
            {
                if (k != K::Record)
                {
                    return pred(false);
                }
                auto record = types_.record(r.type);
                auto key    = record_keys_.find(types_.get(r.type).entity);
                if (!record && key == record_keys_.end())
                {
                    fail(Error::Unsupported, "record kind not established");
                }
                bool u = record ? record->is_union : key->second;
                return pred(q == Q::IsUnionType ? u : !u);
            }
            case Q::TypeOf:
            {
                if (is_base)
                {
                    auto* rec = types_.record(r.type);
                    if (!rec || r.sub_index >= rec->bases.size())
                    {
                        fail(Error::Conflict, "invalid base reflection");
                    }
                    return intern_reflection(
                        {ReflectKind::Type, rec->bases[r.sub_index].type}
                    );
                }
                if (is_method)
                {
                    auto it = record_methods_.find(types_.get(r.type).entity);
                    if (it == record_methods_.end()
                        || r.sub_index >= it->second.size())
                    {
                        fail(Error::Conflict, "invalid method reflection");
                    }
                    return intern_reflection(
                        {ReflectKind::Type,
                         it->second[r.sub_index].declaration.type}
                    );
                }
                if (is_special && special_ptr)
                {
                    return intern_reflection(
                        {ReflectKind::Type, special_ptr->signature}
                    );
                }
                if (entity && r.symbol)
                {
                    if (auto cit = reflected_constants_.find(r.symbol.slot);
                        cit != reflected_constants_.end())
                    {
                        return intern_reflection(
                            {ReflectKind::Type, cit->second.first}
                        );
                    }
                }
                if (r.kind == ReflectKind::Parameter
                    && r.sub_index < reflected_parameters_.size())
                {
                    return intern_reflection(
                        {ReflectKind::Type,
                         reflected_parameters_[r.sub_index].type}
                    );
                }
                if (!entity || !d || !d->type
                    || (d->kind != NameKind::Variable
                        && d->kind != NameKind::Function
                        && d->kind != NameKind::Enumerator))
                {
                    fail(
                        Error::Type,
                        "type_of requires reflected typed entity"
                    );
                }
                return intern_reflection({ReflectKind::Type, d->type});
            }
            case Q::Dealias:
                if (type)
                {
                    return intern_reflection({ReflectKind::Type, r.type});
                }
                if (entity && r.symbol && namespace_aliases_.contains(r.symbol))
                {
                    auto it = namespace_alias_targets_.find(r.symbol);
                    if (it == namespace_alias_targets_.end())
                    {
                        fail(Error::Conflict, "missing namespace alias target");
                    }
                    return intern_reflection(
                        {ReflectKind::Entity, {}, it->second}
                    );
                }
                return value;
            default:
                fail(Error::InvalidBytecode, "unknown meta query");
        }
    }

    bool Session::is_derived_from_record(TypeId derived, TypeId base) const
    {
        if (derived == base)
        {
            return true;
        }
        auto* rec = types_.record(derived);
        if (!rec)
        {
            return false;
        }
        std::vector<TypeId> stack;
        for (auto& b : rec->bases)
        {
            stack.push_back(b.type);
        }
        std::set<TypeId> seen;
        while (!stack.empty())
        {
            auto cur = stack.back();
            stack.pop_back();
            if (cur == base)
            {
                return true;
            }
            if (!seen.insert(cur).second)
            {
                continue;
            }
            if (auto* r = types_.record(cur))
            {
                for (auto& b : r->bases)
                {
                    stack.push_back(b.type);
                }
            }
        }
        return false;
    }

    bool Session::is_accessible_reflection(
        Reflection const& r,
        AccessContext     ctx
    ) const
    {
        if (ctx.mode == AccessMode::Unchecked)
        {
            return true;
        }
        std::optional<Access> access;
        TypeId                owner{};
        if (r.kind == ReflectKind::Entity && r.symbol)
        {
            if (auto it = reflected_fields_.find(r.symbol);
                it != reflected_fields_.end())
            {
                owner  = it->second.owner;
                access = it->second.access;
            }
        }
        else if (r.kind == ReflectKind::Base)
        {
            if (auto* rec = types_.record(r.type);
                rec && r.sub_index < rec->bases.size())
            {
                owner  = r.type;
                access = rec->bases[r.sub_index].access;
            }
        }
        else if (r.kind == ReflectKind::Method)
        {
            if (auto it = record_methods_.find(types_.get(r.type).entity);
                it != record_methods_.end() && r.sub_index < it->second.size())
            {
                owner  = r.type;
                access = it->second[r.sub_index].access;
            }
        }
        else if (r.kind == ReflectKind::SpecialMethod)
        {
            if (auto oit = record_operations_.find(types_.get(r.type).entity);
                oit != record_operations_.end())
            {
                if (r.sub_index == 0 && oit->second.destructor)
                {
                    owner  = r.type;
                    access = oit->second.destructor->access;
                }
                else if (
                    r.sub_index > 0
                    && r.sub_index - 1 < oit->second.constructors.size()
                )
                {
                    owner  = r.type;
                    access = oit->second.constructors[r.sub_index - 1].access;
                }
            }
        }
        if (!access || *access == Access::Public)
        {
            return true;
        }
        if (ctx.mode == AccessMode::Unprivileged)
        {
            return false;
        }
        auto check_class = [&](TypeId c) -> bool
        {
            if (!c)
            {
                return false;
            }
            if (c == owner)
            {
                return true;
            }
            if (*access == Access::Protected
                && is_derived_from_record(c, owner))
            {
                return true;
            }
            if (auto fit = record_friends_.find(types_.get(owner).entity);
                fit != record_friends_.end()
                && fit->second.contains(types_.get(c).entity))
            {
                return true;
            }
            return false;
        };
        if (ctx.mode == AccessMode::Via)
        {
            return check_class(ctx.via_class);
        }
        for (auto s = ctx.current_scope; s; s = scopes_.parent(s))
        {
            if (auto it = reflected_class_scopes_.find(s);
                it != reflected_class_scopes_.end() && check_class(it->second))
            {
                return true;
            }
        }
        return false;
    }

    std::vector<Session::Reflection> Session::collect_meta_sequence_internal(
        Reflection const& target,
        NativeMetaSpecial kind,
        AccessContext     ctx
    ) const
    {
        std::vector<Reflection> out;
        if (kind == NativeMetaSpecial::NonstaticDataMembersOf)
        {
            if (target.kind != ReflectKind::Type
                || types_.get(target.type).kind != TypeKind::Record)
            {
                fail(
                    Error::Type,
                    "nonstatic_data_members_of requires class type"
                );
            }
            auto it =
                reflected_record_order_.find(types_.get(target.type).entity);
            if (it == reflected_record_order_.end())
            {
                fail(
                    Error::Unsupported,
                    "nonstatic_data_members_of requires completed indexed "
                    "record"
                );
            }
            for (auto sym : it->second)
            {
                Reflection r{ReflectKind::Entity, {}, sym};
                if (is_accessible_reflection(r, ctx))
                {
                    out.push_back(r);
                }
            }
        }
        else if (kind == NativeMetaSpecial::BasesOf)
        {
            if (target.kind != ReflectKind::Type
                || types_.get(target.type).kind != TypeKind::Record)
            {
                fail(Error::Type, "bases_of requires class type");
            }
            auto* rec = types_.record(target.type);
            if (!rec)
            {
                fail(Error::Unsupported, "bases_of requires completed record");
            }
            for (std::uint32_t i = 0; i < rec->bases.size(); ++i)
            {
                Reflection r{ReflectKind::Base, target.type, {}, true, i};
                if (is_accessible_reflection(r, ctx))
                {
                    out.push_back(r);
                }
            }
        }
        else if (kind == NativeMetaSpecial::MemberFunctionsOf)
        {
            if (target.kind != ReflectKind::Type
                || types_.get(target.type).kind != TypeKind::Record)
            {
                fail(Error::Type, "member_functions_of requires class type");
            }
            auto entity = types_.get(target.type).entity;
            if (auto it = record_methods_.find(entity);
                it != record_methods_.end())
            {
                for (std::uint32_t i = 0; i < it->second.size(); ++i)
                {
                    Reflection r{ReflectKind::Method, target.type, {}, true, i};
                    if (is_accessible_reflection(r, ctx))
                    {
                        out.push_back(r);
                    }
                }
            }
            if (auto oit = record_operations_.find(entity);
                oit != record_operations_.end())
            {
                for (std::uint32_t ci = 0; ci < oit->second.constructors.size();
                     ++ci)
                {
                    Reflection r{
                        ReflectKind::SpecialMethod,
                        target.type,
                        {},
                        true,
                        ci + 1
                    };
                    if (is_accessible_reflection(r, ctx))
                    {
                        out.push_back(r);
                    }
                }
                if (oit->second.destructor)
                {
                    Reflection
                        r{ReflectKind::SpecialMethod, target.type, {}, true, 0};
                    if (is_accessible_reflection(r, ctx))
                    {
                        out.push_back(r);
                    }
                }
            }
        }
        else if (kind == NativeMetaSpecial::StaticDataMembersOf)
        {
            if (target.kind != ReflectKind::Type
                || types_.get(target.type).kind != TypeKind::Record)
            {
                fail(Error::Type, "static_data_members_of requires class type");
            }
            auto entity = types_.get(target.type).entity;
            if (auto sit = nominal_scopes_.find(entity);
                sit != nominal_scopes_.end())
            {
                for (auto sym : scopes_.declarations(sit->second))
                {
                    if (static_data_members_.contains(sym))
                    {
                        Reflection r{ReflectKind::Entity, {}, sym};
                        if (is_accessible_reflection(r, ctx))
                        {
                            out.push_back(r);
                        }
                    }
                }
            }
        }
        else if (kind == NativeMetaSpecial::ParametersOf)
        {
            TypeId            fn_t{};
            std::vector<bool> defs;
            if (target.kind == ReflectKind::Entity && target.symbol
                && scopes_.get(target.symbol).kind == NameKind::Function)
            {
                fn_t     = scopes_.get(target.symbol).type;
                auto dit = function_default_exprs_.find(target.symbol);
                auto df  = function_defaults_.find(target.symbol);
                auto n   = types_.get(fn_t).parameters.size();
                defs.resize(n, false);
                for (std::size_t i = 0; i < n; ++i)
                {
                    if (dit != function_default_exprs_.end()
                        && i < dit->second.size() && dit->second[i].first)
                    {
                        defs[i] = true;
                    }
                    if (df != function_defaults_.end() && i < df->second.size()
                        && df->second[i])
                    {
                        defs[i] = true;
                    }
                }
            }
            else if (target.kind == ReflectKind::Method)
            {
                auto it = record_methods_.find(types_.get(target.type).entity);
                if (it != record_methods_.end()
                    && target.sub_index < it->second.size())
                {
                    fn_t     = it->second[target.sub_index].declaration.type;
                    auto dit = method_default_exprs_.find(
                        it->second[target.sub_index].function
                    );
                    auto n = types_.get(fn_t).parameters.size();
                    defs.resize(n, false);
                    if (dit != method_default_exprs_.end())
                    {
                        for (std::size_t i = 0; i < n && i < dit->second.size();
                             ++i)
                        {
                            defs[i] = bool(dit->second[i].first);
                        }
                    }
                }
            }
            if (!fn_t || types_.get(fn_t).kind != TypeKind::Function)
            {
                fail(Error::Type, "parameters_of requires a function");
            }
            auto& ps   = types_.get(fn_t).parameters;
            auto* self = const_cast<Session*>(this);
            for (std::size_t i = 0; i < ps.size(); ++i)
            {
                std::uint32_t slot =
                    std::uint32_t(self->reflected_parameters_.size());
                self->reflected_parameters_.push_back(
                    {ps[i],
                     target.type,
                     target.symbol,
                     target.sub_index,
                     std::uint32_t(i),
                     i < defs.size() && defs[i],
                     {}}
                );
                out.push_back(
                    {ReflectKind::Parameter, ps[i], target.symbol, true, slot}
                );
            }
        }
        else if (kind == NativeMetaSpecial::AnnotationsOf)
        {
            auto* self = const_cast<Session*>(this);
            if (target.symbol)
            {
                if (auto ait = symbol_annotations_.find(target.symbol);
                    ait != symbol_annotations_.end())
                {
                    for (std::size_t i = 0; i < ait->second.size(); ++i)
                    {
                        SymbolId syn_sym{
                            target.symbol.owner ? target.symbol.owner : 1u,
                            std::uint32_t(
                                0x70000000u + self->reflected_constants_.size()
                                + 1
                            )
                        };
                        self->reflected_constants_.emplace(
                            syn_sym.slot,
                            ait->second[i]
                        );
                        out.push_back(
                            {ReflectKind::Entity, ait->second[i].first, syn_sym}
                        );
                    }
                }
            }
            else if (target.kind == ReflectKind::Type)
            {
                if (auto nit =
                        nominal_scopes_.find(types_.get(target.type).entity);
                    nit != nominal_scopes_.end())
                {
                    auto par = scopes_.parent(nit->second);
                    if (par)
                    {
                        for (auto s : scopes_.declarations(par))
                        {
                            if (scopes_.get(s).kind == NameKind::Type
                                && scopes_.get(s).type == target.type)
                            {
                                if (auto ait = symbol_annotations_.find(s);
                                    ait != symbol_annotations_.end())
                                {
                                    for (std::size_t i = 0;
                                         i < ait->second.size();
                                         ++i)
                                    {
                                        SymbolId syn_sym{
                                            par.owner,
                                            std::uint32_t(
                                                0x70000000u
                                                + self->reflected_constants_
                                                      .size()
                                                + 1
                                            )
                                        };
                                        self->reflected_constants_.emplace(
                                            syn_sym.slot,
                                            ait->second[i]
                                        );
                                        out.push_back(
                                            {ReflectKind::Entity,
                                             ait->second[i].first,
                                             syn_sym}
                                        );
                                    }
                                }
                                break;
                            }
                        }
                    }
                }
            }
        }
        else if (kind == NativeMetaSpecial::EnumeratorsOf)
        {
            if (target.kind != ReflectKind::Type
                || types_.get(target.type).kind != TypeKind::Enum)
            {
                fail(Error::Type, "enumerators_of requires enum type");
            }
            auto it =
                reflected_enum_order_.find(types_.get(target.type).entity);
            if (it == reflected_enum_order_.end())
            {
                fail(
                    Error::Unsupported,
                    "enumerators_of requires completed enum"
                );
            }
            for (auto sym : it->second)
            {
                out.push_back({ReflectKind::Entity, {}, sym});
            }
        }
        else if (kind == NativeMetaSpecial::TemplateArgumentsOf)
        {
            SpecializationInfo const* info = nullptr;
            if (target.kind == ReflectKind::Type)
            {
                if (auto it = record_specialization_info_.find(target.type);
                    it != record_specialization_info_.end())
                {
                    info = &it->second;
                }
            }
            else if (target.kind == ReflectKind::Entity && target.symbol)
            {
                if (auto it = function_specialization_info_.find(target.symbol);
                    it != function_specialization_info_.end())
                {
                    info = &it->second;
                }
            }
            if (!info)
            {
                fail(
                    Error::Type,
                    "template_arguments_of requires a template specialization"
                );
            }
            for (auto& a : info->args)
            {
                if (a.kind == templates::ArgKind::Type)
                {
                    out.push_back({ReflectKind::Type, a.type});
                }
                else if (
                    a.kind == templates::ArgKind::Meta && a.meta.valid()
                    && a.meta.owner == reflection_owner_
                    && a.meta.slot <= reflection_values_.size()
                )
                {
                    out.push_back(reflection_values_[a.meta.slot - 1]);
                }
            }
        }
        else if (kind == NativeMetaSpecial::MembersOf)
        {
            if (target.kind == ReflectKind::Type
                && types_.get(target.type).kind == TypeKind::Record)
            {
                auto entity = types_.get(target.type).entity;
                if (auto it = reflected_record_order_.find(entity);
                    it != reflected_record_order_.end())
                {
                    for (auto sym : it->second)
                    {
                        Reflection r{ReflectKind::Entity, {}, sym};
                        if (is_accessible_reflection(r, ctx))
                        {
                            out.push_back(r);
                        }
                    }
                }
                if (auto it = record_methods_.find(entity);
                    it != record_methods_.end())
                {
                    for (std::uint32_t i = 0; i < it->second.size(); ++i)
                    {
                        Reflection
                            r{ReflectKind::Method, target.type, {}, true, i};
                        if (is_accessible_reflection(r, ctx))
                        {
                            out.push_back(r);
                        }
                    }
                }
                if (auto oit = record_operations_.find(entity);
                    oit != record_operations_.end())
                {
                    for (std::uint32_t ci = 0;
                         ci < oit->second.constructors.size();
                         ++ci)
                    {
                        Reflection r{
                            ReflectKind::SpecialMethod,
                            target.type,
                            {},
                            true,
                            ci + 1
                        };
                        if (is_accessible_reflection(r, ctx))
                        {
                            out.push_back(r);
                        }
                    }
                    if (oit->second.destructor)
                    {
                        Reflection r{
                            ReflectKind::SpecialMethod,
                            target.type,
                            {},
                            true,
                            0
                        };
                        if (is_accessible_reflection(r, ctx))
                        {
                            out.push_back(r);
                        }
                    }
                }
                if (auto sit = nominal_scopes_.find(entity);
                    sit != nominal_scopes_.end())
                {
                    for (auto sym : scopes_.declarations(sit->second))
                    {
                        auto& d = scopes_.get(sym);
                        if (d.kind == NameKind::Type)
                        {
                            Reflection r{ReflectKind::Type, d.type, sym};
                            if (is_accessible_reflection(r, ctx))
                            {
                                out.push_back(r);
                            }
                        }
                        else if (static_data_members_.contains(sym))
                        {
                            Reflection r{ReflectKind::Entity, {}, sym};
                            if (is_accessible_reflection(r, ctx))
                            {
                                out.push_back(r);
                            }
                        }
                    }
                }
            }
            else if (
                target.kind == ReflectKind::Type
                && types_.get(target.type).kind == TypeKind::Enum
            )
            {
                if (auto it = reflected_enum_order_.find(
                        types_.get(target.type).entity
                    );
                    it != reflected_enum_order_.end())
                {
                    for (auto sym : it->second)
                    {
                        out.push_back({ReflectKind::Entity, {}, sym});
                    }
                }
            }
            else if (
                target.kind == ReflectKind::Entity && target.symbol
                && scopes_.get(target.symbol).kind == NameKind::Namespace
                && scopes_.get(target.symbol).member_scope
            )
            {
                for (auto sym : scopes_.declarations(
                         scopes_.get(target.symbol).member_scope
                     ))
                {
                    auto& d = scopes_.get(sym);
                    out.push_back(
                        d.kind == NameKind::Type
                            ? Reflection{ReflectKind::Type, d.type, sym}
                            : Reflection{ReflectKind::Entity, {}, sym}
                    );
                }
            }
            else
            {
                fail(
                    Error::Type,
                    "members_of requires class, enum, or namespace"
                );
            }
        }
        else
        {
            fail(Error::Type, "unsupported meta sequence operation");
        }
        return out;
    }

    std::string Session::canonical_type_key(TypeId id, std::size_t depth) const
    {
        if (depth > 64)
        {
            return "<depth>";
        }
        auto&       t = types_.get(id);
        std::string out;
        if (contains(t.cv, CV::Const))
        {
            out += "const ";
        }
        if (contains(t.cv, CV::Volatile))
        {
            out += "volatile ";
        }
        switch (t.kind)
        {
            case TypeKind::Builtin:
                out += "b" + std::to_string(unsigned(t.builtin));
                break;
            case TypeKind::MetaInfo:
                out += "std::meta::info";
                break;
            case TypeKind::Pointer:
                out += canonical_type_key(t.element, depth + 1) + "*";
                break;
            case TypeKind::LReference:
                out += canonical_type_key(t.element, depth + 1) + "&";
                break;
            case TypeKind::RReference:
                out += canonical_type_key(t.element, depth + 1) + "&&";
                break;
            case TypeKind::Array:
                out += canonical_type_key(t.element, depth + 1) + "["
                       + std::to_string(t.extent) + "]";
                break;
            case TypeKind::Function:
            {
                out += canonical_type_key(t.element, depth + 1) + "(";
                for (std::size_t i = 0; i < t.parameters.size(); ++i)
                {
                    if (i)
                    {
                        out += ",";
                    }
                    out += canonical_type_key(t.parameters[i], depth + 1);
                }
                out += ")";
                break;
            }
            case TypeKind::MemberPointer:
                out += "mptr(" + canonical_type_key(t.element, depth + 1) + ")";
                break;
            case TypeKind::Record:
            case TypeKind::Enum:
            {
                if (auto sit = record_specialization_info_.find(
                        types_.get(id).cv == CV::None ? id : id
                    );
                    sit != record_specialization_info_.end())
                {
                    out += canonical_symbol_key(sit->second.primary) + "<";
                    for (std::size_t i = 0; i < sit->second.args.size(); ++i)
                    {
                        if (i)
                        {
                            out += ",";
                        }
                        auto& a = sit->second.args[i];
                        if (a.kind == templates::ArgKind::Type)
                        {
                            out += canonical_type_key(a.type, depth + 1);
                        }
                        else
                        {
                            out += std::to_string(a.value.bits);
                        }
                    }
                    out += ">";
                    break;
                }
                auto it = nominal_scopes_.find(t.entity);
                if (it != nominal_scopes_.end())
                {
                    auto p = scopes_.parent(it->second);
                    if (p)
                    {
                        for (auto sym : scopes_.declarations(p))
                        {
                            if (scopes_.get(sym).kind == NameKind::Type
                                && scopes_.get(sym).type == id)
                            {
                                out += canonical_symbol_key(sym);
                                return out;
                            }
                        }
                    }
                }
                out += (t.kind == TypeKind::Record ? "record#" : "enum#")
                       + std::to_string(t.entity.slot);
                break;
            }
            default:
                out += "dep";
                break;
        }
        return out;
    }

    std::string Session::canonical_scope_key(ScopeId s) const
    {
        if (!s)
        {
            return "";
        }
        auto p = scopes_.parent(s);
        if (!p)
        {
            return "";
        }
        std::string prefix = canonical_scope_key(p);
        if (auto it = reflected_class_scopes_.find(s);
            it != reflected_class_scopes_.end())
        {
            auto& t = types_.get(it->second);
            for (auto sym : scopes_.declarations(p))
            {
                if (scopes_.get(sym).kind == NameKind::Type
                    && types_.get(scopes_.get(sym).type).entity == t.entity)
                {
                    return prefix + "::" + scopes_.get(sym).name;
                }
            }
        }
        for (auto sym : scopes_.declarations(p))
        {
            if (scopes_.get(sym).kind == NameKind::Namespace
                && scopes_.get(sym).member_scope == s)
            {
                return prefix + "::" + scopes_.get(sym).name;
            }
        }
        return prefix;
    }

    std::string Session::canonical_symbol_key(SymbolId sym) const
    {
        auto&       d = scopes_.get(sym);
        std::string mod;
        if (auto fit = files_.find(d.file);
            fit != files_.end() && fit->second.module.is_named_module()
            && !fit->second.module.name.empty())
        {
            mod = fit->second.module.name;
            if (!fit->second.module.partition.empty())
            {
                mod += ":" + fit->second.module.partition;
            }
            mod += "@";
        }
        std::string key =
            mod + canonical_scope_key(d.declaring_scope) + "::" + d.name;
        if (d.kind == NameKind::Function && d.type)
        {
            key += ":" + canonical_type_key(d.type);
        }
        return key;
    }

    StableMetaIdentity Session::compute_stable_identity(
        Reflection const& r
    ) const
    {
        std::string key;
        switch (r.kind)
        {
            case ReflectKind::GlobalScope:
                key = "global::";
                break;
            case ReflectKind::Type:
                if (r.symbol && type_alias_symbols_.contains(r.symbol))
                {
                    key = "alias:" + canonical_symbol_key(r.symbol);
                }
                else
                {
                    key = "type:" + canonical_type_key(r.type);
                }
                break;
            case ReflectKind::Entity:
                key =
                    r.symbol && reflected_constants_.contains(r.symbol.slot)
                        ? ("const:" + std::to_string(r.symbol.slot))
                    : r.symbol && data_member_spec_ids_.contains(r.symbol.slot)
                        ? ("dms:" + std::to_string(r.symbol.slot))
                        : ("entity:" + canonical_symbol_key(r.symbol));
                break;
            case ReflectKind::Base:
            {
                auto* rec = types_.record(r.type);
                key = "base:" + canonical_type_key(r.type) + "["
                      + std::to_string(r.sub_index) + "]->"
                      + (rec && r.sub_index < rec->bases.size()
                             ? canonical_type_key(rec->bases[r.sub_index].type)
                             : "?");
                break;
            }
            case ReflectKind::Method:
            {
                auto it = record_methods_.find(types_.get(r.type).entity);
                key = "method:" + canonical_type_key(r.type) + "::"
                      + (it != record_methods_.end()
                                 && r.sub_index < it->second.size()
                             ? it->second[r.sub_index].name + ":"
                                   + canonical_type_key(
                                       it->second[r.sub_index].declaration.type
                                   )
                             : "?");
                break;
            }
            case ReflectKind::SpecialMethod:
                key = "special:" + canonical_type_key(r.type) + "#"
                      + std::to_string(r.sub_index);
                break;
            case ReflectKind::Parameter:
                key = "param:" + std::to_string(r.sub_index);
                break;
        }
        return {fnv1a_64(key), std::move(key)};
    }

    bool Session::is_std_meta_intrinsic_scope(FileId file, ScopeId scope) const
    {
        if (!files_.contains(file) || files_.at(file).module.name != "std.meta")
        {
            return false;
        }
        for (auto s = scope; s; s = scopes_.parent(s))
        {
            auto p = scopes_.parent(s);
            if (!p)
            {
                continue;
            }
            for (auto sym : scopes_.declarations(p))
            {
                auto& d = scopes_.get(sym);
                if (d.member_scope == s
                    && (d.name == "meta" || d.name == "access_context"))
                {
                    return true;
                }
            }
        }
        return false;
    }

    void Session::bind_std_meta_function(
        SymbolId         sym,
        TypeId           signature,
        std::string_view name,
        bool             is_template
    )
    {
        (void)is_template;
        for (auto [ename, q] : meta_exports_)
        {
            if (ename == name)
            {
                native_meta_functions_.emplace(sym, q);
                auto id        = function_slot(sym, true);
                functions_[id] = {
                    2,
                    1,
                    true,
                    {{.op  = vm::Op::MetaQuery,
                      .dst = 1,
                      .a   = 0,
                      .aux = unsigned(q)},
                     {.op = vm::Op::Return, .a = 1}}
                };
                immediate_functions_.insert(sym);
                defined_functions_.insert(sym);
                ++stats_.functions;
                if (q == vm::MetaQuery::OffsetOf
                    && types_.get(signature).kind == TypeKind::Function
                    && types_.get(signature).element
                           == native_member_offset_type_)
                {
                    native_meta_specials_.emplace(
                        sym,
                        NativeMetaSpecial::OffsetOfRecord
                    );
                }
                return;
            }
        }
        std::optional<NativeMetaSpecial> sp;
        if (name == "identifier_of")
        {
            sp = NativeMetaSpecial::IdentifierOf;
        }
        else if (name == "display_string_of")
        {
            sp = NativeMetaSpecial::DisplayStringOf;
        }
        else if (name == "is_accessible")
        {
            sp = NativeMetaSpecial::IsAccessible;
        }
        else if (name == "members_of")
        {
            sp = NativeMetaSpecial::MembersOf;
        }
        else if (name == "nonstatic_data_members_of")
        {
            sp = NativeMetaSpecial::NonstaticDataMembersOf;
        }
        else if (name == "static_data_members_of")
        {
            sp = NativeMetaSpecial::StaticDataMembersOf;
        }
        else if (name == "bases_of")
        {
            sp = NativeMetaSpecial::BasesOf;
        }
        else if (name == "enumerators_of")
        {
            sp = NativeMetaSpecial::EnumeratorsOf;
        }
        else if (name == "member_functions_of")
        {
            sp = NativeMetaSpecial::MemberFunctionsOf;
        }
        else if (name == "template_arguments_of")
        {
            sp = NativeMetaSpecial::TemplateArgumentsOf;
        }
        else if (name == "parameters_of")
        {
            sp = NativeMetaSpecial::ParametersOf;
        }
        else if (name == "annotations_of")
        {
            sp = NativeMetaSpecial::AnnotationsOf;
        }
        else if (name == "define_aggregate")
        {
            sp = NativeMetaSpecial::DefineAggregate;
        }
        else if (name == "define_static_array")
        {
            sp = NativeMetaSpecial::DefineStaticArray;
        }
        else if (name == "define_static_object")
        {
            sp = NativeMetaSpecial::DefineStaticObject;
        }
        else if (name == "define_static_string")
        {
            sp = NativeMetaSpecial::DefineStaticString;
        }
        else if (name == "data_member_spec")
        {
            sp = NativeMetaSpecial::DataMemberSpec;
        }
        else if (name == "can_substitute")
        {
            sp = NativeMetaSpecial::CanSubstitute;
        }
        else if (name == "substitute")
        {
            sp = NativeMetaSpecial::Substitute;
        }
        else if (name == "extract")
        {
            sp = NativeMetaSpecial::Extract;
        }
        else if (name == "reflect_constant")
        {
            sp = NativeMetaSpecial::ReflectConstant;
        }
        else if (name == "unchecked")
        {
            sp = NativeMetaSpecial::AccessContextUnchecked;
        }
        else if (name == "current")
        {
            sp = NativeMetaSpecial::AccessContextCurrent;
        }
        else if (name == "unprivileged")
        {
            sp = NativeMetaSpecial::AccessContextUnprivileged;
        }
        if (sp)
        {
            native_meta_specials_.emplace(sym, *sp);
            immediate_functions_.insert(sym);
            defined_functions_.insert(sym);
            auto id        = function_slot(sym, true);
            functions_[id] = {
                2,
                std::uint32_t(types_.get(signature).parameters.size()),
                true,
                {{.op = vm::Op::NonConstant}}
            };
            ++stats_.functions;
        }
    }

    void Session::ensure_native_std(FileId file, ScopeId scope, NodeId origin)
    {
        if (!native_std_)
        {
            auto existing = scopes_.existing(scope, "std");
            if (!existing.empty())
            {
                bool from_std_module = std::ranges::all_of(
                    existing,
                    [&](SymbolId s)
                    {
                        auto& d = scopes_.get(s);
                        return d.kind == NameKind::Namespace
                               && files_.contains(d.file)
                               && (files_.at(d.file).module.name == "std"
                                   || files_.at(d.file).module.name.starts_with(
                                       "std."
                                   ));
                    }
                );
                if (!from_std_module)
                {
                    fail(
                        Error::Type,
                        "std module conflicts with existing std namespace"
                    );
                }
            }
            native_meta_module_ = native_meta_node(origin);
            auto root           = scopes_.create(file);
            auto std_scope      = scopes_.create(file, root);
            native_meta_scopes_.insert(std_scope);
            namespace_scopes_.insert(std_scope);
            scopes_.mark_native_namespace(std_scope);
            native_std_ = scopes_.declare(
                root,
                {"std",
                 NameKind::Namespace,
                 {},
                 native_meta_node(native_meta_module_),
                 file,
                 0,
                 std_scope}
            );
            native_std_scope_ = std_scope;
            scopes_.close(std_scope);
            scopes_.close(root);
        }
    }

    void Session::import_std(
        FileId     file,
        ScopeId    scope,
        NodeId     origin,
        ByteOffset point
    )
    {
        ensure_native_std(file, scope, origin);
        if (!native_std_core_loaded_)
        {
            native_std_core_loaded_ = true;
            auto std_file           = scopes_.get(native_std_).file;
            scopes_.reopen_native(native_std_scope_);
            auto reg_type = [&](std::string_view name, TypeId t)
            {
                auto syn   = native_meta_node(native_meta_module_);
                auto alias = scopes_.declare(
                    native_std_scope_,
                    {std::string(name), NameKind::Type, t, syn, std_file, 0}
                );
                type_alias_symbols_.insert(alias);
                publish_type(syn, t);
            };
            reg_type("size_t", size_type());
            auto ptr_bits  = types_.target().pointer_bits;
            auto ptrdiff_b = ptr_bits == types_.target().int_bits ? Builtin::Int
                             : ptr_bits == types_.target().long_bits
                                 ? Builtin::Long
                                 : Builtin::LongLong;
            reg_type("ptrdiff_t", types_.builtin(ptrdiff_b));
            reg_type("nullptr_t", types_.builtin(Builtin::Nullptr));
            reg_type("int8_t", types_.builtin(Builtin::SChar));
            reg_type("int16_t", types_.builtin(Builtin::Short));
            reg_type("int32_t", types_.builtin(Builtin::Int));
            reg_type("int64_t", types_.builtin(Builtin::LongLong));
            reg_type("uint8_t", types_.builtin(Builtin::UChar));
            reg_type("uint16_t", types_.builtin(Builtin::UShort));
            reg_type("uint32_t", types_.builtin(Builtin::UInt));
            reg_type("uint64_t", types_.builtin(Builtin::ULongLong));
            auto byte_ent = native_meta_node(native_meta_module_);
            auto byte_t   = types_.nominal(
                TypeKind::Enum,
                byte_ent,
                types_.builtin(Builtin::UChar),
                true
            );
            enum_definitions_.insert(byte_ent);
            auto byte_sym = scopes_.declare(
                native_std_scope_,
                {"byte", NameKind::Type, byte_t, byte_ent, std_file, 0}
            );
            publish_type(byte_ent, byte_t);
            (void)byte_sym;
            // Native constexpr std::min(int,int), std::max(int,int),
            // std::abs(int).
            auto i_t = types_.builtin(Builtin::Int);
            auto fmt = types_.integral(i_t)->format;
            auto reg_fn =
                [&](std::string_view name, TypeId sig, vm::Function code)
            {
                auto syn = native_meta_node(native_meta_module_);
                auto sym = scopes_.declare(
                    native_std_scope_,
                    {std::string(name),
                     NameKind::Function,
                     sig,
                     syn,
                     std_file,
                     0}
                );
                publish_type(syn, sig);
                auto id        = function_slot(sym, true);
                functions_[id] = std::move(code);
                defined_functions_.insert(sym);
                ++stats_.functions;
            };
            reg_fn(
                "min",
                types_.function(i_t, {i_t, i_t}),
                {3,
                 2,
                 true,
                 {
                     {.op = vm::Op::Lt, .dst = 2, .a = 0, .b = 1},
                     {.op = vm::Op::Branch, .a = 2, .b = 2, .aux = 3},
                     {.op = vm::Op::Return, .a = 0},
                     {.op = vm::Op::Return, .a = 1},
                 }}
            );
            reg_fn(
                "max",
                types_.function(i_t, {i_t, i_t}),
                {3,
                 2,
                 true,
                 {
                     {.op = vm::Op::Gt, .dst = 2, .a = 0, .b = 1},
                     {.op = vm::Op::Branch, .a = 2, .b = 2, .aux = 3},
                     {.op = vm::Op::Return, .a = 0},
                     {.op = vm::Op::Return, .a = 1},
                 }}
            );
            reg_fn(
                "abs",
                types_.function(i_t, {i_t}),
                {4,
                 1,
                 true,
                 {
                     {.op        = vm::Op::Const,
                      .dst       = 1,
                      .immediate = 0,
                      .format    = fmt},
                     {.op = vm::Op::Lt, .dst = 2, .a = 0, .b = 1},
                     {.op = vm::Op::Branch, .a = 2, .b = 3, .aux = 5},
                     {.op = vm::Op::Neg, .dst = 3, .a = 0},
                     {.op = vm::Op::Return, .a = 3},
                     {.op = vm::Op::Return, .a = 0},
                 }}
            );
            auto reg_std_tmpl =
                [&](std::string_view name, NativeMetaSpecial kind)
            {
                if (!scopes_.existing(native_std_scope_, name).empty())
                {
                    return;
                }
                auto syn = native_meta_node(native_meta_module_);
                auto sym = scopes_.declare(
                    native_std_scope_,
                    {std::string(name),
                     NameKind::Template,
                     types_.nominal(TypeKind::Dependent, syn),
                     syn,
                     std_file,
                     0}
                );
                const_cast<Declaration&>(scopes_.get(sym)).function_template =
                    true;
                native_meta_template_specials_.emplace(sym, kind);
            };
            reg_std_tmpl(
                "define_static_array",
                NativeMetaSpecial::DefineStaticArray
            );
            reg_std_tmpl(
                "define_static_object",
                NativeMetaSpecial::DefineStaticObject
            );
            reg_std_tmpl(
                "define_static_string",
                NativeMetaSpecial::DefineStaticString
            );
            if (scopes_.existing(native_std_scope_, "initializer_list").empty())
            {
                auto il_syn = native_meta_node(native_meta_module_);
                native_initializer_list_template_ = scopes_.declare(
                    native_std_scope_,
                    {"initializer_list",
                     NameKind::Template,
                     types_.nominal(TypeKind::Dependent, il_syn),
                     il_syn,
                     std_file,
                     0}
                );
                template_ids_.try_emplace(
                    native_initializer_list_template_,
                    il_syn.slot
                );
            }
            scopes_.close(native_std_scope_);
        }
        if (!scopes_.existing(scope, "std").empty())
        {
            import_module_symbol(scope, native_std_, point);
        }
        else
        {
            scopes_.import_namespace(scope, native_std_, point);
        }
        publish(
            origin,
            st::Field(st::Facet::Binding),
            st::Value::node(native_meta_module_)
        );
    }

    void Session::import_std_meta(
        FileId     file,
        ScopeId    scope,
        NodeId     origin,
        ByteOffset point
    )
    {
        ensure_native_std(file, scope, origin);
        if (!native_std_meta_loaded_)
        {
            native_std_meta_loaded_ = true;
            auto std_file           = scopes_.get(native_std_).file;
            raw_publish(
                native_meta_module_,
                NativeModuleName,
                st::Value::text("std.meta")
            );
            scopes_.reopen_native(native_std_scope_);
            auto meta_scope = scopes_.create(std_file, native_std_scope_);
            native_meta_scopes_.insert(meta_scope);
            namespace_scopes_.insert(meta_scope);
            scopes_.mark_native_namespace(meta_scope);
            (void)scopes_.declare(
                native_std_scope_,
                {"meta",
                 NameKind::Namespace,
                 {},
                 native_meta_node(native_meta_module_),
                 std_file,
                 0,
                 meta_scope}
            );
            auto info  = types_.meta_info();
            auto alias = scopes_.declare(
                meta_scope,
                {"info",
                 NameKind::Type,
                 info,
                 native_meta_node(native_meta_module_),
                 std_file,
                 0}
            );
            type_alias_symbols_.insert(alias);
            publish_type(scopes_.get(alias).syntax, info);
            auto sz_type   = size_type();
            auto cstr_type = types_.pointer(
                types_.qualify(types_.builtin(Builtin::Char), CV::Const)
            );
            for (auto [name, q] : meta_exports_)
            {
                auto result    = vm::meta_result(q) ? info
                                 : vm::meta_size_result(q)
                                     ? sz_type
                                     : types_.builtin(Builtin::Bool);
                auto signature = types_.function(result, {info});
                auto syntax    = native_meta_node(native_meta_module_);
                auto sym       = scopes_.declare(
                    meta_scope,
                    {std::string(name),
                     NameKind::Function,
                     signature,
                     syntax,
                     std_file,
                     0}
                );
                publish_type(syntax, signature);
                raw_publish(
                    syntax,
                    NativeMetaQuery,
                    st::Value::u64(unsigned(q))
                );
                native_meta_functions_.emplace(sym, q);
                auto id        = function_slot(sym, true);
                functions_[id] = {
                    2,
                    1,
                    true,
                    {{.op  = vm::Op::MetaQuery,
                      .dst = 1,
                      .a   = 0,
                      .aux = unsigned(q)},
                     {.op = vm::Op::Return, .a = 1}}
                };
                immediate_functions_.insert(sym);
                defined_functions_.insert(sym);
                ++stats_.functions;
            }
            // Native std::meta::access_context type and factory functions.
            auto ac_entity = native_meta_node(native_meta_module_);
            auto ac_scope  = scopes_.create(std_file, meta_scope);
            native_access_context_type_ =
                types_.nominal(TypeKind::Record, ac_entity);
            (void)types_.define_record(
                native_access_context_type_,
                false,
                {{"mode",
                  types_.builtin(Builtin::UInt),
                  native_meta_node(native_meta_module_),
                  Access::Public}}
            );
            nominal_scopes_.emplace(ac_entity, ac_scope);
            reflected_class_scopes_.emplace(
                ac_scope,
                native_access_context_type_
            );
            (void)scopes_.declare(
                meta_scope,
                {"access_context",
                 NameKind::Type,
                 native_access_context_type_,
                 ac_entity,
                 std_file,
                 0,
                 ac_scope}
            );
            auto reg_special = [&](ScopeId           target_scope,
                                   std::string_view  name,
                                   TypeId            sig,
                                   NativeMetaSpecial kind)
            {
                auto syn = native_meta_node(native_meta_module_);
                auto sym = scopes_.declare(
                    target_scope,
                    {std::string(name),
                     NameKind::Function,
                     sig,
                     syn,
                     std_file,
                     0}
                );
                publish_type(syn, sig);
                native_meta_specials_.emplace(sym, kind);
                immediate_functions_.insert(sym);
                defined_functions_.insert(sym);
                auto id        = function_slot(sym, true);
                functions_[id] = {
                    2,
                    std::uint32_t(types_.get(sig).parameters.size()),
                    true,
                    {{.op = vm::Op::NonConstant}}
                };
                ++stats_.functions;
            };
            reg_special(
                ac_scope,
                "unchecked",
                types_.function(native_access_context_type_, {}),
                NativeMetaSpecial::AccessContextUnchecked
            );
            reg_special(
                ac_scope,
                "current",
                types_.function(native_access_context_type_, {}),
                NativeMetaSpecial::AccessContextCurrent
            );
            reg_special(
                ac_scope,
                "unprivileged",
                types_.function(native_access_context_type_, {}),
                NativeMetaSpecial::AccessContextUnprivileged
            );
            reg_special(
                ac_scope,
                "via",
                types_.function(native_access_context_type_, {info}),
                NativeMetaSpecial::AccessContextVia
            );
            scopes_.close(ac_scope);
            reg_special(
                meta_scope,
                "identifier_of",
                types_.function(cstr_type, {info}),
                NativeMetaSpecial::IdentifierOf
            );
            reg_special(
                meta_scope,
                "display_string_of",
                types_.function(cstr_type, {info}),
                NativeMetaSpecial::DisplayStringOf
            );
            reg_special(
                meta_scope,
                "is_accessible",
                types_.function(
                    types_.builtin(Builtin::Bool),
                    {info, native_access_context_type_}
                ),
                NativeMetaSpecial::IsAccessible
            );
            // Native member_offset and info_span record types.
            {
                auto mo_ent = native_meta_node(native_meta_module_);
                auto mo_sc  = scopes_.create(std_file, meta_scope);
                native_member_offset_type_ =
                    types_.nominal(TypeKind::Record, mo_ent);
                auto ll_t = types_.builtin(Builtin::LongLong);
                (void)types_.define_record(
                    native_member_offset_type_,
                    false,
                    {{"bytes",
                      ll_t,
                      native_meta_node(native_meta_module_),
                      Access::Public},
                     {"bits",
                      ll_t,
                      native_meta_node(native_meta_module_),
                      Access::Public}}
                );
                nominal_scopes_.emplace(mo_ent, mo_sc);
                reflected_class_scopes_.emplace(
                    mo_sc,
                    native_member_offset_type_
                );
                scopes_.close(mo_sc);
                (void)scopes_.declare(
                    meta_scope,
                    {"member_offset",
                     NameKind::Type,
                     native_member_offset_type_,
                     mo_ent,
                     std_file,
                     0,
                     mo_sc}
                );
                // Rebind offset_of to return member_offset (compatible with
                // both .bytes and == 0 via binary op handling).
                auto off_syms = scopes_.existing(meta_scope, "offset_of");
                if (off_syms.size() == 1)
                {
                    auto off_sig =
                        types_.function(native_member_offset_type_, {info});
                    const_cast<Declaration&>(scopes_.get(off_syms[0])).type =
                        off_sig;
                    native_meta_specials_[off_syms[0]] =
                        NativeMetaSpecial::OffsetOfRecord;
                }
            }
            {
                auto is_ent = native_meta_node(native_meta_module_);
                auto is_sc  = scopes_.create(std_file, meta_scope);
                native_info_span_type_ =
                    types_.nominal(TypeKind::Record, is_ent);
                auto info_ptr = types_.pointer(types_.qualify(info, CV::Const));
                (void)types_.define_record(
                    native_info_span_type_,
                    false,
                    {{"data_",
                      info_ptr,
                      native_meta_node(native_meta_module_),
                      Access::Public},
                     {"size_",
                      sz_type,
                      native_meta_node(native_meta_module_),
                      Access::Public},
                     {"seq_id_",
                      sz_type,
                      native_meta_node(native_meta_module_),
                      Access::Public}}
                );
                nominal_scopes_.emplace(is_ent, is_sc);
                reflected_class_scopes_.emplace(is_sc, native_info_span_type_);
                auto& ms         = record_methods_[is_ent];
                auto  reg_span_m = [&](std::string_view  mname,
                                       TypeId            msig,
                                       NativeMetaSpecial mkind)
                {
                    auto msyn = native_meta_node(native_meta_module_);
                    auto fid  = std::uint32_t(functions_.size());
                    functions_.push_back(
                        {2,
                         std::uint32_t(1 + types_.get(msig).parameters.size()),
                         true,
                         {{.op = vm::Op::NonConstant}}}
                    );
                    function_returns_[fid] = types_.get(msig).element;
                    Decl md{msyn, msig, {}};
                    ms.push_back(
                        {std::string(mname),
                         msyn,
                         NodeId{},
                         msyn,
                         std::move(md),
                         Access::Public,
                         CV::Const,
                         0,
                         true,
                         true,
                         false,
                         fid}
                    );
                    native_meta_methods_.emplace(fid, mkind);
                };
                reg_span_m(
                    "size",
                    types_.function(sz_type, {}),
                    NativeMetaSpecial::MetaSeqSize
                );
                reg_span_m(
                    "operator[]",
                    types_.function(info, {sz_type}),
                    NativeMetaSpecial::MetaSeqAt
                );
                scopes_.close(is_sc);
                (void)scopes_.declare(
                    meta_scope,
                    {"info_span",
                     NameKind::Type,
                     native_info_span_type_,
                     is_ent,
                     std_file,
                     0,
                     is_sc}
                );
            }
            {
                auto dm_ent = native_meta_node(native_meta_module_);
                auto dm_sc  = scopes_.create(std_file, meta_scope);
                native_data_member_options_type_ =
                    types_.nominal(TypeKind::Record, dm_ent);
                auto n_mem   = native_meta_node(native_meta_module_),
                     a_mem   = native_meta_node(native_meta_module_),
                     w_mem   = native_meta_node(native_meta_module_),
                     nua_mem = native_meta_node(native_meta_module_);
                (void)types_.define_record(
                    native_data_member_options_type_,
                    false,
                    {{"name", cstr_type, n_mem, Access::Public},
                     {"alignment", sz_type, a_mem, Access::Public},
                     {"width", sz_type, w_mem, Access::Public},
                     {"no_unique_address",
                      types_.builtin(Builtin::Bool),
                      nua_mem,
                      Access::Public}}
                );
                zero_default_members_.insert(n_mem);
                zero_default_members_.insert(a_mem);
                zero_default_members_.insert(w_mem);
                zero_default_members_.insert(nua_mem);
                nominal_scopes_.emplace(dm_ent, dm_sc);
                reflected_class_scopes_.emplace(
                    dm_sc,
                    native_data_member_options_type_
                );
                scopes_.close(dm_sc);
                (void)scopes_.declare(
                    meta_scope,
                    {"data_member_options",
                     NameKind::Type,
                     native_data_member_options_type_,
                     dm_ent,
                     std_file,
                     0,
                     dm_sc}
                );
            }
            auto reg_seq = [&](std::string_view name, NativeMetaSpecial kind)
            {
                auto syn = native_meta_node(native_meta_module_);
                auto sig = types_.function(
                    native_info_span_type_,
                    {info, native_access_context_type_}
                );
                auto sym = scopes_.declare(
                    meta_scope,
                    {std::string(name),
                     NameKind::Function,
                     sig,
                     syn,
                     std_file,
                     0}
                );
                publish_type(syn, sig);
                native_meta_specials_.emplace(sym, kind);
                immediate_functions_.insert(sym);
                defined_functions_.insert(sym);
                auto id        = function_slot(sym, true);
                functions_[id] = {2, 2, true, {{.op = vm::Op::NonConstant}}};
                auto& dfs      = function_defaults_[sym];
                dfs.resize(2);
                dfs[1] = Integer::make({32, false, false}, 1);
                ++stats_.functions;
            };
            reg_seq("members_of", NativeMetaSpecial::MembersOf);
            reg_seq(
                "nonstatic_data_members_of",
                NativeMetaSpecial::NonstaticDataMembersOf
            );
            reg_seq(
                "static_data_members_of",
                NativeMetaSpecial::StaticDataMembersOf
            );
            reg_seq("bases_of", NativeMetaSpecial::BasesOf);
            reg_seq(
                "member_functions_of",
                NativeMetaSpecial::MemberFunctionsOf
            );
            reg_special(
                meta_scope,
                "enumerators_of",
                types_.function(native_info_span_type_, {info}),
                NativeMetaSpecial::EnumeratorsOf
            );
            reg_special(
                meta_scope,
                "template_arguments_of",
                types_.function(native_info_span_type_, {info}),
                NativeMetaSpecial::TemplateArgumentsOf
            );
            reg_special(
                meta_scope,
                "parameters_of",
                types_.function(native_info_span_type_, {info}),
                NativeMetaSpecial::ParametersOf
            );
            reg_special(
                meta_scope,
                "annotations_of",
                types_.function(native_info_span_type_, {info}),
                NativeMetaSpecial::AnnotationsOf
            );
            {
                auto dms_syn = native_meta_node(native_meta_module_);
                auto dms_sig = types_.function(
                    info,
                    {info, native_data_member_options_type_}
                );
                auto dms_sym = scopes_.declare(
                    meta_scope,
                    {"data_member_spec",
                     NameKind::Function,
                     dms_sig,
                     dms_syn,
                     std_file,
                     0}
                );
                publish_type(dms_syn, dms_sig);
                native_meta_specials_.emplace(
                    dms_sym,
                    NativeMetaSpecial::DataMemberSpec
                );
                immediate_functions_.insert(dms_sym);
                defined_functions_.insert(dms_sym);
                auto id        = function_slot(dms_sym, true);
                functions_[id] = {2, 2, true, {{.op = vm::Op::NonConstant}}};
                function_defaults_[dms_sym].resize(2);
                function_defaults_[dms_sym][1] =
                    Integer::make({32, false, false}, 0);
                ++stats_.functions;
            }
            reg_special(
                meta_scope,
                "define_aggregate",
                types_.function(info, {info, native_info_span_type_}),
                NativeMetaSpecial::DefineAggregate
            );
            reg_special(
                meta_scope,
                "can_substitute",
                types_.function(
                    types_.builtin(Builtin::Bool),
                    {info, native_info_span_type_}
                ),
                NativeMetaSpecial::CanSubstitute
            );
            reg_special(
                meta_scope,
                "substitute",
                types_.function(info, {info, native_info_span_type_}),
                NativeMetaSpecial::Substitute
            );
            {
                auto reg_meta_tmpl =
                    [&](std::string_view name, NativeMetaSpecial kind)
                {
                    auto syn = native_meta_node(native_meta_module_);
                    auto sym = scopes_.declare(
                        meta_scope,
                        {std::string(name),
                         NameKind::Template,
                         types_.nominal(TypeKind::Dependent, syn),
                         syn,
                         std_file,
                         0}
                    );
                    const_cast<Declaration&>(scopes_.get(sym))
                        .function_template = true;
                    native_meta_template_specials_.emplace(sym, kind);
                };
                reg_meta_tmpl("extract", NativeMetaSpecial::Extract);
                reg_meta_tmpl(
                    "reflect_constant",
                    NativeMetaSpecial::ReflectConstant
                );
                reg_meta_tmpl(
                    "define_static_array",
                    NativeMetaSpecial::DefineStaticArray
                );
            }
            {
                auto reg_std_tmpl =
                    [&](std::string_view name, NativeMetaSpecial kind)
                {
                    if (!scopes_.existing(native_std_scope_, name).empty())
                    {
                        return;
                    }
                    auto syn = native_meta_node(native_meta_module_);
                    auto sym = scopes_.declare(
                        native_std_scope_,
                        {std::string(name),
                         NameKind::Template,
                         types_.nominal(TypeKind::Dependent, syn),
                         syn,
                         std_file,
                         0}
                    );
                    const_cast<Declaration&>(scopes_.get(sym))
                        .function_template = true;
                    native_meta_template_specials_.emplace(sym, kind);
                };
                reg_std_tmpl(
                    "define_static_array",
                    NativeMetaSpecial::DefineStaticArray
                );
                reg_std_tmpl(
                    "define_static_object",
                    NativeMetaSpecial::DefineStaticObject
                );
                reg_std_tmpl(
                    "define_static_string",
                    NativeMetaSpecial::DefineStaticString
                );
                if (scopes_.existing(native_std_scope_, "initializer_list")
                        .empty())
                {
                    auto il_syn = native_meta_node(native_meta_module_);
                    native_initializer_list_template_ = scopes_.declare(
                        native_std_scope_,
                        {"initializer_list",
                         NameKind::Template,
                         types_.nominal(TypeKind::Dependent, il_syn),
                         il_syn,
                         std_file,
                         0}
                    );
                    template_ids_.try_emplace(
                        native_initializer_list_template_,
                        il_syn.slot
                    );
                }
            }
            scopes_.close(meta_scope);
            scopes_.close(native_std_scope_);
        }
        if (!scopes_.existing(scope, "std").empty())
        {
            import_module_symbol(scope, native_std_, point);
        }
        else
        {
            scopes_.import_namespace(scope, native_std_, point);
        }
        publish(
            origin,
            st::Field(st::Facet::Binding),
            st::Value::node(native_meta_module_)
        );
    }

    std::optional<vm::GlobalData> Session::global_data(std::uint32_t gid) const
    {
        if (gid >= globals_.size())
        {
            return std::nullopt;
        }
        auto& gv = globals_[gid];
        if (!gv.defined)
        {
            return std::nullopt;
        }
        auto read_u64 = [&](std::uint64_t off, unsigned n) -> std::uint64_t
        {
            std::uint64_t v = 0;
            for (unsigned i = 0; i < n; ++i)
            {
                if (off + i < gv.bytes.size())
                {
                    v |= std::uint64_t(gv.bytes[std::size_t(off + i)])
                         << (8u * i);
                }
            }
            return v;
        };
        auto build =
            [&](auto&& self, TypeId t, std::uint64_t off) -> vm::GlobalData
        {
            using K = vm::GlobalData::Kind;
            vm::GlobalData d{};
            d.readonly = gv.read_only;
            d.readable = gv.read_only;
            auto& ty   = types_.get(t);
            if (ty.kind == TypeKind::Array)
            {
                d.kind       = K::Array;
                auto elem_sz = object_layout(types_, ty.element).size;
                d.children.reserve(std::size_t(ty.extent));
                for (std::uint64_t i = 0; i < ty.extent; ++i)
                {
                    d.children.push_back(
                        self(self, ty.element, off + i * elem_sz)
                    );
                }
                return d;
            }
            if (auto* rec = types_.record(t))
            {
                d.kind     = K::Record;
                d.type_tag = types_.unqualified_existing(t).slot;
                d.is_union = rec->is_union;
                for (auto& bs : rec->bases)
                {
                    d.children.push_back(self(self, bs.type, off + bs.offset));
                }
                for (auto& fm : rec->members)
                {
                    d.children.push_back(self(self, fm.type, off + fm.offset));
                }
                return d;
            }
            if (ty.kind == TypeKind::Pointer)
            {
                d.kind = K::Null;
                for (auto& r : gv.relocs)
                {
                    if (r.offset == off)
                    {
                        d.kind         = K::Pointer;
                        d.reloc_global = r.target_global;
                        d.reloc_func   = r.target_func;
                        d.reloc_string = r.target_c_string;
                        break;
                    }
                }
                return d;
            }
            if (types_.floating(t))
            {
                d.kind        = K::Floating;
                d.float_width = std::uint8_t(float_width(t));
                d.int_val     = read_u64(off, d.float_width == 32 ? 4u : 8u);
                return d;
            }
            if (auto fmt = types_.representation(t))
            {
                d.kind          = K::Integer;
                d.int_fmt       = fmt->format;
                unsigned nbytes = std::max(1u, (fmt->format.width + 7u) / 8u);
                d.int_val =
                    Integer::make(fmt->format, read_u64(off, nbytes)).bits;
                return d;
            }
            d.kind    = K::Integer;
            d.int_fmt = {64, false, false};
            d.int_val = read_u64(off, 8u);
            return d;
        };
        return build(build, gv.type, 0);
    }

    std::uint32_t Session::meta_reg(Builder& b, EvalExpr const& x)
    {
        if (types_.get(x.expr.type).kind != TypeKind::MetaInfo)
        {
            fail(Error::Type, "expected reflection value");
        }
        if (x.reg != vm::invalid)
        {
            return x.reg;
        }
        if (x.address != vm::invalid)
        {
            auto r = b.reg();
            b.emit({.op = vm::Op::Load, .dst = r, .a = x.address});
            return r;
        }
        if (!x.reflection)
        {
            fail(Error::Unsupported, "reflection value lacks identity");
        }
        auto m   = intern_reflection(*x.reflection);
        auto reg = b.reg();
        b.emit(
            {.op        = vm::Op::MetaConst,
             .dst       = reg,
             .aux       = m.slot,
             .immediate = m.owner}
        );
        return reg;
    }
}  // namespace light::sema
