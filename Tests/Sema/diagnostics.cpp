/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Semantics.Diagnostics;

using namespace luna;

struct Sink
{
    auto operator()(const diag::Event& event, const diag::Request& request) const -> bool
    {
        return diag::EqualText(event.message, text("Повторное определение x."))
            && request.primary.line == 2 && request.primary.column == 5
            && request.related.size() == 1 && request.related[0].range.line == 1
            && request.related[0].range.column == 5
            && diag::EqualText(request.related[0].message, text("Предыдущее объявление"));
    }
};

auto main() -> int
{
    sema::Store store{};
    sema::Issue problems[1];
    sema::Declaration symbols[1];
    store.issues.bind(problems);
    store.symbols.bind(symbols);
    store.symbol_count = 1;
    symbols[0].name = text("x");
    symbols[0].point = 4;
    store.Report(sema::Code::DeclarationRedefinition, 11, 12, 0);
    diag::Broker broker{};
    char scratch[512];
    Sink sink{};
    auto result = sema::Diagnose(store, 0, text("int x;\nint x;"), text("a.cpp"), diag::Language::Russian,
                                 broker, buffer(scratch), sink);
    if (result != diag::Delivery::Emitted) return 1;
    if (sema::Diagnose(store, 0, text("int x;"), text("a.cpp"), diag::Language::Russian,
                       broker, buffer(scratch), sink) != diag::Delivery::Rejected) return 2;
    store.Report(sema::Code::DeclarationRedefinition, 11, 12, 0);
    if (store.status != sema::Status::Limit || store.issue_count != 1) return 3;
    return 0;
}
