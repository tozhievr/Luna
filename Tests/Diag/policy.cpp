/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Diagnostics.Policy;
using namespace luna;
using namespace luna::diag;

auto main() -> int
{
    Descriptor d{};
    Policy policy{};
    Severity severity = Severity::Note;
    if (!Find(ErrorCode::LexerReservedIdentifier, d)) return 1;
    policy.warnings_as_errors = true;
    if (!policy.Resolve(d, severity) || severity != Severity::Error) return 2;
    Rule rules[2];
    rules[0].group = ErrorClass::Lexer;
    rules[0].action = Action::Ignore;
    policy.rules.bind(rules);
    if (policy.Resolve(d, severity)) return 3;
    rules[1].code = d.code;
    rules[1].action = Action::Warn;
    policy.rules.bind(rules);
    if (!policy.Resolve(d, severity) || severity != Severity::Warning) return 4;
    if (!Find(ErrorCode::LexerUnexpectedToken, d)) return 5;
    if (!policy.Resolve(d, severity) || severity != Severity::Error) return 6;
    FeatureProfile profile{};
    if (!Find(ErrorCode::PatternMatchingFeatureDisabled, d) || profile.Allows(d)) return 7;
    Text papers[1];
    papers[0] = text("P2688R6");
    profile.proposals.bind(papers);
    return profile.Allows(d) ? 0 : 8;
}
