"""Compile recode's token grammar to indexed tables. Rule IDs follow BNF order."""
import argparse
import csv
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1] / 'Sources'
SYNTAX = ROOT.parent / 'Library/Parser'
PREDICATES = ('None', 'TypeName', 'TemplateName', 'NamespaceName', 'ConceptName',
              'ScopeName', 'NoTypeFunction', 'ValueName', 'Custom', 'TypeTemplateName')
GATES = ('None', 'Cpp29Draft', 'Implication', 'Backtick', 'PatternMatching',
         'TemplateStrings', 'UnicodeOperators')
SPECIAL = ('@id', '@integer', '@float', '@char', '@string', '@attribute_word',
           '@balanced', '@close_angle', '@zero')
CATEGORIES = ('Nonterminal', 'Exact', 'Identifier', 'Integer', 'Floating', 'Character',
              'String', 'AttributeWord', 'Balanced', 'CloseAngle', 'Zero', 'Contextual')


def array(name, values):
    # Each table is one literal, so its size does not determine the number
    # of parser states needed to compile the generated module.
    data = b''.join(n.to_bytes(2, 'little') for n in values)
    encoded = ''.join(f'\\x{byte:02x}' for byte in data)
    return f'    constexpr Table<{len(data) + 1}> {name}{{"{encoded}"}};\n'


def blob(name, strings):
    offsets = [0]
    for s in strings:
        offsets.append(offsets[-1] + len(s))
    value = json.dumps(''.join(strings))
    return f'    constexpr char {name}[] = {value};\n' + array(name + '_offset', offsets)


def grammar():
    raw = []
    for number, text in enumerate((SYNTAX / 'cpp.bnf').read_text().splitlines(), 1):
        line = text.partition('#')[0].strip()
        if line:
            production, _, metadata = line.partition(';')
            lhs, rhs = production.split(':', 1)
            options = dict(item.split('=', 1) for item in metadata.split())
            if options.keys() - {'gate', 'kind', 'predicate'}:
                raise ValueError(f'Invalid metadata on line {number}')
            raw.append((lhs.strip(), rhs.split(), options, number))
    nonterminals = {r[0] for r in raw}
    terminals = set()
    rules = []
    seen = set()
    with (SYNTAX / 'nodes.tsv').open() as data:
        nodes = list(csv.DictReader(data, delimiter='\t'))
    kinds = {r['production']: r['node'] for r in nodes if r['production']}
    ids = {r['node']: int(r['id'], 16) for r in nodes}
    ids['Invalid'] = 0
    gates = {r['node']: 'Cpp29Draft' if r['standard'] == 'Cpp29Draft' else r['feature'] for r in nodes}

    def add(lhs, rhs, meta, line):
        kind = meta.get('kind', kinds.get(lhs, 'Invalid'))
        gate = meta.get('gate', gates.get(kind, 'None'))
        if gates.get(kind, 'None') not in ('None', gate):
            raise ValueError(f'Inconsistent feature for {lhs}')
        rule = (lhs, tuple(rhs), GATES.index(gate), PREDICATES.index(meta.get('predicate', 'None')), ids[kind])
        if rule not in seen:
            rules.append((*rule, line))
            seen.add(rule)

    def expand(symbol):
        if symbol[-1] not in '?*+':
            if symbol not in nonterminals:
                terminals.add(symbol)
            return symbol
        op = symbol[-1]
        base = expand(symbol[:-1])
        helper = '$' + op + base
        if helper not in nonterminals:
            nonterminals.add(helper)
            if op != '+':
                add(helper, [], {}, 0)
            if op != '*':
                add(helper, [base], {}, 0)
            if op != '?':
                add(helper, [helper, base], {}, 0)
        return helper

    for lhs, rhs, meta, line in raw:
        add(lhs, [expand(s) for s in rhs], meta, line)
    return sorted(nonterminals), sorted(terminals), rules


def generate():
    nts, terminals, rules = grammar()
    names = nts + terminals
    symbols = {name: i for i, name in enumerate(names)}
    lex = (ROOT / 'Lexer/Types.ixx').read_text()
    tokens = {k: int(v, 16) for k, v in re.findall(r'(\w+)\s*=\s*(0x\w+)', lex)}
    categories, exact, contextual = [], [], []
    for symbol in terminals:
        spelling = ''
        if symbol in SPECIAL:
            category = SPECIAL.index(symbol) + 2
        elif symbol.startswith('@'):
            category = CATEGORIES.index('Contextual')
            spelling = symbol[1:]
            if spelling.startswith(('is_', 'builtin_', 'declspec')):
                spelling = '__' + spelling
            elif spelling == 'wildcard':
                spelling = '_'
        else:
            category = CATEGORIES.index('Exact')
            if symbol not in tokens:
                raise ValueError(f'Unknown terminal {symbol}')
        categories.append(category)
        exact.append(tokens.get(symbol, 0))
        contextual.append(spelling)

    body = ['// Generated from syntax/cpp.bnf by Tools.parser_tables.',
            '/*\n    Luna - C++ Compiler\n    MIT Licensed Component\n    Author Email : tozhievr@gmail.com\n*/', '', 'export namespace luna::parse::tables', '{']
    for key, values in [('Terminal', CATEGORIES), ('Predicate', PREDICATES), ('Gate', GATES)]:
        body.append(f'    enum class {key} : unsigned {{ ' + ', '.join(values) + ' };')
    for key, value in [('nonterminals', len(nts)), ('symbols', len(names)), ('rules', len(rules))]:
        body.append(f'    constexpr unsigned {key} = {value};')
    for name in ('translation-unit', 'unit-item', 'unit-sequence', 'global-tail', 'module-tail',
                 'declaration-seq', 'declaration', 'expression', 'statement', 'type-id'):
        body.append(f'    constexpr unsigned {name.replace("-", "_")} = {symbols[name]};')
    body.append("""
    // Decode explicitly to avoid unaligned loads and host byte order.
    template<unsigned N>
    struct Table
    {
        char bytes[N];

        constexpr unsigned operator[](unsigned index) const noexcept
        {
            unsigned offset = index * 2;
            return static_cast<unsigned char>(bytes[offset])
                 | (static_cast<unsigned char>(bytes[offset + 1]) << 8);
        }
    };
""")
    body.extend([blob('names', names), blob('words', contextual), array('category', categories),
                 array('exact', exact)])
    offsets, flat = [0], []
    by_lhs = [[] for _ in nts]
    for i, (lhs, rhs, *_) in enumerate(rules):
        by_lhs[symbols[lhs]].append(i)
        flat.extend(symbols[s] for s in rhs)
        offsets.append(len(flat))
    index = [0]
    for group in by_lhs:
        index.append(index[-1] + len(group))
    body.append(array('productions', [i for group in by_lhs for i in group]))
    body.append(array('index', index))
    # Inverse index for lazy prediction of the first dotted item.
    first = [[] for _ in names]
    for i, (_, rhs, *_) in enumerate(rules):
        if rhs:
            first[symbols[rhs[0]]].append(i)
    index = [0]
    for group in first:
        index.append(index[-1] + len(group))
    body.append(array('initial', [i for group in first for i in group]))
    body.append(array('initial_index', index))
    body.append(array('lhs', [symbols[r[0]] for r in rules]))
    body.append(array('offset', offsets))
    body.append(array('rhs', flat))
    for i, name in enumerate(('gate', 'predicate', 'node_kind', 'source_line'), 2):
        body.append(array(name, [r[i] for r in rules]))
    return '\n'.join(body) + '}\n'


def update(check=False):
    path = ROOT / 'Parser/Tables.ixx'
    output = generate()
    if not path.exists() or path.read_text() != output:
        if check:
            raise ValueError('Stale parser tables')
        path.write_text(output)


if __name__ == '__main__':
    cli = argparse.ArgumentParser()
    cli.add_argument('--check', action='store_true')
    update(cli.parse_args().check)
