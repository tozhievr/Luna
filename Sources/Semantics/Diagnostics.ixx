/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Store;
export import Diagnostics.Broker;

export namespace luna::sema
{
    struct TypeName
    {
        char data[160];
        Id length = 0;

        auto Append(Text part) noexcept -> void
        {
            for (Id i = 0; i < part.size() && length < sizeof(data); ++i) data[length++] = part[i];
        }

        auto Format(const Store& store, Type t) noexcept -> Text
        {
            length = 0;
            if (Bits(t) & Qualifier(0)) Append(text("const "));
            if ((GetRecord(t) || GetEnumeration(t)) && RecordId(t) < store.symbol_count)
            {
                const auto& item = store.symbols[RecordId(t)];
                Append(item.specialization_name.size() ? item.specialization_name : item.name);
            }
            else Append(Spelling(Base(t)));
            for (Id i = 1; i <= Depth(t); ++i)
            {
                Append(text("*"));
                if (Bits(t) & Qualifier(i)) Append(text(" const"));
            }
            if (Lref(t)) Append(text("&"));
            if (Rref(t)) Append(text("&&"));
            return written(buffer(data), length);
        }
    };

    auto Location(Text source, Text file, Id begin, Id end) noexcept -> diag::SourceRange
    {
        diag::SourceRange range{};
        range.filename = file;
        range.begin = begin;
        range.end = end;
        range.line = 1;
        range.column = 1;
        for (Id i = 0; i < begin; ++i)
        {
            if (source[i] == 10)
            {
                ++range.line;
                range.column = 1;
            }
            else ++range.column;
        }
        return range;
    }

    template <class Sink>
    [[nodiscard]] auto Diagnose(const Store& store, Id index, Text source, Text file, diag::Language language,
                                diag::Broker& broker, Buffer scratch, Sink& sink) -> diag::Delivery
    {
        if (index >= store.issue_count) return diag::Delivery::Rejected;
        const auto& issue = store.issues[index];
        if (issue.begin > issue.end || issue.end > source.size()) return diag::Delivery::Rejected;
        diag::Descriptor descriptor{};
        if (!diag::Find(issue.code, descriptor) || descriptor.argument_count > 3) return diag::Delivery::Rejected;
        diag::Request request{};
        request.code = issue.code;
        request.primary = Location(source, file, issue.begin, issue.end);
        request.language = language;
        Text args[3];
        args[0] = source.sub(issue.begin, issue.end - issue.begin);
        TypeName first{};
        TypeName second{};
        auto from = first.Format(store, issue.from);
        auto to = second.Format(store, issue.to);
        args[1] = from;
        args[2] = to;
        if (issue.code == Code::ConversionNoImplicitConversion || issue.code == Code::TypeSystemInconsistentAutoDeduction
            || issue.code == Code::ConversionInvalidReferenceBinding
            || issue.code == Code::ConversionAmbiguousConversion
            || issue.code == Code::ConversionNarrowingConversion || issue.code == Code::ConversionNoExplicitConversion)
        {
            args[0] = from;
            args[1] = to;
        }
        if ((issue.code == Code::OverloadDeletedFunction || issue.code == Code::OverloadNoViableFunction || issue.code == Code::OverloadAmbiguousCall
            || issue.code == Code::ClassPrivateMember || issue.code == Code::ClassProtectedMember
            || issue.code == Code::InheritanceInaccessibleBase
            || issue.code == Code::InheritanceAmbiguousBase) && issue.previous < store.symbol_count)
            args[0] = store.symbols[issue.previous].name;
        if (issue.code == Code::NameLookupUnknownMember)
        {
            args[1] = args[0];
            args[0] = from;
        }
        if (issue.code == Code::ClassDeletedSpecialMember || issue.code == Code::ClassAbstractClassInstantiation || issue.code == Code::ExpressionInvalidMemberAccess || issue.code == Code::TypeSystemInvalidArrayElement || issue.code == Code::ExpressionNotCallable || issue.code == Code::ExpressionInvalidDereference
            || issue.code == Code::TypeSystemInvalidReferenceType || issue.code == Code::TypeSystemInvalidPointerType) args[0] = from;
        slice<const Text> values;
        values.bind(args);
        request.arguments.values = values.sub(0, descriptor.argument_count);
        diag::RelatedLocation previous[1];
        if (issue.previous < store.symbol_count)
        {
            const auto& old = store.symbols[issue.previous];
            if (old.point > source.size() || old.name.size() > source.size() - old.point) return diag::Delivery::Rejected;
            previous[0].range = Location(source, file, old.point, old.point + old.name.size());
            previous[0].message = language == diag::Language::Russian ? text("Предыдущее объявление") : text("Previous declaration");
            if (old.deleted && old.deletion_reason.size()) previous[0].message = old.deletion_reason;
            request.related.bind(previous);
        }
        return broker.Deliver(request, scratch, sink);
    }
}
