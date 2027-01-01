/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import pal.nextos.process;
export import Native.Features;

export namespace luna::native
{
    using Word = unsigned long long;
    using Signed = long long;
    using Byte = unsigned char;
    using Id = unsigned;

    // Pools are backed by a demand-paged NextOS VM object. Indices start at
    // one so that a missing edge is also a valid, zero-filled sentinel.
    constexpr Id SourceLimit = 16 * 1024 * 1024;
    constexpr Id TokenLimit = 2400000;
    constexpr Id ModuleLimit = 1024;
    constexpr Id InternerSize = 262144;
    constexpr Id TypeLimit = 65536;
    constexpr Id ScopeLimit = 131072;
    constexpr Id SymbolLimit = 200000;
    constexpr Id SymbolBuckets = 262144;
    constexpr Id FunctionLimit = 32768;
    constexpr Id ParameterLimit = 131072;
    constexpr Id ArgumentLimit = 48;
    constexpr Id NodeLimit = 131072;
    constexpr Id LabelLimit = 262144;
    constexpr Id FixupLimit = 1048576;
    constexpr Id ImageLimit = 48 * 1024 * 1024;
    constexpr Id DataLimit = 16 * 1024 * 1024;

    struct Token
    {
        Id Kind;
        Id Begin;
        Id Length;
        Id Link;
    };

    struct Module
    {
        char Path[224];
        Id Length;
        Id Start;
        Id End;
        Id First;
        Id Last;
        Id Body;
        Id State;
        bool Input;
        bool Named;
        bool PrivateFragment;
        Id Prefix;
        Id Stem;
        Id Primary;
        Word Visible[ModuleLimit / 64];
        Word Exports[ModuleLimit / 64];
    };

    constexpr Id PatternLimit = 4096;
    constexpr Id InstanceLimit = 16384;
    constexpr Id GenericLimit = 48;
    constexpr Id KeyLimit = GenericLimit + 256;
    constexpr Id KeyStorage = InstanceLimit * GenericLimit;
    constexpr Id SpecializationLimit = 128;

    struct Pattern
    {
        Id Names[GenericLimit];
        Id Types[GenericLimit];
        Id Defaults[GenericLimit];
        Id Constraints[GenericLimit];
        Id ConstraintArgs[GenericLimit];
        Id Requires;
        Id Count;
        Id First;
        Id Body;
        Id Owner;
        Id SymbolId;
        Id Arguments;
        Id ClosureStart;
        Id Partial;
        Id Guide;
        Id MemberOf[GenericLimit];
        Id Templates[GenericLimit];
        bool Packs[GenericLimit];
        Id Pack;
    };

    // Store only the keys that belong to each instance. Temporary buffers
    // are shared by nesting depth and never become part of an instance.
    struct SpecializationFrame
    {
        Word Keys[KeyLimit];
        Word Deduced[KeyLimit];
        Word Selected[KeyLimit];
        Word Flat[KeyLimit];
    };

    struct Instance
    {
        Word* Keys;
        Id KeyCount;
        Id PatternId;
        Id Result;
        Id Next;
        bool Rejected;
    };

    struct Type
    {
        Id Kind;
        Id Size;
        Id Align;
        Id Base;
        Id Count;
        Id Scope;
        Id First;
        Id Last;
        Id LastBits;
        Id DispatchCount;
        Id FirstMethod;
        Id VTable;
        Id TypeInfo;
        Id ExceptionDestructor;
        Id CompleteDestructor;
        Id CatchMatch;
        bool Thrown;
        bool PublicBase;
        bool ProtectedBase;
        bool VirtualBase;
        Id VirtualBases;
        Id VirtualTail;
        Id BaseBytes;
        Id RootMarker;
        Id InitialState;
        Id Conversion;
        Id Enclosing;
        Id DefinitionToken;
        Id Definition;
        Id Declaration;
        Id Generic;
        Id Inherited;
        Id Constructor;
        Id Destructor;
        Id Pointer;
        Id Reference;
        Id RValueReference;
        Id Unqualified;
        Id Cv;
        Id QualifiedTypes[3];
        Id Flags;
    };

    struct Scope
    {
        Id Parent;
        Id Barrier;
        Id Record;
        Id FirstUsing;
        Id FirstFriend;
        Id Owner;
        bool ClosureScope;
    };

    struct Symbol
    {
        Id Kind;
        Id Name;
        Id Scope;
        Id TypeId;
        Id ModuleId;
        Id TokenId;
        Id Next;
        Id Linked;
        Id Member;
        Id AnonymousUnion;
        bool VirtualBase;
        bool Uninitialized;
        bool IndirectValue;
        bool BlockStatic;
        Id BitShift;
        Id BitWidth;
        Word Annotations;
        Id Previous;
        Id InitFunction;
        Id FiniFunction;
        Id ObjectCv;
        Id PointedCv;
        Id Alignment;
        Id Offset;
        Id Init;
        Id Flags;
        Id Label;
        Word Value;
    };

    struct Parameter
    {
        Id Name;
        Id Constraint;
        Id TypeId;
        Id Init;
        Id ObjectCv;
        Id PointedCv;
    };

    struct Function
    {
        Id SymbolId;
        Id Owner;
        Id First;
        Id Count;
        Id Body;
        Id Contracts;
        Id ContractFirst;
        Id DeleteToken;
        Id Origin;
        Id InstanceId;
        Id DeducedResult;
        bool PlaceholderResult;
        bool Constrained;
        bool ExplicitDeclaration;
        bool ExplicitDefinition;
        Id Variants;
        Id ObjectName;
        Id PackName;
        Id PackStart;
        Id PackCount;
        Id VirtualSlot;
        Id VirtualThunk;
        Id NextMethod;
        Id Initializers;
        Id Delegates;
        Id Flags;
        Id Label;
        Id LocalBytes;
        Id CodeEnd;
        bool Frameless;
        bool AddressTaken;
        Id CallGate;
        Id GateResult;
        Id ExceptionTable;
        Id ProtectedEntry;
        Id FramePatch;
        Id SpillCount;
        Id End;
    };

    struct Node
    {
        Id Op;
        Id TypeId;
        Id Left;
        Id Right;
        Id Third;
        Id Next;
        Id Slot;
        Id Flags;
        Word Value;
    };

    // The completed prefix of an object with an implicit constructor.
    // These are compiler-side records. A loop over an array also needs
    // the address of the current element in the generated stack frame.
    struct PartialObject
    {
        Id TypeId;
        Id Address;
        Id VirtualTail;
        Id Last;
        Id Cursor;
        bool Primary;
    };

    struct Materialized
    {
        Id Object;
        Id Guard;
    };

    struct Label
    {
        Id Name;
        Id Symbol;
        Id Section;
        Id Offset;
        Id CommonAlignment;
    };

    struct Fixup
    {
        Id Section;
        Id Site;
        Id Target;
        Id Addend;
    };

    struct CallSite
    {
        Id Start;
        Id Length;
        Id Landing;
        Id Handler;
    };

    struct Handler
    {
        Id Label;
        Id Depth;
        Id First;
        Id Count;
        Id Object;
        Id TypeSlot;
        Id Spill;
    };

    struct ExceptionSpill
    {
        Id FunctionId;
        Id Area;
        Id Site;
    };

    struct Suspension
    {
        Id Source;
        Id Object;
        Id Awaiter;
        Id Prepare;
        Id Ready;
        Id Suspend;
        Id Resume;
        bool Final;
    };

    struct Coroutine
    {
        Id Handle;
        Id Promise;
        Id Finish;
        Id Free;
        Id Storage;
        Id SizePatch;
        Id OffsetPatch;
        Id HeaderBytes;
        Id Alignment;
        Id Retained;
        Id Count;
    };

    constexpr Id LeafEntry = 0;
    constexpr Id LeafHeader = 1;
    constexpr Id LeafBody = 2;
    constexpr Id LeafExit = 3;
    constexpr Id LeafRejected = 4;

    constexpr Id LoopValueLimit = 16;

    struct LoopTrace
    {
        Id Labels;
        Id Fixups;
        Id Begin;
        Id Test;
        Id Step;
        Id Guard;
        Id Continue;
        Id GuardAt;
        Id Count;
        Id Locals[LoopValueLimit];
        Id Values[LoopValueLimit];
    };

    struct LeafPlan
    {
        Id First;
        Id Second;
        Id Third;
        Id Local[2];
        Id Initial[2];
        Id Count;
        Id Test;
        Id Guard;
        Id Update;
        Id Step;
        Id Result;
        Id Phase;
    };

    struct StaticObject
    {
        Id TypeId;
        Id First;
        Id Count;
        Id Label;
    };

    struct NamedJump
    {
        Id Name;
        Id TokenId;
        Id Label;
        Id Barrier;
        Id First;
        Id Depth;
        bool Definition;
    };

    struct CastTarget
    {
        Id Source;
        Id Destination;
        Id Label;
    };

    struct ControlTarget
    {
        Id Name;
        Id Exit;
        Id Next;
        Id ExitDepth;
        Id NextDepth;
    };

    struct ThrownValue
    {
        Id TypeId;
        Word Value;
    };

    struct Workspace
    {
        Coroutine Active;
        Suspension Awaits[1024];
        Id NoopFrame;
        Id NoopEntry;
        pal::ProcessQueue IO;
        Word Studio;
        Word Fs;
        Word Log;
        char Root[224];
        Id RootLength;
        bool InstalledSDK;
        char EntryName[96];
        char Package[128];
        Id PackageLength;
        Id PageSize;
        Byte Publisher[32];
        Id Status;
        Id Missing;
        Id Expected;
        Id LineToken;
        Id ErrorModule;
        const char* Message;
        Id DetailLength;
        char Detail[256];
        Id File;
        Id Position;
        Id HalfAngle;
        Id ArgumentListType;
        Id SourceBytes;
        Id Tokens;
        Id Modules;
        Id Sorted;
        Id AllocationModule;
        Id Types;
        Id Scopes;
        Id Symbols;
        Id Functions;
        Id Parameters;
        Id Nodes;
        Id ScopeId;
        Id Current;
        Id ParameterScope;
        bool Predicate;
        Id Self;
        Id Result;
        Id Frame;
        Id Depth;
        Id LabelCount;
        Id Fixups;
        // Optional frame state log for targets with PC-range unwind tables.
        Id* FrameStates;
        bool LibraryTarget;
        Id FrameCount;
        Id CodeSize;
        Id DataSize;
        Id ZeroSize;
        Id ReadOnlySize;
        Id Entry;
        Id Gate;
        Id Pending;
        Id DestructionCount;
        Id Destructions[TypeLimit];
        Id Compiled;
        Id PePages[ImageLimit / 4096];
        Id JumpCount;
        Id JumpObjects;
        Id Barriers;
        Id BarrierParents[SymbolLimit];
        Id JumpCleanups[65536];
        NamedJump Jumps[8192];
        Id CaseCount;
        Id CaseBase;
        Id SwitchType;
        Id SwitchDefault;
        Word Cases[8192];
        Id CaseLabels[8192];
        Id Personality;
        Id AllocateException;
        Id ThrowException;
        Id BeginCatch;
        Id EndCatch;
        Id Resume;
        Id ActiveHandler;
        Id AllocationGuard;
        Id CaughtHandler;
        Id Rethrowing;
        Id ReleaseException;
        bool NativeHandlers;
        Id ExceptionTarget;
        Id ConstructedField;
        Id ConstructedVirtual;
        bool ConstructedBase;
        Id ExceptionBytes;
        Id ExceptionSites;
        Id CastCount;
        CastTarget Casts[FunctionLimit];
        ExceptionSpill ExceptionSpills[4096];
        Id HandlerCount;
        Id FilterCount;
        Id SiteCount;
        Handler Handlers[64];
        Id Filters[64];
        CallSite Sites[4096];
        Id Cleanups[4096];
        Id CleanupCount;
        Materialized Temporaries[4096];
        Id TemporaryCount;
        Id ConditionalDepth;
        Id Destination;
        Id Extending;
        Id GuardCount;
        Id GuardPatch;
        Id GuardSlots[4096];
        Id BreakCleanup;
        Id ContinueCleanup;
        Id TargetCount;
        ControlTarget Targets[128];
        Id BreakLabel;
        Id ContinueLabel;
        Id Options;
        bool DirectLeaves;
        Id Optimization;
        Id Features;
        Id VectorBits;
        Id RealBits;
        bool NoVectorize;
        bool Contract;
        bool FastContract;
        bool Reassociate;
        LeafPlan Leaf;
        LoopTrace* Iteration;
        Id SavedRegisters;
        Id ReturnLabel;
        Id InitLabel;
        Id FiniLabel;
        Id FiniHead;
        bool GlobalCleanup;
        bool StaticCleanup;
        bool PendingCleanup;
        Id InitCount;
        Id Initialized;
        Id Initializers[SymbolLimit];
        Id EmittedSymbols;
        Id Recursion;
        Id ConstantReturn;
        Id ConstantReferent;
        Id ConstantMemberScope;
        Id ConstantFlow;
        Id ConstantLabel;
        Id ConstantHandlers;
        ThrownValue ConstantException;
        ThrownValue ConstantCaught;
        Id ConstantFunction;
        Id LiveAllocations;
        Id EvaluationDepth;
        Id ConstantFrames;
        Id CallerScopes[128];
        Id StaticCount;
        Id StaticWords;
        StaticObject StaticObjects[TypeLimit];
        Word StaticData[SymbolLimit];
        Id ReflectionCount;
        Id Reflections[SymbolLimit];
        Id InitializationDepth;
        PartialObject Partial[128];
        Id PatternCount;
        Id InstanceCount;
        Id ActiveInstance;
        Id Expansion;
        Id Specializing;
        Id Substituting;
        Pattern Patterns[PatternLimit];
        Instance Instances[InstanceLimit];
        Id UsedKeys;
        Word ArgumentKeys[KeyStorage];
        Id SpecializationDepth;
        SpecializationFrame Specializations[SpecializationLimit];
        char Source[SourceLimit];
        Token Stream[TokenLimit];
        Id Intern[InternerSize];
        Module Files[ModuleLimit];
        Id Order[ModuleLimit];
        Type Shapes[TypeLimit];
        Scope Regions[ScopeLimit];
        Symbol Names[SymbolLimit];
        Id Buckets[SymbolBuckets];
        Function Routines[FunctionLimit];
        Parameter Arguments[ParameterLimit];
        Id Queue[FunctionLimit];
        Node Tree[NodeLimit];
        Id LinkNames[TokenLimit];
        Label Labels[LabelLimit];
        Fixup References[FixupLimit];
        Byte Image[ImageLimit];
        Byte Data[DataLimit];
    };

    auto VectorWidth(const Workspace& w, bool real) noexcept -> Id
    {
        if (w.NoVectorize || w.Optimization < 2) return 0;
        if (real) return w.RealBits;
        return w.VectorBits ? w.VectorBits : 128;
    }

    auto Align(Id value, Id alignment) noexcept -> Id
    {
        return (value + alignment - 1) & (0u - alignment);
    }

    auto Length(const char* text) noexcept -> Id
    {
        Id n = 0;
        while (text[n]) ++n;
        return n;
    }

    auto Same(const char* a, const char* b, Id length) noexcept -> bool
    {
        for (Id i = 0; i < length; ++i)
        {
            if (a[i] != b[i]) return false;
        }
        return true;
    }

    auto Fail(Workspace& w, const char* message, Id status = 2) noexcept -> Id
    {
        if (!w.Status)
        {
            w.Message = message;
            w.LineToken = w.Position;
            w.ErrorModule = w.File;
            w.Status = status;
        }
        return 0;
    }

    auto Limit(Workspace& w, const char* pool) noexcept -> Id
    {
        return Fail(w, pool, 3);
    }
}
