# Проверка конструкций

Каждая строка — самостоятельный вход для `lunac --target=linux --check -e`. Флаг `--experimental` выключен. Код означает первую диагностику при отказе. Принятый пример не гарантирует генерацию кода, исполнение или поддержку всех вариантов конструкции.

| Конструкция | 26 | 29 | Исходный текст |
|---|---|---|---|
| Ссылки и перегрузки | принят | принят | `int f(int& x){return x;} int f(double x){return 2;} int g(){int n=1; return f(n);}` |
| Указатели на члены | LGT-00260006 | LGT-00260006 | `struct S{int n;}; int f(S s){int S::*p=&S::n; return s.*p;}` |
| Пользовательский литерал | LGT-00260006 | LGT-00260006 | `constexpr auto operator""_k(unsigned long long x){return x*1000;} static_assert(2_k==2000);` |
| Структурные привязки | принят | принят | `struct S{int x,y;}; int f(S s){auto [a,b]=s; return a+b;}` |
| Диапазонный for | принят | принят | `int f(){int a[]={1,2}; int n=0; for(int x:a){n+=x;} return n;}` |
| Лямбда с захватом | принят | принят | `int f(int x){return [x](int y){return x+y;}(1);}` |
| Виртуальный вызов | принят | принят | `struct B{virtual int f(){return 0;}}; struct D:B{int f() override{return 1;}}; int g(B& b){return b.f();}` |
| Исключения | принят | принят | `int f(){try{throw 7;}catch(int n){return n;}}` |
| Концепт и ограничение | принят | принят | `template<class T> concept Add = requires(T v){v+v;}; template<Add T> T twice(T x){return x+x;} int f(){return twice(2);}` |
| Свёртка пакета | принят | принят | `template<class... T> constexpr int sum(T... x){return (x + ...);} static_assert(sum(1,2,3)==6);` |
| Индексация пакета | принят | принят | `template<class... T> using First=T...[0]; static_assert(sizeof(First<char,int>)==1);` |
| Вычисления при компиляции | принят | принят | `consteval int f(int n){return n*n;} static_assert(f(7)==49);` |
| Раскрытие цикла | принят | принят | `consteval int f(){int s=0; template for(auto x : {1,2,3}){s+=x;} return s;} static_assert(f()==6);` |
| Отражение и подстановка | принят | принят | `template<bool b> using pick = [: b ? ^^int : ^^char :]; static_assert(sizeof(pick<false>)==1);` |
| Контракт функции | принят | принят | `int square(int n) pre(n>=0) post(r: r>=0) {return n*n;}` |
| Явная восьмеричная запись | LGT-00010024 | принят | `static_assert(0o17 == 15);` |
| Константная структурная привязка | принят | принят | `struct point {int x,y;}; constexpr auto [x,y]=point{4,8}; static_assert(x*y==32);` |
| Разнородный пакет в template for | принят | принят | `template<class... t> constexpr int f(t... a){int n=0;template for(auto x : {a...}) { n+=sizeof(x); } return n;} static_assert(f(1,'x')==sizeof(int)+1);` |
| Локальный атрибут indeterminate | принят | принят | `int f(){ int x [[indeterminate]]; x=9; return x; }` |
| Друзья из пакета типов | принят | принят | `template<class... t> class vault { friend t...; static constexpr int key=9; }; struct a { static constexpr int get(){return vault<a>::key;} }; static_assert(a::get()==9);` |
| Опущенные скобки массива структур | принят | принят | `struct cell{int x,y;}; constexpr cell a[]={1,2,3,4}; static_assert(a[1].y==4);` |
| Чтение после завершения времени жизни | LGT-00110008 | LGT-00110008 | `constexpr int x = []{ using t=int; int a=2; a.~t(); return a; }();` |
| Постфиксный инкремент по умолчанию | принят | принят | `struct n{int x; constexpr n& operator++(){++x;return *this;} n operator++(int)=default;}; constexpr bool f(){n a{6}; auto b=a++;return a.x==7 && b.x==6;} static_assert(f());` |
| Квалификатор && у присваивания по умолчанию | принят | LGT-00040002 | `struct x {x& operator=(const x&) && =default;};` |
| Выбрасывающий исключение operator delete | принят | LGT-00040002 | `struct x{static void operator delete(void*) noexcept(false);};` |
| Указатель на отражение | LGT-00260006 | принят | `constexpr auto t=^^int; constexpr auto p=&t; static_assert(*p==^^int);` |
| Атрибут Luna | принят | принят | `[[luna_comptime]] int square(int n){return n*n;} static_assert(square(3)==9);` |
| Препроцессор | LGT-00010003 | LGT-00010003 | `#define VALUE 4`<br>`static_assert(VALUE==4);` |
| Заведомо ложное утверждение | LGT-00040016 | LGT-00040016 | `static_assert(1==2);` |
