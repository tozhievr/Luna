"""Run only locally compiled LunaCheck.vela images against the NextOS launch ABI."""
import ctypes as c
import mmap
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'SDK/NextOS/Tools'))
from vela import derive_module_id, parse_vela


def execute(data, source):
    """Load only images produced locally by the compiler under test."""
    meta = parse_vela(data, expect_isa=1, expect_page_shift=12)
    protect = c.CDLL(None).mprotect
    protect.argtypes = [c.c_void_p, c.c_size_t, c.c_int]
    with mmap.mmap(-1, meta['span'], prot=mmap.PROT_WRITE | mmap.PROT_READ) as area:
        base = c.addressof(c.c_uint64.from_buffer(area))
        for item in meta['maps']:
            start = item['rva']
            offset = item['fo']
            size = item['file_len']
            area[start:start+size] = data[offset:offset+size]
            mode = {1: 5, 2: 1, 3: 3, 4: 3}[item['class']]
            if protect(base + start, item['mem_len'], mode):
                raise OSError('cannot map Vela segment')
        entry = c.CFUNCTYPE(c.c_int, c.c_void_p)(base + meta['entry'])
        launch = c.create_string_buffer(96)
        payload = c.create_string_buffer(source)
        struct.pack_into('<IIQ', launch, 0, 96, 1, base)
        struct.pack_into('<QQ', launch, 48, c.addressof(payload), len(source))
        status = entry(c.addressof(launch))
        return status


def run_program(data):
    """Run the native process entry with a checked replacement for the NPABI gate."""
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'SDK/NextOS/Tools'))
    from vela_queue import run
    word = c.c_uint64
    exits = []

    @c.CFUNCTYPE(word, word, word, word, word)
    def gate(number, status, second, third):
        exits.append((number, c.c_int64(status).value, second, third))
        return status

    meta = parse_vela(data, expect_isa=1, expect_page_shift=12)
    protect = c.CDLL(None).mprotect
    protect.argtypes = [c.c_void_p, c.c_size_t, c.c_int]
    result = run(data, meta, gate, c.create_string_buffer(4096), protect, word)
    if exits != [(2, result, 0, 0)]:
        raise AssertionError(('incorrect Exit ABI', exits, result))
    return result


RESOURCE = b'struct T{int& out;int x;T(int& n,int v):out(n),x(v){} T(T&& a)noexcept:out(a.out),x(a.x){a.x=0;}~T(){out+=x;}};'

BOTH = b'struct T{int x;T(int n):x(n){} T(T&& a):x(a.x+2){a.x=0;} T(const T& a):x(a.x+1){}};'

ASSIGNABLE = (
    b'struct T{int x;T(int a):x(a){}'
    b'T& operator=(const T& a){x=a.x+1;return *this;}'
    b'T& operator=(T&& a)noexcept{x=a.x;a.x=0;return *this;}};'
)
MOVE_ONLY = (
    b'struct R{int& log;int v;R(int& n,int x):log(n),v(x){}'
    b'R(const R&)=delete;R& operator=(const R&)=delete;'
    b'~R(){log+=v;}R& operator=(R&& a){if(this==&a)return *this;'
    b'log+=v;v=a.v;a.v=0;return *this;}};'
)


def check_assignment(compile_source):
    guarded = ASSIGNABLE.replace(b'x=a.x;a.x=0;', b'if(this!=&a){x=a.x;a.x=0;}')
    procedure = ASSIGNABLE.replace(b'T& operator=', b'void operator=').replace(b'return *this;', b'')
    cases = [
        (ASSIGNABLE + b'int main(){T a(2);T b(3);a=b;return a.x+b.x;}', 7),
        (ASSIGNABLE + b'int main(){T a(2);T b(3);a=static_cast<T&&>(b);return a.x+b.x;}', 3),
        (ASSIGNABLE + b'int main(){T a(2);a=T(42);return a.x;}', 42),
        (ASSIGNABLE + b'int main(){T a(2);T b(3);a=b=T(20);return a.x+b.x;}', 41),
        (ASSIGNABLE + b'int main(){T a(2);a=a;return a.x;}', 3),
        (guarded + b'int main(){T a(2);a=static_cast<T&&>(a);return a.x;}', 2),
        (guarded + b'int main(){T a(2);T b(3);a=static_cast<T&&>(b);return a.x+b.x;}', 3),
        (MOVE_ONLY + b'int main(){int n=0;{R a(n,12);R b(n,30);a=static_cast<R&&>(b);}return n;}', 42),
        (MOVE_ONLY + b'int main(){int n=0;{R a(n,42);a=static_cast<R&&>(a);}return n;}', 42),
        (MOVE_ONLY + b'int main(){int n=0;{R a(n,12);a=R(n,30);}return n;}', 42),
        (ASSIGNABLE + b'int main(){T a(2);const T b(2);a=b;return a.x;}', 3),
        (ASSIGNABLE + b'int main(){T a(2);T b(3);T& c=(a=b);c.x=42;return a.x;}', 42),
        (ASSIGNABLE + b'int main(){T a(2);T b(3);T& c=a;c=b;return a.x;}', 4),
        (ASSIGNABLE + b'int main(){T a(2);T b(3);T* p=&a;*p=b;return a.x;}', 4),
        (procedure + b'int main(){T a(2);a=T(42);return a.x;}', 42),
        (MOVE_ONLY + b'int main(){int n=0;{R a(n,12);R b(n,30);a=static_cast<R&&>(b);'
         b'if(n!=12)return 1;if(b.v!=0)return 2;if(a.v!=30)return 3;}return n;}', 42),
    ]
    for source, expected in cases:
        actual = run_program(compile_source(source))
        if actual != expected:
            raise AssertionError((source, expected, actual))


def check_lifetime(compile_source):
    guard = b'struct G{int& out;int v;G(int& n,int a):out(n),v(a){}~G(){out=out*10+v;} int Read(){return v;}};'
    cases = [
        (guard + b'int main(){int n=0;{G a(n,1);G b(n,2);}return n;}', 21),
        (guard + b'int main(){int n=0;{G a(n,1);{G b(n,2);} G c(n,3);}return n;}', 231),
        (guard + b'int F(int& n,int x){G a(n,1);if(x){G b(n,2);return n+3;}return 7;}int main(){int n=0;int v=F(n,1);return n+v;}', 24),
        (guard + b'int F(int& n,int x){G a(n,1);if(x){G b(n,2);return n+3;}return 7;}int main(){int n=0;int v=F(n,0);return n+v;}', 8),
        (guard + b'int main(){int n=0;for(int i=1;i<=3;++i){G g(n,i);}return n;}', 123),
        (guard + b'int main(){int n=0;{G a(n,2);G& b=a;}return n;}', 2),
        (guard + b'int main(){int n=0;int v=G(n,4).Read();return n+v;}', 8),
        (guard + b'int main(){int n=0;{const G& a=G(n,7);int v=n;}return n;}', 7),
        (guard + b'int F(G& a){return a.Read();}int main(){int n=0;{G a(n,1);F(a);}return n;}', 1),
        (guard + b'int F(G a){return a.Read();}int main(){int n=0;{G a(n,1);F(a);}return n;}', 11),
        (guard + b'G Make(int& n){return G{n,5};}int main(){int n=0;{G a=Make(n);}return n;}', 5),
        (b'struct T{int x;~T(){x++;}};int main(){T t{2};return t.x;}', 2),
        (RESOURCE + b'int main(){int n=0;{T a(n,42);T b(static_cast<T&&>(a));}return n;}', 42),
        (RESOURCE + b'int main(){int n=0;T a(n,42);T b=static_cast<T&&>(a);return a.x+b.x;}', 42),
        (RESOURCE + b'T Make(int& n){T a(n,42);return a;}int main(){int n=0;{T b=Make(n);}return n;}', 42),
        (BOTH + b'int main(){T a(2);T b=a;return a.x+b.x;}', 5),
        (BOTH + b'int main(){T a(2);T b(a);return a.x+b.x;}', 5),
        (BOTH + b'int main(){T a(2);T b{static_cast<T&&>(a)};return a.x+b.x;}', 4),
        (BOTH + b'int F(T a){return a.x;}int main(){T a(2);return F(a);}', 3),
        (BOTH + b'T F(T& a){return a;}int main(){T a(2);T b=F(a);return b.x;}', 3),
        (BOTH + b'T F(){T a(2);return a;}int main(){T b=F();return b.x;}', 4),
        (BOTH + b'T F(){const T a(2);return a;}int main(){T b=F();return b.x;}', 3),
        (BOTH + b'int F(T a){return a.x;}int main(){return F(T(2));}', 2),
        (BOTH + b'int main(){T a(T{2});return a.x;}', 2),
        (BOTH + b'int main(){T a(2);T b=static_cast<T&&>(a);return a.x;}', 0),
        (guard + b'int main(){int n=0;int v=0;{const G& a=G(n,7);v=n;}return v+n;}', 7),
        (guard + b'int F(G a){return a.Read();}int main(){int n=0;int x=F(G(n,4));return n+x;}', 8),
        (RESOURCE + b'int main(){int n=0;{T a(n,42);T b(static_cast<T&&>(a));if(a.x)return 1;}return n;}', 42),
    ]
    for source, expected in cases:
        actual = run_program(compile_source(source))
        if actual != expected:
            raise AssertionError((source, expected, actual))


def check_methods(compile_source):
    cases = [
        (b'struct Point{int x;int y;int Sum()const{return x+y;}};int main(){Point a{1,2};return a.Sum();}', 3),
        (b'struct Point{int x;int y;Point(int a,int b):x(a),y(b){} int Sum(){return x+y;}};int main(){Point a(1,2);return a.Sum();}', 3),
        (b'struct T{int x;void Add(int n){x+=n;}};int main(){T t{2};t.Add(4);return t.x;}', 6),
        (b'struct T{int x;int Read(){return this->x;}};int main(){T t{2};return t.Read();}', 2),
        (b'struct T{int x; int Sum(){return Get()+1;}int Get(){return x;}};int main(){T a{2};return a.Sum();}', 3),
        (b'struct T{int x;T(int v):x(v){}void Inc(){this->x++;}};int main(){T a{2};a.Inc();return a.x;}', 3),
        (b'struct T{int x;T(int v){x=v;}int Get()const{return x;}};int main(){T a(2);return a.Get();}', 2),
        (b'struct T{int x;T():x(7){}int Get(){return x;}};int main(){T a;return a.Get();}', 7),
        (b'struct T{int x;T(int x):x(x){}int Get(){return x;}};int main(){T a(42);return a.Get();}', 42),
        (b'struct T{int x;int Get(){return x;}};int main(){T a{8};T* p=&a;return p->Get();}', 8),
        (b'struct T{int x;int Get(){return x;}int Get(int n){return n+x;}};int main(){T a{3};return a.Get(7)+a.Get();}', 13),
        (b'struct T{int x;int y;T(int n):y(x+1),x(n){}int Get(){return y;}};int main(){T a{4};return a.Get();}', 5),
        (b'struct T{int x;T(int a):x(a+1){}}; T F(){return T{3};}int main(){return F().x;}', 4),
        (b'struct T{int x;T(int a):x(a+1){} int Get(){return x;}}; int main(){T t=T(5);return t.Get();}', 6),
        (b'struct T{int x;T(int a):x(a+1){}}; T F(){return T(3);}int main(){return F().x;}', 4),
        (b'struct T{int x;T(int a):x(a+1){} T Shift(int n)const{return T{x+n};}};int main(){T a{1};T b=a.Shift(2);return a.x+b.x;}', 7),
        (b'struct T{int x; T Copy()const{return *this;}};int main(){T a{1};T b=a.Copy();b.x++;return a.x+b.x;}', 3),
        (b'struct T{int x;void Add(int n){x+=n;}int Get()const{return x;}};int main(){T t{0};for(int i=0;i<6;++i){t.Add(i);}return t.Get();}', 15),
        (b'struct T{int Get(){return x;}int x;};int main(){T t{42};return t.Get();}', 42),
        (b'struct A{int x;int Get(){return x;}};struct B{int x;int Get(){return x*2;}};int main(){A a{1};B b{2};return a.Get()+b.Get();}', 5),
        (b'int Get(int x){return x+2;}struct T{int x;int Get(){return x;}};int main(){T t{42};return t.Get()+Get(1);}', 45),
        (b'struct T{int x;T(int a):x{a}{} T():x{2}{}int Get()const{return x;}};int main(){T a;T b{40};return a.Get()+b.Get();}', 42),
        (b'struct T{int x;T(int a):x(a+1){} int Get(){return x;}}; int main(){return T{5}.Get();}', 6),
        (b'struct T{int x;T(int a):x(a+1){} int Get(){return x;}}; int main(){return T(5).Get();}', 6),
        (b'struct T{int x;T(int a,int b):x(a*10+b){} int Get(){return x;}}; int main(){return T{4,2}.Get();}', 42),
        (b'struct T{int x;T(int a):x(a+1){} int Get(){return x;}};int Read(const T& a){return a.x;} int main(){return Read(T{41});}', 42),
        (b'struct T{int x;T(int a):x(a+1){} int Get()const{return x;}};int main(){T a{2};const T& b=a;return b.Get();}', 3),
        (b'struct T{int x;int Get(){return x;} void Set(int x){this->x=x;}};int main(){T t{0};t.Set(42);return t.Get();}', 42),
        (b'struct T{int x;T():x(32){}};int main(){T t;return 1;}', 1),
        (b'struct Counter\n{\n    int value;\n\n    Counter(int start) : value(start) {}\n\n    void Add(int delta)\n    {\n        value += delta;\n    }\n\n    int Read() const\n    {\n        return value;\n    }\n};\n\nint main()\n{\n    Counter counter{36};\n    for (int i = 1; i <= 3; ++i)\n    {\n        counter.Add(i);\n    }\n    return counter.Read();\n}\n', 42),
    ]
    for source, expected in cases:
        image = compile_source(source)
        actual = run_program(image)
        if actual != expected:
            raise AssertionError((source, expected, actual))


def check_records(compile_source):
    pair = b'struct Pair{int x;int y;};'
    cases = [
        (pair + b'int F(Pair& a){a.x+=5;return a.y;}int main(){Pair p{1,2};F(p);return p.x;}', 6),
        (pair + b'int F(Pair a){a.x+=5;return a.x;}int main(){Pair p{1,2};return F(p)+p.x;}', 7),
        (pair + b'int F(const Pair& a){return a.x+a.y;}int main(){Pair p{1,2};return F(p);}', 3),
        (pair + b'int F(Pair* a){a->x+=5;return a->x;}int main(){Pair p{1,2};return F(&p);}', 6),
        (pair + b'int main(){Pair p{1,2};Pair q=p;q.x++;return p.x+q.x;}', 3),
        (pair + b'int main(){Pair p{1,2};Pair q{3,4};q=p;return q.x;}', 1),
        (pair + b'int main(){Pair p{1,2};Pair* q=&p; q->x+=3;return q->x;}', 4),
        (pair + b'int main(){Pair p{1,2};Pair& q=p; q.x+=3;return p.x;}', 4),
        (pair + b'int F(Pair& a){return a.x;}int main(){Pair p{1,2};int s=0;while(s<3){s+=F(p);}return s;}', 3),
        (pair + b'struct Vec{int x;int y;};int F(Pair p){return p.x;}int F(Vec v){return v.y;}int main(){Pair a{1,2};Vec b{3,4};return F(a)+F(b);}', 5),
        (pair + b'int F(Pair a, Pair& b){b.x+=a.y;return a.x;}int main(){Pair a{3,5};int x=F(a,a);return a.x+x;}', 11),
        (pair + b'int F(Pair a,int n){a.x++;if(n==0)return a.x;return F(a,n-1);}int main(){Pair a{1,2};return F(a,3);}', 5),
        (pair + b'Pair Make(int x,int y){return {x,y};}int main(){Pair a=Make(1,2);return a.x+a.y;}', 3),
        (pair + b'Pair Make(int x){return Pair{x,x};} int main(){return Make(11).x;}', 11),
        (pair + b'Pair Make(int x){Pair p{x,4};return p;} int main(){Pair a=Make(3);return a.x+a.y;}', 7),
        (pair + b'Pair Make(int x);int main(){Pair a=Make(3);return a.x;}Pair Make(int x){return {x,4};}', 3),
        (pair + b'Pair Rev(Pair a){return {a.y,a.x};}int main(){Pair a{2,3};a=Rev(a);return a.x*10+a.y;}', 32),
        (pair + b'Pair Inc(Pair a){a.x++;return a;}int main(){Pair a{2,3};Pair b=Inc(Inc(a));return a.x*10+b.x;}', 24),
        (pair + b'Pair Make(int i){if(i==0)return {1,2};return {3,4};} int main(){return Make(1).x+Make(0).y;}', 5),
        (pair + b'Pair Make(int n){if(n==0)return {1,2}; Pair a=Make(n-1);a.x++;return a;}int main(){return Make(4).x;}', 5),
        (pair + b'Pair F(int a,int b,int c,int d,int e,int f){return {a+e,b+f};}'
                b'int main(){Pair p=F(1,2,3,4,5,6);return p.x+p.y;}', 14),
        (pair + b'int F(Pair& p){p.x++;return p.x;} int main(){Pair p{1,2}; Pair a=p;'
                b'F(a);a=a;return p.x*10+a.x;}', 12),
    ]
    for source, expected in cases:
        actual = run_program(compile_source(source))
        if actual != expected:
            raise AssertionError((source, expected, actual))


def check_storage(compile_source):
    cases = [
        (b'struct Pair { int x; int y; };\n\nint Add(int& target, int* source)\n{\n    target += *source;\n    return target;\n}\n\nint main()\n{\n    Pair point{1, 2};\n    int data[3] = {7, 11, 23};\n    for (int i = 0; i < 3; ++i)\n    {\n        Add(point.x, &data[i]);\n    }\n    return point.x;\n}\n', 42),
        (b'int main(){int x=4; int* p=&x; *p+=3;return x;}', 7),
        (b'int main(){int x=4;int& r=x; r++;return r;}', 5),
        (b'int main(){int a[3]={2,3,4};a[1]+=2;return a[1];}', 5),
        (b'int main(){int a[3]={2,3,4};int s=0;for(int i=0;i<3;++i)s+=a[i];return s;}', 9),
        (b'struct Pair{int x;int y;};int main(){Pair p{4,5}; p.x+=2;return p.x+p.y;}', 11),
        (b'int Sum(int* p){return *p;} int main(){int x=42;return Sum(&x);}', 42),
        (b'int Add(int* p,int x){*p+=x;return *p;} int main(){int x=1;int y=Add(&x,5);return x+y;}', 12),
        (b'int main(){int a[4]={1,-2,3};a[2]=7;return a[0]+a[1]+a[2]+a[3];}', 6),
        (b'int main(){int x=4;int* p=&x;return *p;}', 4),
        (b'int main(){int a[4]={1,2,3,4}; for(int i=0;i<4;i++)a[i]*=2;return a[3]+a[0];}', 10),
        (b'int Add(int& a){a+=5;return a;}int main(){int x=4;int y=Add(x);return x+y;}', 18),
        (b'int main(){int a[3]={1,2,3};int* p=&a[1];*p+=3;return a[1];}', 5),
        (b'int F(int a){int* p=&a;*p=6;return a;}int main(){return F(1);}', 6),
        (b'int F(int& a,int& b){a++;b+=3;return a;}int main(){int x=7;return F(x,x);}', 11),
        (b'int F(int n){int a[3]={2,n,4};if(n<1)return a[0]; int r=F(n-1);return r+a[1];}int main(){return F(5);}', 17),
        (b'struct Point{int x;int y;};int main(){Point a={2,3}; int& r=a.y; r+=5;return a.x*10+a.y;}', 28),
        (b'int main(){int a[3]={1,2,3};int* p=&a[1];int i=0;while(i<3){*p+=i;i++;}return a[1];}', 5),
        (b'int V(int& v); int main(){int a[2]={2,3};int y=V(a[1]);return y+a[1];}int V(int& v){v+=2;return v;}', 10),
        (b'int F(int a,int b,int c,int d,int e,int f,int g,int h){return g+h;} int main(){int a[4]={10,11,12,13};int r=F(1,2,3,4,5,6,a[1],a[3]);return a[0]+a[2]+r;}', 46),
    ]
    for source, expected in cases:
        actual = run_program(compile_source(source))
        if actual != expected:
            raise AssertionError((source, expected, actual))


def check_bounds(compile_source):
    import signal
    import subprocess

    # Invalid runtime indices must trap before the memory instruction.
    # Keep the fault isolated from the compiler and test coordinator.
    for index in (-1, 2):
        source = (f'int F(int i){{int a[2]={{1,2}};a[i]=7;return a[0];}}'
                  f'int main(){{return F({index});}}').encode()
        test = 'import resource,sys; resource.setrlimit(resource.RLIMIT_CORE,(0,0)); ' \
               'from Tools.check_vela import run_program; run_program(sys.stdin.buffer.read())'
        result = subprocess.run([sys.executable, '-B', '-c', test], cwd=Path(__file__).resolve().parents[1],
                                input=compile_source(source), timeout=5)
        if result.returncode != -signal.SIGILL:
            raise AssertionError(('missing index trap', index, result.returncode))


def check_control_flow(compile_source):
    cases = [
        (b'int Factorial(int n){if(n<=1)return 1;return n*Factorial(n-1);}'
         b'int main(){int sum=0;for(int i=1;i<=4;++i){sum+=Factorial(i);}return sum;}', 33),
        (b'int main(){int a=3; int b=a+1; a=b*2; return a;}', 8),
        (b'int main(){int x=1; if(x==1){x=3;}else{x=5;}return x;}', 3),
        (b'int F(int n){if(n<=1)return 1; return n*F(n-1);} int main(){return F(5);}', 120),
        (b'int main(){int n=6; int s=0; while(n>0){s=s+n;n=n-1;}return s;}', 21),
        (b'int F(int n){int r=1; while(n>1){r*=n;n--;}return r;} int main(){return F(5);}', 120),
        (b'int F(int n){if(n>0) return 5; else return 9;} int main(){return F(0)+F(1);}', 14),
        (b'int F(int x){return x+1;} int main(){int i=0; while(i<4){i=F(i);} return i;}', 4),
        (b'int F(int n){if(n<2)return n;return F(n-1)+F(n-2);} int main(){return F(9);}', 34),
        (b'int main(){int i=4;int r=0;while(i){if(i&1){r+=i;}i--;}return r;}', 4),
        (b'int main(){int sum=0; for(int i=0;i<10;++i){sum+=i;}return sum;}', 45),
        (b'int main(){int sum=0;for(int i=0;i<4;i++){for(int j=0;j<3;j++){sum+=j+i;}}return sum;}', 30),
        (b'int Even(int n);int Odd(int n){if(n==0)return 0;return Even(n-1);}int Even(int n){if(n==0)return 1;return Odd(n-1);}int main(){return Even(8);}', 1),
        (b'int Test(int x){int y=3;if(x<0)y=1;else if(x>0)y=2;return y;} int main(){return Test(0-1)*100+Test(5)*10+Test(0);}', 123),
        (b'int main(){int i=0;int a=1;while(i<4){int v=a*2;a=v;i++;}return a;}', 16),
        (b'int main(){int i=0;int a=1;for(;i<4;i=i+1)a=a*2;return a;}', 16),
        (b'int main(){int i=0;while(i<5){if(i==3)return i; ++i;}return 0;}', 3),
        (b'int F(int n){if(n<=0)return -1;return n;}int main(){return F(-1);}', -1),
        (b'int main(){int x=4294967295; if(x<0)return 1;return 0;}', 1),
        (b'int F(int x){if(x<0)return 1; return 0;}int main(){return F(4294967295);}', 1),
        (b'int F(){return 4294967295;}int main(){if(F()<0)return 1;return 0;}', 1),
        (b'int main(){int x=3; int r=0;while(x>=-3){r+=x*x;x--;}return r;}', 28),
    ]
    for source, expected in cases:
        actual = run_program(compile_source(source))
        if actual != expected:
            raise AssertionError((source, expected, actual))


def check_helpers(compile_source):
    guarded = compile_source(b'int f(int n){if(n)__builtin_trap();return 42;}int main(){return f(0);}')
    if run_program(guarded) != 42 or b'\x0f\x0b' not in guarded[4096:]:
        raise AssertionError("conditional trap lowering")
    for program, expected in [
        (BOTH + b'int F(T v){return v.x;}int main(){T a(2);int x=F(std::move(a));return a.x+x;}', 4),
        (BOTH + b'int F(T a,T b){return a.x*10+b.x;}int main(){T a(2);T b(3);return F(a,std::move(b));}', 35),
        (BOTH + b'int F(T a,T b){return a.x*10+b.x;}int main(){T a(2);T b(3);return F(std::move(a),b);}', 44),
        (BOTH + b'int main(){const T a(2);T b=std::move(a);return a.x+b.x;}', 5),
        (BOTH + b'int main(){T a(2);T b(std::move(a));return a.x+b.x;}', 4),
        (BOTH + b'T F(T& a){return std::move(a);}int main(){T a(2);T b=F(a);return a.x+b.x;}', 4),
        (ASSIGNABLE + b'int main(){T a(2);T b(3);a=std::move(b);return a.x+b.x;}', 3),
    ]:
        if run_program(compile_source(b'import std.utility;' + program)) != expected:
            raise AssertionError(program)
    check_layout(compile_source)
    check_assignment(compile_source)
    check_lifetime(compile_source)
    check_methods(compile_source)
    check_records(compile_source)
    check_storage(compile_source)
    check_bounds(compile_source)
    check_control_flow(compile_source)
    pair = b'int Pair(int a, int b){return a*10+b;} '
    examples = [
        (b'int F(int); int main(){return F(F(1))+F(4);} int F(int x){return x*3;}', 21),
        (b'int F(int a); int F(); int main(){return F(2)+F();} '
         b'int F(){return 1;} int F(int x){return F()+x;}', 4),
        (b'int F(int); int F(int); int Unused(); int F(int x){return x;} '
         b'int main(){return F(3);}', 3),
        (b'int F(int,int); int main(void){return F(7,9);} int F(int,int y){return y;}', 9),
        (b'int F(void); int main(){return F();} int F(void){return 42;}', 42),
        (pair + b'int main(){return Pair(Pair(1,2),3);}', 123),
        (pair + b'int main(){return Pair(3,4)+Pair(5,6);}', 90),
        (pair + b'int J(int a){return Pair(a,3)*Pair(a,2);} int main(){return J(1);}', 156),
        (b'int Neg(){return 1-9;} int main(){return Neg();}', -8),
        (b'int main(){return 9;} int Unused(){return 7;}', 9),
        (b'int Last(int a,int b,int c,int d,int e,int f,int g,int h){return g*10+h;} '
         b'int main(){return Last(1,2,3,4,5,6,7,8);}', 78),
    ]
    for source, value in examples:
        image = compile_source(source)
        actual = run_program(image)
        if actual != value:
            raise AssertionError((source, value, actual))


def check_bindings(compile_source):
    compile_source(BOTH + b'int main(){T a(2);T b=std::move(a);return b.x;}', 1)
    compile_source(MOVE_ONLY + b'int main(){int n=0;R a(n,2);R b(n,4);a=b;return a.v;}', 1)
    compile_source(ASSIGNABLE + b'int main(){const T a(2);T b(3);a=b;return a.x;}', 1)
    compile_source(RESOURCE + b'int main(){int n=0;T a(n,3);T b=a;return b.x;}', 1)
    compile_source(BOTH + b'int main(){const T a(2);T b(static_cast<T&&>(a));return b.x;}', 1)
    compile_source(b'struct T{int& x;T(int n):x(n){}};int main(){T a(2);return a.x;}', 2)
    compile_source(b'struct T{int& x;T(int& n){}};int main(){int n=2;T a(n);return a.x;}', 1)
    # Exercise reachability across multiple words, including forward calls.
    def chain(count, tail):
        declarations = ''.join(f'int F{i}();' for i in range(count))
        bodies = ''.join(f'int F{i}(){{return F{i+1}();}}' for i in range(count - 1))
        return (declarations + 'int main(){return F0();}' + bodies +
                f'int F{count-1}(){{return {tail};}}').encode()

    if run_program(compile_source(chain(127, '13'), 0)) != 13:
        raise AssertionError('chain of forward calls')
    compile_source(chain(127, 'F0()'), 2)
    compile_source(b'int F(int n){if(n)return F(n-1);else return F(n+1);} int main(){return F(1);}', 2)
    compile_source(b'int main(){int n=1; while(n){break;} return n;}', 2)
    compile_source(b'int main(){const int a=1; a=2; return a;}', 1)
    compile_source(b'int main(){int a[2]={1,2}; return a[2];}', 2)
    compile_source(b'int main(){int a[2]={1,2}; a[2]=4; return 1;}', 2)
    compile_source(b'int main(){int a[1200]={}; return a[0];}', 3)
    compile_source(b'struct P{int x;};int F(const P& p){p.x=1;return p.x;}int main(){return 0;}', 1)
    compile_source(b'struct P{int x;};int F(P& p){return p.x;}int main(){int x=1;return F(x);}', 1)
    compile_source(b'struct T{int x; void Bad() const{x=1;}};int main(){return 0;}', 1)
    compile_source(b'struct T{int x; void Add(){x++;}};int main(){const T a{2};a.Add();return a.x;}', 1)
    if run_program(compile_source(chain(160, '13'), 0)) != 13:
        raise AssertionError('long forward chain')
    compile_source(chain(160, 'F0()'), 2)
    compile_source(b'int F(int); int main(){return F(42);}', 2)
    compile_source(b'int A(); int B(){return A();} int A(){return B();} int main(){return A();}', 2)
    compile_source(b'int main(){return Late();} int Late(){return 1;}', 1)


def check_visibility(compile_files):
    def expect(source, files):
        if run_program(compile_files(source, files, 0)) != 42:
            raise AssertionError((source, files))

    expect(b'import A;import B;int main(){return Z::a+Z::b;}',
           {'A.ixx': b'export namespace Z{constexpr int a=40;}',
            'B.ixx': b'export namespace Z{constexpr int b=2;}'})
    # A wrongly evaluated right operand mutates the value we return.
    expect(b'import Guard;int main(){UI::Guard s{};if(s.a!=42 && s.Touch())return 2;'
           b'if(s.a==42 || s.Touch())return s.a;return 3;}',
           {'Guard.ixx': b'export namespace UI{struct Guard{int a=42;int Touch(){a=1;return 1;}};}'})
    expect(b'int main(){int a=42;if(a!=42 && a)return 1;'
           b'if(a==42 || (a==1 && !a))return a;return 2;}', {})
    expect(b'import Report;int main(){UI::State s{};s.Report(UI::Code::A,true);'
           b's.Report(UI::Code::B);s.Report(UI::Code::A);'
           b'if(s.warning)return 1;if(s.code!=UI::Code::B)return 2;return 42;}',
           {'Report.ixx': b'export namespace UI{enum class Code:unsigned short{Unknown,A,B};'
                          b'struct State{Code code=Code::Unknown;bool warning=false;'
                          b'auto Report(Code issue,bool warn=false) noexcept -> void{'
                          b'if(code==Code::Unknown || (warning && !warn)){code=issue;warning=warn;}}};}'})
    expect(b'import Project;int main(){View::Source s{};View::Range v{40};'
           b'View::Range r=s.Project(v,2);if(v.n!=40)return 1;return r.n;}',
           {'Project.ixx': b'export namespace View{struct Range{int n;};struct Source{int n=0;'
                           b'[[nodiscard]] auto Project(Range v,int delta) const noexcept -> Range'
                           b'{v.n=v.n+delta;return v;}};}'})
    # Mixed widths must survive direct writes, padding, a copy, and an
    # independent mutation of the original. The wide value exceeds 32 bits.
    mixed = (b'export namespace UI{enum class Tag:unsigned short{First=257,Last=65535};'
             b'struct Item{bool before=true;Tag tag=Tag::Last;bool after=true;'
             b'unsigned long long wide=4294967297;double weight=1.25;int n=40;};}')
    expect(b'import Mixed;int main(){UI::Item a{};UI::Item b=a;a.after=false;'
           b'if(b.wide!=4294967297)return 3;if(b.tag!=UI::Tag::Last)return 4;'
           b'return b.n+b.before+b.after;}', {'Mixed.ixx': mixed})
    expect(b'import Nested.Math;int main(){return A::N()+B::N();}',
           {'Nested/Math.ixx': b'export namespace A{auto N() noexcept -> int{return 40;}}'
                               b'export namespace B{int N(){return 2;}}'})
    fields = b''.join(f'bool b{i}=true;'.encode() for i in range(17))
    expect(b'import Wide;int main(){UI::Flags f{};return f.n+f.b16;}',
           {'Wide.ixx': b'export namespace UI{struct Flags{' + fields + b'int n=41;};}'})
    expect(b'import Defaults;int main(){T t{42};return t.x+t.y;}',
           {'Defaults.ixx': b'export struct T{int x=1;int y=0;T(int a):x(a){}};'})
    expect(b'import Defaults;int main(){T t{};return t.Read();}',
           {'Defaults.ixx': b'export struct T{int x=42;auto Read() const noexcept -> int{return x;}};'})
    expect(b'import Nested.A;int main(){M::T t{};return t.x+t.Read();}',
           {'Nested/A.ixx': b'export namespace M{struct T{int x=40;int Read(){return 2;}};}'})
    compile_files(b'import Nested.A;int main(){return 42;}',
                  {'Nested/A.ixx': b'export namespace M{\n  struct T{int x[4];};}'},
                  2, b'Nested/A.ixx:2:12:')
    compile_files(b'import B;int main(){return Z::a+Z::b;}',
                  {'A.ixx': b'export namespace Z{constexpr int a=40;}',
                   'B.ixx': b'import A;export namespace Z{constexpr int b=2;}'},
                  1, b'undeclared identifier a')
    expect(b'import Values;int main(){return M::A::value+1;}',
           {'Values.ixx': b'export namespace M::A{constexpr int value=41;}'})
    expect(b'import Values;int main(){return A::value+B::value;}',
           {'Values.ixx': b'export namespace A{constexpr int value=41;}'
                          b'export namespace B{constexpr int value=1;}'})
    private = {
        'A.ixx': b'int Helper(){return 40;}export int Left(){return Helper();}',
        'B.ixx': b'int Helper(){return 2;}export int Right(){return Helper();}',
    }
    main = b'import A;import B;int main(){return Left()+Right();}'
    expect(main, private)
    expect(main.replace(b'import A;import B;', b'import B;import A;'), private)
    compile_files(b'import A;int main(){return Helper();}', private, 1, b'Helper')
    expect(main, {
        'A.ixx': b'struct T{int x;int Value(){return x;}};export int Left(){T t{40};return t.Value();}',
        'B.ixx': b'struct T{int x;int Value(){return x+1;}};export int Right(){T t{1};return t.Value();}',
    })
    expect(b'import A;int T(int x){return x;}int main(){return T(42);}',
           {'A.ixx': b'struct T{int x;};export int F(){return 1;}'})

    graph = {'A.ixx': b'export int Helper(){return 42;}',
             'B.ixx': b'import A;export int Via(){return Helper();}'}
    direct = b'import B;int main(){return Helper();}'
    expect(b'import B;int main(){return Via();}', graph)
    compile_files(direct, graph, 1, b'Helper')
    expect(b'import A;' + direct, graph)
    expect(direct.replace(b'import B;', b'import B;import A;'), graph)
    graph['B.ixx'] = b'export ' + graph['B.ixx']
    expect(direct, graph)
    graph['B.ixx'] = b'export int Via(){return Helper();}'
    compile_files(b'import A;import B;int main(){return Via();}', graph, 1, b'B.ixx:1:')

    graph['B.ixx'] = b'export int Helper(){return 2;}'
    compile_files(b'import A;' + direct, graph, 1, b'ambiguous')
    graph['A.ixx'] = b'export int Helper(int n){return n;}'
    expect(b'import A;import B;int main(){return Helper(40)+Helper();}', graph)
    graph['B.ixx'] = b'import A;' + graph['B.ixx']
    compile_files(b'import B;int main(){return Helper(42);}', graph, 1, b'No viable overload')

    record = b'export struct T{int x;};'
    use = b'import B;int main(){T t{42};return t.x;}'
    graph = {'A.ixx': record, 'B.ixx': b'import A;export int Via(){T t{42};return t.x;}'}
    compile_files(use, graph, 1, b'Unknown type name T')
    graph['B.ixx'] = b'export ' + graph['B.ixx']
    expect(use, graph)
    compile_files(b'import A;' + use, {'A.ixx': record, 'B.ixx': record}, 1, b'ambiguous')
    move = b'import A;int main(){T t{42};T b=std::move(t);return b.x;}'
    compile_files(move, {'A.ixx': b'import std.utility;' + record}, 1, b'Unknown namespace std')
    expect(move, {'A.ixx': b'export import std.utility;' + record})
    compile_files(b'import A;int Other(){return 0;}', {'A.ixx': b'export int main(){return 42;}'}, 2)

    # Exercise both visibility words and a re-export through a cached unit.
    graph = {f'N{i}.ixx': f'export import N{i+1};'.encode() for i in range(75)}
    graph['N75.ixx'] = b'export int Answer(){return 42;}'
    graph['N1.ixx'] += b'export int Identity(int x){return x;}'
    expect(b'import N75;import N0;int main(){return Identity(Answer());}', graph)


def check_layout(compile_source):
    # Prototypes give functions a different symbol order from the order
    # in which the encoder places them in the staging buffer.
    source = (b'int Sum(int x);int Left(int x){return x+1;}'
              b'int main(){return Sum(40);}int Sum(int n){return Left(n)+1;}')
    gaps = (b'int Sum(int x);int Unused(){return 27;}int Left(int x){return x+1;}'
            b'int Spare(){return Left(99);}int main(){return Sum(40);}'
            b'int Extra(){return 2;}int Sum(int n){return Left(n)+1;}')
    reference = compile_source(source)
    if compile_source(gaps) != reference or run_program(reference) != 42:
        raise AssertionError('unused functions changed live code or relocations')
    for program in [
        (b'int Dead(){return 1;}int F(int n){if(n==0)return 2;return F(n-1)+1;}'
         b'int Unused(){return F(41);}int main(){return F(20)+F(18);}'),
        (b'int A(int n);int B(int n){if(n)return A(n-1);return 2;}int Dead(){return 5;}'
         b'int A(int n){if(n)return B(n-1)+2;return 0;}int main(){return A(42);}'),
    ]:
        if run_program(compile_source(program)) != 42:
            raise AssertionError('recursive relocation after code compaction')


def check_module_images(compile_files):
    # The pre-link machine code exceeds 128 KiB. Exactly three
    # dependencies are reachable, including two calls across large gaps.
    graph = {}
    for i in range(105):
        body = f'export int Step{i}(int Input){{int Accumulator=Input;' + 'Accumulator+=1;' * 42
        graph[f'Layer{i}.ixx'] = (body + 'return Accumulator;}').encode()
    imports = ''.join(f'import Layer{i};' for i in range(105)).encode()
    entry = (b'int main(){int Value=-84;Value=Step0(Value);Value=Step52(Value);'
             b'Value=Step104(Value);return Value;}')
    full = compile_files(imports + entry, graph, 0)
    subset = {f'Layer{i}.ixx': graph[f'Layer{i}.ixx'] for i in (0, 52, 104)}
    minimal = compile_files(b'import Layer0;import Layer52;import Layer104;' + entry, subset, 0)
    if full != minimal or run_program(full) != 42:
        raise AssertionError('unreachable modules affected the Vela image')

    # An aggregate parse exceeds both the byte and token budgets. All
    # bodies must be compiled, including those without callers.
    graph = {}
    imports = bytearray()
    for i in range(28):
        body = f'export int F{i}(){{int n=0;' + 'n+=1;' * 42 + 'return n;}'
        graph[f'M{i}.ixx'] = body.encode().ljust(65536)
        imports.extend(f'import M{i};'.encode())
    main = bytes(imports) + b'int main(){return F0()+F27()-42;}'
    full = compile_files(main, graph, 0)
    if run_program(full) != 42:
        raise AssertionError('lost function across module image compaction')
    compact = {name: data.rstrip() for name, data in graph.items()}
    if compile_files(main, compact, 0) != full:
        raise AssertionError('trivia changed generated module code')
    graph['M25.ixx'] = b'export int Unused(){return Missing;}'
    compile_files(main, graph, 1, b'M25.ixx:1:28:')

    source = b'import Lib;\nint main(){return F(42);}'
    files = {'Lib.ixx': b'// intro\nexport int Early(){return 1;}\n\nexport int F(int x){return x;}'}
    if run_program(compile_files(source, files, 0)) != 42:
        raise AssertionError('second declaration after a discarded body')
    compile_files(source.replace(b'F(42)', b'F()'), files, 1, b'Lib.ixx:4:12:')
    duplicate = b'import Lib;int F(int x){return x+2;} int main(){return F(40);}'
    compile_files(duplicate, files, 1, b'Redefinition of F')
    files['Lib.ixx'] = b'export int F(int);'
    if run_program(compile_files(duplicate, files, 0)) != 42:
        raise AssertionError('an imported declaration was treated as a definition')
    files['Lib.ixx'] = b'export struct R{int& n;R(int& v):n(v){}~R(){n+=42;}};'
    if run_program(compile_files(b'import Lib;int main(){int n=0;{R r(n);}return n;}', files, 0)) != 42:
        raise AssertionError('imported destructor')
    compile_files(b'import Lib;\nint main(){return Missing;}', files, 1, b'.cpp:2:19:')
    files['Lib.ixx'] = b'export int F(int n){return n;}'.ljust(65536)
    if run_program(compile_files(source.ljust(65536), files, 0)) != 42:
        raise AssertionError('full size root plus dependency')


def check_templates(compile_files):
    base = b'export template<class T> T Twice(T x){T v=x;return v+x;}'
    main = b'import Math;int main(){return Twice(21);}'
    concept = b'export template<class T> concept Add = requires(T x){x+x;};'
    for pattern in (
        base,
        b'export template<Add T> T Twice(T x){return x+x;}',
        b'export template<class T> requires Add<T> T Twice(T x){return x+x;}',
        b'export template<class T> T Twice(T x) requires Add<T>{return x+x;}',
        b'export template<class T> requires requires(T x){x+x;} T Twice(T x){return x+x;}',
    ):
        files = {'Traits.ixx': concept, 'Math.ixx': b'import Traits;' + pattern}
        if run_program(compile_files(main, files, 0)) != 42:
            raise AssertionError('selected constrained function')
    def expect(unit, expr):
        image = compile_files(b'import Math;int main(){return ' + expr + b';}', {'Math.ixx': unit}, 0)
        if run_program(image) != 42:
            raise AssertionError(expr)
    overload = base + b'export int Twice(int x){return x+1;}'
    expect(b'int Inc(int& x){x+=1;return x;} export template<class T>T Twice(T x){return Inc(x);}', b'Twice(41)')
    expect(base + b'export template<class T> requires true T Twice(T n){return n+n+2;}', b'Twice(20)')
    expect(overload, b'Twice(41)')
    expect(overload, b'Twice<int>(21)')
    expect(base + b'export template<class U>U Apply(U v){return Twice(v);}', b'Apply(21)')
    expect(b'export template<class T>T Count(T x){if(x==0)return 0;return Count(x-1)+2;}', b'Count(21)')
    discard = b'import Math;int main(){int x=41;Inc<int>(x);return x;}'
    if run_program(compile_files(discard, {'Math.ixx': b'export template<class T>T Inc(T& n){n+=1;return n;}'}, 0)) != 42:
        raise AssertionError('explicit specialization with discarded return')
    bad = b'// instantiate only on use\nexport template<class T>T Twice(T x){return Missing;}'
    expect(bad, b'42')
    compile_files(main, {'Math.ixx': bad}, 1, b'Math.ixx:2:')
    compile_files(main, {'Math.ixx': b'export template<class T>concept No=false;'
                                    b'export template<No T>T Twice(T x){return x+x;}'}, 1, b'No viable overload')
    compile_files(main.replace(b'21', b'true'), {'Math.ixx': base}, 2, b'int type argument')
    compile_files(main, {'Math.ixx': base.replace(b'export ', b'')}, 1, b'Twice')


    def record(fields, body, extra=b''):
        module = b'export template<typename T>struct Box{' + fields + b'};' + extra
        source = b'import Boxes;int main(){' + body + b'}'
        if run_program(compile_files(source, {'Boxes.ixx': module}, 0)) != 42:
            raise AssertionError((fields, body))

    record(b'T x;', b'Box<int> b{42};return b.x;')
    record(b'T x;T Get()const{return x;}', b'Box<int> b{42};return b.Get();')
    record(b'T x;Box(T v):x(v){} T Add(T y){T z=y;return x+z;}',
           b'Box<int> b{40};return b.Add(2);')
    record(b'T x;', b'Box<int> b{42};return Read(b);',
           b'export int Read(Box<int> b){return b.x;}')
    record(b'T x;T y;', b'return Box<int>{1,42}.y;')
    record(b'T x;T Get(){return x;}', b'return 42;')
    record(b'T x;', b'Box<bool> b{true};return b.x+41;')
    record(b'T x;', b'Box<bool> b{false};b.x=42;return b.x+41;')
    methods = b'T x;T Get(){return x;} T Id(T n){T v=n;return v;}'
    record(methods, b'Box<bool> a{true};Box<int> b{41};return b.Get()+a.Get();')
    record(methods, b'Box<int> b{41};Box<bool> a{true};return b.Get()+a.Get();')
    record(methods, b'Box<bool> a{false};return a.Id(42)+41;')
    record(methods, b'return Box<int>{41}.Get()+Box<bool>{true}.Get();')
    record(b'T x;Box(T n):x(n){}', b'Box<bool> a(42);Box<int> b(41);return b.x+a.x;')
    record(b'T x;T Get(){return x+42;}', b'Box<bool> a{false};return a.Get()+41;')
    record(b'T x;int F(T n){return n+41;}', b'Box<bool> a{false};return a.F(9);')
    record(b'T x;int F(){T n=9;return n+41;}', b'Box<bool> a{false};return a.F();')
    compile_files(b'import Boxes;int main(){Box<long> a{42};return 42;}',
                  {'Boxes.ixx': b'export template<class T>struct Box{T x;};'}, 2, b'int/bool')

    record(b'T x;int Set(T& a){a=42;return a+41;}',
           b'Box<bool> b{false};bool q=false;return b.Set(q);')
    record(b'T x;int Set(T* a){*a=42;return *a+41;}',
           b'Box<bool> b{false};return b.Set(&b.x);')
    record(b'T& x;Box(T& a):x(a){} int Set(){x=42;return x+41;}',
           b'bool q=false;Box<bool> b(q);return b.Set();')
    record(b'T x;int Get(){T* p=&x;*p=42;return x;}',
           b'Box<int> a{0};Box<bool> b{false};return a.Get()+b.Get()-1;')
    record(b'T x;', b'bool a=false;bool& r=a;bool* p=&r;*p=42;return a+41;')
    record(b'T x;', b'bool b=false;return Set(b)+41;',
           b'export bool Set(bool& b){b=42;return b;}')

    def pair(module, body):
        source = b'import Pairs;int main(){' + body + b'}'
        if run_program(compile_files(source, {'Pairs.ixx': module}, 0)) != 42:
            raise AssertionError((module, body))

    pair(b'export template<class X,typename Y=int>class Pair{public:X a;Y b;'
         b'X Sum(){Y tmp=b;return a+tmp;}};', b'Pair<int> p{40,2};return p.Sum();')
    pair(b'export template<class T>concept Add=requires(T n){n+n;};'
         b'export template<Add X,Add Y>struct Pair{X a;Y b;};',
         b'Pair<int,int> p{40,2};return p.a+p.b;')
    pair(b'export template<class X=int,typename Y=int>struct Pair{X a;Y b;};',
         b'Pair<> p{40,2};return p.a+p.b;')
    partial = (b'export template<class A,class B>struct P{A x;B y;A Get(){return x;}};'
               b'export template<class T>struct P<T,bool>{T v;T Get(){return v+1;}};')
    pair(partial, b'P<int,bool> a{41};return a.Get();')
    pair(b'export template<class X,class Y>struct P{X x;Y y;};'
         b'export template<class T>struct P<T,T>{T a;T Get(){return a;}};',
         b'P<int,int> a{41};P<bool,bool> b{true};return a.Get()+b.Get();')
    pair(b'export template<class X,class Y,class Z>struct Tri{X x;Y y;Z z;int Sum(){return x+y+z;}};',
         b'Tri<int,bool,bool> a{39,true,true};Tri<bool,bool,bool> b{false,true,false};'
         b'return a.Sum()+b.Sum();')
    pair(partial, b'P<int,int> b{20,0};P<int,bool> a{21};return a.Get()+b.Get();')
    mixed = b'export template<class X,typename Y=bool>struct Pair{X a;Y b;};'
    pair(mixed, b'Pair<int> p{41,true};return p.a+p.b;')
    pair(mixed, b'Pair<int,bool> p{41,false};p.b=-p.a;return p.a+p.b;')
    pair(mixed, b'Pair<int,bool> p{42,true};p.b=p.a-42;return p.a+p.b;')
    pair(mixed, b'Pair<int,bool> p{41,true};Pair<int,bool> q=p;return q.a+q.b;')
    pair(mixed, b'return Pair<int,bool>{41,true}.b+41;')


def check_modules(compile_files):
    check_templates(compile_files)
    check_module_images(compile_files)
    graph = {
        'Math/Scale.ixx': b'// base\nexport int Double(int v){return v*2;}',
        'Math/Left.ixx': b'export import Math.Scale; export int Left(){return Double(10);}',
        'Math/Right.ixx': b'import Math.Scale; export int Right(){return Double(11);}',
    }
    main = b'/* project */ import Math.Left; import Math.Right; import Math.Left; int main(){return Left()+Right();}'
    if run_program(compile_files(main, graph, 0)) != 42:
        raise AssertionError('diamond imports')
    record = b'import std.utility; import Types.T; int main(){T a(40);T b=std::move(a);return a.x+b.x;}'
    if run_program(compile_files(record, {'Types/T.ixx': b'export ' + BOTH}, 0)) != 42:
        raise AssertionError('imported move constructor')
    unit = b'import A; int main(){return 0;}'
    compile_files(unit, {'A.ixx': b'import B;', 'B.ixx': b'import A;'}, 1, b'cyclic import')
    compile_files(unit, {}, 6, b'A.ixx')
    chain = {f'N{i}.ixx': f'import N{i+1};'.encode() for i in range(256)}
    compile_files(b'import N0; int main(){return 0;}', chain, 3, b'module graph capacity')
    check_visibility(compile_files)
    compile_files(unit, {'A.ixx': b'export int F(){return Unknown;}'}, 1, b'A.ixx:1:23:')
    compile_files(unit, {'A.ixx': b' ' * 65537}, 0)
    compile_files(unit, {'A.ixx': b' ' * (1024 * 1024 + 1)}, 3, b'capacity')
    compile_files(b'import ../A; int main(){return 0;}', {}, 1, b'invalid module path')
    compile_files(b'import A;\nint main(){return Missing;}', {'A.ixx': b'// comment\n'}, 1, b'.cpp:2:19:')


def check_cache(build, corrupt):
    main = b'import B; int main(){return Result();}'
    graph = {'A.ixx': b'export int Add(int x){return x+1;}',
             'B.ixx': b'import A; export int Result(){return Add(Add(40));}'}

    def compare(value, writes):
        image, changed = build(main, graph, 0)
        if changed != writes or run_program(image) != value:
            raise AssertionError(('cache', changed, writes, value))
        return image

    cold = compare(42, 2)
    if compare(42, 0) != cold:
        raise AssertionError('cache replay changed executable')
    graph['A.ixx'] = b'export int Add(int x){return x+x-x+2;}'
    changed = compare(44, 1)
    if changed != compare(44, 0):
        raise AssertionError('relocation changed executable')
    corrupt()
    if compare(44, 2) != changed:
        raise AssertionError('failed to rebuild damaged cache')
    graph['A.ixx'] = b'export int Sub(int x){return x-2;}'
    build(main, graph, 1)
    record = b'import std.utility; import T; int main(){T a(40);T b=std::move(a);return a.x+b.x;}'
    files = {'T.ixx': b'export ' + BOTH}
    first, writes = build(record, files, 0)
    second, hits = build(record, files, 0)
    if first != second or writes != 1 or hits or run_program(second) != 42:
        raise AssertionError('record replay')

    # Shift both code addresses and declaration numbers under the right
    # branch. The duplicate private names intentionally share a spelling.
    main = b'import Left; import Right; int main(){return Left()+Right();}'
    graph = {
        'X.ixx': b'int Helper(){return 10;} export int X(){return Helper();}',
        'Left.ixx': b'import X; export int Left(){return X();}',
        'Y.ixx': b'int Helper(){return 16;} export int Y(){return Helper();}',
        'Right.ixx': b'import Y; export int Right(){return Y()+Y();}',
    }
    compare(42, 4)
    graph['X.ixx'] = (b'export int Ref(int& x){return x;} struct Local{int x;};'
                      b'int Helper(){return 11;} export int X(){return Helper();}')
    normal = compare(43, 2)
    main = b'import Right; import Left; int main(){return Left()+Right();}'
    compare(43, 0)
    graph['Join.ixx'] = b'import Left; import Right; export int Sum(){return Left()+Right();}'
    main = b'import Right; import Join; int main(){return Sum();}'
    compare(43, 1)
    main = b'import Left; import Join; int main(){return Sum();}'
    compare(43, 0)
    main = b'import Left; import Right; int main(){return Left()+Right();}'
    if compare(43, 0) != normal:
        raise AssertionError('branch order changed executable')
    graph['X.ixx'] = b'int Helper(){return 10;} export int X(){return Helper();}'
    compare(42, 2)
    main = b'import Left; import T; int main(){T a(40);return a.x+Left();}'
    graph.update(files)
    compare(50, 0)
    main = b'import Left; int main(){return Helper();}'
    build(main, graph, 1)

    # Reload the entire interface before the first semantic pass. Check
    # that the compacted name still maps to its original declaration.
    graph = {'Scalar.ixx': (b'// original location\nexport int Add(int& x){x+=1;return x;}'
                            b'export int Add(){return 1;}'
                            b'export int Read(const int* x){return *x;}')}
    main = b'import Scalar; int main(){int x=40; Add(x); return Read(&x)+Add();}'
    cold = compare(42, 1)
    if cold != compare(42, 0):
        raise AssertionError('restored scalar signatures')
    build(b'import Scalar; int main(){return Add(42);}', graph, 1, b'No viable overload')
    build(b'import Scalar; int Add(int& x){return x;} int main(){return 0;}',
          graph, 1, b'Scalar.ixx:2:12:')
    graph['Box.ixx'] = b'import Scalar; export struct Box{int x;int Value(){return Add(x);}};'
    main = b'import Box; int main(){Box b{41};return b.Value();}'
    cold = compare(42, 1)
    if cold != compare(42, 0):
        raise AssertionError('record after scalar prefix')

    # Rebind the same type in return, value and reference positions after
    # another import changes all its arena indices.
    graph = {
        'Pair.ixx': (b'// exported record\nexport struct Pair{int x; int y; '
                     b'int Sum() const {return x+y;}};'),
        'Factory.ixx': (b'export import Pair; export Pair Make(int x){Pair p{x,2};return p;}'
                        b'export int Read(const Pair& p){return p.Sum();}'),
        'Other.ixx': b'struct Pair{int x;}; export int Other(){Pair p{1};return p.x;}',
    }
    main = b'import Factory;int main(){Pair p=Make(40);return Read(p);}'
    cold = compare(42, 2)
    if cold != compare(42, 0):
        raise AssertionError('record signatures changed executable')
    main = b'import Other;import Factory;int main(){Pair p=Make(39);return Read(p)+Other();}'
    compare(42, 1)
    main = b'import Factory;import Other;int main(){Pair p=Make(39);return Read(p)+Other();}'
    compare(42, 0)
    build(b'import Factory;int main(){Pair p{1,2};return p.Sum(7);}', graph, 1, b'Pair.ixx:2:')
    build(b'import Other;int main(){Pair p{42};return p.x;}', graph, 1, b'Pair')
    graph['Pair.ixx'] = graph['Pair.ixx'].replace(b'x+y', b'x+y+1')
    compare(43, 2)
    graph['Guard.ixx'] = b'export struct Guard{int x;Guard(int a):x(a){}~Guard(){x=0;}};'
    main = b'import Pair;import Guard;int main(){Pair p{40,1};Guard g(p.Sum());return g.x;}'
    cold = compare(42, 1)
    if cold != compare(42, 0):
        raise AssertionError('retained destructor')

    graph = {'Resource.ixx': b'export ' + MOVE_ONLY,
             'Write.ixx': b'export ' + ASSIGNABLE.replace(b'operator=', b'operator  =')}
    main = (b'import Resource;import std.utility;int main(){int n=0;'
            b'{R a(n,12);R b(n,30);a=std::move(b);}return n;}')
    cold = compare(42, 1)
    if cold != compare(42, 0):
        raise AssertionError('move assignment or destructor changed after replay')
    build(b'import Resource;int main(){int n=0;R a(n,2);R b(n,5);a=b;return n;}',
          graph, 1, b'Call to deleted function')
    build(b'import Resource;int main(){int n=0;R a(n,2);R b=a;return n;}',
          graph, 1, b'Resource.ixx:')
    main = b'import Write;import Resource;int main(){T a(1);T b(41);a=b;return a.x;}'
    compare(42, 1)
    main = (b'import Resource;import Write;import std.utility;'
            b'int main(){T a(1);T b(42);a=std::move(b);return a.x+b.x;}')
    compare(42, 0)
    graph['Write.ixx'] = b'export ' + ASSIGNABLE.replace(b'x=a.x+1', b'x=a.x+2')
    main = b'import Write;import Resource;int main(){T a(1);T b(41);a=b;return a.x;}'
    compare(43, 1)
    graph['Extra.ixx'] = b'export int Extra(int x); export int Extra(int x){return x+1;}'
    main = b'import Write;import Extra;int main(){T a(41);return Extra(a.x);}'
    cold = compare(42, 1)
    if cold != compare(42, 0):
        raise AssertionError('full chart recovery after retained records')

    graph = {
        'Boxes.ixx': b'export template<class T>struct Box{T x;Box(T n):x(n){} T Get(){return x;}};',
        'A.ixx': b'import Boxes;export int A(){Box<int> a{20};return a.Get();}',
        'B.ixx': b'import Boxes;export int B(){Box<int> b{22};return b.Get();}',
    }
    main = b'import A;import B;int main(){return A()+B();}'
    compare(42, 3)
    compare(42, 0)
    main = b'import B;import A;int main(){return A()+B();}'
    if compare(42, 0) != build(main, graph, 0, cached=False)[0]:
        raise AssertionError('duplicate class template methods')
    main = b'import B;int main(){return B();}'
    compare(22, 0)
    graph['Boxes.ixx'] = graph['Boxes.ixx'].replace(b'return x;', b'return x+1;')
    compare(23, 2)

    graph = {
        'Pairs.ixx': b'export template<class X,typename Y=int>struct Pair{X a;Y b;'
                     b'X Sum(){Y tmp=b;return a+tmp;}};',
        'Left.ixx': b'import Pairs;export int Left(){Pair<int> p{19,1};return p.Sum();}',
        'Right.ixx': b'import Pairs;export int Right(){Pair<int,int> p{20,2};return p.Sum();}',
    }
    main = b'import Left;import Right;int main(){return Left()+Right();}'
    compare(42, 3)
    main = b'import Right;import Left;int main(){return Left()+Right();}'
    if compare(42, 0) != build(main, graph, 0, cached=False)[0]:
        raise AssertionError('defaulted template arguments changed method identity')
    graph['Pairs.ixx'] = graph['Pairs.ixx'].replace(b'a+tmp', b'a+tmp+1')
    compare(44, 3)
    graph = {
        'Flags.ixx': b'export template<class X,typename Y=bool>struct Flag{X a;Y b;};',
        'UseFlags.ixx': b'import Flags;export int Read(){Flag<int> p{41,false};p.b=p.a;return p.a+p.b;}',
    }
    main = b'import UseFlags;int main(){return Read();}'
    compare(42, 2)
    compare(42, 0)
    graph['Flags.ixx'] = graph['Flags.ixx'].replace(b'Y=bool', b'Y=int')
    compare(82, 2)

    graph = {
        'Choices.ixx': b'export template<class T>struct Choice{T x;T Get(){return x+1;}};',
        'Numbers.ixx': b'import Choices;export int Number(){Choice<int> a{40};return a.Get();}',
        'Bits.ixx': b'import Choices;export int Bit(){Choice<bool> a{true};return a.Get();}',
    }
    main = b'import Numbers;import Bits;int main(){return Number()+Bit();}'
    compare(42, 3)
    main = b'import Bits;import Numbers;int main(){return Number()+Bit();}'
    if compare(42, 0) != build(main, graph, 0, cached=False)[0]:
        raise AssertionError('specialization code depends on module traversal')
    main = b'import Bits;int main(){return Bit();}'
    compare(1, 0)
    graph = {
        'Shapes.ixx': b'export template<class A,class B>struct P{A x;B y;A Get(){return x;}};'
                      b'export template<class T>struct P<T,bool>{T v;T Get(){return v+1;}};',
        'Normal.ixx': b'import Shapes;export int Normal(){P<int,int> p{20,0};return p.Get();}',
        'Special.ixx': b'import Shapes;export int Special(){P<int,bool> p{21};return p.Get();}',
    }
    main = b'import Normal;import Special;int main(){return Normal()+Special();}'
    compare(42, 3)
    main = b'import Special;import Normal;int main(){return Normal()+Special();}'
    if compare(42, 0) != build(main, graph, 0, cached=False)[0]:
        raise AssertionError('partial specialization changed after cache replay')
    graph['Shapes.ixx'] = graph['Shapes.ixx'].replace(b'v+1', b'v+2')
    compare(43, 3)

    # Sixty independent type-parameter decisions exceed the old fixed
    # selection buffer. Only the first of these templates needs code.
    graph = {f'Trio{i}.ixx': (f'export template<class A,class B,class C>struct Tri{i}'
                             '{A x;B y;C z;int Sum(){return x+y+z;}};').encode()
             for i in range(20)}
    main = (''.join(f'import Trio{i};' for i in range(20))
            + 'int main(){Tri0<int,int,bool> t{40,1,true};return t.Sum();}').encode()
    cold = compare(42, 20)
    if compare(42, 0) != cold:
        raise AssertionError('large template interface changed during replay')

    # A target and a layout above 255 must survive the compact import
    # index, generated rel32 fixups and replay of a cached caller.
    for records in (False, True):
        graph = {}
        for i in range(6):
            source = ''.join(f'export struct R{j}{{int x;}};' if records else
                             f'export int F{j}(){{return {j};}}'
                             for j in range(45*i, 45*(i+1)))
            graph[f'Large{i}.ixx'] = source.encode()
        imports = ''.join(f'import Large{i};' for i in range(6)).encode()
        body = b'R269 a{42};return a.x;' if records else b'return F269()-227;'
        graph['Aggregate.ixx'] = imports + b'export int Total(){' + body + b'}'
        main = b'import Aggregate;int main(){return Total();}'
        cold = compare(42, 7)
        if compare(42, 0) != cold:
            raise AssertionError('wide symbol or layout tag truncated')

    # The last parameter uses the high bit in the specialization key.
    # Both consumers share one variant but only one needs the other.
    params = b','.join(b'class P%d' % i for i in range(16))
    one = b'W<' + b'int,' * 15 + b'bool>'
    two = b'W<' + b'bool,' * 15 + b'int>'
    graph = {
        'Wide.ixx': b'export template<' + params + b'>struct W{P15 x;P15 Get(){return x+1;}'
                     b'int Value(){return Get()+1;}};',
        'Both.ixx': b'import Wide;export int Both(){' + one + b' a{true};' + two
                    + b' b{36};return a.Value()+b.Value();}',
        'Bit.ixx': b'import Wide;export int Bit(){' + one + b' a{true};return a.Value();}',
    }
    main = b'import Both;import Bit;int main(){return Both()+Bit();}'
    compare(42, 3)
    main = b'import Bit;import Both;int main(){return Both()+Bit();}'
    if compare(42, 0) != build(main, graph, 0, cached=False)[0]:
        raise AssertionError('sparse specialization replay changed code')
    graph['Both.ixx'] = graph['Both.ixx'].replace(b'36', b'37')
    compare(43, 1)
    main = b'import Bit;int main(){return Bit();}'
    compare(2, 0)

    # Both consumers need the same instance. Each BMI must work on its
    # own, even if another sibling originally supplied the machine code.
    graph = {
        'Traits.ixx': b'export template<class T>concept Add=requires(T n){n+n;};',
        'Math.ixx': b'import Traits;export template<Add T>T Twice(T x){return x+x;}',
        'Low.ixx': b'import Math;export int Low(){return Twice(10);}',
        'High.ixx': b'import Math;export int High(){return Twice<int>(11);}',
    }
    main = b'import Low;import High;int main(){return Low()+High();}'
    compare(42, 4)
    compare(42, 0)
    main = b'import High;import Low;int main(){return Low()+High();}'
    if compare(42, 0) != build(main, graph, 0, cached=False)[0]:
        raise AssertionError('specialization linked twice')
    main = b'import High;int main(){return High();}'
    compare(22, 0)
    graph['Math.ixx'] = graph['Math.ixx'].replace(b'x+x', b'x+x+1')
    compare(23, 2)
    graph['Traits.ixx'] = b'export template<class T>concept Add=false;'
    build(main, graph, 1, b'No viable overload')

    graph = {
        'One.ixx': b'export template<class T>T One(T x){return x+1;}',
        'Two.ixx': b'export template<class T>T Two(T x){return x+x;}',
        'Use.ixx': b'import One;import Two;export int Answer(){return Two(One(20));}',
    }
    for first, writes in [(b'One', 3), (b'Two', 0)]:
        main = b'import ' + first + b';import Use;int main(){return Answer();}'
        if compare(42, writes) != build(main, graph, 0, cached=False)[0]:
            raise AssertionError('specialization order differs from clean image')


def check_program(compiler):
    import subprocess

    def compile_source(source, app='dev.luna.test', expected=0):
        result = subprocess.run([compiler, '--emit=vela', '--app-id', app],
                                input=source, capture_output=True, timeout=10)
        if result.returncode != expected or (expected and (result.stdout or not result.stderr)):
            raise AssertionError((source, app, result.returncode, result.stderr[:512]))
        return result.stdout

    sample = b'int main(){return 6 * 7;}'
    from tempfile import TemporaryDirectory

    def compile_files(source, modules, expected, diagnostic=b''):
        with TemporaryDirectory() as directory:
            root = Path(directory)
            for name, content in modules.items():
                file = root / name
                file.parent.mkdir(parents=True, exist_ok=True)
                file.write_bytes(content)
            main = root / 'My File.cpp'
            main.write_bytes(source)
            result = subprocess.run([compiler, '--emit=vela', main], capture_output=True, timeout=10)
            if result.returncode != expected or diagnostic not in result.stderr or (expected and result.stdout):
                raise AssertionError((source, expected, result.returncode, result.stderr[:512]))
            return result.stdout

    check_modules(compile_files)
    with TemporaryDirectory() as directory:
        root = Path(directory)
        main = root / 'My File.cpp'

        def build(source, files, expected, diagnostic=b'', cached=True):
            main.write_bytes(source)
            for name, content in files.items():
                (root / name).write_bytes(content)
            old = {p: p.stat().st_ino for p in root.glob('*.lbmi')}
            options = ['--cache-dir', root] if cached else []
            result = subprocess.run([compiler, '--emit=vela', *options, main],
                                    capture_output=True, timeout=10)
            if (result.returncode != expected or diagnostic not in result.stderr
                    or (expected and (result.stdout or not result.stderr))):
                raise AssertionError((expected, result.returncode, result.stderr[:512]))
            return result.stdout, sum(old.get(p) != p.stat().st_ino for p in root.glob('*.lbmi'))

        def corrupt():
            for i, slot in enumerate(root.glob('*.lbmi')):
                data = bytearray(slot.read_bytes())
                data[-1] ^= 1
                slot.write_bytes(data if i else data[:12])

        check_cache(build, corrupt)
    original = compile_source(sample)
    if original != compile_source(sample):
        raise AssertionError('non-deterministic Vela image')
    for source, app, value in [(sample, 'dev.luna.test', 42),
                               (b'int main(){return (7-9)*3;}', 'dev.luna.test', -6),
                               (b'int main(){return 255 & 12;}', 'dev.luna.other', 12)]:
        image = compile_source(source, app)
        if image[64:96] != derive_module_id(bytes(32), app, 'main'):
            raise AssertionError('wrong module ID')
        meta = parse_vela(image, expect_isa=1, expect_page_shift=12)
        if [segment['class'] for segment in meta['maps']] != [1]:
            raise AssertionError('expected one RX segment')
        actual = run_program(image)
        if actual != value:
            raise AssertionError((source, actual, value))
    check_helpers(compile_source)
    check_bindings(lambda source, status: compile_source(source, expected=status))
    # Reverse the argument order across both register and stack slots.
    # Keep one incoming value live across the nested call.
    for count in range(1, 16):
        params = ','.join(f'int x{i}' for i in range(count))
        total = '+'.join(f'x{i}*{i+1}' for i in range(count))
        args = ','.join(f'x{i}' for i in reversed(range(count)))
        values = ','.join(str(i + 2) for i in range(count))
        source = (f'int F({params}){{return {total};}} '
                  f'int G({params}){{return F({args})+x0;}} '
                  f'int main(){{return G({values});}}').encode()
        expected = sum((count + 1 - i) * (i + 1) for i in range(count)) + 2
        if run_program(compile_source(source)) != expected:
            raise AssertionError(('argument order', count))
    compile_source(b'int F(int a){return F(a);} int main(){return F(1);}', expected=2)
    compile_source(b'int F(int a){return a;} int main(){return F(1,2);}', expected=1)
    compile_source(sample, 'invalid', 64)
    compile_source(sample, 'a.' + 'x' * 126, 64)
    compile_source(b'long Add(long x){return x;}', expected=2)
    compile_source(b'int Other(){return 1;}', expected=2)
    compile_source(b'int main(){return missing;}', expected=1)
    print('Native Vela emission, identity, launch and rejection checks passed')


def check(path):
    data = path.read_bytes()
    for source, expected in [(b'long F(long a){return a+1;}', 0), (b'int x = missing;', 1),
                             (b'int a = ;', 1), (b'', 64), (b' ' * 65537, 64)]:
        status = execute(data, source)
        if status != expected:
            raise AssertionError((source[:64], status, expected))
    print('Vela launch and semantic checks passed')


if __name__ == '__main__':
    check(Path(sys.argv[1]))
