"""Compile and execute portable language examples with only the Native driver."""
from pathlib import Path
from signal import SIGILL, SIGTRAP
from tempfile import TemporaryDirectory

from .capabilities import CASES, REJECTED
from .check_linux import ROOT, execute


def check(folder, driver):
    sdk = '--stdlib-dir=' + str(ROOT / 'SDK/Luna')

    def accepts(source, revision=29):
        return execute(folder, driver, sdk, f'--std={revision}', '--check', '-e', source)

    def rejects(source, revision=29):
        error = execute(folder, driver, sdk, f'--std={revision}', '--check', '-e', source, status=1)
        assert error.stderr and not error.stdout, (source, error)

    def program(source, status=42, revision=29):
        accepts(source, revision)
        for level in (0, 3):
            execute(folder, driver, sdk, f'--std={revision}', f'-O{level}', '-e', source, '-o', 'sample')
            execute(folder, folder / 'sample', status=status)

    program("static_assert(0o17 == 15); int main(){return 0O5'2u;}")
    program('int main(){return 052;}', revision=26)
    rejects('static_assert(0o17 == 15);', 26)
    for invalid in ('0o', '0O9', '0o88', '0ou', "0o7''3", '0b', '0x'):
        rejects(f'int main(){{return {invalid};}}')

    program("""int main(){
        int x [[indeterminate]];
        int a [[maybe_unused]][2] [[maybe_unused]] {20,22};
        x = a[0] + a[1];
        return x;
    }""", revision=26)
    rejects('int main(){int a[[indeterminate]; return 42;}')

    program("""template<class T> concept Add = requires(T v){v+v;};
    template<class T> concept Mod = requires(T v){v%2;};
    struct No {};
    struct Yes { int operator+(const Yes& rhs) const {return 42;} };
    static_assert(Add<int> && Add<double> && Add<Yes>);
    static_assert(!Add<int*> && !Add<No> && Mod<int> && !Mod<float>);
    template<Add T> T twice(T x){return x+x;}
    int main(){return twice(21);}""")
    rejects("""template<class T> concept Add = requires(T v){v+v;};
    struct X {};
    template<Add T> int test(T x){return 42;}
    int main(){X x;return test(x);}""")

    rejects('template<class T> int bad(T v){return unknown;} int main(){return bad(42);}')
    accepts('template<class T> int bad(T v){return unknown;} int main(){return 42;}')

    program("""template<class... T> using Last = T...[sizeof...(T)-1];
    static_assert(sizeof(Last<int,char>) == 1);
    static_assert(sizeof(Last<char,int>) == 4);
    template<class... T> int second(T... values){return values...[1];}
    int main(){return second('x',42,3);}""", revision=26)
    rejects('template<class...T> using Bad=T...[2]; using X=Bad<int,char>;')
    rejects('template<class...T> int get(T...v){return v...[2];} int main(){return get(1,2);}')

    program("""template<class... T> constexpr int second(T... values) {
        return values...[1] + sizeof(values...[0]);
    }
    static_assert(second(12,38) == 42);
    static_assert(second(2ull,34) == 42);
    int main(){return second(12,38);}""")
    rejects('template<class...T> constexpr int at(T... v){return v...[1];} static_assert(at(42)==42);')

    program("""template<class... T> constexpr int sum(T... xs){return (xs + ...);}
    template<class... T> constexpr int left(T... xs){return (20 - ... - xs);}
    template<class... T> constexpr int right(T... xs){return (xs - ... - 1);}
    template<class... T> constexpr bool all(T... xs){return (... && xs);}
    static_assert(sum(20,21,1) == 42);
    static_assert(left(3,4,5) == 8);
    static_assert(right(9,4,2) == 6);
    static_assert(all() && !all(1,0,1));
    int main(){
        int v=20;
        if(left(3,4,5)!=8 || right(9,4,2)!=6 || !all()) return 1;
        return sum(v,21,1);
    }""")
    rejects('template<class...T> constexpr int sum(T... x){return (x + ...);} static_assert(sum()==0);')

    program("""consteval int total(){
        int n = 0;
        template for (auto x : {10, 11, 21}) { n += x; }
        return n;
    }
    template<class... T> constexpr int widths(T... xs) {
        int n=0;
        template for(auto x : {xs...}) { n+=sizeof(x); }
        return n;
    }
    static_assert(total()==42);
    static_assert(widths(1,'x') == sizeof(int)+1);
    static_assert(widths()==0);
    int main(){
        int n=0;
        template for(auto i : {7, 11, 13, 18, 0, 1}){
            if(i==7) continue;
            if(!i) break;
            n+=i;
        }
        return n==42 && widths(1,'x')==5 ? n : 1;
    }""")
    rejects('int main(){int n=1;template for(auto i : {n...}) {} return 42;}')

    program("""template<bool wide> using Select = [: wide ? ^^int : ^^char :];
    static_assert(sizeof(Select<false>) == 1);
    static_assert(sizeof(Select<true>) == 4);
    static_assert(^^int != ^^char);
    using Word = int;
    static_assert(^^int != ^^Word);
    static_assert(^^int == ^^int && ^^int != ^^long);
    using Alias = [: ^^Word :];
    static_assert(sizeof(Alias) == 4);
    int main(){Select<true> i=42;return i;}""", revision=26)
    program("""constexpr auto t=^^int; constexpr auto p=&t;
    static_assert(*p==^^int);
    int main(){return *p==^^int ? 42 : 1;}""")
    rejects('constexpr auto t=^^int; constexpr auto p=&t;', 26)
    rejects('using Bad = [: 123 :];')
    rejects('using Bad = [: ^^:: :];')

    for source in ('struct X {X& operator=(const X&) && =default;};',
                   'struct X {static void operator delete(void*) noexcept(false);};',
                   'void operator delete[](void*) noexcept(1 == 0);'):
        accepts(source, 26)
        rejects(source, 29)
    accepts('struct X {X& operator=(const X&) & = default;};')
    accepts('void operator delete(void*) noexcept(true);')

    program("""template<class... T> class Vault { friend T...; static constexpr int key=21; };
    struct B;
    struct A { static constexpr int get(){return Vault<A,B>::key;} };
    struct B { static constexpr int get(){return Vault<A,B>::key;} };
    static_assert(A::get() + B::get() == 42);
    int main(){return A::get()+B::get();}""")
    rejects("""template<class... T> class Vault { friend T...; static constexpr int key=21; };
    struct A {};
    struct B { static constexpr int get(){return Vault<A>::key;} };
    static_assert(B::get() == 21);""")
    rejects('class Secret {int i;}; int read(Secret s){return s.i;}')

    program("""struct Pair {int x,y;};
    constexpr Pair row[]={1,2,3,4};
    constexpr Pair board[2][2]={1,2,3,4,{5,6,7,8}};
    static_assert(sizeof(row)==2*sizeof(Pair));
    static_assert(row[1].y==4 && board[0][1].y==4 && board[1][1].y==8);
    int main(){
        Pair local[]={1,2,{3,4},10,20,30};
        if(sizeof(local)!=4*sizeof(Pair) || local[3].y) return 1;
        int i=1;
        return board[i][i].y + row[i].y + local[3].x;
    }""")
    rejects('struct Pair{int x,y;}; constexpr Pair a[]={1,2}; static_assert(a[1].x==1);')

    program("""struct point {int x,y;};
    constexpr auto [x,y]=point{4,8};
    static_assert(x*y==32);
    constexpr int row[3]={4,6};
    constexpr auto [a,b,c]=row;
    static_assert(a+b+c==10);
    constexpr int sum(){constexpr auto [m,n]=point{16,26};return m+n;}
    static_assert(sum()==42);
    int main(){constexpr auto [x,y]=point{a,b}; static_assert(x==4);return x+y+32;}""", revision=26)
    program("""struct Wide {long x; int y; short z=12;};
    constexpr Wide w{18,12}; constexpr auto [i,j,k]=w;
    static_assert(i+j+k==42); int main(){return i+j+k;}""")
    rejects('struct P{int x,y;}; constexpr auto [x]=P{1,2};')
    rejects('struct P{int x,y;}; constexpr auto [x,x]=P{1,2};')
    rejects('struct P{int x;}; constexpr auto [x,y]=P{1};')
    rejects('struct P{int x;}; P p{1}; constexpr auto [x]=p;')

    accepts("""struct n{int x; constexpr n& operator++(){++x;return *this;}
        n operator++(int)=default;};
    constexpr bool f(){n a{6}; auto b=a++;return a.x==7 && b.x==6;}
    static_assert(f());""", revision=26)

    program("""struct Counter {
        int x,y;
        constexpr Counter& operator++(){x+=2; ++y; return *this;}
        Counter operator++(int)=default;
        constexpr Counter& operator--(){x-=2; --y; return *this;}
        Counter operator--(int)=default;
    };
    constexpr int probe(){Counter c{7,10};auto a=c++;auto b=c--;return a.x+b.y+c.x+c.y;}
    static_assert(probe()==35);
    int calls=0;
    Counter* next(Counter* p){++calls;return p;}
    int main(){
        Counter c{7,10};
        auto a=(*next(&c))++;
        if (calls!=1 || a.x!=7 || a.y!=10 || c.x!=9 || c.y!=11) return 1;
        auto b=c--; ++c;
        return b.x+b.y+c.x+c.y+2;
    }""", revision=26)
    program("""struct C{int x; int operator++(int){x+=7;return x;}};
    int main(){C c{35};return c++;}""")
    rejects('struct C{C& operator++()=default;};')
    rejects('struct C{int x; C operator++(int)=default;}; int main(){C c{1};c++;}')
    rejects('constexpr int n=1; static_assert(n++==1);')

    program("""constexpr int square(int n) pre(n>=0) post(r: r>=0) {return n*n;}
    static_assert(square(6)==36);
    bool equal(int x, int y){return x==y;}
    int choose(int n) pre(n>0) pre(n<9) post(v:equal(v,n+1)) post(r:r>0){
        if(n==5){int n=42;return n-36;} return n+1;
    }
    int main(){return square(6)+choose(5);}""", revision=26)
    program("""struct Pair {int x,y;};
    Pair halves(int n) pre(n>0) post(p:p.x+p.y==n){return Pair{n/2,n-n/2};}
    void check(int n) pre(n>0) post(n<100) {}
    int main(){auto p=halves(83);check(p.y);return p.y;}""")
    program('int f(int n) pre(n>0){return n;} int main(){return f(0);}', status=-SIGILL)
    program('int f(int n) post(r:r>n){return n;} int main(){return f(1);}', status=-SIGILL)
    rejects('int f(int n) pre(foo>0){return n;}')
    rejects('void f() post(r:r==0) {}')
    rejects('int f(int n) pre(){return n;}')
    rejects('int f(int n) post(r:missing){return n;}')
    rejects('constexpr int f(int x) pre(x!=0){return x+1;} static_assert(f(0)==1);')
    rejects('constexpr int f(int x) post(r:r>0){return x;} static_assert(f(0)==0);')

    program("""int shift(int left, int right) pre(left<right) post(r:r==right-left);
    int shift(int right, int left){return left-right;}
    int main(){return shift(2,44);}""")
    program("""constexpr int f(int x) pre(x>0) post(r:r>x);
    constexpr int f(int y){return y+1;}
    static_assert(f(41)==42); int main(){return f(41);}""")

    program("""int f(){try{throw 7;}catch(int n){return n;}}
    int main(){return 6*f();}""", revision=26)
    program("""struct Error { long x; int y; };
    int cleaned=0;
    struct Guard { ~Guard(){++cleaned;} };
    int main(){
        try {
            Guard first;
            try {Guard second; throw Error{17,22};}
            catch (int) {return 3;}
            catch (Error& e) {++e.x;throw;}
        }
        catch (const Error& e) {return cleaned+e.x+e.y;}
        catch (...) {return 4;}
        return 5;
    }""")
    program("""int main(){try{try {throw 42;}catch(char){return 1;}}
    catch(int x){return x;}return 2;}""")
    program("""int main(){try{throw 3;}catch(double){return 1;}catch(...){return 42;}}""")
    program("""int main(){int n=1;try {n+=41;}catch(...) {return 4;}return n;}""")
    rejects('int f(){try {return 1;} }')
    rejects('int f(){try {throw 1;} catch(...){return 1;} catch(int){return 2;}}')
    rejects('int f(){try {throw 1;} catch(void){return 2;}}')

    program("""int fail(int n){if (n<0) throw -n;return n;}
    int wrap(int n){return 1+fail(n);}
    int main(){try {if(wrap(8)!=9)return 1;return wrap(-42);}catch(int x){return x;}}""")
    program("""struct E{long n; long m; int c;};
    int cleaned=0;
    struct G{~G(){++cleaned;}};
    int fail(int n){G g; if(n==0)throw E{10,20,5};return 1+fail(n-1);}
    int other(){G g;try{return fail(3);}catch(E& e){e.n+=2;throw;}}
    int main(){try {return other();}catch(int){return 1;}
        catch (const E& e){return e.n+e.m+e.c+cleaned;}}""")
    program("""int fail(int n){throw n;}
    int outer(){try{return fail(36);}catch(int& a){
        try{return fail(6);}catch(int& b){return a+b;}
    }}
    int main(){return outer();}""")
    program("""int f(int n){if(n>5)throw n;return 0;}
    int g(int n) noexcept {try {return f(n);}catch(int x){return x;}}
    int main(){return g(42);}""")

    program("""int released=0;
    struct Error { int code; ~Error(){released+=code;} };
    int raise(){throw Error{20};}
    int forward(){try {return raise();} catch(Error& e){++e.code;throw;}}
    int main(){
        int value=0;
        try {return forward();}catch(const Error& e){value=e.code;}
        return value+released;
    }""")
    program("""int cleaned=0;
    struct Error { int code; ~Error(){++cleaned;} };
    int main(){try {throw Error{1};} catch(...) {} return cleaned+41;}""")

    program("""int fail(int n) noexcept {throw n;}
    int main(){try{return fail(42);}catch(...){return 1;}}""", status=-SIGILL)
    program("""int fail(int a,int b,int c,int d,int e,int f,int g,int h){
        throw a+b+c+d+e+f+g+h;
    }
    int consume(int a,int b){return a+b;}
    int main(){try {return consume(1,fail(1,2,3,4,5,6,7,14));}
        catch (int result) {return result;}}""")

    program("""struct A{int x;}; struct B{int y;}; struct C: A, public B {int z;};
    int f(){C c{};c.x=1;c.y=42;c.z=7;throw c;}
    int main(){try{return f();}catch(const B& b){return b.y;}catch(...){return 1;}}""")
    program("""struct A{int x;}; class B : A {}; struct C: private A {};
    int main(){try{throw B{};}catch(A& a){return 1;}catch(...){}
        try{throw C{};}catch(A& a){return 2;}catch(...){return 42;}}""")
    program("""struct A{int x;}; struct L : A {}; struct R : A {}; struct D : L, R {};
    int main(){try{throw D{};}catch(A& a){return 1;}catch(...){return 42;}}""")

    execute(folder, driver, '--color=never', '--check', '-e', 'int main(){return 0;}')
    plain = execute(folder, driver, '--color=never', '--check', '-e', 'int main(){return 1+;}', status=1)
    assert plain.stderr and b'\x1b[' not in plain.stderr

    program("""int n=0;
    struct A{~A(){++n;}};
    struct B{A m;B(){throw 1;} ~B(){n+=10;}};
    int main(){try{B v;}catch(int e){return n==1 && e==1 ? 42:1;}return 2;}""")
    program("""int n=0;
    struct Base {~Base(){n=n*10+2;}};
    struct Good {~Good(){n=n*10+4;}};
    struct Bad {Bad(){throw 7;} ~Bad(){n=100;}};
    struct Full : Base {Good a; Bad b; Good c; Full(){} ~Full(){n=200;}};
    int main(){try {Full v;}catch(int e){return e==7 ? n:3;}return 2;}""")

    program("""consteval int sum(int n) {
        int s=0;
        for(int i=0;i<n;++i) s+=i*i;
        for(int i=0;i<0;++i) if(i) ++s; else --s;
        return s;
    }
    static_assert(sum(5)==30);
    constexpr int mode(){if consteval {return 3;}else{return 7;}}
    constexpr int alt(){if !consteval {return 6;}else{return 5;}}
    static_assert(mode()==3 && alt()==5);
    int main(){return mode()*alt();}""",revision=26)
    rejects('consteval int f(){int x=0;for(int i=0;i<4;++i) x+=i;return x;} static_assert(f()==7);')

    program("""template<class X, class Y> struct Same {static constexpr bool yes=false;};
    template<class X> struct Same<X,X>{static constexpr bool yes=true;};
    using A = bool; using B = unsigned char; using C = long; using D = double;
    static_assert(Same<decltype(A{} / B{}),int>::yes);
    static_assert(Same<decltype(B{} << C{}),int>::yes);
    static_assert(Same<decltype(B{} + C{} * D{}),double>::yes);
    static_assert(Same<decltype(B{} < C{}),bool>::yes);
    static_assert(Same<decltype((C{}+A{})*B{}),long>::yes);
    int main(){decltype(B{}+A{}) x=42;return x;}""", revision=26)
    rejects('using X=double; using Y=decltype(X{} % 2);')

    program("""int count=0;
    struct A {int n;~A(){++count;}};
    int main(){
        {const A& x=A{42}; if(count || x.n!=42) return 1;}
        if(count!=1) return 2;
        {const A& y={84};if(count!=1 || y.n!=84)return 3;}
        return count+40;
    }""")

    for kind in ('int', 'unsigned char', 'double', 'bool', 'long long'):
        rejects(f'using T={kind}; void f(const T& v){{T& r=v;}}')
        rejects(f'using T={kind}; void f(volatile T& v){{T& r=v;}}')
        rejects(f'using T={kind}; void f(T& v){{T&& r=v;}}')
        rejects(f'using T={kind}; void f(){{T& r=T{{}};}}')
    rejects('void f(){int& r;}')
    rejects('void f(){const int v=1; auto& a=v; int& r=a;}')
    program("""int main(){int v=20;auto&& x=v; ++x;const int& a=x;
        int&& b=21; return a+b;}""")

    program("""struct A {int n;};
    struct B {A& a;B(A& v):a(v){}};
    struct C {A& a;C(A& v):a{v}{}};
    int main(){A x{10};B b(x);C c(x);b.a.n=21;c.a.n+=21;return x.n;}""")

    program("""constexpr int first(int n,...){return n;}
    static_assert(first(42,3,7,4.5)==42);
    int calls=0;
    int tick(){return ++calls;}
    int main(){
        int n=first(40,1.25f,tick(),true,2,3,4,5,6,7,tick());
        return n+calls;
    }""")
    program("""int choose(int n){return n;} int choose(...){return 0;}
    int main(){return choose(42)+choose('a',2);}""")
    rejects('int f(int n){return n;} int main(){return f(42,1);}')

    program("""template<int N> requires(N>4) constexpr int f(int m){return m+N;}
    template<int N> constexpr int f(...){return 8;}
    static_assert(f<4>(3)==8 && f<7>(3)==10);
    constexpr int pick(double){return 1;}
    constexpr int pick(int){return 2;}
    constexpr int pick(bool){return 3;}
    static_assert(pick(0.0)==1 && pick(1)==2 && pick(true)==3);
    int main(){return f<5>(29)+f<4>(0);}""")
    rejects('template<int N> requires(N>0) constexpr int f(int x){return x;} static_assert(f<0>(1));')

    program("""template<class T> constexpr int score(T& a){
        auto& [first,...mid,last]=a;
        return first+(0+...+mid)+last+100*sizeof...(mid);
    }
    constexpr int pair[]={1,2}; constexpr int row[]={1,2,3,4};
    static_assert(score(pair)==3 && score(row)==210);
    int main(){int a[]={1,2,3,4};return score(a)-168;}""", revision=26)
    program("""struct Parts{int x; char y; short z;};
    template<class T> int total(T& p){
        auto& [...xs,last]=p;
        last+=1;
        return (0+...+xs)+last;
    }
    int main(){Parts p{20,10,11};int n=total(p);return p.z==12 ? n:0;}""")
    rejects('struct A{int a,b;};int main(){A x{};auto [...a,...b]=x;}')
    rejects('constexpr int a[]={1,2};constexpr auto [x,y,...xs,z]=a;')

    accepts("""namespace N { struct X{ int a,b; }; enum class E { a, b }; }
    static_assert(^^N::X::a != ^^N::X::b && ^^N::E::a != ^^N::E::b);
    static_assert(^^N::X == ^^::N::X && ^^N != ^^::);
    static_assert(^^int[3] == ^^int[3] && ^^int[3] != ^^int[2]);
    static_assert(^^decltype(nullptr) != ^^void*);
    static_assert(^^int& != ^^int&&);""")
    rejects('void f(int); void f(char); constexpr auto r = ^^f;')
    rejects('int n; using Bad = [: ^^n :];')

    program("""import std.meta;
    using namespace std::meta;
    struct S { int n; };
    enum class E : unsigned { x };
    using A = int[2][4];
    using F = long(int);
    using R = const int&;
    static_assert(is_type_alias(^^A) && is_array_type(dealias(^^A)));
    static_assert(is_function_type(dealias(^^F)) && is_lvalue_reference_type(dealias(^^R)));
    static_assert(remove_extent(dealias(^^A)) == ^^int[4]);
    static_assert(is_class_type(^^S) && size_of(^^S) == sizeof(S));
    static_assert(is_scoped_enum_type(^^E) && underlying_type(^^E) == ^^unsigned);
    static_assert(is_const_type(add_const(^^int)) && !is_const_type(^^int));
    static_assert(make_unsigned(^^int) == ^^unsigned);
    static_assert(remove_cvref(dealias(^^R)) == ^^int);
    using T = [: remove_pointer(^^int*) :];
    int main(){T value=42;return value;}""", revision=26)
    rejects('import std.meta; static_assert(std::meta::is_type(8));')
    rejects('import std.meta; static_assert(std::meta::size_of(^^void));')

    accepts("""import std.meta; using namespace std::meta;
    struct Mixed { int a; private: int b; };
    struct Abstract { virtual int f()=0; };
    static_assert(!is_standard_layout_type(^^Mixed));
    static_assert(is_abstract_type(^^Abstract) && !is_standard_layout_type(^^Abstract));
    static_assert(is_standard_layout_type(^^int) && !is_standard_layout_type(^^int&));""")

    accepts("""import std.meta; using namespace std::meta;
    namespace ns { template<class T> struct Box { T value; }; }
    namespace alias = ns;
    struct S { int a=42; mutable int b; virtual long f() const noexcept; };
    static_assert(is_namespace_alias(^^alias) && dealias(^^alias)==^^ns);
    static_assert(template_of(^^ns::Box<int>) == ^^ns::Box);
    static_assert(parent_of(^^S::a)==^^S && parent_of(^^S)==^^::);
    static_assert(is_mutable_member(^^S::b) && has_default_member_initializer(^^S::a));
    static_assert(is_const(^^S::f) && is_virtual(^^S::f) && is_noexcept(^^S::f));
    static_assert(return_type_of(^^S::f) == ^^long && type_of(^^S::b) == ^^int);
    static_assert(!is_structural_type(^^S) && is_structural_type(^^ns::Box<int>));""")
    rejects('import std.meta; struct S{}; constexpr auto r=std::meta::template_of(^^S);')

    accepts("""import std.meta; using namespace std::meta;
    enum class E { z=6, a=5 };
    struct Base { int x; };
    struct Child : Base { static int g; private: int secret; public: double n; };
    void f(int x, long y=4);
    constexpr auto params = parameters_of(^^f);
    static_assert(params.size()==2 && has_default_argument(params[1]));
    static_assert(type_of(params[1])==^^long);
    static_assert(enumerators_of(^^E)[0]==^^E::z);
    static_assert(nonstatic_data_members_of(^^Child).size()==1);
    static_assert(nonstatic_data_members_of(^^Child, access_context::unchecked()).size()==2);
    static_assert(static_data_members_of(^^Child)[0]==^^Child::g);
    static_assert(type_of(bases_of(^^Child)[0])==^^Base);
    static_assert(offset_of(^^Child::n).bytes == 8);
    static_assert(offset_of(^^Child::n).total_bits() == 64);
    """)
    rejects('import std.meta; void f(); constexpr auto r=std::meta::parameters_of(^^f)[0];')

    program("""template<class T> struct Box { T n; };
    constexpr auto t=^^Box;
    using S=template [:t:]<int>;
    constexpr auto field=^^S::n;
    constexpr int add(int x){return x+2;}
    constexpr S a{40};
    static_assert([:^^add:](a.[:field:])==42);
    int main(){S s{40};return [:^^add:](s.[:field:]);}""")
    accepts("""enum class E { x=42 }; constexpr int i=42;
    static_assert(int([:^^E::x:])==[:^^i:]);""")
    rejects('struct X{int n;}; struct Y{int n;}; int main(){X x;return x.[:^^Y::n:];}')
    rejects('int x=[:^^int:];')

    program("""import std.meta; using namespace std::meta;
    struct S { int a, b; int f(); };
    using Data = int S::*;
    using Method = int (S::*)();
    static_assert(is_member_object_pointer_type(dealias(^^Data)));
    static_assert(is_member_function_pointer_type(dealias(^^Method)));
    constexpr auto first=&S::a;
    constexpr auto second=&S::[:^^S::b:];
    static_assert(S{20,22}.*first==20 && S{20,22}.*second==22);
    int sum(S* s, int S::*p){return s->*p + s->*first;}
    int main(){
        S s{20,0};
        int S::*p=&S::b;
        s.*p=22;
        return sum(&s,p);
    }""")
    rejects('struct S{int n;};struct T{int n;};int main(){T t;return t.*&S::n;}')
    rejects('struct S{int n;}; constexpr int S::*p=nullptr; static_assert(S{42}.*p==42);')

    program("""struct X {};
    template<class T> struct Box {int n;};
    static_assert(true and not false or false);
    static_assert((3 bitand 6) == 2 and (4 bitor 2) == 6);
    int main()<%
        Box<::X> b<%40%>;
        int a<:2:> = <%b.n,0%>;
        a<:1:> or_eq 3;
        a<:1:> xor_eq 1;
        a<:1:> and_eq 6;
        return a<:0:> + a<:1:>;
    %>""", revision=26)
    rejects('int and=42;')

    program("""constexpr auto operator""_k(unsigned long long n){return n*1000;}
    constexpr int operator""_unit(unsigned long long n){return int(n);}
    constexpr int operator""_unit(char c){return c-'0';}
    int _unit(int x){return x-1;}
    static_assert(2_k==2000 && '2'_unit==2);
    int main(){return 40_unit + '1'_unit + _unit(2);}""", revision=26)
    rejects('int _unknown(int x){return x;} int main(){return 42_unknown;}')
    rejects('constexpr auto operator""_k(unsigned long long n){return n;} static_assert(2 _k==2);')

    accepts("""template<class T> constexpr T sum(T a,T b){using R=T;R x=a;return x+b;}
    static_assert(sum(20,22)==42);
    static_assert(sum(1u,2u)==3u);""")
    rejects('template<class T> constexpr int f(T,T){return 0;} static_assert(f(1,2u)==0);')

    accepts("""import std.algorithm;
    static_assert(std::clamp(5,1,4)==4);
    static_assert(std::gcd(27,18)==9 && std::gcd(-27,18)==9);""")

    program("""import std.math;
    static_assert(std::rotl(1u,5)==32u && std::bit_floor(25u)==16u);
    static_assert(std::popcount(0x5au)==4 && std::popcount(0ull)==0);
    static_assert(std::countl_zero(1ull)==63 && std::countr_zero(16u)==4);
    int ones(unsigned long long x){return std::popcount(x);}
    int main(){
        return ones(0)==0 && ones(0xffffffffffffffffull)==64 &&
               std::popcount(0x80000001u)==2 ? 42 : 1;
    }""")
    rejects('static_assert(__builtin_clz(0)==0);')

    program("""struct S {
        int f() & {return 20;}
        int f() && {return 22;}
    };
    int main(){S s; return s.f()+S{}.f();}""")
    rejects('struct S{int f() && {return 42;}}; int main(){S s;return s.f();}')

    program("""struct Data {
        int tag;
        union { int number; unsigned long long wide; };
        int tail;
        Data(int n):tag(1),number(n),tail(1){}
    };
    static_assert(sizeof(Data)==24);
    int main(){Data d{40};return d.tag + d.number + d.tail;}""")
    rejects('struct S{union{int i;char c;};S():i(1),c(2){}}; int main(){S s;}')

    program("""struct Tag{explicit Tag(int){}};
    struct S{
        int n;
        S(Tag):n(0){}
        template<class T> S(T v):n(v){}
    };
    int main(){S s{42};return s.n;}""")
    rejects('struct Tag{explicit Tag(int){}};void f(Tag){}int main(){f(1);}')

    program("""import std;
    struct Tag{explicit Tag(int){}};
    static_assert(std::is_constructible_v<Tag,int>);
    static_assert(!std::is_convertible_v<int,Tag>);
    int main(){
        std::optional<int> v{40};
        if(!v || *v!=40) return 1;
        v.reset();
        if(v) return 2;
        v.emplace(42);
        return *v;
    }""")

    accepts("""template<class... T> struct Count {static constexpr int n=sizeof...(T);};
    template<class T> using Wrap=T*;
    template<class... T> using Test=Count<Wrap<T>...,int>;
    template<class... T> using Refs=Count<T&&...>;
    static_assert(Test<int,long>::n==3 && Test<>::n==1);
    static_assert(Refs<int,long>::n==2);""")

    accepts("""template<int... N> struct Seq{};
    template<class A,class B> struct Join;
    template<int... A,int... B> struct Join<Seq<A...>,Seq<B...>>{
        static constexpr int n=sizeof...(A)*10+sizeof...(B);
        static constexpr int first=A...[0]+B...[0];
    };
    using X=Join<Seq<1,2>,Seq<3,4,5>>;
    static_assert(X::n==23 && X::first==4);""")

    accepts("""import std.utility;
    using Seq = std::make_index_sequence<8>;
    static_assert(std::is_same_v<Seq,std::index_sequence<0,1,2,3,4,5,6,7>>);""")

    accepts("""template<class T> struct One{T n;};
    template<template<class,class...>class C,class T,class... More> struct Copy {
        using type=C<T,More...>;
    };
    using R=Copy<One,int>::type;
    static_assert(sizeof(R)==sizeof(int));""")

    accepts("""import std.traits; struct Tag{};
    struct X{template<class... T> X(Tag, T&&... args){}};
    static_assert(std::is_constructible_v<X,Tag,int,double>);
    static_assert(!std::is_constructible_v<X,int,int>);""")

    program("""struct Vault {
        private: int n=42;
        template<class T> friend int read(T& v);
    };
    template<class U> int read(U& value){return value.n;}
    int main(){Vault v;return read(v);}""")
    rejects("""struct V{private:int x;template<class T>friend int read(T& v);};
    template<class T> int other(T& v){return v.x;}
    int main(){V v;return other(v);}""")
    rejects("""struct V{private:int x;template<class T>friend int read(T& v);};
    template<class T> int read(T* v){return v->x;}
    int main(){V v;return read(&v);}""")

    program("""struct Box {
        int value;
        template<class T> explicit Box(T v):value(v+2){}
    };
    int main(){Box b{40}; return b.value;}""")

    program("""struct Empty{};
    struct X {
        int i;
        [[no_unique_address]] Empty tag;
        X(Empty e):i(42),tag(e){}
    };
    static_assert(sizeof(X)==sizeof(int));
    int main(){Empty e{};X x{e};return x.i;}""")

    program("""import std;
    int drops=0;
    struct Guard{int n;Guard(int x):n(x){}~Guard(){++drops;}};
    int main(){
        {
            auto p=std::make_shared<Guard>(42);
            if (p.use_count()!=1) return 1;
            auto q=p;
            if (p.use_count()!=2 || q->n!=42) return 2;
            p.reset();
            if (drops || q.use_count()!=1) return 3;
        }
        return drops==1 ? 42 : 4;
    }""")

    program("""int main(){
        int v=1,a=2,out=0;
        __atomic_store(&v,&a,5);
        __atomic_load(&v,&out,5);
        if (out!=2 || v!=2) return 1;
        a=4;
        __atomic_exchange(&v,&a,&out,5);
        if(v!=4 || out!=2) return 2;
        a=40;
        if (__atomic_compare_exchange(&v,&out,&a,false,5,0) || out!=4) return 3;
        if (!__atomic_compare_exchange(&v,&out,&a,false,5,0)) return 4;
        if (__atomic_fetch_xor(&v,3,5)!=40) return 5;
        return __atomic_xor_fetch(&v,1,5);
    }""")
    rejects('int main(){int v=0; char out; __atomic_load(&v,&out,5);return 0;}')
    program("""import std;
    int main(){
        auto p=std::make_shared<int>(42);
        std::weak_ptr<int> w(p);
        if(w.expired()) return 1;
        {auto q=w.lock();if(*q!=42)return 2;}
        p.reset();
        return w.expired()?42:0;
    }""")

    program("""import std.concurrency;
    int main(){std::atomic<int> n(40); n.fetch_add(2);return n.load();}""")

    program("""template<class... T> struct Joined:T...{};
    struct A{int a;};
    struct B{int b;};
    static_assert(sizeof(Joined<>)==1);
    static_assert(sizeof(Joined<A,B>)==8);
    int main(){Joined<A,B> v;v.a=20;v.b=22;return v.a+v.b;}""")
    rejects('struct A final{};struct B:A{};')
    rejects('template<class... T> struct X:T...{};struct A{};X<A,A> v;static_assert(sizeof(v)>0);')

    accepts("""import std;
    using T=std::tuple<int,long>;
    static_assert(std::tuple_size<T>::value == 2);
    static_assert(std::is_same_v<std::tuple_element_t<1,T>,long>);""")

    program("""template<class... T> struct List {};
    template<int I, class... T> int pick(List<T...>&){return I+sizeof...(T);}
    template<class H, class... T> int pick(List<T...>&){return sizeof(H)+sizeof...(T);}
    int main(){List<int,char> v;return pick<34>(v)+pick<int>(v);}""")

    program("""template<int I,class T> struct Leaf { T n; };
    struct S : Leaf<0,int>, Leaf<1,long>{};
    template<int I, class T> T& get(Leaf<I,T>& v){return v.n;}
    int main(){S s;get<0>(s)=20;get<1>(s)=22;return get<0>(s)+get<1>(s);}""")

    program("""template<class... T> struct Pair : T... {
        template<class... U> Pair(U... args):T(args)...{}
    };
    struct A{int a;A(int n):a(n){}};
    struct B{int b;B(int n):b(n){}};
    int main(){Pair<A,B> p(20,22);return p.a+p.b;}""")

    program("""import std;
    int main(){auto t=std::make_tuple(20,22);return std::get<0>(t)+std::get<1>(t);}""")

    program("""import std;
    static_assert(std::is_same_v<std::make_index_sequence<5>,std::index_sequence<0,1,2,3,4>>);
    int main(){
        auto t=std::make_tuple(7,12L,23);
        return std::get<0>(t)+int(std::get<long>(t))+std::get<2>(t);
    }""")

    program("""int i=0;
    int index(){return i;}
    int main(){
        int a[3]{};
        a[index()]=++i;
        if(a[0]!=0 || a[1]!=1)return 1;
        a[index()]+=++i;
        if(a[1]!=1 || a[2]!=2)return 2;
        double b[2]{1.0,3.0};
        i=0; b[index()]+=++i;
        if(b[1]!=4.0)return 3;
        return 42;
    }""")

    program("""int seen=0;
    struct A {int n;virtual int f(){return 5;} A():n(f()){} virtual ~A(){seen=f();}};
    struct B:A {int f()override{return 6;}};
    int main(){
        {B v;if(v.n!=5 || v.f()!=6)return 1;}
        return seen==5 ? 42 : 2;
    }""")
    program("""struct Base{virtual int f()=0;};
    struct Derived:Base{int f()override{return 42;}};
    int main(){Derived d;Base* p=&d;return p->f();}""")
    rejects('struct A{virtual int f()=0;};A a;')
    rejects('struct A{virtual int f()=0;};int main(){A a;return 42;}')

    program("""
        struct base { virtual ~base() = default; };
        struct extra { int n = 42; };
        struct child : base, extra {};
        struct leaf : child {};
        int main() {
            base b;
            leaf v;
            base *p = &v, *q = &b, *empty = nullptr;
            if (dynamic_cast<child*>(q) || dynamic_cast<child*>(empty)) return 1;
            if (dynamic_cast<child*>(p) != &v || dynamic_cast<void*>(p) != &v) return 2;
            extra *s = dynamic_cast<extra*>(p);
            return s && s == dynamic_cast<extra*>(&v) ? s->n : 3;
        }
    """, status=42)
    rejects("struct a {}; struct b : a {}; int main(){a x; dynamic_cast<b*>(&x);}")
    rejects("struct a {}; int main(){const a *p=nullptr; dynamic_cast<a*>(p);}")
    rejects("struct a {}; struct b : private a {}; int main(){b x; dynamic_cast<a*>(&x);}")

    rejects("struct a {}; int main(){const a a1{}; auto p=&a1; dynamic_cast<a*>(p);}")
    accepts("struct a {}; int main(){const a *p=nullptr; dynamic_cast<const a*>(p);}")

    program("""
        struct calculator { int k; int run(int n) const { return k*n; } };
        using action = int (calculator::*)(int) const;
        int invoke(const calculator* p, action f) { return (p->*f)(6); }
        int main() {
            calculator x{8};
            auto m = &calculator::k;
            auto f = &calculator::run;
            x.*m = 7;
            if ((x.*f)(2) != 14) return 1;
            return invoke(&x, f);
        }
    """, status=42)
    program("""
        struct a { virtual int read(int x) const = 0; };
        struct b : a { int read(int n) const override { return n + 2; } };
        int main() { b v; a* p = &v; auto f = &a::read; return (p->*f)(40); }
    """, status=42)
    rejects("struct a{void f(){}}; int main(){const a x{}; auto f=&a::f; (x.*f)();}")

    program("""
        struct s { int f(int n) { return 2*n; } int f() { return 0; } };
        int call(s& x, int (s::*fn)(int)) { return (x.*fn)(21); }
        int main(){ s x; int (s::*p)(int) = &s::f; return call(x, p); }
    """, status=42)
    rejects("struct a{int f(){return 1;}}; int main(){int (a::*f)(int)=&a::f;}")

    program("""
        int live = 0;
        struct object { object(){ ++live; } ~object(){ --live; } };
        int main() {
            int i = 0;
            object outer;
        again:
            object nested;
            if (++i < 4) goto again;
            { object third; goto done; }
            return 1;
        done:
            return live == 2 && i == 4 ? 42 : 2;
        }
    """, status=42)
    program("int main(){goto end; int n; end: n=42; return n;}", status=42)
    accepts("int main(){goto finish; finish:}")
    rejects("int main(){goto missing;}")
    rejects("int main(){same: ; same: return 0;}")
    rejects("int main(){goto exit; int x=1; exit: return x;}")
    rejects("int main(){goto exit; {constexpr int x=1; exit: return x;}}")
    rejects("int main(){goto label; try{label: ;}catch(...){}}")

    program("""
        int live = 0;
        struct item { item(){ ++live; } ~item(){ --live; } };
        int main() {
            int n = 2;
            auto p = new item[n++];
            if (live != 2 || n != 3) return 1;
            delete[] p;
            auto q = new int(42);
            int result = *q;
            delete q;
            return live ? 2 : result;
        }
    """, status=42)
    rejects("int main(){ auto p=new int; delete p; std::bad_alloc x; }")

    program("""
        int result = 0;
        struct base { virtual ~base() { result = 10*result + 2; } };
        struct derived : base { ~derived() override { result = 4; } };
        int main(){ base* p = new derived; delete p; return result; }
    """)
    program("""
        int result = 0;
        struct base { virtual ~base() = default; };
        struct member { ~member() { result += 42; } };
        struct derived : base { member value; };
        int main(){ base* p = new derived; delete p; p=nullptr; delete p; return result; }
    """)

    program("int main(){__builtin_debugtrap();}", status=-SIGTRAP)

    program("""
        namespace std { enum class align_val_t : unsigned long {}; }
        alignas(128) unsigned char storage[256];
        int sign = 0;
        void* operator new(unsigned long, std::align_val_t a) {
            sign = static_cast<int>(a);
            return storage;
        }
        void operator delete(void*) { sign = 1; }
        void operator delete(void*, std::align_val_t a) { sign -= static_cast<int>(a); }
        struct base { virtual ~base() = default; };
        struct alignas(64) aligned : base {};
        struct alignas(128) plain { int n; };
        int main() {
            base* p = new aligned;
            if (sign != 64) return 1;
            delete p;
            if (sign) return 2;
            plain* q = new plain;
            if (sign != 128) return 3;
            delete q;
            return sign == 0 ? 42 : 4;
        }
    """)

    accepts("struct A{}; struct alignas(128) B:A{}; static_assert(sizeof(B)==128 && alignof(B)==128);")

    program("""
        import std.meta;
        using namespace std::meta;
        struct item { item(int); ~item(); int field; };
        consteval bool special() {
            bool found = false;
            template for (constexpr auto x : std::define_static_array(members_of(^^item))) {
                if (is_constructor(x)) found = true;
                if (is_destructor(x) && is_special_member_function(x)) return found;
            }
            return false;
        }
        static_assert(special());
        int main() {
            int n = 0;
            template for (constexpr auto x : members_of(^^item)) {
                if constexpr (is_constructor(x)) n += 20;
                if (is_destructor(x)) n += 21;
            }
            template for (constexpr int k : {1}) n += k;
            return n;
        }
    """)
    rejects("import std.meta; int main(){template for(constexpr auto x : 17) {}}")

    program("""
        import std.meta;
        using namespace std::meta;
        constexpr auto r = reflect_constant(40);
        static_assert(is_value(r) && !is_type(r) && type_of(r) == ^^int);
        static_assert(r == reflect_constant(20 + 20) && r != reflect_constant(40u));
        static_assert(extract<int>(r) == 40 && [:r:] == 40);
        static_assert(extract<double>(reflect_constant(1.25)) == 1.25);
        int main(){ return [:r:] + extract<int>(reflect_constant<int>(2u)); }
    """)
    rejects("import std.meta; using namespace std::meta; static_assert(extract<int>(^^int));")
    rejects("import std.meta; using namespace std::meta; static_assert(extract<int>(reflect_constant(1u)));")

    accepts("""
        import std.meta;
        using namespace std::meta;
        template<class T, class U=T> struct pair {};
        template<class... Ts> struct list {};
        template<int value> struct tag {};
        static_assert(substitute(^^pair, {^^int}) == ^^pair<int,int>);
        static_assert(can_substitute(^^pair, {^^double, ^^int}));
        static_assert(!can_substitute(^^pair, {}));
        static_assert(!can_substitute(^^pair, {reflect_constant(1)}));
        static_assert(substitute(^^list, template_arguments_of(^^pair<int, bool>)) == ^^list<int, bool>);
        static_assert(substitute(^^tag, {reflect_constant(42)}) == ^^tag<42>);
    """)
    rejects("import std.meta; template<class T> struct box {}; "
            "constexpr auto bad=std::meta::substitute(^^box, {});")

    program("""
        import std.meta;
        using namespace std::meta;
        template<auto f> consteval int apply(int x) { return [:f:](x); }
        template<auto v> struct tag {};
        template<auto... vs> constexpr int sum() { return (vs + ...); }
        constexpr int twice(int n){ return n+n; }
        static_assert(apply<^^twice>(21) == 42);
        static_assert(^^tag<1> != ^^tag<1u>);
        static_assert(template_arguments_of(^^tag<7>)[0] == reflect_constant(7));
        static_assert(substitute(^^tag, {reflect_constant(8u)}) == ^^tag<8u>);
        static_assert(sum<8,4,9>() == 21);
        int main(){ return sum<20, 22>(); }
    """)

    program("""
        import std.meta;
        using namespace std::meta;
        struct zebra { int number; };
        constexpr const char* s = std::define_static_string("he" "llo");
        constexpr auto field = identifier_of(^^zebra::number);
        constexpr auto p = std::define_static_object(81);
        static_assert(s[1]=='e' && s[5]==0 && *p==81);
        static_assert(identifier_of(^^zebra)=="zebra" && field=="number");
        int main() {
            if (s[4] != 'o' || field[2] != 'm') return 1;
            return *p - 39;
        }
    """)
    rejects('import std.meta; constexpr auto s=std::define_static_string("a"); static_assert(s[2]);')
    rejects("import std.meta; static_assert(std::define_static_object(42)[1]);")

    program("""
        import std.meta;
        constexpr auto p = std::define_static_object(^^int);
        static_assert(*p == ^^int);
        constexpr auto name = std::define_static_string("alpha");
        const char* saved = name;
        int main() { return *p == ^^int && saved == name && saved[4] == 'a' ? 42 : 0; }
    """)

    program("""
        import std.meta;
        constexpr auto a = std::define_static_array(std::initializer_list<int>{-4, 3 * 7, 2, });
        static_assert(a[0] == -4 && a[2] == 2);
        int main() { int i=1; return a[i]*a[i+1]; }
    """)
    rejects("import std.meta; constexpr auto a=std::define_static_array(std::initializer_list<int>{}); "
            "static_assert(a[0]);")

    program("""
        import std.meta;
        using namespace std::meta;
        struct [[=37]] [[=2+3]] tagged { [[=true]] int x; };
        static_assert(annotations_of(^^tagged).size() == 2);
        static_assert(is_annotation(annotations_of(^^tagged::x)[0]));
        static_assert(extract<bool>(annotations_of(^^tagged::x)[0]));
        int main(){ return extract<int>(annotations_of(^^tagged)[0]) +
                           extract<int>(annotations_of(^^tagged)[1]); }
    """)
    rejects("import std.meta; int n; struct [[=n]] A {};")

    program("""
        import std.meta;
        using namespace std::meta;
        struct point;
        consteval {
            auto a = data_member_spec(^^int, {.name="x"});
            define_aggregate(^^point, {a, data_member_spec(^^int, {.name="y"})});
        }
        static_assert(point{6,9}.y == 9);
        static_assert(nonstatic_data_members_of(^^point).size() == 2);
        struct row;
        consteval { define_aggregate(^^row, { data_member_spec(^^int, {.name="n", .alignment=16}) }); }
        static_assert(alignof(row)==16 && sizeof(row)==16);
        int main(){ point p{3,7}; p.x *= 2; return p.x * p.y; }
    """)
    rejects('import std.meta; using namespace std::meta; struct t; consteval { '
            'auto d=data_member_spec(^^int,{.name="x"}); define_aggregate(^^t,{d,d}); }')
    rejects("import std.meta; struct t {}; consteval { std::meta::define_aggregate(^^t,{}); }")

    accepts("""
        import std.meta;
        using namespace std::meta;
        struct packed_values { unsigned x:3; int y:5; unsigned z:10; };
        static_assert(sizeof(packed_values) == 4 && is_bit_field(^^packed_values::x));
        static_assert(bit_size_of(^^packed_values::y) == 5);
        static_assert(offset_of(^^packed_values::z).total_bits() == 8);
        static_assert(packed_values{3,-5,100}.y == -5 && packed_values{3,-5,100}.z == 100);
        struct more { unsigned x:13; unsigned :0; unsigned y:4; };
        static_assert(sizeof(more)==8 && offset_of(^^more::y).bytes==4);
    """)
    rejects("struct x { float n:3; };")
    rejects("struct x { int n:0; };")
    rejects("struct x { int n:3; }; int main(){x v; auto p = &v.n;}")
    rejects("struct x { int n:3; }; int main(){auto p = &x::n;}")

    program("""
        struct bits { unsigned low:3; int mid:5; unsigned high:7; char tail; };
        static_assert(sizeof(bits)==4);
        constexpr bits start{6,-9,70,12};
        static_assert(start.mid==-9 && start.high==70);
        bits values{7,-11,75,4};
        int main() {
            bits v{3,-3,65,12};
            if (v.low++!=3 || v.low!=4 || v.mid!=-3 || v.high!=65) return 1;
            v.mid -= 4;
            if (v.mid!=-7 || v.high!=65 || ++v.low!=5) return 2;
            if ((v.high=130)!=2 || v.tail!=12 || v.low!=5 || v.mid!=-7) return 3;
            if (values.low!=7 || values.mid!=-11 || values.high!=75 || values.tail!=4) return 4;
            return 42;
        }
    """)
    program("""
        import std.meta;
        using namespace std::meta;
        struct fields;
        consteval { define_aggregate(^^fields, {data_member_spec(^^int, {.name="x", .width=4}),
                                                data_member_spec(^^unsigned, {.name="n", .width=5})}); }
        struct packed { unsigned a:3; int b:4; packed(int n):a(6),b(n){} };
        int main(){ fields p{-3,18}; packed q(-7); p.x = {-2}; return p.n - p.x + q.a - q.b + 9; }
    """)
    rejects("struct x{int n:3;}; auto p=&x::n;")

    accepts("""template<class T> concept small=sizeof(T)<=2;
               template<class T> concept tiny=small<T> && sizeof(T)==1;
               constexpr int f(small auto){return 1;} constexpr int f(tiny auto){return 2;}
               static_assert(f('s')==2);""")
    program('extern int x; int x=42; int main(){return x;}', status=42)
    rejects('int f(){return 1;} int f(){return 2;}')
    rejects('int f(); long f();')
    rejects('extern "unknown" int f();')

    program("""template<class T> T twice(T x){return x+x;}
               template int twice<int>(int); int main(){return twice(21);}""", status=42)
    accepts('template<class T> struct Box{T x;}; template struct Box<int>;')
    rejects('template<class T> T f(T); template int f<int>(int);')
    rejects('template<class T> T f(T x){return x;} template long f<int>(int);')
    rejects('template<class T> T f(T x){return x;} template int f<int>(long);')
    rejects('template<class T> T f(T x){return x;} template int f(int); template int f(int);')

    program('struct X{friend int read(X,int n){return n;}}; int main(){return read(X{},42);}', status=42)
    accepts('struct X{friend constexpr int read(X){return 42;}}; static_assert(read(X{})==42);')
    rejects('struct X{int f(X);}; int main(){return f(X{});}')
    rejects('struct X{static int f(X);}; int main(){return f(X{});}')
    rejects('struct X{friend int f(int){return 1;}}; int main(){return f(0);}')

    program("""import std.traits;
               static_assert(std::is_same_v<std::size_t,decltype(sizeof(1))>);
               int main(){std::uint32_t n=42; return n;}""", status=42)
    program("""import std.collections.sequence;
               int main(){std::array<int,2> a{20,22}; return a[0]+a[1];}""", status=42)

    # Language policy applies to both profiles, even when the SDK is available.
    for revision in (26, 29):
        for directive in ('#include <cstddef>', '# include <array>', '#include "local.hpp"',
                          '#define X 42', '#if 1\n#endif', '#pragma once', '#line 80',
                          '%:include <cstddef>', 'module;\n#include <cstddef>\nexport module m;'):
            error = execute(folder, driver, sdk, f'--std={revision}', '--check', '-e', directive, status=1)
            assert b'preprocessor directives are not part of Luna' in error.stderr, error.stderr
        rejects('import <type_traits>;', revision=revision)
        rejects('import "local.hpp";', revision=revision)
        rejects('int va\\\nlue=42;', revision=revision)
        rejects('static_assert("a\\\nb"[1]==98);', revision=revision)
        accepts('static_assert(R"(a\\\nb)"[1]==92);', revision=revision)
        accepts("""// #include <cstddef>
            /* #if X */
            static_assert("#define"[0]=='#');""", revision=revision)
    program("int main(){ // comment\\\n return 42; }")

    accepts('struct X{}; int f(const X&){return 1;} int f(X&){return 2;}')
    accepts('int f(const int*){return 1;} int f(int*){return 2;}')
    rejects('int f(const int){return 1;} int f(int){return 2;}')

    program("""int select(int&){return 1;} int select(int const&){return 4;}
               int select(int*){return 8;} int select(int const*){return 16;}
               int main(){int x=0; const int y=0;
                 return select(x)*2+select(y)+select(&x)+select(&y)+3*select(42);}""")
    rejects('int f(int&); int main(){const int x=42; return f(x);}')
    rejects('int f(int*); int main(){const int x=42; return f(&x);}')
    rejects('int f(int&); int main(){return f(42);}')

    program("""import std.slice;
               int main(){return luna::text("Native").size()*7;}""")
    program("""template<class T> int read(T& n){return n;}
               int main(){const int x=42; return read(x);}""")

    program("""import std.utility;
               int f(int&){return 1;} int f(int const&){return 42;}
               template<class T> int call(T&& n){return f(std::forward<T>(n));}
               int main(){int const x=42; return call(x);}""")

    rejects('template<class T> void dec(T& n){--n;} int main(){const int x=42;dec(x);return x;}')
    rejects('int f(){const int x=0; x=1; return x;}')
    rejects('int f(){const int x=0; int* p=&x; return *p;}')
    rejects('void change(const int* p){*p=42;}')
    rejects('void change(int const* p, int* q){q=p;}')
    rejects('int f(){bool b=false; return ++b;}')
    rejects('int f(){return ++42;}')
    program("""struct Box{mutable int x=41; int read() const{++x;return x;}};
               int main(){const Box a{};return a.read();}""")

    program("""struct View{int const* data;};
               void copy(int const src[1],int dest[1]){dest[0]=src[0];}
               int main(){const int x=42; View view{&x};int out[1];copy(view.data,out);return out[0];}""")
    rejects('int f(){const int a[]={3,2};a[1]=42;return a[1];}')
    rejects('void change(int const p[4]){p[0]=42;}')
    rejects('struct S{int n=1;void set() const{n=42;}};int f(){const S s;s.set();return s.n;}')

    for size in (0, 1, 48, 64, 127, 256):
        numbers = ','.join(map(str, range(size)))
        accepts('template<int... values> constexpr int count=sizeof...(values);'
                f'static_assert(count<{numbers}> == {size});'
                'static_assert(count<1,2,3> == 3);'
                f'static_assert(count<{numbers}> == {size});')
    many = ','.join('int' for _ in range(256))
    accepts('template<class... T> struct List{};'
            'template<class T> constexpr int length=0;'
            'template<class... T> constexpr int length<List<T...>> = sizeof...(T);'
            f'static_assert(length<List<{many}>> == 256);')
    rejects('template<int... I> constexpr int n=sizeof...(I);'
            f'static_assert(n<{",".join(map(str, range(512)))}> != 0);')

    rejects('auto a=1,b=1.0;')
    rejects('auto value;')
    rejects('int n=0b102;')
    rejects('int n=0o128;')
    rejects('const int n=1; int* p=&n;')
    rejects('int* p=1;')
    rejects('int get(); constinit int n=get();')
    rejects('auto n=0x1.2;')
    rejects('auto n=1e+;')
    rejects("char c='';")
    rejects('struct X{X()=delete;}; X value;')
    program('auto a=20,b=22; int main(){return a+b;}')

    program('int main(){int x=20; auto f=[x,y=22](){return x+y;}; return f();}')
    program('int main(){int n=1; auto f=[&y=n]{y=42;}; f(); return n;}')
    program('int main(){auto f=[n=41]()mutable{return ++n;};return f();}')
    program('int main(){int _=1; int _=2;return 42;}')
    accepts('auto f=[_=1,_=2](){return 42;};')
    rejects('int f(int n){return []{return n;}();}')
    rejects('void f(int n){auto g=[n]{return ++n;};}')
    rejects('void f(int n){auto g=[n,n]{return n;};}')

    accepts('inline void (*const Ignore)(int)=reinterpret_cast<void (*)(int)>(1ull);')
    rejects('void f(); void (*p)() noexcept=f;')
    program('auto f=[x=42]{return x;}; int main(){return f();}')
    rejects('int f(){int _=1; int _=2; return _;}')

    rejects('char word[2]="ab";')
    program('char word[3]="ab";int main(){return word[2]+42;}')

    program(r'int main(){int \u00E9=19;int счёт=23;return é+счёт;}')
    accepts(r"static_assert(U'\N{NBSP}' == U'\u00A0');")
    accepts(r"static_assert(U'\N{GREEK SMALL LETTER PI}' == U'π');")
    accepts(r"static_assert(U'\N{CJK UNIFIED IDEOGRAPH-4E00}' == U'一');")
    accepts('constexpr int ∇f=7, ∂x=9; static_assert(∇f+∂x==16);')
    rejects(r'int e\u0301=42;')
    rejects(r'int \uD800=42;')
    rejects(r"static_assert(U'\N{UNKNOWN CODE POINT}');")

    accepts("constexpr char8_t c=u8'x'; static_assert(c==120);")
    rejects("constexpr char8_t c=u8'Ω';")
    accepts(r"static_assert(u'\x{03A9}'==u'Ω' && U'\N{SNOWMAN}'==U'☃');")
    rejects('auto x=u"x" U"y";')
    accepts('static_assert(sizeof(u"α" u"β")==6 && sizeof(U"🌙")==8 && sizeof(u8"é")==3);')
    program(r'''char16_t wide[]=u"A🌙";
               int main(){char32_t v[3]=U"Ω" U"𝄞";
                   return wide[0]==65 && wide[1]==0xd83c && wide[2]==0xdf19 &&
                       wide[3]==0 && v[0]==0x3a9 && v[1]==0x1d11e && v[2]==0 ? 42 : 1;}''')
    program(r'''int main(){char16_t a[]=uR"(\n)"; auto p=u8"\u00e9";
               return a[0]==92 && a[1]=='n' && p[0]==195 && p[1]==169 ? 42 : 1;}''')

    program('using P = const int*; P get(P p){return p;} int main(){const int n=42; P p=get(&n);return *p;}')
    rejects('static_assert(true, u8"text");')
    rejects(r'static_assert(true, "\x41");')
    accepts('static_assert(true, "a" "b");')

    message = """struct Message {
        int n;
        constexpr int size() const {return n;}
        constexpr const char* data() const {return "wrong size";}
    }; """
    accepts(message + 'static_assert(Message{4}.size()==4,Message{10});')
    error = execute(folder, driver, '--std=29', '--check', '-e',
                    message + 'static_assert(false, Message{5});', status=1)
    assert b'static assertion failed (wrong)' in error.stderr, error.stderr
    for revision in (26, 29):
        error = execute(folder, driver, f'--std={revision}', '--check', '-e',
                        'int x;\nstatic_assert(false, "layout mismatch");\nint y;', status=1)
        assert b':2:1 static_assert(' in error.stderr and b'layout mismatch' in error.stderr, error.stderr
    rejects(message + 'static_assert(true,Message{512});')
    rejects('struct M{}; static_assert(true,M{});')

    deleted = 'void f(long); void f(int)=delete("use " "long");'
    accepts(deleted + ' void g(){f(1L);}')
    error = execute(folder, driver, '--std=26', '--check', '-e',
                    deleted + ' void g(){f(1);}', status=1)
    assert b'use of deleted function (use long)' in error.stderr, error.stderr
    rejects('void f(int)=delete; void f(long); void g(){f(1);}')
    rejects('constexpr int f(int)=delete; constexpr int f(long){return 1;} static_assert(f(1));')
    rejects('void f()=delete(123);')

    virtual = 'struct Base{virtual Base* copy() const noexcept;}; '
    accepts(virtual + 'struct D:Base{D* copy() const noexcept(true) final override;};')
    rejects(virtual + 'struct D:Base{D* copy() const override;};')
    rejects(virtual + 'struct D:Base{D* copy() noexcept override;};')
    rejects(virtual + 'struct D:Base{int* copy() const noexcept override;};')
    rejects('struct B{virtual void f() final;}; struct D:B{void f();};')
    rejects('struct A{static int f() const;};')
    rejects('struct A{void f() final;};')

    program("int f(int,int=2); int f(int=40,int); int f(int a,int b){return a+b;} int main(){return f();}")
    rejects('void f(int=1,int);')
    rejects('void f(int=1); void f(int=1);')
    rejects('void f() noexcept; void f();')
    rejects('double f(int); int f(int);')
    rejects('int f(int x, int x);')
    rejects('void f(void x);')

    program("""int f(){return 1;}
        static_assert(sizeof(&f)==8 && sizeof(int[3])==12);
        int main(){int a[]={1,2,3}; return sizeof(a)+sizeof(&f)+sizeof(int[5])+2;}""")
    for invalid in ('using t=int&; t a[3];', 'using t=int&; using p=t*;', 'using t=void&;',
                    'int a[0];', 'auto n=sizeof(void);', 'class A; auto n=alignof(A);',
                    'int f(); auto n=sizeof(f);', 'int f(); static_assert(sizeof(f));'):
        rejects(invalid)

    accepts('struct A{int d; A operator-(); A operator++(int); ~A();}; A operator+(A,int);')
    rejects('struct A{int x; double x;};')
    rejects('struct A{}; A operator+(A,A,A);')
    rejects('int operator+(int,int);')
    rejects('struct X{X operator++(long);};')

    pair = 'struct Pair{int x,y;}; '
    program(pair + 'int main(){Pair p{.y=40}; Pair a[2]={1,2,3,4}; return p.y+a[0].y;}')
    for clauses in ('.y=1,.x=2', '.x=1,.x=2', '1,2,3', '.x=1,2', '1,.y=2', '.z=1'):
        rejects(pair + 'Pair p{' + clauses + '};')
    for bad in ('int x{2.5};', 'unsigned x{-1};', 'int n; bool b{&n};',
                'void f(double n){float x{n};}', 'int a[2]={1,2,3};'):
        rejects(bad)
    accepts('float a{1.5}; unsigned b{1}; unsigned char c{255};')

    accepts('float x{0.1};')
    rejects('float x{1.0e100};')

    derived = 'struct A{int x;}; struct B:A{int y;}; '
    accepts(derived + 'constexpr B b{.x=3,.y=9}; static_assert(b.x+b.y==12);')
    program(derived + """constexpr B c{{5},.y=9};
        static_assert(c.x==5 && c.y==9);
        int main(){B v{.x=11,.y=17}; return c.x+c.y+v.x+v.y;}""")
    program(derived + 'constexpr B c{.x=40,.y=2}; int main(){return c.x+c.y;}')
    rejects(derived + 'B b{.y=1,.x=2};')
    rejects(derived + 'B b{.x=1,.y=2};', revision=26)
    rejects('union U{int x;double y;};constexpr U u{1};constexpr auto n=u.y;')

    rejects(derived + 'constexpr B b{.x=1,.x=2};')

    anon = 'struct S{int x;union{int n;char c;};}; '
    program(anon + """constexpr S a{.x=3,.n=10};static_assert(a.n==10);
        int main(){ S v{.x=9,.c=20}; return a.x+a.n+v.x+v.c; }""")
    rejects(anon + 'constexpr S a{.n=1}; constexpr int n=a.c;')

    accepts('void f(){} void g(){return f();} auto h(bool b){if(b)return 1;return 2;}')
    rejects('void f(){return 1;}')
    rejects('auto f(bool b){if(b)return 1;return 0.0;}')
    rejects('const double& f(const int& i){return i;}')
    accepts('const int& f(const int& i){return i;}')

    program("""constexpr int f(int n){ contract_assert(n>0); return n+1; }
        static_assert(f(41)==42); int main(){return f(41);}""")
    program('int main(){contract_assert(false);return 42;}', status=-SIGILL)
    rejects('constexpr int f(){contract_assert(false); return 1;} static_assert(f());')
    rejects('struct X{};void f(X x) pre(x);')
    rejects('void f(int x) pre(++x>1);')
    rejects('void f(int x) pre(++[:^^x:]>0);')
    accepts('void f(int x) pre([:^^x:]>0);')
    rejects('int f(int a) post(r: r > unknown);')

    program("""unsigned long long f(unsigned long long a, unsigned long long b)
        pre(a>b){return a+b;}
        int main(){return f(1,2);}""", status=-SIGILL)

    accepts("enum A{a}; int b=a+2; enum class C{x}; bool eq=C::x==C::x;")
    rejects("enum A{a}; enum B{b}; int n=a+b;")
    rejects("enum A{a}; auto x=a+0.5;")
    rejects("enum class C{x}; int n=C::x;")
    rejects("enum E:unsigned{x=-1};")
    rejects("enum E:unsigned char{x=255,y};")
    rejects("int a[2],b[2]; bool same=a==b;")
    rejects("void f(void* p){++p;}")

    accepts("enum class Bits:unsigned{r=1,w=2,rw=r|w};")

    accepts("""static_assert(!(false && (1/0)));
        static_assert(true || (1/0));
        static_assert(false && 1/0 || 2==2);
        template<class T> concept Small=sizeof(T)==1 || T::flag;
        static_assert(Small<char>);
        constexpr int test(){int n=0;return (++n,++n,n*5);}
        static_assert(test()==10);""")
    accepts("""struct X {constexpr explicit operator bool()const{return true;}};
        static_assert(X{} && true);""")
    accepts('static_assert(0xffffffffu+1u==0);')
    rejects('constexpr int a=2147483647+1;')
    rejects('constexpr int a=50000*50000;')
    rejects('constexpr int a=1<<32;')
    rejects('static_assert(true || );')

    accepts("""struct B{int n; constexpr explicit operator bool()const{return n==42;}};
        static_assert(B{42}); static_assert(!B{2} && B{42});""")
    rejects("struct X{};static_assert(X{});")

    program("""int a[]{19,20}; auto [x [[maybe_unused]], y]=a;
        auto& [one,two]=a;
        int main(){x+=3; one++; return a[0]+x;}""")
    program("""struct S{int a,b;}; S s{11,20};
        auto [u,v]=s; auto& [p,q]=s;
        int main(){p=30;v++; return s.a+u+(v-q);}""")
    rejects('int a[2]{}; auto [x]=a;')
    rejects('int a[2]{}; const auto& [x,y]=a; void f(){++x;}')

    accepts('[[sample::annotation]]; [[maybe_unused]] int x;')
    rejects('[[maybe_unused(1)]] int x;')
    program('int main(){int x=42; [[assume(++x>0)]]; return x;}')
    rejects('void f(){[[assume(missing)]];}')

    program("""constexpr int n=42;constexpr auto& r=n;constexpr auto p=&r;
        static_assert(&n==p && p-&n==0 && *p==42);
        int main(){return p==&n ? *p : 1;}""")
    accepts("""constexpr int read(int *p){return *p;}
        constexpr int f(){int n=42;void* p=&n;return read(static_cast<int*>(p));}
        static_assert(f()==42);""")
    rejects('constexpr int x=1,y=2; constexpr auto d=&x-&y;')
    rejects('constexpr auto f(){int x=7;return &x;} constexpr auto p=f();')
    rejects('constexpr bool f(){int i=3;void* p=&i;return static_cast<float*>(p)!=nullptr;}static_assert(f());')

    program("""constexpr int n=42; constexpr const int* p=&n;constexpr auto q=p+1;
        static_assert(*p==42 && q-p==1);
        int main(){return q-p==1?*p:0;}""")

    accepts("""constexpr int sum(){auto a=new int[2]{5,7};a[0]+=30;
        int n=a[0]+a[1];delete[] a;return n;} static_assert(sum()==42);""")
    accepts("""constexpr int f(){int x[3]{20};x[2]=22;return x[0]+x[2];}
        constexpr int g(){auto p=new int; *p=42; int n=*p; delete p; return n;}
        static_assert(f()==g() && f()==42);""")
    for body in ('auto p=new int;return 1;', 'auto p=new int[2];delete p;return 1;',
                 'auto p=new int;delete p;delete p;return 1;',
                 'auto p=new int(2);delete p;return *p;',
                 'auto p=new int;int x=*p;delete p;return x;',
                 'int x[2]{1,2};return x[2];'):
        rejects('constexpr int f(){' + body + '} constexpr int x=f();')

    program("""int test(int n){int* a=new int[n]{40,2};int r=a[0]+a[1];
        if(n>2)r+=a[2]; delete[] a;return r;}
        int main(){return test(2)==42?test(3):1;}""")
    rejects('void f(){auto p=new int[1]{1,2};}')

    program("""struct X{int a,b;}; int main(){
        int n=3;auto p=new X[n]{{11,12},{9,10}};
        int r=p[0].a+p[0].b+p[1].a+p[1].b+p[2].b;delete[] p;return r;
    }""")
    program('int main(){int n=2;auto p=new int[n]{40,2,3};delete[] p;return 1;}', status=-SIGILL)
    program("""constexpr int f(){auto p=new int[2]{40,2};int r=p[0]+p[1];
        delete[] p;return r;}static_assert(f()==42); int main(){return f();}""")

    accepts("""template<class T> concept Tiny=sizeof(T)==1;
        template<class T> constexpr auto size=sizeof(T);
        template<template<class> concept C> constexpr bool test=C<char>;
        template<template<class> auto V> constexpr auto value=V<char>;
        static_assert(test<Tiny> && value<size> == 1);""")
    rejects('template<class T>struct X{};template<template<class> auto V>struct Y{};Y<X> y;')
    rejects('template<class T=int,class U>struct X{};')
    rejects('template<class... T,class U>struct X{};')
    rejects('template<class T=int>struct X;template<class T=int>struct X{};')
    rejects('struct A{template<class T> virtual void f(T);};')

    accepts("""constexpr int f(){
        int a[]={1,2}; auto& [x,y]=a; auto [z,w]=a;
        ++x; ++z; int n=19,m=19; {int n=42; ++n;}
        return a[0]+y+n+m;
    } static_assert(f()==42);""")
    accepts("""constexpr int f(){struct P{int n;}; P a{42}; return a.n;}
        static_assert(f()==42);""")
    rejects('constexpr int f(){int x;return x;} static_assert(f()==0);')

    program("""struct P {int a,b; constexpr explicit operator bool()const{return a!=0;}};
        constexpr int sum(int n){
            int r=0;
            if(int k=n-2;k>0) r+=k;
            if(int k=n-3) r+=k;
            if(auto [x,y]=P{2,5}) r+=x+y;
            while(int v=--n) r+=v;
            return r;
        }
        static_assert(sum(8)==46);
        int main(){return sum(8)-4;}""")

    program("""constexpr int choose(int n){
        switch(int k=n+1; k){
            case 1: ++k; [[fallthrough]];
            case 2: return k;
            case 3: if(n==2) break;
            default: return -1;
        }
        return 40;
    }
    static_assert(choose(0)==2 && choose(3)==-1 && choose(2)==40);
    int main(){return choose(0)+choose(2);}""")
    accepts("""constexpr int f(){
        int n=0;
        for(int i=0;i<6;++i){if(i==3)continue;if(i==5)break;n+=i;}
        while(n<12){++n;if(n==9)break;}
        return n;
    }static_assert(f()==9);""")

    program("""constexpr int read(int x){if(x<0)throw 7;return x;}
        constexpr int recover(int n){
            try{try{return read(n);}catch(...){throw;}}
            catch(double d){return 1;}
            catch(int k){return k*6;}
        }
        static_assert(recover(-1)==42 && recover(2)==2);
        int main(){return recover(-1);}""",revision=26)
    accepts('constexpr int f(){try{throw 21;}catch(const int& n){return 2*n;}} static_assert(f()==42);')
    rejects('constexpr int f(int n){if(n<0) throw n;return n;}static_assert(f(-1));')
    rejects('struct X; void f(){try{}catch(X&){} }')

    program("""constexpr int parse(int n) try {if(n<0)throw -n;return n;}
        catch(int k){return k;} catch(...){return 1;}
        static_assert(parse(-3)==3);int main(){return parse(-42);}""")
    rejects("int f() try {return 1;}")

    program("""constexpr int find(){
        int n=0;
        outer: for(int i=0;i<4;++i){
            for(int j=0;j<10;++j){++n;if(j==2) break outer;}
        }
        scan: for(int k=0;k<4;++k){for(;;){n+=10;continue scan;}}
        return n-1;
    } static_assert(find()==42); int main(){return find();}""")
    accepts('void f(int n){s: switch(n){case 1: break s;}}')
    rejects('void f(int n){s: switch(n){case 1: continue s;}}')
    rejects('void f(){outer:while(false){} for(;;){break outer;}}')
    rejects('void f(){outer:for(;;){break outer;}}',revision=26)

    program("""int count; struct Guard{~Guard(){++count;}};
        int main(){
            out: for(int i=0;i<3;i++){
                Guard x; for(;;){ Guard y; if(i==1)break out; continue out; }
            }
            return count==4?42:count;
        }""")

    program("""consteval int mode(int v){if consteval {return v+1;}else{return 0;}}
        int main(){return mode(40+1);}""")
    rejects('consteval int f(int n){return n;} int g(int n){return f(n);}')
    rejects('consteval int f(){return 42;} constexpr auto p=&f;')
    rejects('constexpr auto t=^^int; auto p=&t;')

    program("""consteval int f(int n){auto p=new int(n);int x=*p;delete p;return x;}
        int main(){constexpr int x=42;return f(x);}""")

    rejects('struct R{const int x;}; void f(R& r,R a){r=a;}')
    accepts('struct R{const int x;}; static_assert(!__is_assignable(R&,R));')
    rejects('struct A{A():A(){} };')
    rejects('struct A{~A(int);};')
    rejects('struct A; void f(A* p){delete p;} struct A{~A();};')
    accepts('struct A{~A();}; void f(A* p){delete p;}')

    program("""template<int N>struct Text{char data[N];};
        template<unsigned long N> consteval auto copy(const char (&s)[N]){
            Text<N-1> r{};for(unsigned i=0;i<N-1;++i) r.data[i]=s[i];return r;
        }
        int main(){constexpr auto text=copy("Luna Moon!");
            return text.data[4]==' ' && text.data[9]=='!' ? 42:0;}""")

    accepts("""template<int N> struct Buffer{char bytes[N];};
        template<unsigned long N>consteval auto buffer(const char (&str)[N]){
            Buffer<N> b{};for(unsigned i=0;i<N;++i)b.bytes[i]=str[i];return b;
        }
        static_assert(buffer("0123456789").bytes[9]=='9');
        static_assert(buffer("xyz").bytes[3]==0);""")

    program(r"""constexpr auto operator""_length(const char*,decltype(sizeof(0)) n){return n;}
        constexpr char text[7]=R"tag(a)"b)tag";
        static_assert(text[1]==')' && text[2]=='"' && text[6]==0);
        static_assert("a\0b"_length==3);
        int main(){return 39+"x\0y"_length;}""")
    rejects('constexpr char t[]="aa"; static_assert(t[3]==0);')

    accepts('using I=int; static_assert(I(7.5)==7 && int(2.5)==2 && double(3)==3.0);')
    program("""struct R{int a[2];}; constexpr R make(){return {{40,2}};}
        static_assert(make().a[1]==2);int main(){auto r=make();return r.a[0]+r.a[1];}""")

    accepts("typedef struct {int i;} Pair; constexpr Pair p{42}; static_assert(p.i==42);")
    accepts("enum class Token:int; Token next(); enum class Token:int{end}; Token next(){return Token::end;}")
    rejects("enum class T:int;enum class T:unsigned{ok};")
    accepts("namespace outer::inline inner {constexpr int k=42;} static_assert(outer::k==42);")
    rejects("namespace a{int x;} namespace b{int x;} using namespace a; using namespace b; int y=x;")

    program("""template<int n> consteval int f(){static_assert(n%2==1);return n+1;}
        int main(){return f<41>();}""")
    rejects('consteval int bad(){static_assert(false,"bad"); return 0;} constexpr int x=bad();')

    program("""consteval int fold(char a,char b){
            auto code=[](char x){return x>='a'? x-'a'+10 : x-'0';};
            return code(a)*4+code(b);
        } int main(){return fold('a','2');}""")
    accepts("""constexpr int f(int v){auto g=[n=v]() mutable{return ++n;};
        int a=g();[&v=v,&g]{v+=g();}();return a+v;} static_assert(f(1)==6);""")
    accepts("""constexpr int f(int n){[&]{n+=7;}();return [=]{return n*3;}();}
        static_assert(f(3)==30);""")
    accepts("""constexpr int f(){int i=0;return [a=++i,b=++i]{return 10*a+b;}();}
        static_assert(f()==12);""")
    rejects("constexpr int f(){int n=0;return [n]{return ++n;}();}static_assert(f()==1);")

    members = "struct A{static constexpr int base=42; static int x; int y;}; "
    for definition in ("int A::x=42;", "int A::x=base;", "int A::x{42};"):
        program(members + definition + " int main(){return A::x;}")
    for invalid in ("double A::x=42;", "int A::x=42; int A::x=1;", "int A::y=42;"):
        rejects(members + invalid)

    program("""struct Result{static constexpr int size=4; char data[4];};
        consteval Result fill(const char(&text)[5]){
            Result out; auto read=[](char x){return x-'0';};
            for(int i=0;i<out.size;++i) out.data[i]=read(text[i]);
            return out;
        }
        int main(){auto r=fill("1432"); return 10*r.data[1]+r.data[3];}""")
    accepts("""struct A{int x=39;};struct B{A a; int b[2]{1,2};};
        constexpr int f(){B obj;return obj.a.x+obj.b[0]+obj.b[1];} static_assert(f()==42);""")
    rejects("struct A{int a[2];};constexpr int bad(){A x;return x.a[1];}static_assert(bad()==0);")

    rejects("int** p=nullptr; const int** q=p;")
    rejects("void f(int** p){const int** q; q=p;}")
    rejects("void f(const int** p){int** q=p;}")
    rejects("void f(int*** p){const int* const** q=p;}")
    accepts("int** p=nullptr; const int* const* q=p;")
    accepts("void f(int*** p){const int* const* const* q=p;}")

    rejects("struct A{};class B:A{};void test(B* b){A* a=b;}")
    accepts("struct A{};class B:A{A* get(){return this;}};")
    accepts("struct A{};struct B:protected A{};struct C:B{A* get(){return this;}};")
    rejects("struct A{int n;};struct B:A{};struct C:A{};struct D:B,C{};int f(D d){return d.n;}")
    program("""struct A{int n;};struct B:A{};struct C:A{};struct D:B,C{};
        int main(){D d;d.B::n=40;d.C::n=2;return d.B::n+d.C::n;}""")

    rejects("int concept=0;")
    rejects("int f(int class){return 0;}")
    rejects("struct int{};")
    rejects("int f(){int for=0; return 1;}")
    accepts("int concept1=0; int final=0; int override=1;")

    accepts("template<const char* p> struct S{};inline constexpr char name[]=\"ok\"; S<name> a;")
    rejects("template<const char* p> struct S{}; S<\"ok\"> a;")
    rejects("struct X{mutable int n;};template<X x> struct A{};")
    rejects("template<class T,int T> struct A{};")
    rejects("namespace N{enum class E{v};using E::v;} constexpr auto r=^^N::v;")
    accepts("namespace N{enum class E{v};using E::v;} constexpr auto r=^^N::E::v;")

    accepts("""template<class T> struct A{static constexpr int k=0;};
        template<class T>struct A<T*>{static constexpr int k=1;};
        template<class T>struct A<const T*>{static constexpr int k=2;};
        static_assert(A<const int*>::k==2 && A<int*>::k==1 && A<int>::k==0);""")

    rejects("template<class T> struct A;template<class T>struct A<T>{};")
    rejects("template<class T> struct A{}; A<int> x; template<>struct A<int>{};")
    accepts("template<class T> struct A{}; A<long> x; template<>struct A<int>{};")
    accepts("template<class T> struct A{}; A<int>* p; template<>struct A<int>{};")
    rejects("template<class T> struct A{int T;};")
    rejects("template<class... T>struct S{using U=T;};")
    accepts("template<class... T>struct S{static constexpr int n=sizeof...(T);};")

    program("const int& x=40+2; const int& y=x;int main(){return &x==&y?y:1;}")
    rejects("int& r=42;")
    rejects("const int x=1; int& y=x;")
    accepts("constexpr const int& x=42;static_assert(x==42);")

    rejects("void f(long);void f(double);void g(){f(1);}")
    rejects("int f(double){return 0;}int f(long){return 1;}int main(){return f(1);}")
    program("""int f(int){return 42;}int f(double){return 0;}
        int main(){short x=0;return f(x);}""")

    rejects("""struct Pool{};struct S{S();void* operator new(decltype(sizeof(0)),Pool&);
        void operator delete(void*,Pool&)=delete;};void f(Pool& p){new(p) S;}""")
    program("""struct Pool{int space;int freed;};int calls;
        Pool& next(Pool& p){++calls;return p;}
        struct S{int n;
            void* operator new(decltype(sizeof(0)),Pool& p){return &p.space;}
            void operator delete(void* ptr,Pool& p){if(ptr==&p.space)++p.freed;}
            S(int k):n(k){if(k<0)throw 1;}
        };
        int main(){Pool p{};S* x=new(next(p)) S(40);int n=x->n;
            try{new(next(p)) S(-2);}catch(int e){return calls==2?n+p.freed+e:0;}return 0;}""")
    program("""int storage;int calls;
        struct S{int n;void* operator new(decltype(sizeof(0))){return &storage;}
            void operator delete(void*){++calls;}};
        int main(){S* s=new S{41};delete s;return storage+calls;}""")

    accepts("""constexpr int f(){int n=0;
        for(int a[]={1,2,3}; auto v:a){if(v==2) [[unlikely]] continue; n+=v;}
        if(n) [[likely]] return n; return -1;
        } static_assert(f()==4);""")
    accepts("""constexpr int f(){int a[]={1,2};for(auto& e:a)e+=4;return a[0]+a[1];}
        static_assert(f()==11);""")

    program("""int n;struct Guard{~Guard(){++n;}};int main(){int a[]={40,1,4};
        for(Guard guard{};int v:a){if(v==4)break;n+=v;}return n;}""")

    program("""struct X{int n;};constexpr X a{42},b=a,c=b;
        static_assert(c.n==42);int main(){return b.n;}""")
    program("""struct X{int i,j,k;constexpr int read(this X const& self){return self.k;}};
        static_assert(X{1,2,42}.read()==42);int main(){return X{1,2,42}.read();}""")

    program("""struct Table{constexpr int operator[](int row,int col)const{return row*10+col;}};
        static_assert(Table{}[4,2]==42);int main(){Table t;return t[4,2];}""")
    program("""struct F{int n;constexpr int operator()() & {return ++n;}
            constexpr int operator()() && {return n+2;}};
        constexpr int test(){F f{40};int n=f();return f();}
        static_assert(test()==42 && F{40}()==42);int main(){return test();}""")

    program("""struct X{int i;X& operator++(){++i;return *this;}auto operator++(int)=default;};
        int main(){X x{20};int n=(x++).i;return n+x.i+1;}""")
    program("""struct X{int i;constexpr int operator++(int){return i++;}};
        constexpr int f(){X x{20};int n=x++;return n+x.i+1;}
        static_assert(X{42}++==42 && f()==42);int main(){return f();}""")
    program("""struct X{int i;auto& operator=(const X&)=default;};
        constexpr int f(){X a{},b{42};return &(a=b)==&a?a.i:0;}
        static_assert(f()==42);int main(){return f();}""")

    program("""constexpr int f(bool b){int a=2,c=3;(b?a:c)=40;return a+c;}
        static_assert(f(false)==42);int main(){return f(false);}""")
    accepts("""constexpr int factorial(int n){return n ? n*factorial(n-1) : 1;}
        constexpr int test(){int i=0;int n=false?++i:++i;return i+n;}
        static_assert(factorial(5)==120 && test()==2);
        static_assert((true ? 2 : 3.5)==2.0 && (false ? true ? 7 : 1/0 : 42)==42);""")

    accepts("""template<class T>concept Add=requires(T x){{x+x} noexcept;};
        struct A{A operator+(A);}; struct B{B operator+(B) noexcept;};
        static_assert(Add<int> && !Add<A> && Add<B>);""",26)
    accepts("""struct F{void operator()();};struct G{void operator()()noexcept;};
        template<class T,bool flag> concept Call=requires(T t){{t()} noexcept(flag);};
        template<class T> concept Flag=requires(T t){{t+1} noexcept(T::safe);};
        static_assert(Call<F,false> && !Call<F,true> && Call<G,true> && !Flag<int>);""")
    rejects("template<class T> concept C=requires(T t){{t+t} noexcept(false);};static_assert(C<int>);",26)

    accepts("""template<class T>void f()noexcept(sizeof(T)==1);
        static_assert(noexcept(f<char>()) && !noexcept(f<int>()));""")
    program("""int n;
        int f(int x)noexcept{n+=x;return x;} int g();
        static_assert(noexcept(f(1)) && !noexcept(g()) && noexcept(1/0));
        int main(){return noexcept(f(2))?42+n:0;}""")
    accepts("""struct A{int call()noexcept;int bad();};A a;
        static_assert(noexcept(a.call()) && !noexcept(a.bad()));""")

    program("""template<class T>struct Box{T n;};Box(int)->Box<long>;
        static_assert(sizeof(Box{42}.n)==sizeof(long));
        int main(){Box b{42};return sizeof(b.n)==sizeof(long)?b.n:0;}""")
    program("""template<class T>struct Box{T n;};
        template<template<class>class C>constexpr auto make(){return C{42};}
        static_assert(make<Box>().n==42);int main(){Box b{42};return b.n;}""")
    accepts("""template<class T=int,int N=3>struct S{T data[N];};
        static_assert(sizeof(S<>{}.data)==3*sizeof(int));""")

    program("""int arr[7];int (&items())[7]{return arr;}
        static_assert(sizeof(items())==sizeof(int)*7);
        int main(){items()[1]=42;return arr[1];}""")
    accepts("int f(int);double f(double);static_assert(sizeof(f(0))==sizeof(int));")

    rejects("int a[5]; int (&items())[7]{return a;}")

    program("""constexpr int f(long){return 42;}
        template<class T>constexpr int g(T t){return f(t);}
        constexpr int f(int){return 0;}
        static_assert(g(3)==42);int main(){return g(3);}""")
    program("""template<int N>struct X{friend constexpr int get(X){return N;}};
        static_assert(get(X<42>{})==42);int main(){return get(X<42>{});}""")
    accepts("""template<class T>constexpr int tag(T){return 0;}
        template<class T>constexpr int tag(T*){return 1;}
        static_assert(tag((int*)nullptr)==1);""")

    accepts("""template<class T>auto pick(int)->typename T::result;
        template<class T>char pick(...); struct X{using result=long;};
        static_assert(sizeof(pick<int>(0))==sizeof(char));
        static_assert(sizeof(pick<X>(0))==sizeof(long));""")
    accepts("""template<class T>auto f(T v)->decltype(v.data());char f(...);
        struct X{int data();};static_assert(sizeof(f(0))==1 && sizeof(f(X{}))==sizeof(int));""")

    program("""template<class T>auto f(T v)->decltype(v.data()){return v.data();}
        int f(...){return 2;} struct X{int data(){return 40;}};
        int main(){return f(1)+f(X{});}""")
    program("""template<class T>auto pick(int)->typename T::result{return 40;}
        template<class T>int pick(...){return 2;} struct X{using result=int;};
        int main(){return pick<int>(1)+pick<X>(0);}""")

    indexed = """template<class T>struct A{static constexpr int i=1;};
        template<class T>struct B{static constexpr int i=2;};
        template<template<class>class... Ts>using Second=Ts...[1]<int>;"""
    accepts(indexed + "static_assert(Second<A,B>::i==2);")
    rejects(indexed + "static_assert(Second<A>::i==1);")
    rejects(indexed + "static_assert(Second<A,B>::i==2);",26)

    program("""struct Pair{int n;short k;};
        constexpr int f(){int r=0;template for(auto v:Pair{40,2})r+=v;return r;}
        static_assert(f()==42);int main(){return f();}""",revision=26)
    program("""struct Pair{int n;short k;};
        constexpr int f(){Pair p{39,1};template for(auto& v:p){++v;}return p.n+p.k;}
        static_assert(f()==42);int main(){return f();}""")

    accepts("""constexpr int f(){int n=0;template for(auto v:{1,2,3,4}){
        if(v==1)continue;if(v==3)break;n+=v;}return n;}static_assert(f()==2);""")

    program("""constexpr int(*add)(int)=[](int n){return n+1;};
        static_assert(add(2)==3);int main(){return add(41);}""")
    rejects("constexpr int(*f)(int)=[k=1](int n){return k+n;};")
    program("""constexpr auto fact=[](this auto self,int n)->int{return n?n*self(n-1):1;};
        static_assert(fact(5)==120);int main(){return fact(3)*7;}""")

    program("""constexpr auto add=[k=4]<class t>(t x){return k+x;};
        static_assert(add(3)==7 && add(4L)==8L);int main(){return add(38);}""")
    program("""constexpr auto plus=[]<int n>(){return n+2;};
        static_assert(plus.operator()<4>()==6);int main(){return plus.operator()<40>();}""")
    program("""int main(){int i=2;auto f=[i]<typename T>(T a){return a+i;};
        auto g=[&]<int n>(){i+=n;};g.operator()<3>();return f(35)+i;}""")

    rejects("int main(){auto g=[]<int n>(){return n;};return g();}")
    rejects("int main(){auto g=[]<class t>(t a){return a;};return g(42,2);}")

    program("""template<class... T> constexpr int twice(T... x){
            return [...y=x*2]{return (0+...+y);}();}
        static_assert(twice(1,3)==8 && twice()==0);
        int main(){return twice(2,7L,12);}""")
    program("""template<class... T> constexpr int sum(T... x){
            return [x...]{return (0+...+x);}();}
        static_assert(sum(1,3)==4);int main(){return sum(20,22L);}""")
    program("""template<class... T> int sum(T... x){
            auto f=[&...y=x]{return (0+...+y);};return f();}
        int main(){return sum(1,41L);}""")
    rejects("int main(){auto f=[...a=4]{return 0;};return f();}")

    program("""struct x{int i;};constexpr x operator+(x a,x b){return {a.i+b.i};}
        static_assert((x{3}+x{7}).i==10);int main(){return (x{12}+x{30}).i;}""")
    program("""namespace n{struct a{int v;};constexpr int operator*(int l,a r){return l*r.v;}
        constexpr a operator+(a l,int r){return {l.v+r};}}
        static_assert(6*(n::a{4}+3)==42);int main(){return 6*(n::a{5}+2);}""")
    program("""struct x{int i;constexpr x operator+(int n) const{return {i+n};}};
        static_assert((x{4}+38).i==42);int main(){return (x{20}+22).i;}""")

    program("""struct x{int n;constexpr int f(int k)const{return n*k;}};
        constexpr auto method=&x::f;
        static_assert((x{3}.*&x::f)(4)==12 && (x{4}.*method)(5)==20);
        int main(){return (x{7}.*method)(6);}""")
    rejects("""struct x{constexpr int g(){return 1;}};struct y{};
        static_assert((y{}.*&x::g)()==1);""")

    program("""struct x{int n;};struct p{x v;constexpr const x* operator->()const{return &v;}};
        static_assert(p{{8}}->n==8);int main(){return p{{42}}->n;}""")
    program("""struct x{int n;constexpr int value()const{return n;}};
        constexpr int f(){x obj{42};auto p=&obj;return p->value();}
        static_assert(f()==42);int main(){return f();}""")
    rejects("""struct x{int n;};constexpr int f(){x* p=nullptr;return p->n;}
        static_assert(f()==0);""")

    program("""struct id{int n;constexpr operator int&(){return n;}};
        constexpr int f(){id a{3};int& n=a;n++;return a.n;}
        static_assert(f()==4);int main(){return f()+38;}""")
    program("""struct id{int k,n;constexpr operator int&(){return n;}};
        void inc(int& n){n++;}int main(){id a{20,21};inc(a);return a.k+a.n;}""")
    program("""constexpr int f(){int i=40;int& a=i;a+=2;return i;}
        static_assert(f()==42);int main(){return f();}""")
    rejects("""struct id{int n;explicit operator int&(){return n;}};
        int main(){id a{1};int& i=a;return i;}""")
    rejects("""struct id{int n;constexpr operator int&(){int j=2;return j;}};
        constexpr int f(){id a{1};int& i=a;return i;}static_assert(f()==2);""")

    program("""struct s{int i; s(int n):i(n){} s(int n,int k):s{n+k}{++i;} s():s(20,21){}};
        int main(){s a;return a.i;}""")
    program("""int result=0;struct s{int n;s(int x):n(x){}s():s(42){throw 1;}~s(){result=n;}};
        int main(){try{s x;}catch(int){return result;}return 0;}""")
    rejects("struct s{int x;s(int k):x(k){}s():s(2),x(3){}};")
    rejects("struct s{s(int n):s(){}s():s(2){}};int main(){s a;}")

    program("""struct s{int i;constexpr s(int k):i(k){} constexpr s():s(2){}};
        static_assert(s{}.i==2);int main(){return s{}.i+40;}""")
    program("""struct s{int a;int b=2;constexpr s(int a):a(a){this->a+=b;}
        constexpr s():s{40}{}};constexpr int test(){s x(39);return x.a+1;}
        static_assert(test()==42 && s{}.a==42);int main(){return s{}.a;}""")
    program("""struct v{int a,b,c;constexpr v(int k):a(k),b(a+1),c(a+b){}
        constexpr v():v(20){++c;}};static_assert(v{}.c==42);int main(){return v{}.c;}""")
    rejects("struct x{int a; x(int n):a(n){}};static_assert(x{42}.a==42);")

    program("""struct x{int n=42;constexpr x()=default;};
        static_assert(x{}.n==42);int main(){return x{}.n;}""")
    program("""struct x{int n;constexpr x(int n){this->n=n;}};
        static_assert(x{42}.n==42);int main(){return x{42}.n;}""")
    rejects("struct x{int n;private:constexpr x(int k):n(k){}};static_assert(x{42}.n==42);")
    rejects("struct x{int n;constexpr x(){}};static_assert(x{}.n==0);")

    program("""struct a{int i;constexpr a(int n):i(n){}};
        struct b:a{using a::a;};static_assert(b{5}.i==5);
        int main(){return b{42}.i;}""")
    program("""template<class T> struct a{int n=6;};
        template<class T> struct b:a<T>{constexpr int f(){return this->n;}};
        static_assert(b<int>{}.f()==6);int main(){return b<long>{}.f()*7;}""")
    program("""struct a{int i;constexpr a(int n):i(n){}};
        struct b:a{int j;constexpr b(int n):a(n+1),j(n-1){}constexpr int sum(){return i+j;}};
        static_assert(b{21}.sum()==42);int main(){return b{21}.sum();}""")
    program("""struct a{int x;};struct b:a{int y;};
        constexpr int f(){b v{{40},2};v.x++;return v.x+v.y-1;}
        static_assert(f()==42);int main(){return f();}""")

    program("""struct a{int n;constexpr a(int a,int b):n(a+b){}};
        struct b:a{using a::a;int k=2;};constexpr int f(){b v(15,25);return v.n+v.k;}
        static_assert(f()==42);int main(){return f();}""")

    program("""int n=40;
        int order(){++n;return n==41?4:5;}
        int main(){__atomic_signal_fence(order());__atomic_thread_fence(order());return n;}""")
    rejects("int main(){__atomic_signal_fence(6);}")
    rejects("int main(){__atomic_thread_fence(-1);}")
    rejects("int main(){__atomic_thread_fence(0.5);}")

    program("""int calls=0;int order(int mode){++calls;return mode;}
        int main(){int v=0;__atomic_store_n(&v,36,order(3));int x=__atomic_load_n(&v,order(2));
        int y=37;if(!__atomic_compare_exchange(&v,&x,&y,order(0),order(5),order(0)))return 0;
        return calls+v;}""")
    rejects("int main(){int x=0;return __atomic_load_n(&x,3);}")
    rejects("int main(){int x=0;__atomic_store_n(&x,2,2);}")
    rejects("int main(){int x=0,y=0;return __atomic_compare_exchange_n(&x,&y,1,false,5,4);}")

    # Check unaligned copies, exactly sized tails, assignment results
    # and the transition between scalar moves and a longer byte copy.
    for size in (1, 2, 3, 4, 7, 8, 12, 15, 16, 23, 31, 32, 33, 64):
        program(f"""struct Block {{ char bytes[{size}]; }};
        struct Frame {{ char left; Block block; char right; }};
        int main(){{
            Frame source{{1, {{}}, 2}};
            Frame target{{3, {{}}, 4}};
            for (int i=0;i<{size};++i) source.block.bytes[i]=i+1;
            if (&(target.block=source.block) != &target.block) return 1;
            if (target.left!=3 || target.right!=4) return 2;
            for (int i=0;i<{size};++i) {{
                if (target.block.bytes[i]!=i+1) return 3;
            }}
            return 42;
        }}""")
    program("""int main(){
        char text[30]="abcdef";
        char longText[49]="abcdefghijklmnopqrstuvwxyz0123456789";
        for(int i=6;i<30;++i) if (text[i]) return 1;
        for(int i=36;i<49;++i) if(longText[i]) return 2;
        return text[5]=='f' && longText[35]=='9' ? 42 : 3;
    }""")

    diamond = """
        struct A { int x = 1; };
        struct B : virtual A { int b = 2; };
        struct C : public virtual A { int c = 3; };
        struct D : B, C { int d = 4; };
    """
    for revision in (26, 29):
        program(diamond + """
            constexpr int initial() { D v; return v.x + v.b + v.c + v.d; }
            static_assert(initial() == 10);
            static_assert(!__is_aggregate(D) && !__is_trivially_copyable(D));
            int main() {
                D v[3]; v[1].B::x = 42;
                B* b = &v[1]; C* c = &v[1];
                A* left = b; A* right = c;
                C* empty = nullptr; A* nil = empty;
                if (left != right || nil || v[2].x != 1) return 1;
                C copy = v[1]; v[1].x = 11;
                if (copy.x != 42 || copy.c != 3) return 2;
                *c = copy;
                A slice = v[1];
                D complete = v[1]; v[1].x = 17;
                if (complete.C::x != 42 || slice.x != 42) return 3;
                v[1] = complete;
                return left->x;
            }
        """, revision=revision)
        program("""
            int side_effects;
            struct A { int x; A(int n) : x(n) {} ~A() { ++side_effects; } };
            struct B : virtual A { B() : A(++side_effects) {} };
            struct C : virtual A { C() : A(++side_effects) {} };
            struct D : B, C { D(int n) : A(n) {} D() : D(42) {} };
            int main() {
                { D d; if (side_effects || d.x != 42) return 1; }
                return side_effects == 1 ? 42 : 2;
            }
        """, revision=revision)
        program("""
            struct A { int x; A(int n = 1) : x(n) {} };
            struct B : virtual A { B() : A(5) {} };
            struct C : virtual B { C() : B(), A(42) {} };
            int main() { C v; B* b = &v; B u = v; return b->x == 42 ? u.x : 0; }
        """, revision=revision)
        rejects(diamond + "int main() { A v; B* b = static_cast<B*>(&v); }", revision)
        rejects(diamond + "struct E : D, A {}; int main() { E v; A* a = &v; }", revision)
        rejects(diamond + "struct E : B { virtual int f() { return 0; } };", revision)

    program("""
        int n;
        struct A { A() { n = 1; } ~A() { n += 41; } };
        struct B : virtual A { B() { throw 3; } };
        struct D : B {};
        int main() { try { D d; } catch (int) { return n; } return 1; }
    """)
    program("""
        int n;
        struct A { A() { n = 1; } ~A() { n += 41; } };
        struct B : virtual A { B() {} };
        struct D : B { D() { throw 3; } };
        int main() { try { D d; } catch (int) { return n; } return 1; }
    """)
    program("""
        int seen; int result;
        struct Guard {
            int i;
            Guard() : i(++seen) { if (i == 4) throw 1; }
            ~Guard() { result = result * 10 + i; }
        };
        struct Group { Guard a; Guard values[5]; };
        int main() {
            try { Group g; }
            catch (int) { return seen == 4 && result == 321 ? 42 : 2; }
            return 1;
        }
    """)

    for revision in (26, 29):
        accepts("import std.traits;" + diamond + """
            struct Private : private C {};
            struct Empty {};
            struct Child : Empty {};
            struct Hidden { private: int x; public: int y; };
            struct User { User() {} int z; };
            struct Owns { int z; ~Owns() {} };
            union Union { int i; };
            static_assert(std::is_base_of_v<C, D>);
            static_assert(std::is_base_of_v<const A, Private>);
            static_assert(!std::is_base_of_v<Union, Union>);
            static_assert(std::is_virtual_base_of_v<const A, D>);
            static_assert(std::is_virtual_base_of_v<A, Private>);
            static_assert(!std::is_virtual_base_of_v<C, D>);
            static_assert(!std::is_virtual_base_of_v<D, D>);
            static_assert(!std::is_standard_layout_v<D> && !std::is_aggregate_v<B>);
            static_assert(!std::is_standard_layout_v<Hidden> && !std::is_aggregate_v<Hidden>);
            static_assert(std::is_standard_layout_v<Owns> && !std::is_trivially_copyable_v<Owns>);
            static_assert(!std::is_aggregate_v<User> && std::is_empty_v<Child>);
        """, revision)

    program("""
        import std.text;
        import std.exception;
        struct Missing : std::locale::facet { Missing() = delete; };
        int main() {
            std::locale loc;
            if (!std::has_facet<std::ctype<char>>(loc)) return 1;
            if (!std::has_facet<std::ctype<wchar_t>>(loc)) return 2;
            if (std::has_facet<Missing>(loc)) return 3;
            if (std::use_facet<std::ctype<char>>(loc).toupper('b') != 'B') return 4;
            try { std::use_facet<Missing>(loc); }
            catch (std::bad_cast const&) { return 42; }
            return 5;
        }
    """)

    program("""
        template<class T> struct Identity { using type = T; };
        template<class... Items> struct Pattern { Pattern(const char*) {} };
        template<class... Items> using Format = Pattern<typename Identity<Items>::type...>;
        template<class... Items> int count(Format<Items...>, Items&&... args) {
            return sizeof...(args);
        }
        template<class T, class... Items> struct Store {};
        template<class T> struct View {
            int n;
            template<class... Items> View(Store<T, Items...> const&) : n(sizeof...(Items)) {}
        };
        int size(View<char> v) { return v.n; }
        int main() {
            Store<char, int, double> args;
            Store<char> empty;
            return count("") + count("{} {}", 1, 2) * 20 + size(args) + size(empty);
        }
    """)

    program("""
        template<class T, T... I> struct Sequence {};
        template<int... I> using Indices = Sequence<int, I...>;
        template<int... I> int sum(Indices<I...>) { return (0 + ... + I); }
        int main() { Indices<17, 25> values; return sum(values); }
    """)

    program("""
        template<class... T> constexpr int last(T... values) { return (values, ...); }
        static_assert(last(2, 7, 42) == 42);
        int result;
        int append(int value) { return result = 10 * result + value; }
        template<class... T> void fill(T... v) { (append(v), ...); }
        template<class... T> int finish(T... v) { return (..., append(v)); }
        int main() { fill(); fill(4); return finish(2); }
    """)

    accepts("""
        struct Action { constexpr int operator()(int i) const { return i; } };
        inline constexpr Action action{};
        template<class T> concept Callable = requires(T value) { action(value); };
        struct Invalid {};
        static_assert(Callable<int>);
        static_assert(!Callable<Invalid>);
    """)
    program("""
        namespace family {
            template<class... T> int select() { return sizeof...(T); }
            int select() { return 40; }
        }
        int main() { return family::select<int, long>() + family::select(); }
    """)

    program("""
        template<class T> struct Has { static constexpr bool value = requires { typename T::tag; }; };
        template<class T> struct Traits { static constexpr int n = 0; };
        template<class T> requires Has<T>::value struct Traits<T> { static constexpr int n = 42; };
        template<class T> requires (!Has<T>::value) struct Traits<T> { static constexpr int n = 3; };
        struct X { using tag = int; };
        static_assert(Traits<int>::n == 3);
        int main() { return Traits<X>::n; }
    """)

    program("""
        struct Item { int value; };
        int echo(Item x) {
            static_assert(__is_same(decltype(x), Item));
            static_assert(__is_same(decltype((x)), Item&));
            return x.value;
        }
        int main() { return echo(Item{42}); }
    """)

    program("""
        struct Cursor {
            int n;
            Cursor& operator=(Cursor const&) = default;
            Cursor& operator=(char ch) { n = ch; return *this; }
        };
        int main() { Cursor first{1}; Cursor second{42}; first = second; return first.n; }
    """)

    program("""
        struct Context { using iterator = int*; int n; };
        template<class T> int read(typename T::iterator it, T const& ctx) { return *it + ctx.n; }
        int main() { int n = 19; return read(&n, Context{23}); }
    """)

    program("""
        using Cursor = char const*;
        template<typename Char> int advance(Char const*& p, Char const* end) {
            if (p < end) ++p;
            return sizeof(Char);
        }
        int main() {
            Cursor p = "a*";
            if (advance(p, p + 2) != 1) return 1;
            return *p;
        }
    """)
    rejects("void read(int const*& p) {} int main(){int n; int* p=&n; read(p);}")
    rejects("using Ptr = int const*; void write(int*& p) {} int main(){Ptr p=nullptr; write(p);}")

    program("""
        import std.vocab;
        int main() {
            std::tuple<int, int, int> t(1, 13, 19);
            auto& [a, b, c] = t;
            static_assert(__is_same(decltype(a), int));
            a = 10;
            auto [head, ...tail] = t;
            a = 1;
            return head + (tail + ...);
        }
    """)
    program("""
        import std.text;
        int main() {
            auto result = std::scan<int, char, int>("17+25", "{}{}{}");
            if (!result) return 1;
            auto [a, op, b] = result->values();
            return op == '+' ? a + b : 2;
        }
    """)
    program("""
        import std.utility;
        struct Point {
            int x; int y;
            template<unsigned I> int& get() { if constexpr(I == 0) return y; else return x; }
        };
        namespace std { template<> struct tuple_size<Point> { static constexpr unsigned value=2; }; }
        int main() { Point p{1, 42}; auto& [a, b] = p; return a; }
    """)
    rejects("import std.vocab; int main(){std::tuple<int,int> t(1,2);auto [a]=t;}")
    rejects("import std.vocab; int main(){std::tuple<int,int> t(1,2);const auto& [x,y]=t;x=4;}")

    program("""
        namespace sample {
            template<class T> struct key { T value; };
            template<class T> struct identity { using type = T; };
            template<class T> using fixed = typename identity<T>::type;
            template<class T> bool operator==(key<T> k, fixed<T> value) {
                return k.value == value;
            }
        }
        int main() {
            sample::key<int> k{42};
            return k == 42L && 42 == k && 43 != k && k != 44 ? 42 : 1;
        }
    """, status=42, revision=29)
    program("""
        import std.text;
        int main() {
            std::string_view a = "luna", b = "luna";
            std::string s = "moon";
            return a == b && a == "luna" && "luna" == a &&
                   "moon" != a && s == "moon" && "moon" == s ? 42 : 1;
        }
    """, status=42, revision=26)

    program("""
        const char* global[] = {"first", "*"};
        int main() {
            const char* words[] = {"a", "b", "*"};
            const char* rows[2][2] = {"p", "q", "*", "z"};
            char letters[][2] = {"a", "*"};
            return words[2][0] == *rows[1][0] && letters[1][0] == *global[1]
                ? *words[2] : 1;
        }
    """, status=42, revision=26)
    rejects('int main(){char s[2] = {"ab"};}', revision=29)

    program("""
        int kind(char) { return 1; }
        int kind(signed char) { return 2; }
        int kind(unsigned char) { return 3; }
        int main() {
            signed char c = -128;
            unsigned char u = 255;
            char letters[] = "abc";
            return kind(letters[0]) + kind(c) + kind(u) == 6 && c == -128 && u == 255 ? 42 : 1;
        }
    """, status=42, revision=26)

    program("""
        struct Label {
            const char* text;
            int n;
            consteval Label(const char* s, int x) : text(s+2), n(x+1) {
                if (x < 0) throw x;
            }
        };
        int main() {
            Label value("ab*def", 41);
            return value.n == 42 ? *value.text : 1;
        }
    """, revision=26)
    program("""
        constexpr void bump(int& i) { ++i; }
        template<class T> constexpr void once(int& i) { bump(i); }
        template<class... T> consteval int count() {
            int x = 40;
            (once<T>(x), ...);
            return x;
        }
        int main() {return count<char, int>();}
    """, revision=29)
    program("""
        struct Check {
            int value;
            consteval Check(int k) { if consteval {value = k;} else {value = 1;} }
        };
        int read(Check c) {return c.value;}
        int main() {return read(6 * 7);}
    """, revision=29)
    rejects('struct X{consteval X(int x){if(x<0)throw x;}};int main(){X x(-1);}', revision=26)
    rejects('struct X{consteval X(int){}};int f(int n){X x(n);return 0;}int main(){return f(4);}', revision=29)

    failure = execute(folder, driver, sdk, '--std=29', '--check', '-e',
                      'struct Argument { consteval Argument(const char* s){ if(!s[0]) throw "empty text"; } };\n'
                      'int main(){ Argument input(""); }', status=1)
    assert b'<command-line>:2:' in failure.stderr and b'empty text' in failure.stderr, failure.stderr

    program("""struct Parent {}; struct Child : Parent {};
        int pick(Parent*) {return 42;} int pick(void*) {return 1;}
        int main(){Child c;return pick(&c);}""", status=42, revision=29)
    program('struct X{}; int get(X* p) {return p ? 1 : 42;} int main(){return get(nullptr);}',
            status=42, revision=26)
    rejects('struct X{}; void show(X*){} int main(){show("text");}', revision=29)
    rejects('struct X{}; void show(X*){} int main(){int x=1; show(&x);}', revision=26)
    rejects('void write(void*){} int main(){const int i=0; write(&i);}', revision=29)

    for revision in (26, 29):
        program("""
            static_assert(__builtin_bit_cast(unsigned, -0.0f) == 0x80000000u);
            static_assert(__builtin_bit_cast(double, 0x3ff0000000000000ull) == 1.0);
            static_assert(__builtin_bit_cast(unsigned long long, -1.5) == 0xbff8000000000000ull);
            static_assert(__builtin_bit_cast(int, 0xffffffffu) == -1);
            int main(){
                volatile unsigned u = 0xffffffffu;
                long long n = __builtin_bit_cast(int, u);
                return n == -1 ? 42 : 1;
            }
        """, status=42, revision=revision)
        rejects('constexpr int x = __builtin_bit_cast(int, 0.0);', revision=revision)
        rejects('constexpr auto x = __builtin_bit_cast(void*, 0ull);', revision=revision)
        rejects('constexpr bool x = __builtin_bit_cast(bool, static_cast<char>(3));', revision=revision)

    for revision in (26, 29):
        program("""
            template<class T> requires (__is_same(T,double))
            constexpr int kind(T) { return 41; }
            template<class T> requires (__is_same(T,int))
            constexpr int kind(T) { return 1; }
            static_assert(kind(0.0) == 41);
            static_assert(kind(0) == 1);
            int main(){return kind(1.0) + kind(1);}
        """, status=42, revision=revision)
        rejects("""
            template<class T> requires (__is_same(T,double))
            constexpr int kind(T) { return 41; }
            template<class T> requires (__is_same(T,int))
            constexpr int kind(T) { return 1; }
            static_assert(kind(0.0f) == 1);
        """, revision=revision)

    for revision in (26, 29):
        program("""
            static_assert(__builtin_isinf(__builtin_huge_val()));
            static_assert(__builtin_isnan(__builtin_nanf("")));
            static_assert(__builtin_signbit(-0.0));
            static_assert(__builtin_isnormal(1.0f) && !__builtin_isnormal(0.0));
            static_assert(__builtin_isfinite(__builtin_copysign(-0.0, 0.0)));
            static_assert(__builtin_fabsl(-5.0L) == 5.0L);
            int main(){
                double value[] = { -0.0, 1.5, __builtin_huge_val() };
                int i = 0;
                bool ok = __builtin_signbit(value[i++]) && __builtin_isnormal(value[i++])
                    && !__builtin_isfinite(value[i++]) && __builtin_copysignf(2.f, -0.f) == -2.f;
                return ok && i == 3 ? 42 : 1;
            }
        """, status=42, revision=revision)
        rejects('static_assert(__builtin_isnan(0));', revision=revision)

    program("""struct Box { union { const char* text; unsigned bits:4; }; };
               int main(){
                   Box b;
                   const char* p="*";
                   b.text=p;
                   return *b.text;
               }""")
    rejects('struct A{union{const int* p;int i;};}; int main(){A a; *a.p=1;}')
    rejects('struct A{union{const int x;int i;};}; int main(){A a; a.x=1;}')
    program("""int pick(void*){return 19;}
               int pick(const void*){return 23;}
               int main(){
                   char buffer[]="a";
                   const char* p=buffer;
                   if(pick(buffer)!=19 || pick("test")!=23) return 1;
                   if(pick(static_cast<void const*>(buffer))!=23) return 2;
                   return pick(p)+pick(const_cast<char*>(p));
               }""")
    program("""struct Base{};struct Derived:Base{};
               int pick(void*){return 1;}
               int pick(const Base*){return 42;}
               int main(){Derived value;return pick(&value);}""")
    rejects('void mutate(void*);int main(){mutate("literal");}')
    rejects('int main(){char* p="literal";}')
    rejects('int main(){const int a[3]={};int* p=a;}')
    rejects('int main(){char* p; p="literal";}')
    rejects('int main(){const int* p=nullptr;(void)static_cast<void*>(p);}')
    rejects('int main(){const int* p=nullptr;(void)reinterpret_cast<char*>(p);}')
    program("""template<typename T> int read(T& q){return *q;}
               int main(){
                   const char* p="*";
                   auto f=[](auto q){return *q;};
                   if(f(p)!=42 || f("*")!=42) return 1;
                   return read(p);
               }""")
    rejects('int main(){const int* p=nullptr;(void)const_cast<char*>(p);}')
    rejects('int main(){const int* p=nullptr;[](auto q){*q=1;}(p);}')
    rejects('int main(){[](auto q){*q=1;}("literal");}')
    for revision, rejected in REJECTED.items():
        assert rejected <= CASES.keys()
        for name, source in CASES.items():
            verify = rejects if name in rejected else accepts
            try:
                verify(source, revision)
            except AssertionError as failure:
                raise AssertionError(f'C++{revision} {name}') from failure
    print(f'Native language checks passed, including {len(CASES) * len(REJECTED)} documentation cases')


if __name__ == '__main__':
    with TemporaryDirectory(prefix='luna-language-') as directory:
        check(Path(directory), ROOT / 'build/luna')
