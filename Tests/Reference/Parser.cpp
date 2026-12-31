import std;
import light.parser.earley;
import light.lexer.rules;

auto main() -> int
{
    using namespace light::parser;
    using namespace light::parser::generalized;
    using namespace light::lexer;
    int mode = std::getchar();
    std::string root;
    std::getline(std::cin, root);
    std::string source(std::istreambuf_iterator<char>(std::cin), {});
    LanguageProfile profile{};
    if (mode != '6') profile.version = LanguageVersion::Cpp29Draft;
    if (mode == 'x') profile.features = 31;
    LexerRuleOptions options{};
    options.version = mode == '6' ? LexerLanguageVersion::Cpp26 : LexerLanguageVersion::Cpp29Draft;
    options.pattern_matching = options.implication_operator = options.backtick_operator =
        options.unicode_operators = options.template_strings = mode == 'x';
    LightLexer lexer({.preserve_trivia = true}, options);
    Chart chart(std::make_shared<Grammar>(profile), cfg::Find(root));
    std::size_t pos = 0;
    for (const auto& token : lexer.process(source))
    {
        auto n = token.lexeme.size();
        auto k = token.type;
        if (k == T::EndOfFile) break;
        if (!IsTrivia(k) && (k == T::Invalid || !chart.push(k, {pos, n}, token.lexeme)))
        {
            std::println("0 {}", pos);
            return 0;
        }
        pos += n;
    }
    std::println("{} {}", unsigned(chart.accepts()), pos);
    if (!chart.accepts()) return 0;
    auto forest = chart.freeze();
    for (const auto& node : forest->nodes())
    {
        if (node.kind != ForestKind::Symbol) continue;
        for (auto a = node.first; a != none; a = forest->alternative(a).next)
        {
            auto rule = forest->alternative(a).rule;
            auto meta = cfg::rules[rule];
            std::println("{} {} {} {} {}", rule, node.range.begin, node.range.end(),
                         unsigned(meta.kind), unsigned(meta.predicate));
        }
    }
}
