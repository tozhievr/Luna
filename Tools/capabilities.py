"""Обновить справочник по локальной сборке luna из корня recode."""
import re
import subprocess
from .config import COMPILER, STDLIB, WORKROOT

DOCS = WORKROOT / 'Documentations'
CASES = {
    'Ссылки и перегрузки': 'int f(int& x){return x;} int f(double x){return 2;} int g(){int n=1; return f(n);}',
    'Указатели на члены': 'struct S{int n;}; int f(S s){int S::*p=&S::n; return s.*p;}',
    'Пользовательский литерал': 'constexpr auto operator""_k(unsigned long long x){return x*1000;} static_assert(2_k==2000);',
    'Структурные привязки': 'struct S{int x,y;}; int f(S s){auto [a,b]=s; return a+b;}',
    'Диапазонный for': 'int f(){int a[]={1,2}; int n=0; for(int x:a){n+=x;} return n;}',
    'Лямбда с захватом': 'int f(int x){return [x](int y){return x+y;}(1);}',
    'Виртуальный вызов': 'struct B{virtual int f(){return 0;}}; struct D:B{int f() override{return 1;}}; int g(B& b){return b.f();}',
    'Исключения': 'int f(){try{throw 7;}catch(int n){return n;}}',
    'Концепт и ограничение': 'template<class T> concept Add = requires(T v){v+v;}; template<Add T> T twice(T x){return x+x;} int f(){return twice(2);}',
    'Свёртка пакета': 'template<class... T> constexpr int sum(T... x){return (x + ...);} static_assert(sum(1,2,3)==6);',
    'Индексация пакета': 'template<class... T> using First=T...[0]; static_assert(sizeof(First<char,int>)==1);',
    'Вычисления при компиляции': 'consteval int f(int n){return n*n;} static_assert(f(7)==49);',
    'Раскрытие цикла': 'consteval int f(){int s=0; template for(auto x : {1,2,3}){s+=x;} return s;} static_assert(f()==6);',
    'Отражение и подстановка': 'template<bool b> using pick = [: b ? ^^int : ^^char :]; static_assert(sizeof(pick<false>)==1);',
    'Контракт функции': 'int square(int n) pre(n>=0) post(r: r>=0) {return n*n;}',
    'Явная восьмеричная запись': 'static_assert(0o17 == 15);',
    'Константная структурная привязка': 'struct point {int x,y;}; constexpr auto [x,y]=point{4,8}; static_assert(x*y==32);',
    'Разнородный пакет в template for': "template<class... t> constexpr int f(t... a){int n=0;template for(auto x : {a...}) { n+=sizeof(x); } return n;} static_assert(f(1,'x')==sizeof(int)+1);",
    'Локальный атрибут indeterminate': 'int f(){ int x [[indeterminate]]; x=9; return x; }',
    'Друзья из пакета типов': 'template<class... t> class vault { friend t...; static constexpr int key=9; }; struct a { static constexpr int get(){return vault<a>::key;} }; static_assert(a::get()==9);',
    'Опущенные скобки массива структур': 'struct cell{int x,y;}; constexpr cell a[]={1,2,3,4}; static_assert(a[1].y==4);',
    'Чтение после завершения времени жизни': 'constexpr int x = []{ using t=int; int a=2; a.~t(); return a; }();',
    'Постфиксный инкремент по умолчанию': 'struct n{int x; constexpr n& operator++(){++x;return *this;} n operator++(int)=default;}; constexpr bool f(){n a{6}; auto b=a++;return a.x==7 && b.x==6;} static_assert(f());',
    'Квалификатор && у присваивания по умолчанию': 'struct x {x& operator=(const x&) && =default;};',
    'Выбрасывающий исключение operator delete': 'struct x{static void operator delete(void*) noexcept(false);};',
    'Указатель на отражение': 'constexpr auto t=^^int; constexpr auto p=&t; static_assert(*p==^^int);',
    'Атрибут Luna': '[[luna_comptime]] int square(int n){return n*n;} static_assert(square(3)==9);',
    'Препроцессор': '#define VALUE 4\nstatic_assert(VALUE==4);',
    'Заведомо ложное утверждение': 'static_assert(1==2);',
}


# Keep rejection tests independent of the compiler being measured.
# Revision-specific rules complement the shared invalid inputs.
INVALID = {
    'Чтение после завершения времени жизни',
    'Препроцессор',
    'Заведомо ложное утверждение',
}
REJECTED = {
    26: INVALID | {'Явная восьмеричная запись', 'Указатель на отражение'},
    29: INVALID | {
        'Квалификатор && у присваивания по умолчанию',
        'Выбрасывающий исключение operator delete',
    },
}


def run(*args):
    return subprocess.run([COMPILER, *args], capture_output=True, text=True, timeout=60)


def check(source, revision):
    result = run('--target=linux', '--stdlib-dir=' + str(STDLIB), '--std=' + revision,
                 '--check', '-e', source)
    if not result.returncode:
        return 'принят'
    code = re.search(r'LGT-[0-9A-F]+', result.stdout + result.stderr)
    return code[0] if code else f'выход {result.returncode}'


def generate():
    help_text = run('--help')
    help_text.check_returncode()
    help_plain = re.sub(r'\x1b\[[0-9;]*m', '', help_text.stdout + help_text.stderr)
    (DOCS / 'cli.md').write_text('# Справка этой сборки luna\n\n```text\n' +
                                 help_plain.strip() + '\n```\n')
    lines = ['# Проверка конструкций', '',
             'Каждая строка — самостоятельный вход для `luna --target=linux --check -e`. '
             'При отказе указан код диагностики или статус завершения. '
             'Принятый пример не гарантирует генерацию кода, исполнение или поддержку всех вариантов конструкции.',
             '', '| Конструкция | 26 | 29 | Исходный текст |', '|---|---|---|---|']
    for name, source in CASES.items():
        results = [check(source, revision) for revision in ['26', '29']]
        example = source.replace('\n', '`<br>`')
        lines.append(f'| {name} | {results[0]} | {results[1]} | `{example}` |')
    (DOCS / 'examples.md').write_text('\n'.join(lines) + '\n')


if __name__ == '__main__':
    generate()
