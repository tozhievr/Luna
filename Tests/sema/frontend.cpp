/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Semantics.Resolve;
using namespace luna;
parse::Column positions[512];
parse::State states[65536];
parse::Alternative alternatives[65536];
unsigned choices[65536];
unsigned queue[65536];
unsigned evidence[65536];
ast::Node nodes[16384];
ast::Edge edges[32768];
ast::Edge pending[512];
ast::Frame frames[512];
unsigned buckets[16381];

sema::Scope scopes[512];
sema::Declaration symbols[512];
sema::Signature signatures[1024];
sema::Reference references[8192];
sema::Issue issues[256];
sema::Alias aliases[256];
sema::Analyzer analyzer;

using Status = sema::Status;
using Code = sema::Code;

auto Run(Text input, unsigned budget = 1000000) -> Status
{
    ast::Frontend front{};
    front.storage.Bind(positions, states, alternatives);
    front.solver.Bind(choices, queue, evidence);
    front.builder.Bind(frames, pending);
    front.builder.store.Bind(input, nodes, edges, buckets);
    lex::Options options{};
    return analyzer.Run(front, options, budget);
}

auto invalid(Text input, Code code) -> bool
{
    if (Run(input) != Status::Invalid) return false;
    return analyzer.expressions.store.issue_count == 1 && issues[0].code == code;
}

int classes()
{
    auto& store = analyzer.expressions.store;
    if (Run(text("struct A{int x;};struct B:A{};B b;int y=b.x;")) != Status::Valid
        || references[store.reference_count - 1].symbol != 1) return 61;
    if (Run(text("struct A{virtual int f()=0;};struct B:A{int f()override final;};B b;")) != Status::Valid
        || !symbols[0].abstract || !symbols[1].pure || symbols[2].abstract || !symbols[4].is_virtual
        || !symbols[4].is_final) return 62;
    if (!invalid(text("struct A{int x;};struct B:A{};struct C:A{};struct D:B,C{};D d;int y=d.x;"),
        Code::NameLookupAmbiguousMember)) return 63;
    if (!invalid(text("struct A{virtual int f()final;};struct B:A{int f();};"), Code::InheritanceOverridesFinal)
        || issues[0].previous != 1) return 64;
    if (!invalid(text("struct A{protected:int x;};struct B:A{int f(A& a){return a.x;}};"),
        Code::ClassProtectedMember)) return 65;
    if (Run(text("struct A{};struct B:A{};struct C:B{};int f(A*);bool f(B*);C c;auto x=f(&c);")) != Status::Valid
        || symbols[references[store.reference_count - 1].symbol].type != sema::Type::Bool) return 66;
    if (Run(text("struct A{virtual ~A()=default;};struct B:A{~B()override=default;};B b;")) != Status::Valid)
        return 67;
    unsigned destructor = scopes[symbols[2].members].destructor;
    if (destructor >= store.symbol_count || !symbols[destructor].defaulted || !symbols[destructor].is_virtual) return 68;
    if (!invalid(text("struct P{P(int);P(bool)=delete;};P p{true};"), Code::OverloadDeletedFunction)
        || issues[0].previous >= store.symbol_count || !symbols[issues[0].previous].deleted) return 69;
    if (Run(text("struct P{int x;P(int);};P::P(int n):x(n){}P p{3};")) != Status::Valid
        || store.signature_count != 1 || symbols[1].initialized_by != 2 || symbols[2].definition == sema::none) return 70;
    if (!invalid(text("struct A{int& r;};void f(A& a,A& b){a=b;}"), Code::ClassDeletedSpecialMember)
        || issues[0].previous != 1) return 71;
    if (!invalid(text("struct P{P():P(0){}P(int):P(){}};"), Code::ClassDelegationCycle)) return 72;
    if (Run(text("struct P{P()=default;P(P&&)=default;};P p;P q=static_cast<P&&>(p);")) != Status::Valid
        || references[store.reference_count - 1].symbol != 2) return 73;
    if (!invalid(text("struct P{P()=default;P(const P&)=delete;};P p;P q=p;"), Code::OverloadDeletedFunction)) return 74;
    if (Run(text("struct A{int x;};struct B:virtual A{};struct C:virtual A{};struct D:B,C{};D d;int y=d.x;"))
        != Status::Valid || references[store.reference_count - 1].symbol != 1) return 75;
    unsigned scope = symbols[sema::RecordId(symbols[store.symbol_count - 2].type)].members;
    unsigned shared = scopes[scope].first_virtual;
    if (shared >= store.symbol_count || symbols[shared].next_base != sema::none
        || symbols[shared].members != symbols[0].members || store.Paths(scope, symbols[0].members, false) != 1) return 76;
    if (!invalid(text("struct A{virtual int f();};struct B:virtual A{int f();};struct C:virtual A{int f();};struct D:B,C{};"),
        Code::InheritanceMultipleFinalOverriders)) return 77;
    return 0;
}

int class_templates()
{
    auto& store = analyzer.expressions.store;
    if (Run(text("template<class T>struct Box{T v;};using I=int;Box<I> a;Box<int> b;Box<bool> c;")) != Status::Valid)
        return 78;
    unsigned a = store.Lookup(text("a"), 0, sema::none);
    unsigned b = store.Lookup(text("b"), 0, sema::none);
    unsigned c = store.Lookup(text("c"), 0, sema::none);
    if (a >= store.symbol_count || b >= store.symbol_count || c >= store.symbol_count
        || symbols[a].type != symbols[b].type || symbols[b].type == symbols[c].type) return 79;
    if (Run(text("template<class T>struct Box{T v;T get(){return v;}};Box<bool> b;auto x=b.get();"))
        != Status::Valid || symbols[store.symbol_count - 1].type != sema::Type::Bool) return 80;
    if (!invalid(text("template<class T>struct Box{};Box<int*> p;template<class T>struct Box<T*>{};"),
        Code::TemplateSpecializationAfterInstantiation)) return 81;
    if (!invalid(text("template<class T>struct Box{T v;};Box<int> a;Box<bool> b=a;"),
        Code::ConversionNoImplicitConversion)) return 82;
    if (Run(text("template<class T>struct Box{T v;};template<class T>struct Box<T*>{T inner;};Box<int*> b;auto x=b.inner;"))
        != Status::Valid || symbols[store.symbol_count - 1].type != sema::Type::Int) return 83;
    return 0;
}

int constraints()
{
    auto& store = analyzer.expressions.store;
    if (Run(text("template<int N>struct B{};B<1+2> a;B<3> b;B<4> c;")) != Status::Valid) return 84;
    unsigned a = store.Lookup(text("a"), 0, sema::none);
    unsigned b = store.Lookup(text("b"), 0, sema::none);
    unsigned c = store.Lookup(text("c"), 0, sema::none);
    if (a >= store.symbol_count || b >= store.symbol_count || c >= store.symbol_count
        || symbols[a].type != symbols[b].type || symbols[b].type == symbols[c].type) return 85;
    if (Run(text("template<class T>concept C=requires(T t){t.x;};static_assert(!C<int>);")) != Status::Valid
        || store.probing || store.issue_count || store.scope_count != 1) return 86;
    for (unsigned i = 0; i < store.reference_count; ++i)
        if (references[i].symbol >= store.symbol_count) return 87;
    if (!invalid(text("template<class T>concept C=false;template<C T>struct B{};B<int> b;"),
        Code::ConstraintUnsatisfied)) return 88;
    if (!invalid(text("template<class T>concept C=true;static_assert(C<int,bool>);"),
        Code::ConstraintInvalidConceptArgument)) return 89;
    if (Run(text("template<class T>concept C=requires(T t){t.x;};template<class T>int f(T t){return 0;}template<C T>bool f(T t){return true;}struct A{int x;};A a;auto b=f(a);auto c=f(1);"))
        != Status::Valid || store.probing) return 90;
    b = store.Lookup(text("b"), 0, sema::none);
    c = store.Lookup(text("c"), 0, sema::none);
    if (b >= store.symbol_count || c >= store.symbol_count
        || symbols[b].type != sema::Type::Bool || symbols[c].type != sema::Type::Int) return 91;
    if (!invalid(text("template<class T>concept C=1;constexpr bool b=C<int>;"),
        Code::ConstraintAtomicConstraintNotBool)) return 104;
    if (Run(text("int g()noexcept;struct B{int x=g();};static_assert(noexcept(B{}));"))
        != Status::Valid || store.probing || store.current != 0) return 105;
    if (Run(text("int a[4];constexpr int* p=a+1;template<int* P>struct S{};S<1+p> b;S<a+2> c;"))
        != Status::Valid) return 106;
    b = store.Lookup(text("b"), 0, sema::none);
    c = store.Lookup(text("c"), 0, sema::none);
    if (b >= store.symbol_count || c >= store.symbol_count || symbols[b].type != symbols[c].type) return 107;
    return 0;
}

int conversions()
{
    auto& store = analyzer.expressions.store;
    if (Run(text("struct A{operator int()const;};A a;double x=a;")) != Status::Valid) return 92;
    unsigned count = 0;
    for (unsigned i = 0; i < store.reference_count; ++i)
    {
        const auto& fn = symbols[references[i].symbol];
        if (!fn.conversion_function) continue;
        if (fn.type != sema::Type::Int || !signatures[fn.signature].method_const) return 93;
        ++count;
    }
    if (count != 1) return 94;
    if (!invalid(text("struct A{operator int()const;operator double()const;};A a;bool b=a;"),
        Code::ConversionAmbiguousConversion)) return 95;
    if (Run(text("int* f(){int x=1;int& r=x;int* p=&r;return p;}")) != Status::Valid
        || store.issue_count != 1 || issues[0].code != Code::LifetimeReturnAddressOfLocal
        || issues[0].previous >= store.symbol_count
        || !sema::Equal(symbols[issues[0].previous].name, text("x"))) return 96;
    if (!invalid(text("const int& f(){const int& r=42;const int& t=r;return t;}"),
        Code::LifetimeReturnReferenceToTemporary)) return 97;
    if (Run(text("struct A{A();A(const A&);A(A&&)=delete;};struct B{A a;};B a;B b=static_cast<B&&>(a);"))
        != Status::Valid || store.issue_count) return 98;
    for (unsigned i = 0; i < store.reference_count; ++i)
        if (symbols[references[i].symbol].deleted) return 99;
    return 0;
}

int branches()
{
    auto& s = analyzer.expressions.store;
    if (Run(text("int* f(bool a,bool b){int x;int* p=nullptr;if(a){if(b)p=&x;else p=&x;}else p=&x;return p;}"))
        != Status::Valid || s.issue_count != 1 || issues[0].code != Code::LifetimeReturnAddressOfLocal
        || s.flow_size || s.flow_start != sema::none) return 100;
    if (Run(text("struct A{int x;};int f(){A a;A& r=a;r.~A();return a.x;}")) != Status::Valid
        || s.issue_count != 1 || issues[0].code != Code::LifetimeUseAfterLifetime
        || issues[0].previous >= s.symbol_count || !sema::Equal(symbols[issues[0].previous].name, text("a"))) return 101;
    if (Run(text("int* f(bool a){int x;int* p=nullptr;if(a)p=&x;else return nullptr;return p;}"), 8)
        != Status::Limit) return 102;
    if (Run(text("int* f(int* p){return p;}")) != Status::Valid || s.issue_count
        || s.flow_size || s.flow_start != sema::none) return 103;
    return 0;
}

int main()
{
    auto& store = analyzer.expressions.store;
    store.Bind(scopes, symbols, signatures, references, issues);
    analyzer.facts.aliases.bind(aliases);
    if (Run(text("int f(int x){{int x=3;x=x+1;}return x;}")) != Status::Valid) return 1;
    if (store.reference_count != 3 || references[0].symbol != 2 || references[1].symbol != 2
        || references[2].symbol != 1 || references[0].begin == references[1].begin) return 2;
    if (!invalid(text("int f(){return x;} int x;"), Code::NameLookupUndeclaredIdentifier)) return 3;
    if (issues[0].begin != 15 || issues[0].end != 16) return 4;
    if (!invalid(text("int x;int x;"), Code::DeclarationRedefinition) || issues[0].previous != 0) return 5;
    if (Run(text("int f(int);int f(int n){return f(n);}")) != Status::Valid
        || store.signature_count != 1 || references[1].symbol != 0) return 6;
    if (Run(text("int f(int);bool f(double);auto v=f(true);")) != Status::Valid
        || references[0].symbol != 0 || symbols[2].type != sema::Type::Int) return 7;
    if (!invalid(text("int f(int,double);int f(double,int);int v=f(1,1);"), Code::OverloadAmbiguousCall)) return 8;
    if (!invalid(text("void f(int);int v=f();"), Code::OverloadNoViableFunction)) return 9;
    if (Run(text("using A=int; A x=1;")) != Status::Valid || symbols[1].type != sema::Type::Int) return 10;
    if (!invalid(text("int f(){const int x=1;return ++x;}"), Code::ConversionModifiableLvalueRequired)) return 11;
    if (Run(text("int f(int n){int s=0;for(int i=0;i<n;++i){s+=i;}return s;}")) != Status::Valid) return 12;
    if (!invalid(text("int f(){for(int i=0;i<3;i++){}return i;}"), Code::NameLookupUndeclaredIdentifier)) return 13;
    if (Run(text("int f(int x){if(x)return 1;}")) != Status::Valid || store.issue_count != 1
        || issues[0].code != Code::ControlFlowMissingReturn) return 14;
    if (Run(text("int a=1;int *p=&a;int x=*p;")) != Status::Valid || store.issue_count) return 15;
    if (Run(text("int x;"), 1) != Status::Limit) return 16;
    if (Run(text("int ; ; }")) != Status::Invalid || store.symbol_count || store.reference_count) return 17;
    if (!invalid(text("int f(){auto x=x;return x;}"), Code::TypeSystemAutoDeductionFailed)) return 18;
    if (Run(text("int f(int x){if(int a=x;a>0)return a;else return -a;}")) != Status::Valid || store.issue_count) return 19;
    if (Run(text("int f(int x){do x--;while(x>1);return x?x:1;}")) != Status::Valid) return 20;
    if (Run(text("auto f(int x){if(x)return 1;return f(x+1);}auto y=f(0);")) != Status::Valid
        || symbols[0].type != sema::Type::Int || symbols[2].type != sema::Type::Int) return 21;
    if (!invalid(text("auto f(){return f();}"), Code::TypeSystemAutoDeductionFailed)) return 22;
    if (!invalid(text("auto f(int x){if(x)return 1;return false;}"), Code::TypeSystemInconsistentAutoDeduction)) return 23;
    if (Run(text("auto f();auto f(){}void g(){return f();}")) != Status::Valid
        || symbols[0].type != sema::Type::Void) return 24;
    if (Run(text("int f(int x){if(int a=x)return a;return 0;}")) != Status::Valid) return 25;
    if (!invalid(text("int x{1.25};"), Code::ConversionNarrowingConversion)) return 26;
    if (!invalid(text("int x; int x; union S{int z;}; int y=missing;"), Code::DeclarationRedefinition)) return 27;
    if (Run(text("int x{}; int y{}; void f(){};")) != Status::Valid
        || store.symbol_count != 3 || symbols[2].kind != sema::NameKind::Function) return 28;
    if (Run(text("int f(int&);bool f(const int&);int x=1;auto y=f(x);")) != Status::Valid
        || symbols[3].type != sema::Type::Int || references[1].symbol != 0) return 29;
    if (Run(text("int f(int&);bool f(const int&);const int x=1;auto y=f(x);")) != Status::Valid
        || symbols[3].type != sema::Type::Bool || references[1].symbol != 1) return 30;
    if (Run(text("int f(int&&);bool f(const int&);auto y=f(1);")) != Status::Valid
        || symbols[2].type != sema::Type::Int) return 31;
    if (Run(text("int f(int*);bool f(const int*);int x=1;auto y=f(&x);")) != Status::Valid
        || symbols[3].type != sema::Type::Int) return 32;
    if (Run(text("int f(void*);bool f(bool);int x=1;auto y=f(&x);")) != Status::Valid
        || symbols[3].type != sema::Type::Int) return 33;
    if (Run(text("int x;auto &&a=x;auto &&b=3;")) != Status::Valid
        || !sema::Lref(symbols[1].type) || !sema::Rref(symbols[2].type)) return 34;
    if (!invalid(text("int f(const int *p){return *static_cast<int*>(p);}"), Code::ConversionNoExplicitConversion)) return 35;
    if (Run(text("int a[]={1,2,3};int x=a[1];")) != Status::Valid || symbols[0].extent != 3
        || symbols[0].element_type != sema::Type::Int || references[0].symbol != 0) return 36;
    if (Run(text("constexpr int n=2+1;int a[n*2];")) != Status::Valid || symbols[1].extent != 6) return 37;
    if (Run(text("int f(int[]);int f(int *p){return p[0];}")) != Status::Valid
        || store.signature_count != 1 || !sema::Pointer(signatures[0].types[0])) return 38;
    if (!invalid(text("int a[1]={1,2};"), Code::InitializationTooManyInitializers)) return 39;
    if (!invalid(text("int n=2;int a[n];"), Code::TypeSystemInvalidArrayBound)) return 40;
    if (Run(text("int a[2];int x=a[1+1];")) != Status::Valid || store.issue_count != 1
        || issues[0].code != Code::MemoryOutOfBounds) return 41;
    if (Run(text("namespace N{int a;}namespace N{int f(){return a;}}int x=N::f();")) != Status::Valid
        || symbols[1].scope != symbols[2].scope || symbols[0].members != symbols[1].scope
        || references[store.reference_count-1].symbol != 2) return 42;
    if (Run(text("namespace A::B{int a;}namespace C=A::B;int y=C::a;")) != Status::Valid
        || references[store.reference_count-1].symbol != 2) return 43;
    if (!invalid(text("int x;namespace N{}int y=N::x;"), Code::NameLookupUndeclaredIdentifier)) return 44;
    if (!invalid(text("int y=Missing::x;"), Code::NameLookupUnknownNamespace)) return 45;
    if (Run(text("namespace A{int f(int);bool f(bool);}auto x=A::f(true);")) != Status::Valid
        || symbols[3].type != sema::Type::Bool) return 46;
    if (Run(text("struct P{int x;};P p;int y=p.x;")) != Status::Valid
        || symbols[0].members != symbols[1].scope || !sema::GetRecord(symbols[2].type)
        || references[store.reference_count - 1].symbol != 1) return 47;
    if (Run(text("struct P{int f()const{return x;}int x;};P p{2};auto y=p.f();")) != Status::Valid
        || symbols[4].type != sema::Type::Int || references[store.reference_count - 1].symbol != 1) return 48;
    if (!invalid(text("class P{int x;};int f(P*p){return p->x;}"), Code::ClassPrivateMember)) return 49;
    if (!invalid(text("struct P{int x;};void f(const P&p){p.x=1;}"), Code::ConversionModifiableLvalueRequired)) return 50;
    if (!invalid(text("struct P{int x;};struct Q{int x;};P p;Q q=p;"), Code::ConversionNoImplicitConversion)) return 51;
    if (Run(text("int a[][3]={{1,2},{3}};int y=a[1][0];")) != Status::Valid || symbols[0].rank != 2
        || symbols[0].dimensions[0] != 2 || symbols[0].dimensions[1] != 3) return 52;
    if (Run(text("int a[2][3];int y=a[1][3];")) != Status::Valid || store.issue_count != 1
        || issues[0].code != Code::MemoryOutOfBounds) return 53;
    if (!invalid(text("int a[2][2]={{1,2,3},{4}};"), Code::InitializationTooManyInitializers)) return 54;
    if (Run(text("struct A{int f()const{return 1;}bool f(){return true;}};A a;auto b=a.f();")) != Status::Valid
        || symbols[4].type != sema::Type::Bool) return 55;
    if (Run(text("enum class C{X=1,Y=X+2,Z};C c=C::Y;")) != Status::Valid
        || symbols[2].constant_value != 3 || symbols[3].constant_value != 4 || symbols[4].type != symbols[0].type) return 56;
    if (Run(text("template<class T>T id(T x){return x;}auto a=id(1);auto b=id(true);auto c=id(3);")) != Status::Valid) return 57;
    unsigned instances = 0;
    for (unsigned i = 0; i < store.symbol_count; ++i)
        if (symbols[i].kind == sema::NameKind::Specialization) ++instances;
    if (instances != 2) return 58;
    if (Run(text("template<class T>T id(T x){return x;}bool id(int x){return true;}auto a=id(1);")) != Status::Valid
        || symbols[references[store.reference_count - 1].symbol].type != sema::Type::Bool) return 59;
    if (Run(text("struct P{int x;int get()const;};int P::get()const{return x;}")) != Status::Valid
        || symbols[2].definition == sema::none || store.signature_count != 1) return 60;
    int result = classes();
    if (result) return result;
    int templates = class_templates();
    if (templates) return templates;
    int checked = constraints();
    if (checked) return checked;
    int converted = conversions();
    if (converted) return converted;
    return branches();
}
