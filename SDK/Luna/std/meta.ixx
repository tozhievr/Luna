/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import std.utility;

export namespace std::meta
{
    using info = decltype(^^::);

    struct access_context
    {
        info scope_;
        info designator_;

        consteval info scope() const noexcept
        {
            return scope_;
        }

        consteval info designator() const noexcept
        {
            return designator_;
        }

        static consteval access_context current() noexcept;
        static consteval access_context unchecked() noexcept;
        static consteval access_context unprivileged() noexcept;
        consteval access_context via(info cls) const noexcept;
    };

    consteval bool is_type(info);
    consteval bool is_namespace(info);
    consteval bool is_variable(info);
    consteval bool is_function(info);
    consteval bool is_type_alias(info);
    consteval bool is_namespace_alias(info);
    consteval bool is_template(info);
    consteval bool is_class_template(info);
    consteval bool is_function_template(info);
    consteval bool is_variable_template(info);
    consteval bool is_alias_template(info);
    consteval bool is_concept(info);
    consteval bool is_value(info);
    consteval bool is_annotation(info);
    consteval bool is_object(info);
    consteval bool is_base(info);
    consteval bool is_bit_field(info);
    consteval bool is_enumerator(info);
    consteval bool is_nonstatic_data_member(info);
    consteval bool is_static_member(info);
    consteval bool is_mutable_member(info);
    consteval bool is_vararg_function(info);
    consteval bool is_class_member(info);
    consteval bool is_namespace_member(info);
    consteval bool is_constructor(info);
    consteval bool is_destructor(info);
    consteval bool is_conversion_function(info);
    consteval bool is_operator_function(info);
    consteval bool is_virtual(info);
    consteval bool is_pure_virtual(info);
    consteval bool is_override(info);
    consteval bool is_final(info);
    consteval bool is_deleted(info);
    consteval bool is_defaulted(info);
    consteval bool is_explicit(info);
    consteval bool is_noexcept(info);
    consteval bool is_const(info);
    consteval bool is_volatile(info);
    consteval bool is_public(info);
    consteval bool is_protected(info);
    consteval bool is_private(info);
    consteval bool is_accessible(info, access_context);
    consteval bool has_default_member_initializer(info);
    consteval bool has_default_argument(info);
    consteval bool is_special_member_function(info);
    consteval bool has_identifier(info);
    consteval bool has_template_arguments(info);
    consteval bool has_parent(info);

    consteval bool is_void_type(info);
    consteval bool is_null_pointer_type(info);
    consteval bool is_integral_type(info);
    consteval bool is_floating_point_type(info);
    consteval bool is_pointer_type(info);
    consteval bool is_array_type(info);
    consteval bool is_lvalue_reference_type(info);
    consteval bool is_rvalue_reference_type(info);
    consteval bool is_member_object_pointer_type(info);
    consteval bool is_member_function_pointer_type(info);
    consteval bool is_enum_type(info);
    consteval bool is_scoped_enum_type(info);
    consteval bool is_union_type(info);
    consteval bool is_class_type(info);
    consteval bool is_function_type(info);
    consteval bool is_reflection_type(info);
    consteval bool is_reference_type(info);
    consteval bool is_arithmetic_type(info);
    consteval bool is_fundamental_type(info);
    consteval bool is_object_type(info);
    consteval bool is_scalar_type(info);
    consteval bool is_compound_type(info);
    consteval bool is_member_pointer_type(info);
    consteval bool is_const_type(info);
    consteval bool is_volatile_type(info);
    consteval bool is_signed_type(info);
    consteval bool is_unsigned_type(info);
    consteval bool is_bounded_array_type(info);
    consteval bool is_unbounded_array_type(info);
    consteval bool is_trivially_copyable_type(info);
    consteval bool is_standard_layout_type(info);
    consteval bool is_empty_type(info);
    consteval bool is_polymorphic_type(info);
    consteval bool is_abstract_type(info);
    consteval bool is_aggregate_type(info);
    consteval bool is_complete_type(info);
    consteval bool is_structural_type(info);
    consteval bool has_virtual_destructor(info);

    consteval info type_of(info);
    consteval info return_type_of(info);
    consteval info dealias(info);
    consteval info parent_of(info);
    consteval info template_of(info);
    consteval info remove_const(info);
    consteval info remove_volatile(info);
    consteval info remove_cv(info);
    consteval info add_const(info);
    consteval info add_volatile(info);
    consteval info add_cv(info);
    consteval info remove_reference(info);
    consteval info add_lvalue_reference(info);
    consteval info add_rvalue_reference(info);
    consteval info remove_extent(info);
    consteval info remove_all_extents(info);
    consteval info remove_pointer(info);
    consteval info add_pointer(info);
    consteval info remove_cvref(info);
    consteval info decay(info);
    consteval info underlying_type(info);
    consteval info make_signed(info);
    consteval info make_unsigned(info);

    consteval const char* identifier_of(info);
    consteval const char* display_string_of(info);
    consteval unsigned long long size_of(info);
    consteval unsigned long long alignment_of(info);
    consteval unsigned long long bit_size_of(info);

    struct member_offset
    {
        long long bytes;
        long long bits;

        consteval long long total_bits() const noexcept
        {
            return bytes * 8 + bits;
        }
    };

    consteval member_offset offset_of(info);

    struct info_span
    {
        const info* data;
        unsigned long long size;
    };

    consteval info_span members_of(info, access_context = access_context::current());
    consteval info_span bases_of(info, access_context = access_context::current());
    consteval info_span static_data_members_of(info, access_context = access_context::current());
    consteval info_span nonstatic_data_members_of(info, access_context = access_context::current());
    consteval info_span member_functions_of(info, access_context = access_context::current());
    consteval info_span enumerators_of(info);
    consteval info_span annotations_of(info);
    consteval info_span template_arguments_of(info);
    consteval info_span parameters_of(info);

    consteval bool can_substitute(info templ, info_span args);
    consteval info substitute(info templ, info_span args);

    template <typename t>
    consteval t extract(info);

    template <typename t>
    consteval info reflect_constant(t value);

    struct data_member_options
    {
        const char* name = nullptr;
        unsigned long long alignment = 0;
        unsigned long long width = 0;
        bool no_unique_address = false;
    };

    consteval info data_member_spec(info type, data_member_options opts = data_member_options());
    consteval info define_aggregate(info class_type, info_span member_specs);

    template <typename t>
    consteval const t* define_static_array(const t* data, unsigned long long count);
}

export namespace std
{
    template <typename t>
    consteval const t* define_static_array(initializer_list<t> values);

    consteval meta::info_span define_static_array(meta::info_span values);
    consteval const char* define_static_string(const char* value);

    template <typename t>
    consteval const t* define_static_object(t value);
}
