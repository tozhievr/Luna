// Light compiler: single-file diagnostic interface and implementation.
// Snapshot: 2026-12-03. Source encoding: UTF-8 (MSVC: /utf-8).
// Build as a named C++ module, after the toolchain's standard-library module.
// No textual header imports, directives, or macro-based code generation.
//
// This is a diagnostic vocabulary and transport, not a parser or a proof of
// language conformance. Emit only when the corresponding compiler rule fails.
// In particular, substitution failures, unsatisfied requirements, and IFNDR
// conditions must be handled by the semantic engine before issuing a
// diagnostic. Warning-based analysis is heuristic; an error can be justified
// only by the applicable language, target, library, or compiler implementation
// rule.
//
// Standards references (status snapshot, not future guarantees):
// https://en.cppreference.com/cpp/26
// https://en.cppreference.com/cpp/compiler_support/29
// https://www.open-std.org/jtc1/sc22/wg21/docs/papers/2026/
// https://wg21.link/p1000r8  (C++29 schedule)
// Paper IDs describe related work; they are not normative clause identifiers.
// Proposal entries are opt-in, not claims of adoption or implementation.
// Defect reports are kept separate; apply per the compiler's conformance
// policy. The public codes are append-only: do not recycle or renumber released
// IDs. Verification: catalogue static assertions; runtime smoke-tested using
// GCC 14 in a temporary header-based translation unit (the delivered module
// uses only import std). Native Light/MSVC standard-module integration is not
// yet tested. The high 16 bits identify the class; the low 16 bits identify the
// condition. Example:
//   import light.diagnostics.broker;
//   using namespace light::diagnostics;
//   DiagnosticsEngineRequest req{};
//   req.msg = DiagnosticEngineMessageProps::LexerUnexpectedToken(
//       DiagnosticEngineNaturalLanguageId::English);
//   req.arguments = {"unexpected spelling"};
//   req.filename = "example.cppm";
//   auto delivered =
//   DiagnosticMessageBroker::Instance().Delivery(std::move(req));
//   // Do not block compiler workers on delivery unless backpressure is
//   desired.
//   // delivered.get() reports transport handling, NOT successful compilation.

export module light.diagnostics.broker;

import std;

export namespace light::diagnostics
{

    enum class DiagnosticEngineErrorClass : std::uint16_t
    {
        Unknown            = 0,
        Lexer              = 0x0001,
        Parser             = 0x0002,
        NameLookup         = 0x0003,
        Declaration        = 0x0004,
        TypeSystem         = 0x0005,
        Conversion         = 0x0006,
        Overload           = 0x0007,
        Initialization     = 0x0008,
        Expression         = 0x0009,
        ControlFlow        = 0x000A,
        Function           = 0x000B,
        Class              = 0x000C,
        Inheritance        = 0x000D,
        Enum               = 0x000E,
        Template           = 0x000F,
        Constraint         = 0x0010,
        ConstantEvaluation = 0x0011,
        Lambda             = 0x0012,
        Coroutine          = 0x0013,
        Module             = 0x0014,
        Reflection         = 0x0015,
        Contract           = 0x0016,
        Lifetime           = 0x0017,
        Memory             = 0x0018,
        Concurrency        = 0x0019,
        Attribute          = 0x001A,
        Exception          = 0x001B,
        Expansion          = 0x001C,
        StandardLibrary    = 0x001D,
        PatternMatching    = 0x001E,
        Experimental       = 0x001F,
        Backend            = 0x0020,
        Linker             = 0x0021,
        Target             = 0x0022,
        Abi                = 0x0023,
        StaticAnalysis     = 0x0024,
        Build              = 0x0025,
        Internal           = 0x0026,
    };

    enum class DiagnosticEngineErrorCode : std::uint32_t
    {
        Unknown = 0,

        // Lexer
        LexerUnexpectedToken              = 0x00010001,
        LexerInvalidNumberLiteral         = 0x00010002,
        LexerInvalidCharacter             = 0x00010003,
        LexerInvalidUtf8                  = 0x00010004,
        LexerInvalidUniversalCharacter    = 0x00010005,
        LexerUnknownUnicodeName           = 0x00010006,
        LexerInvalidIdentifier            = 0x00010007,
        LexerNonNormalizedIdentifier      = 0x00010008,
        LexerReservedIdentifier           = 0x00010009,
        LexerConfusableIdentifier         = 0x0001000A,
        LexerBidirectionalControl         = 0x0001000B,
        LexerUnterminatedComment          = 0x0001000C,
        LexerUnterminatedString           = 0x0001000D,
        LexerUnterminatedCharacter        = 0x0001000E,
        LexerEmptyCharacterLiteral        = 0x0001000F,
        LexerMulticharacterLiteral        = 0x00010010,
        LexerInvalidEscape                = 0x00010011,
        LexerEscapeOutOfRange             = 0x00010012,
        LexerInvalidRawDelimiter          = 0x00010013,
        LexerRawDelimiterTooLong          = 0x00010014,
        LexerUnterminatedRawString        = 0x00010015,
        LexerInvalidDigit                 = 0x00010016,
        LexerInvalidDigitSeparator        = 0x00010017,
        LexerMissingExponentDigits        = 0x00010018,
        LexerMissingHexExponent           = 0x00010019,
        LexerInvalidIntegerSuffix         = 0x0001001A,
        LexerInvalidFloatingSuffix        = 0x0001001B,
        LexerIntegerLiteralOverflow       = 0x0001001C,
        LexerFloatingLiteralOverflow      = 0x0001001D,
        LexerFloatingLiteralUnderflow     = 0x0001001E,
        LexerIncompatibleStringPrefixes   = 0x0001001F,
        LexerUnencodableCharacter         = 0x00010020,
        LexerInvalidLiteralOperatorSuffix = 0x00010021,
        LexerUnevaluatedStringEncoding    = 0x00010022,
        LexerUnevaluatedStringEscape      = 0x00010023,
        LexerOctalPrefixRequiresCpp29     = 0x00010024,
        LexerMissingOctalDigits           = 0x00010025,
        LexerInvalidOctalDigit            = 0x00010026,
        LexerUnicodeIdentifierProfile     = 0x00010027,
        LexerNullCharacter                = 0x00010028,

        // Parser
        ParserExpectedToken             = 0x00020001,
        ParserExpectedIdentifier        = 0x00020002,
        ParserExpectedExpression        = 0x00020003,
        ParserExpectedType              = 0x00020004,
        ParserExpectedDeclaration       = 0x00020005,
        ParserExpectedStatement         = 0x00020006,
        ParserExpectedSemicolon         = 0x00020007,
        ParserExpectedComma             = 0x00020008,
        ParserExpectedColon             = 0x00020009,
        ParserExpectedLeftParen         = 0x0002000A,
        ParserExpectedRightParen        = 0x0002000B,
        ParserExpectedLeftBrace         = 0x0002000C,
        ParserExpectedRightBrace        = 0x0002000D,
        ParserExpectedLeftBracket       = 0x0002000E,
        ParserExpectedRightBracket      = 0x0002000F,
        ParserExpectedTemplateClose     = 0x00020010,
        ParserUnexpectedEndOfFile       = 0x00020011,
        ParserUnmatchedDelimiter        = 0x00020012,
        ParserInvalidDeclarator         = 0x00020013,
        ParserInvalidQualifiedName      = 0x00020014,
        ParserInvalidParameterList      = 0x00020015,
        ParserInvalidInitializer        = 0x00020016,
        ParserInvalidRequiresClause     = 0x00020017,
        ParserInvalidAttributeSyntax    = 0x00020018,
        ParserInvalidOperatorName       = 0x00020019,
        ParserInvalidStructuredBinding  = 0x0002001A,
        ParserInvalidPackExpansion      = 0x0002001B,
        ParserInvalidReflectionSyntax   = 0x0002001C,
        ParserInvalidSpliceSyntax       = 0x0002001D,
        ParserInvalidContractSyntax     = 0x0002001E,
        ParserInvalidExpansionStatement = 0x0002001F,
        ParserAmbiguousParse            = 0x00020020,
        ParserNestingLimit              = 0x00020021,
        ParserRecoveryAbandoned         = 0x00020022,
        ParserOpeningDelimiterHere      = 0x00020023,

        // NameLookup
        NameLookupUndeclaredIdentifier    = 0x00030001,
        NameLookupUnknownType             = 0x00030002,
        NameLookupUnknownNamespace        = 0x00030003,
        NameLookupUnknownMember           = 0x00030004,
        NameLookupAmbiguousName           = 0x00030005,
        NameLookupAmbiguousMember         = 0x00030006,
        NameLookupNotAType                = 0x00030007,
        NameLookupNotATemplate            = 0x00030008,
        NameLookupMissingTypename         = 0x00030009,
        NameLookupMissingTemplateKeyword  = 0x0003000A,
        NameLookupInvalidUsingDeclaration = 0x0003000B,
        NameLookupInvalidUsingDirective   = 0x0003000C,
        NameLookupInvalidUsingEnum        = 0x0003000D,
        NameLookupUsingConflict           = 0x0003000E,
        NameLookupInvalidNamespaceAlias   = 0x0003000F,
        NameLookupHiddenDeclaration       = 0x00030010,
        NameLookupShadowedDeclaration     = 0x00030011,
        NameLookupInaccessibleDeclaration = 0x00030012,
        NameLookupDependentLookupFailure  = 0x00030013,
        NameLookupAdlFailure              = 0x00030014,
        NameLookupPreviousDeclaration     = 0x00030015,
        NameLookupDidYouMean              = 0x00030016,

        // Declaration
        DeclarationRedefinition                      = 0x00040001,
        DeclarationConflictingDeclaration            = 0x00040002,
        DeclarationDuplicateSpecifier                = 0x00040003,
        DeclarationConflictingSpecifiers             = 0x00040004,
        DeclarationMissingTypeSpecifier              = 0x00040005,
        DeclarationInvalidStorageClass               = 0x00040006,
        DeclarationInvalidThreadLocal                = 0x00040007,
        DeclarationInvalidInline                     = 0x00040008,
        DeclarationInvalidConstexpr                  = 0x00040009,
        DeclarationInvalidConsteval                  = 0x0004000A,
        DeclarationInvalidConstinit                  = 0x0004000B,
        DeclarationConstinitNotConstant              = 0x0004000C,
        DeclarationInvalidLinkage                    = 0x0004000D,
        DeclarationInvalidFriend                     = 0x0004000E,
        DeclarationInvalidVariadicFriend             = 0x0004000F,
        DeclarationInvalidPlaceholder                = 0x00040010,
        DeclarationPlaceholderReferenced             = 0x00040011,
        DeclarationInvalidAlignment                  = 0x00040012,
        DeclarationWeakenedAlignment                 = 0x00040013,
        DeclarationIncompleteDefinition              = 0x00040014,
        DeclarationInvalidStaticAssertCondition      = 0x00040015,
        DeclarationStaticAssertionFailed             = 0x00040016,
        DeclarationStaticAssertionMessageType        = 0x00040017,
        DeclarationStaticAssertionMessageConstant    = 0x00040018,
        DeclarationInvalidStructuredBindingCount     = 0x00040019,
        DeclarationInvalidStructuredBindingType      = 0x0004001A,
        DeclarationInvalidStructuredBindingPack      = 0x0004001B,
        DeclarationMultipleStructuredBindingPacks    = 0x0004001C,
        DeclarationInvalidStructuredBindingCondition = 0x0004001D,
        DeclarationInvalidConstexprBinding           = 0x0004001E,
        DeclarationUnusedVariable                    = 0x0004001F,
        DeclarationUnusedParameter                   = 0x00040020,

        // TypeSystem
        TypeSystemIncompleteType            = 0x00050001,
        TypeSystemInvalidVoidType           = 0x00050002,
        TypeSystemInvalidReferenceType      = 0x00050003,
        TypeSystemInvalidPointerType        = 0x00050004,
        TypeSystemInvalidArrayElement       = 0x00050005,
        TypeSystemInvalidArrayBound         = 0x00050006,
        TypeSystemNonPositiveArrayBound     = 0x00050007,
        TypeSystemArrayTooLarge             = 0x00050008,
        TypeSystemInvalidFunctionType       = 0x00050009,
        TypeSystemInvalidMemberPointer      = 0x0005000A,
        TypeSystemInvalidCvQualification    = 0x0005000B,
        TypeSystemInvalidRefQualifier       = 0x0005000C,
        TypeSystemConflictingTypeSpecifiers = 0x0005000D,
        TypeSystemUnsupportedType           = 0x0005000E,
        TypeSystemAutoDeductionFailed       = 0x0005000F,
        TypeSystemInconsistentAutoDeduction = 0x00050010,
        TypeSystemInvalidDecltype           = 0x00050011,
        TypeSystemInvalidDecltypeAuto       = 0x00050012,
        TypeSystemInvalidBitFieldType       = 0x00050013,
        TypeSystemInvalidBitFieldWidth      = 0x00050014,
        TypeSystemBitFieldWidthExceedsType  = 0x00050015,
        TypeSystemInvalidSizeof             = 0x00050016,
        TypeSystemInvalidAlignof            = 0x00050017,
        TypeSystemTypeMismatch              = 0x00050018,
        TypeSystemNonStructuralType         = 0x00050019,

        // Conversion
        ConversionNoImplicitConversion     = 0x00060001,
        ConversionNoExplicitConversion     = 0x00060002,
        ConversionNarrowingConversion      = 0x00060003,
        ConversionLossyConversion          = 0x00060004,
        ConversionSignConversion           = 0x00060005,
        ConversionFloatToInteger           = 0x00060006,
        ConversionDiscardedQualifiers      = 0x00060007,
        ConversionInvalidReferenceBinding  = 0x00060008,
        ConversionLvalueRequired           = 0x00060009,
        ConversionModifiableLvalueRequired = 0x0006000A,
        ConversionInvalidStaticCast        = 0x0006000B,
        ConversionInvalidDynamicCast       = 0x0006000C,
        ConversionInvalidReinterpretCast   = 0x0006000D,
        ConversionInvalidConstCast         = 0x0006000E,
        ConversionOldStyleCast             = 0x0006000F,
        ConversionAmbiguousConversion      = 0x00060010,
        ConversionDeletedConversion        = 0x00060011,
        ConversionInaccessibleConversion   = 0x00060012,
        ConversionInvalidEnumArithmetic    = 0x00060013,

        // Overload
        OverloadNoViableFunction              = 0x00070001,
        OverloadAmbiguousCall                 = 0x00070002,
        OverloadNoMatchingOperator            = 0x00070003,
        OverloadTooFewArguments               = 0x00070004,
        OverloadTooManyArguments              = 0x00070005,
        OverloadInvalidArgument               = 0x00070006,
        OverloadCandidateNotViable            = 0x00070007,
        OverloadCandidateHere                 = 0x00070008,
        OverloadCandidateConstraintFailure    = 0x00070009,
        OverloadCandidateDeductionFailure     = 0x0007000A,
        OverloadDeletedFunction               = 0x0007000B,
        OverloadDeletedFunctionReason         = 0x0007000C,
        OverloadInaccessibleFunction          = 0x0007000D,
        OverloadAddressOfOverload             = 0x0007000E,
        OverloadInvalidExplicitObjectArgument = 0x0007000F,

        // Initialization
        InitializationMissingInitializer           = 0x00080001,
        InitializationTooManyInitializers          = 0x00080002,
        InitializationNoMatchingConstructor        = 0x00080003,
        InitializationInvalidDefaultInitialization = 0x00080004,
        InitializationInvalidValueInitialization   = 0x00080005,
        InitializationInvalidListInitialization    = 0x00080006,
        InitializationInvalidDesignator            = 0x00080007,
        InitializationDuplicateDesignator          = 0x00080008,
        InitializationDesignatorOrder              = 0x00080009,
        InitializationMixedDesignators             = 0x0008000A,
        InitializationInvalidBaseDesignator        = 0x0008000B,
        InitializationBaseDesignatorRequiresCpp29  = 0x0008000C,
        InitializationUninitializedMember          = 0x0008000D,
        InitializationReorderedInitializer         = 0x0008000E,
        InitializationReferenceWithoutInitializer  = 0x0008000F,
        InitializationConstWithoutInitializer      = 0x00080010,
        InitializationSelfInitialization           = 0x00080011,
        InitializationUnionMultipleMembers         = 0x00080012,

        // Expression
        ExpressionInvalidOperand             = 0x00090001,
        ExpressionInvalidBinaryOperands      = 0x00090002,
        ExpressionNotCallable                = 0x00090003,
        ExpressionNotSubscriptable           = 0x00090004,
        ExpressionInvalidSubscript           = 0x00090005,
        ExpressionInvalidDereference         = 0x00090006,
        ExpressionInvalidAddressOf           = 0x00090007,
        ExpressionInvalidMemberAccess        = 0x00090008,
        ExpressionAssignmentToConst          = 0x00090009,
        ExpressionAssignmentToArray          = 0x0009000A,
        ExpressionInvalidConditionalOperands = 0x0009000B,
        ExpressionInvalidComparison          = 0x0009000C,
        ExpressionArrayComparisonRemoved     = 0x0009000D,
        ExpressionInvalidPointerArithmetic   = 0x0009000E,
        ExpressionDivisionByZero             = 0x0009000F,
        ExpressionInvalidShiftCount          = 0x00090010,
        ExpressionIntegerOverflow            = 0x00090011,
        ExpressionUnsequencedModification    = 0x00090012,
        ExpressionDiscardedResult            = 0x00090013,
        ExpressionInvalidTypeid              = 0x00090014,
        ExpressionInvalidNew                 = 0x00090015,
        ExpressionInvalidDelete              = 0x00090016,
        ExpressionInvalidFold                = 0x00090017,
        ExpressionEmptyFold                  = 0x00090018,
        ExpressionInvalidPackIndex           = 0x00090019,
        ExpressionPackIndexOutOfBounds       = 0x0009001A,
        ExpressionPackIndexNotAPack          = 0x0009001B,

        // ControlFlow
        ControlFlowNonBooleanCondition        = 0x000A0001,
        ControlFlowBreakOutsideLoopOrSwitch   = 0x000A0002,
        ControlFlowContinueOutsideLoop        = 0x000A0003,
        ControlFlowCaseOutsideSwitch          = 0x000A0004,
        ControlFlowDefaultOutsideSwitch       = 0x000A0005,
        ControlFlowDuplicateCase              = 0x000A0006,
        ControlFlowDuplicateDefault           = 0x000A0007,
        ControlFlowInvalidCaseConstant        = 0x000A0008,
        ControlFlowInvalidSwitchCondition     = 0x000A0009,
        ControlFlowJumpOverInitialization     = 0x000A000A,
        ControlFlowJumpIntoProtectedScope     = 0x000A000B,
        ControlFlowUndefinedLabel             = 0x000A000C,
        ControlFlowDuplicateLabel             = 0x000A000D,
        ControlFlowUnusedLabel                = 0x000A000E,
        ControlFlowMissingReturn              = 0x000A000F,
        ControlFlowReturnOutsideFunction      = 0x000A0010,
        ControlFlowReturnValueFromVoid        = 0x000A0011,
        ControlFlowMissingReturnValue         = 0x000A0012,
        ControlFlowUnreachableCode            = 0x000A0013,
        ControlFlowImplicitFallthrough        = 0x000A0014,
        ControlFlowUnhandledEnumerator        = 0x000A0015,
        ControlFlowInvalidRangeFor            = 0x000A0016,
        ControlFlowInvalidIfConstexpr         = 0x000A0017,
        ControlFlowInvalidIfConsteval         = 0x000A0018,
        ControlFlowNamedJumpRequiresCpp29     = 0x000A0019,
        ControlFlowInvalidNamedBreakTarget    = 0x000A001A,
        ControlFlowInvalidNamedContinueTarget = 0x000A001B,
        ControlFlowTrivialInfiniteLoop        = 0x000A001C,

        // Function
        FunctionConflictingReturnType          = 0x000B0001,
        FunctionInvalidReturnType              = 0x000B0002,
        FunctionInvalidParameterType           = 0x000B0003,
        FunctionDuplicateParameter             = 0x000B0004,
        FunctionMissingDefaultArgument         = 0x000B0005,
        FunctionRedefinedDefaultArgument       = 0x000B0006,
        FunctionInvalidDefaultArgument         = 0x000B0007,
        FunctionInvalidExplicitObjectParameter = 0x000B0008,
        FunctionInvalidExplicitObjectPosition  = 0x000B0009,
        FunctionExplicitObjectWithCvRef        = 0x000B000A,
        FunctionInvalidDefaultedFunction       = 0x000B000B,
        FunctionInvalidDeletedFunction         = 0x000B000C,
        FunctionInvalidDeleteReason            = 0x000B000D,
        FunctionInvalidDefaultedComparison     = 0x000B000E,
        FunctionInvalidDefaultedPostfix        = 0x000B000F,
        FunctionInvalidDefaultedAssignment     = 0x000B0010,
        FunctionInvalidDefaultedDeducedReturn  = 0x000B0011,
        FunctionInvalidOperatorArity           = 0x000B0012,
        FunctionInvalidOperatorParameter       = 0x000B0013,
        FunctionInvalidLiteralOperator         = 0x000B0014,
        FunctionInvalidMainSignature           = 0x000B0015,
        FunctionInvalidMainLinkage             = 0x000B0016,
        FunctionInvalidNoreturnReturn          = 0x000B0017,
        FunctionInvalidNoexcept                = 0x000B0018,
        FunctionInconsistentNoexcept           = 0x000B0019,
        FunctionDeprecatedVariadicComma        = 0x000B001A,

        // Class
        ClassInvalidMemberDeclaration     = 0x000C0001,
        ClassDuplicateMember              = 0x000C0002,
        ClassInvalidConstructor           = 0x000C0003,
        ClassInvalidDestructor            = 0x000C0004,
        ClassConstructorReturnType        = 0x000C0005,
        ClassDestructorParameters         = 0x000C0006,
        ClassInvalidDelegatingConstructor = 0x000C0007,
        ClassDelegationCycle              = 0x000C0008,
        ClassInvalidMemberInitializer     = 0x000C0009,
        ClassInvalidThis                  = 0x000C000A,
        ClassNonStaticMemberWithoutObject = 0x000C000B,
        ClassPrivateMember                = 0x000C000C,
        ClassProtectedMember              = 0x000C000D,
        ClassAbstractClassInstantiation   = 0x000C000E,
        ClassDeletedSpecialMember         = 0x000C000F,
        ClassInvalidUnionMember           = 0x000C0010,
        ClassInvalidUnionLifetime         = 0x000C0011,
        ClassInvalidAnonymousUnion        = 0x000C0012,
        ClassInvalidMutableMember         = 0x000C0013,
        ClassIncompleteMemberType         = 0x000C0014,
        ClassInvalidLocalClassMember      = 0x000C0015,
        ClassPureVirtualHere              = 0x000C0016,

        // Inheritance
        InheritanceInvalidBaseType         = 0x000D0001,
        InheritanceDuplicateBase           = 0x000D0002,
        InheritanceIncompleteBase          = 0x000D0003,
        InheritanceFinalBase               = 0x000D0004,
        InheritanceInheritanceCycle        = 0x000D0005,
        InheritanceAmbiguousBase           = 0x000D0006,
        InheritanceInaccessibleBase        = 0x000D0007,
        InheritanceInvalidOverride         = 0x000D0008,
        InheritanceOverridesFinal          = 0x000D0009,
        InheritanceInvalidCovariantReturn  = 0x000D000A,
        InheritanceInvalidVirtual          = 0x000D000B,
        InheritanceMultipleFinalOverriders = 0x000D000C,
        InheritanceInvalidPureSpecifier    = 0x000D000D,
        InheritanceNonVirtualDestructor    = 0x000D000E,
        InheritanceHiddenVirtual           = 0x000D000F,

        // Enum
        EnumInvalidUnderlyingType  = 0x000E0001,
        EnumUnderlyingTypeMismatch = 0x000E0002,
        EnumInvalidEnumeratorValue = 0x000E0003,
        EnumEnumeratorOutOfRange   = 0x000E0004,
        EnumDuplicateEnumerator    = 0x000E0005,
        EnumInvalidOpaqueEnum      = 0x000E0006,
        EnumEnumScopeMismatch      = 0x000E0007,

        // Template
        TemplateInvalidTemplateDeclaration       = 0x000F0001,
        TemplateInvalidTemplateParameter         = 0x000F0002,
        TemplateDuplicateTemplateParameter       = 0x000F0003,
        TemplateInvalidTemplateArgument          = 0x000F0004,
        TemplateWrongArgumentKind                = 0x000F0005,
        TemplateTemplateArityMismatch            = 0x000F0006,
        TemplateMissingTemplateArgument          = 0x000F0007,
        TemplateDeductionFailed                  = 0x000F0008,
        TemplateConflictingDeduction             = 0x000F0009,
        TemplateSubstitutionFailure              = 0x000F000A,
        TemplateNonDeducedParameter              = 0x000F000B,
        TemplateInvalidSpecialization            = 0x000F000C,
        TemplateSpecializationAfterInstantiation = 0x000F000D,
        TemplateAmbiguousPartialSpecialization   = 0x000F000E,
        TemplateInvalidPartialSpecialization     = 0x000F000F,
        TemplateInvalidExplicitInstantiation     = 0x000F0010,
        TemplateUndefinedTemplate                = 0x000F0011,
        TemplateInstantiationDepthExceeded       = 0x000F0012,
        TemplateInstantiationCycle               = 0x000F0013,
        TemplateInstantiationHere                = 0x000F0014,
        TemplateInvalidPackPosition              = 0x000F0015,
        TemplateUnexpandedPack                   = 0x000F0016,
        TemplateNoPackInExpansion                = 0x000F0017,
        TemplatePackLengthMismatch               = 0x000F0018,
        TemplateInvalidNonTypeArgument           = 0x000F0019,
        TemplateInvalidStructuralArgument        = 0x000F001A,
        TemplateInvalidTemplateTemplateArgument  = 0x000F001B,
        TemplateCtadFailed                       = 0x000F001C,
        TemplateInvalidDeductionGuide            = 0x000F001D,
        TemplateAmbiguousDeductionGuide          = 0x000F001E,
        TemplateInvalidConceptTemplateParameter  = 0x000F001F,
        TemplateInvalidVariableTemplateParameter = 0x000F0020,
        TemplateInvalidTemplatePackIndex         = 0x000F0021,
        TemplateTemplatePackIndexRequiresCpp29   = 0x000F0022,
        TemplateInvalidTemplateTemplateCtad      = 0x000F0023,

        // Constraint
        ConstraintUnsatisfied                    = 0x00100001,
        ConstraintInvalidConceptDeclaration      = 0x00100002,
        ConstraintConceptRedefinition            = 0x00100003,
        ConstraintInvalidConceptArgument         = 0x00100004,
        ConstraintInvalidConstraintExpression    = 0x00100005,
        ConstraintAtomicConstraintNotBool        = 0x00100006,
        ConstraintConstraintNormalizationFailed  = 0x00100007,
        ConstraintConstraintRecursion            = 0x00100008,
        ConstraintChangedSatisfaction            = 0x00100009,
        ConstraintInvalidRequiresExpression      = 0x0010000A,
        ConstraintInvalidSimpleRequirement       = 0x0010000B,
        ConstraintInvalidTypeRequirement         = 0x0010000C,
        ConstraintInvalidCompoundRequirement     = 0x0010000D,
        ConstraintInvalidNestedRequirement       = 0x0010000E,
        ConstraintRequirementMayThrow            = 0x0010000F,
        ConstraintRequirementReturnType          = 0x00100010,
        ConstraintInvalidRequiresParameter       = 0x00100011,
        ConstraintAmbiguousSubsumption           = 0x00100012,
        ConstraintFoldSubsumptionFailure         = 0x00100013,
        ConstraintConditionalNoexceptRequirement = 0x00100014,

        // ConstantEvaluation
        ConstantEvaluationNotConstantExpression          = 0x00110001,
        ConstantEvaluationNonConstexprCall               = 0x00110002,
        ConstantEvaluationImmediateInvocationFailed      = 0x00110003,
        ConstantEvaluationImmediateFunctionAddressEscape = 0x00110004,
        ConstantEvaluationIndeterminateRead              = 0x00110005,
        ConstantEvaluationErroneousRead                  = 0x00110006,
        ConstantEvaluationVolatileRead                   = 0x00110007,
        ConstantEvaluationLifetimeViolation              = 0x00110008,
        ConstantEvaluationInactiveUnionMember            = 0x00110009,
        ConstantEvaluationInvalidMutation                = 0x0011000A,
        ConstantEvaluationUndefinedBehavior              = 0x0011000B,
        ConstantEvaluationDivisionByZero                 = 0x0011000C,
        ConstantEvaluationOverflow                       = 0x0011000D,
        ConstantEvaluationOutOfBounds                    = 0x0011000E,
        ConstantEvaluationInvalidPointer                 = 0x0011000F,
        ConstantEvaluationInvalidCast                    = 0x00110010,
        ConstantEvaluationVoidPointerCast                = 0x00110011,
        ConstantEvaluationAllocationEscapes              = 0x00110012,
        ConstantEvaluationInvalidPlacementNew            = 0x00110013,
        ConstantEvaluationInvalidVirtualCall             = 0x00110014,
        ConstantEvaluationInvalidVirtualBase             = 0x00110015,
        ConstantEvaluationUncaughtException              = 0x00110016,
        ConstantEvaluationExceptionObjectEscapes         = 0x00110017,
        ConstantEvaluationConstevalOnlyEscape            = 0x00110018,
        ConstantEvaluationStepLimit                      = 0x00110019,
        ConstantEvaluationCallDepthLimit                 = 0x0011001A,
        ConstantEvaluationMemoryLimit                    = 0x0011001B,
        ConstantEvaluationEvaluationFrame                = 0x0011001C,

        // Lambda
        LambdaInvalidCapture                = 0x00120001,
        LambdaDuplicateCapture              = 0x00120002,
        LambdaCaptureNotAllowed             = 0x00120003,
        LambdaMissingCapture                = 0x00120004,
        LambdaInvalidThisCapture            = 0x00120005,
        LambdaDeprecatedImplicitThisCapture = 0x00120006,
        LambdaInvalidInitCapture            = 0x00120007,
        LambdaInvalidCapturePack            = 0x00120008,
        LambdaInvalidStaticLambdaCapture    = 0x00120009,
        LambdaInvalidLambdaSpecifier        = 0x0012000A,
        LambdaInvalidLambdaConversion       = 0x0012000B,
        LambdaDanglingCapture               = 0x0012000C,
        LambdaCaptureInitializationOrder    = 0x0012000D,

        // Coroutine
        CoroutineInvalidContext              = 0x00130001,
        CoroutineInvalidFunction             = 0x00130002,
        CoroutineInvalidPromiseType          = 0x00130003,
        CoroutineIncompletePromiseType       = 0x00130004,
        CoroutineMissingPromiseMember        = 0x00130005,
        CoroutineInvalidPromiseMember        = 0x00130006,
        CoroutineInvalidAwaiter              = 0x00130007,
        CoroutineInvalidAwaitReady           = 0x00130008,
        CoroutineInvalidAwaitSuspend         = 0x00130009,
        CoroutineInvalidAwaitResume          = 0x0013000A,
        CoroutineInvalidAwaitTransform       = 0x0013000B,
        CoroutineInvalidYield                = 0x0013000C,
        CoroutineInvalidCoReturn             = 0x0013000D,
        CoroutineOrdinaryReturn              = 0x0013000E,
        CoroutinePromiseReturnConflictLegacy = 0x0013000F,
        CoroutinePromiseReturnSelection      = 0x00130010,
        CoroutineInvalidAllocationFunction   = 0x00130011,
        CoroutineInvalidFinalSuspend         = 0x00130012,
        CoroutineAwaitInHandler              = 0x00130013,
        CoroutineDanglingCoroutineReference  = 0x00130014,

        // Module
        ModuleInvalidModuleName          = 0x00140001,
        ModuleDuplicateModuleDeclaration = 0x00140002,
        ModuleMisplacedModuleDeclaration = 0x00140003,
        ModuleInvalidPartitionName       = 0x00140004,
        ModuleModuleNotFound             = 0x00140005,
        ModulePartitionNotFound          = 0x00140006,
        ModuleImportCycle                = 0x00140007,
        ModuleSelfImport                 = 0x00140008,
        ModuleMisplacedImport            = 0x00140009,
        ModuleInvalidPartitionImport     = 0x0014000A,
        ModuleInvalidExport              = 0x0014000B,
        ModuleExportInternalLinkage      = 0x0014000C,
        ModuleExportUnreachableEntity    = 0x0014000D,
        ModuleInvalidReexport            = 0x0014000E,
        ModuleMissingPrimaryInterface    = 0x0014000F,
        ModuleDuplicatePrimaryInterface  = 0x00140010,
        ModuleDuplicatePartition         = 0x00140011,
        ModuleInvalidPrivateFragment     = 0x00140012,
        ModuleWrongModuleAttachment      = 0x00140013,
        ModuleOdrViolation               = 0x00140014,
        ModuleUnreachableDefinition      = 0x00140015,
        ModuleArtifactNotFound           = 0x00140016,
        ModuleArtifactIncompatible       = 0x00140017,
        ModuleArtifactCorrupt            = 0x00140018,
        ModuleArtifactStale              = 0x00140019,
        ModuleHeaderUnitUnsupported      = 0x0014001A,
        ModuleStandardModuleUnavailable  = 0x0014001B,
        ModuleImportHere                 = 0x0014001C,

        // Reflection
        ReflectionInvalidOperand             = 0x00150001,
        ReflectionInvalidReflectionValue     = 0x00150002,
        ReflectionInvalidSpliceOperand       = 0x00150003,
        ReflectionSpliceKindMismatch         = 0x00150004,
        ReflectionInaccessibleEntity         = 0x00150005,
        ReflectionUnreachableEntity          = 0x00150006,
        ReflectionIncompleteType             = 0x00150007,
        ReflectionInvalidMemberQuery         = 0x00150008,
        ReflectionInvalidBaseQuery           = 0x00150009,
        ReflectionInvalidEnumeratorQuery     = 0x0015000A,
        ReflectionInvalidTemplateQuery       = 0x0015000B,
        ReflectionInvalidParameterQuery      = 0x0015000C,
        ReflectionInvalidIdentifierQuery     = 0x0015000D,
        ReflectionInvalidSubstitution        = 0x0015000E,
        ReflectionInvalidAggregateDefinition = 0x0015000F,
        ReflectionInvalidDataMemberSpec      = 0x00150010,
        ReflectionAlreadyDefinedAggregate    = 0x00150011,
        ReflectionInvalidAnnotation          = 0x00150012,
        ReflectionInvalidAnnotationQuery     = 0x00150013,
        ReflectionInvalidBaseSplice          = 0x00150014,
        ReflectionInvalidExtract             = 0x00150015,
        ReflectionInvalidDefineStatic        = 0x00150016,
        ReflectionReflectionException        = 0x00150017,
        ReflectionReflectionContext          = 0x00150018,

        // Contract
        ContractInvalidPrecondition       = 0x00160001,
        ContractInvalidPostcondition      = 0x00160002,
        ContractInvalidAssertion          = 0x00160003,
        ContractInvalidPredicate          = 0x00160004,
        ContractInvalidResultBinding      = 0x00160005,
        ContractResultNameConflict        = 0x00160006,
        ContractContractMismatch          = 0x00160007,
        ContractInvalidContractLabel      = 0x00160008,
        ContractConstifiedMutation        = 0x00160009,
        ContractInvalidSplice             = 0x0016000A,
        ContractConstantViolation         = 0x0016000B,
        ContractPossibleViolation         = 0x0016000C,
        ContractSideEffect                = 0x0016000D,
        ContractVirtualRequiresCpp29      = 0x0016000E,
        ContractInvalidVirtualContract    = 0x0016000F,
        ContractViolationHandlerSignature = 0x00160010,
        ContractContractDeclaredHere      = 0x00160011,

        // Lifetime
        LifetimeReturnReferenceToTemporary = 0x00170001,
        LifetimeReturnAddressOfLocal       = 0x00170002,
        LifetimeReturnReferenceToLocal     = 0x00170003,
        LifetimeDanglingReference          = 0x00170004,
        LifetimeDanglingPointer            = 0x00170005,
        LifetimeDanglingView               = 0x00170006,
        LifetimeUseAfterLifetime           = 0x00170007,
        LifetimeUseBeforeLifetime          = 0x00170008,
        LifetimeUseAfterMove               = 0x00170009,
        LifetimeUseAfterFree               = 0x0017000A,
        LifetimeInvalidLifetimeStart       = 0x0017000B,
        LifetimeInvalidLifetimeEnd         = 0x0017000C,
        LifetimeInactiveUnionMember        = 0x0017000D,
        LifetimeInvalidLifetimeCast        = 0x0017000E,
        LifetimeInvalidPointerProvenance   = 0x0017000F,
        LifetimeInvalidPointerLoadStore    = 0x00170010,
        LifetimeLifetimeEndedHere          = 0x00170011,

        // Memory
        MemoryDeleteIncompleteType          = 0x00180001,
        MemoryInvalidAllocationSignature    = 0x00180002,
        MemoryInvalidDeallocationSignature  = 0x00180003,
        MemoryThrowingDeallocation          = 0x00180004,
        MemoryAmbiguousAllocation           = 0x00180005,
        MemoryAmbiguousDeallocation         = 0x00180006,
        MemoryMissingAllocation             = 0x00180007,
        MemoryMissingDeallocation           = 0x00180008,
        MemoryInvalidArrayNewBound          = 0x00180009,
        MemoryMismatchedNewDelete           = 0x0018000A,
        MemoryMismatchedAllocator           = 0x0018000B,
        MemoryDoubleFree                    = 0x0018000C,
        MemoryMemoryLeak                    = 0x0018000D,
        MemoryNullDereference               = 0x0018000E,
        MemoryOutOfBounds                   = 0x0018000F,
        MemoryMisalignedAccess              = 0x00180010,
        MemoryInvalidAliasing               = 0x00180011,
        MemoryInvalidObjectRepresentation   = 0x00180012,
        MemoryIndeterminateRead             = 0x00180013,
        MemoryErroneousRead                 = 0x00180014,
        MemoryInvalidIndeterminateAttribute = 0x00180015,

        // Concurrency
        ConcurrencyDataRace                    = 0x00190001,
        ConcurrencyInvalidMemoryOrder          = 0x00190002,
        ConcurrencyInvalidFailureMemoryOrder   = 0x00190003,
        ConcurrencyAtomicTypeRequirement       = 0x00190004,
        ConcurrencyAtomicAlignment             = 0x00190005,
        ConcurrencyAtomicLifetimeAccess        = 0x00190006,
        ConcurrencyLockOrderCycle              = 0x00190007,
        ConcurrencyDoubleLock                  = 0x00190008,
        ConcurrencyUnlockWithoutLock           = 0x00190009,
        ConcurrencyBlockingInCriticalSection   = 0x0019000A,
        ConcurrencyUnjoinedThread              = 0x0019000B,
        ConcurrencyDanglingThreadCapture       = 0x0019000C,
        ConcurrencyUnsupportedAtomicWidth      = 0x0019000D,
        ConcurrencyInvalidObservableCheckpoint = 0x0019000E,

        // Attribute
        AttributeUnknownAttribute                  = 0x001A0001,
        AttributeInvalidTarget                     = 0x001A0002,
        AttributeInvalidArgumentCount              = 0x001A0003,
        AttributeInvalidArgument                   = 0x001A0004,
        AttributeConflictingAttributes             = 0x001A0005,
        AttributeDuplicateAttribute                = 0x001A0006,
        AttributeDeprecatedEntity                  = 0x001A0007,
        AttributeNodiscardResult                   = 0x001A0008,
        AttributeInvalidFallthrough                = 0x001A0009,
        AttributeInvalidNoUniqueAddress            = 0x001A000A,
        AttributeInvalidAssume                     = 0x001A000B,
        AttributeAssumptionContradicted            = 0x001A000C,
        AttributeInvalidStructuredBindingAttribute = 0x001A000D,

        // Exception
        ExceptionInvalidThrow          = 0x001B0001,
        ExceptionInvalidCatchType      = 0x001B0002,
        ExceptionCatchAllNotLast       = 0x001B0003,
        ExceptionShadowedHandler       = 0x001B0004,
        ExceptionRethrowOutsideHandler = 0x001B0005,
        ExceptionThrowInNoexcept       = 0x001B0006,
        ExceptionExceptionSpecMismatch = 0x001B0007,
        ExceptionOverrideExceptionSpec = 0x001B0008,
        ExceptionExceptionsDisabled    = 0x001B0009,

        // Expansion
        ExpansionInvalidRange           = 0x001C0001,
        ExpansionNonConstantRange       = 0x001C0002,
        ExpansionInvalidElement         = 0x001C0003,
        ExpansionInvalidControlTransfer = 0x001C0004,
        ExpansionExpansionLimit         = 0x001C0005,
        ExpansionExpansionFrame         = 0x001C0006,

        // StandardLibrary
        StandardLibraryUnavailableFacility          = 0x001D0001,
        StandardLibraryInvalidFormatString          = 0x001D0002,
        StandardLibraryFormatArgumentMismatch       = 0x001D0003,
        StandardLibraryFormatArgumentOutOfRange     = 0x001D0004,
        StandardLibraryInvalidFormatWidth           = 0x001D0005,
        StandardLibraryConstexprFormatFailure       = 0x001D0006,
        StandardLibraryInvalidRange                 = 0x001D0007,
        StandardLibraryInvalidIterator              = 0x001D0008,
        StandardLibraryInvalidSentinel              = 0x001D0009,
        StandardLibraryInvalidAllocator             = 0x001D000A,
        StandardLibraryInvalidComparator            = 0x001D000B,
        StandardLibraryInvalidSpanExtent            = 0x001D000C,
        StandardLibraryInvalidMdspanExtents         = 0x001D000D,
        StandardLibraryInvalidLinalgShape           = 0x001D000E,
        StandardLibraryInvalidSimdAbi               = 0x001D000F,
        StandardLibraryInvalidSimdMask              = 0x001D0010,
        StandardLibraryInvalidSender                = 0x001D0011,
        StandardLibraryInvalidReceiver              = 0x001D0012,
        StandardLibraryInvalidScheduler             = 0x001D0013,
        StandardLibraryInvalidCompletionSignatures  = 0x001D0014,
        StandardLibraryInvalidConnect               = 0x001D0015,
        StandardLibraryInvalidOperationState        = 0x001D0016,
        StandardLibraryInvalidExecutionEnvironment  = 0x001D0017,
        StandardLibraryInvalidSenderAdaptor         = 0x001D0018,
        StandardLibraryInvalidAsyncScope            = 0x001D0019,
        StandardLibraryInvalidSenderAllocator       = 0x001D001A,
        StandardLibraryInvalidHazardPointer         = 0x001D001B,
        StandardLibraryInvalidRcu                   = 0x001D001C,
        StandardLibraryInvalidInplaceVectorCapacity = 0x001D001D,
        StandardLibraryInvalidHiveAllocator         = 0x001D001E,
        StandardLibraryInvalidFunctionRef           = 0x001D001F,
        StandardLibraryDanglingFunctionRef          = 0x001D0020,
        StandardLibraryInvalidCopyableFunction      = 0x001D0021,
        StandardLibraryInvalidIndirectType          = 0x001D0022,
        StandardLibraryInvalidPolymorphicType       = 0x001D0023,
        StandardLibraryInvalidSaturationType        = 0x001D0024,
        StandardLibraryInvalidCheckedIntegerType    = 0x001D0025,
        StandardLibraryInvalidTextEncoding          = 0x001D0026,
        StandardLibraryInvalidPointerTag            = 0x001D0027,
        StandardLibraryInvalidThreadAttributes      = 0x001D0028,
        StandardLibraryInvalidBitPermutation        = 0x001D0029,
        StandardLibraryInvalidHazardPointerBatch    = 0x001D002A,
        StandardLibraryInvalidMdspanCopy            = 0x001D002B,

        // PatternMatching
        PatternMatchingFeatureDisabled            = 0x001E0001,
        PatternMatchingInvalidPattern             = 0x001E0002,
        PatternMatchingInvalidBinding             = 0x001E0003,
        PatternMatchingDuplicateBinding           = 0x001E0004,
        PatternMatchingInvalidGuard               = 0x001E0005,
        PatternMatchingDecompositionMismatch      = 0x001E0006,
        PatternMatchingAlternativeBindingMismatch = 0x001E0007,
        PatternMatchingUnreachableArm             = 0x001E0008,
        PatternMatchingNonExhaustive              = 0x001E0009,
        PatternMatchingInvalidArmResult           = 0x001E000A,

        // Experimental
        ExperimentalFeatureNotEnabled             = 0x001F0001,
        ExperimentalProposalRevisionMismatch      = 0x001F0002,
        ExperimentalInvalidControlFlowOperator    = 0x001F0003,
        ExperimentalInvalidControlFlowPropagation = 0x001F0004,
        ExperimentalInvalidInterpolation          = 0x001F0005,
        ExperimentalInvalidInterpolationField     = 0x001F0006,
        ExperimentalInvalidPartialMutableCapture  = 0x001F0007,
        ExperimentalInvalidTypeAwareAllocation    = 0x001F0008,
        ExperimentalInvalidCaseRange              = 0x001F0009,
        ExperimentalOverlappingCaseRange          = 0x001F000A,
        ExperimentalInvalidInfixOperator          = 0x001F000B,
        ExperimentalInvalidKeywordEscape          = 0x001F000C,
        ExperimentalInvalidConcurrentQueue        = 0x001F000D,
        ExperimentalInvalidUnicodeTranscoding     = 0x001F000E,
        ExperimentalInvalidHazardReclamation      = 0x001F000F,

        // Backend
        BackendInvalidIr                  = 0x00200001,
        BackendInvalidInstruction         = 0x00200002,
        BackendInvalidPhi                 = 0x00200003,
        BackendInvalidControlFlowGraph    = 0x00200004,
        BackendDominanceViolation         = 0x00200005,
        BackendInvalidCallingConvention   = 0x00200006,
        BackendUnsupportedLowering        = 0x00200007,
        BackendRegisterAllocationFailed   = 0x00200008,
        BackendInstructionSelectionFailed = 0x00200009,
        BackendRelocationOverflow         = 0x0020000A,
        BackendInvalidInlineAssembly      = 0x0020000B,
        BackendInvalidAssemblyOperand     = 0x0020000C,
        BackendOptimizationBailout        = 0x0020000D,
        BackendOptimizationApplied        = 0x0020000E,
        BackendEmissionFailed             = 0x0020000F,

        // Linker
        LinkerUndefinedSymbol        = 0x00210001,
        LinkerDuplicateSymbol        = 0x00210002,
        LinkerMissingEntryPoint      = 0x00210003,
        LinkerInvalidObjectFile      = 0x00210004,
        LinkerIncompatibleObjectFile = 0x00210005,
        LinkerUnsupportedRelocation  = 0x00210006,
        LinkerUnresolvedRelocation   = 0x00210007,
        LinkerMissingLibrary         = 0x00210008,
        LinkerIncompatibleLto        = 0x00210009,
        LinkerLinkFailed             = 0x0021000A,

        // Target
        TargetUnknownArchitecture             = 0x00220001,
        TargetUnknownTarget                   = 0x00220002,
        TargetUnsupportedFeature              = 0x00220003,
        TargetInvalidCpu                      = 0x00220004,
        TargetInvalidAbi                      = 0x00220005,
        TargetUnsupportedAlignment            = 0x00220006,
        TargetUnsupportedAddressSpace         = 0x00220007,
        TargetUnsupportedFloatingType         = 0x00220008,
        TargetUnsupportedFreestandingFacility = 0x00220009,

        // Abi
        AbiLayoutMismatch            = 0x00230001,
        AbiCallingConventionMismatch = 0x00230002,
        AbiManglingFailed            = 0x00230003,
        AbiAbiTagMismatch            = 0x00230004,
        AbiInvalidObjectLayout       = 0x00230005,
        AbiCInteropType              = 0x00230006,

        // StaticAnalysis
        StaticAnalysisUninitializedVariable = 0x00240001,
        StaticAnalysisDeadStore             = 0x00240002,
        StaticAnalysisUnusedFunction        = 0x00240003,
        StaticAnalysisUnusedType            = 0x00240004,
        StaticAnalysisAlwaysTrue            = 0x00240005,
        StaticAnalysisAlwaysFalse           = 0x00240006,
        StaticAnalysisSelfAssignment        = 0x00240007,
        StaticAnalysisPessimizingMove       = 0x00240008,
        StaticAnalysisRedundantMove         = 0x00240009,
        StaticAnalysisUnusedResult          = 0x0024000A,
        StaticAnalysisSuspiciousComparison  = 0x0024000B,
        StaticAnalysisSuspiciousAssignment  = 0x0024000C,
        StaticAnalysisInfiniteRecursion     = 0x0024000D,
        StaticAnalysisUnsafeDowncast        = 0x0024000E,
        StaticAnalysisTaintedIndex          = 0x0024000F,
        StaticAnalysisTaintedAllocationSize = 0x00240010,
        StaticAnalysisAnalysisLimit         = 0x00240011,

        // Build
        BuildSourceNotFound       = 0x00250001,
        BuildSourceReadFailed     = 0x00250002,
        BuildOutputWriteFailed    = 0x00250003,
        BuildInvalidConfiguration = 0x00250004,
        BuildUnknownOption        = 0x00250005,
        BuildConflictingOptions   = 0x00250006,
        BuildUnsupportedStandard  = 0x00250007,
        BuildFeatureUnavailable   = 0x00250008,
        BuildDependencyFailed     = 0x00250009,
        BuildCompilationCancelled = 0x0025000A,
        BuildCacheCorrupt         = 0x0025000B,
        BuildCacheVersionMismatch = 0x0025000C,

        // Internal
        InternalInvariantViolation        = 0x00260001,
        InternalUnhandledNode             = 0x00260002,
        InternalResourceExhausted         = 0x00260003,
        InternalOutOfMemory               = 0x00260004,
        InternalUnexpectedException       = 0x00260005,
        InternalNotImplemented            = 0x00260006,
        InternalTooManyErrors             = 0x00260007,
        InternalDiagnosticFormatFailure   = 0x00260008,
        InternalDiagnosticDeliveryFailure = 0x00260009,
        InternalRelatedLocation           = 0x0026000A,
    };

    enum class DiagnosticEngineMessageSeverity : std::uint8_t
    {
        Help    = 0,
        Note    = 1,
        Remark  = 2,
        Warning = 3,
        Error   = 4,
        Fatal   = 5
    };

    enum class DiagnosticEngineNaturalLanguageId : std::uint8_t
    {
        English = 0,
        Russian = 1
    };

    enum class DiagnosticStandardStatus : std::uint8_t
    {
        Core,
        Cpp26,
        Cpp29Draft,
        DefectReport,
        Proposal,
        LightExtension
    };

    enum class DiagnosticLanguageRevision : std::uint16_t
    {
        Cpp23 = 2023,
        Cpp26 = 2026,
        Cpp29 = 2029
    };

    using ErrorClass     = DiagnosticEngineErrorClass;
    using ErrorCode      = DiagnosticEngineErrorCode;
    using Severity       = DiagnosticEngineMessageSeverity;
    using Language       = DiagnosticEngineNaturalLanguageId;
    using StandardStatus = DiagnosticStandardStatus;

    [[nodiscard]] constexpr ErrorClass ClassOf(ErrorCode code) noexcept
    {
        return static_cast<ErrorClass>(static_cast<std::uint32_t>(code) >> 16);
    }

    [[nodiscard]] constexpr bool IsError(Severity sev) noexcept
    {
        return sev == Severity::Error || sev == Severity::Fatal;
    }

    [[nodiscard]] constexpr bool IsValidSeverity(Severity sev) noexcept
    {
        return static_cast<unsigned>(sev)
               <= static_cast<unsigned>(Severity::Fatal);
    }

    [[nodiscard]] constexpr std::string_view SeverityName(
        Severity sev,
        Language lang = Language::English
    ) noexcept
    {
        bool const ru = lang == Language::Russian;
        switch (sev)
        {
            case Severity::Help:
                return ru ? "совет" : "help";
            case Severity::Note:
                return ru ? "примечание" : "note";
            case Severity::Remark:
                return ru ? "информация" : "remark";
            case Severity::Warning:
                return ru ? "предупреждение" : "warning";
            case Severity::Error:
                return ru ? "ошибка" : "error";
            case Severity::Fatal:
                return ru ? "критическая ошибка" : "fatal error";
        }
        return "unknown";
    }

    [[nodiscard]] constexpr std::string_view ClassName(ErrorClass cls) noexcept
    {
        switch (cls)
        {
            case ErrorClass::Lexer:
                return "Lexer";
            case ErrorClass::Parser:
                return "Parser";
            case ErrorClass::NameLookup:
                return "NameLookup";
            case ErrorClass::Declaration:
                return "Declaration";
            case ErrorClass::TypeSystem:
                return "TypeSystem";
            case ErrorClass::Conversion:
                return "Conversion";
            case ErrorClass::Overload:
                return "Overload";
            case ErrorClass::Initialization:
                return "Initialization";
            case ErrorClass::Expression:
                return "Expression";
            case ErrorClass::ControlFlow:
                return "ControlFlow";
            case ErrorClass::Function:
                return "Function";
            case ErrorClass::Class:
                return "Class";
            case ErrorClass::Inheritance:
                return "Inheritance";
            case ErrorClass::Enum:
                return "Enum";
            case ErrorClass::Template:
                return "Template";
            case ErrorClass::Constraint:
                return "Constraint";
            case ErrorClass::ConstantEvaluation:
                return "ConstantEvaluation";
            case ErrorClass::Lambda:
                return "Lambda";
            case ErrorClass::Coroutine:
                return "Coroutine";
            case ErrorClass::Module:
                return "Module";
            case ErrorClass::Reflection:
                return "Reflection";
            case ErrorClass::Contract:
                return "Contract";
            case ErrorClass::Lifetime:
                return "Lifetime";
            case ErrorClass::Memory:
                return "Memory";
            case ErrorClass::Concurrency:
                return "Concurrency";
            case ErrorClass::Attribute:
                return "Attribute";
            case ErrorClass::Exception:
                return "Exception";
            case ErrorClass::Expansion:
                return "Expansion";
            case ErrorClass::StandardLibrary:
                return "StandardLibrary";
            case ErrorClass::PatternMatching:
                return "PatternMatching";
            case ErrorClass::Experimental:
                return "Experimental";
            case ErrorClass::Backend:
                return "Backend";
            case ErrorClass::Linker:
                return "Linker";
            case ErrorClass::Target:
                return "Target";
            case ErrorClass::Abi:
                return "Abi";
            case ErrorClass::StaticAnalysis:
                return "StaticAnalysis";
            case ErrorClass::Build:
                return "Build";
            case ErrorClass::Internal:
                return "Internal";
            default:
                return "Unknown";
        }
    }

    struct DiagnosticDescriptor
    {
        ErrorCode        code;
        Severity         default_severity;
        StandardStatus   status;
        std::uint8_t     argument_count;
        std::string_view symbolic_name;
        std::string_view english;
        std::string_view russian;
        std::string_view paper;

        [[nodiscard]] constexpr ErrorClass error_class() const noexcept
        {
            return ClassOf(code);
        }

        [[nodiscard]] constexpr std::string_view message(
            Language lang
        ) const noexcept
        {
            return lang == Language::Russian ? russian : english;
        }
    };

    // One immutable, sorted catalogue. Each row contains both languages.
    // Binary search avoids a sparse 3D array and invalid class/code
    // combinations.
    inline constexpr auto kErrorMessages = std::array<
        DiagnosticDescriptor,
        743>{
        DiagnosticDescriptor{
            ErrorCode::LexerUnexpectedToken,
            Severity::Error,
            StandardStatus::Core,
            1,
            "LexerUnexpectedToken",
            "Unexpected token {0}.",
            "Неожиданная лексема {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerInvalidNumberLiteral,
            Severity::Error,
            StandardStatus::Core,
            1,
            "LexerInvalidNumberLiteral",
            "Invalid numeric literal {0}.",
            "Некорректный числовой литерал {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerInvalidCharacter,
            Severity::Error,
            StandardStatus::Core,
            1,
            "LexerInvalidCharacter",
            "Character {0} is not valid here.",
            "Символ {0} недопустим в этой позиции.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerInvalidUtf8,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LexerInvalidUtf8",
            "Invalid UTF-8 sequence.",
            "Некорректная последовательность UTF-8.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerInvalidUniversalCharacter,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LexerInvalidUniversalCharacter",
            "Invalid universal character escape.",
            "Некорректная универсальная escape-последовательность.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerUnknownUnicodeName,
            Severity::Error,
            StandardStatus::Core,
            1,
            "LexerUnknownUnicodeName",
            "Unknown Unicode character name {0}.",
            "Неизвестное имя символа Unicode {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerInvalidIdentifier,
            Severity::Error,
            StandardStatus::Core,
            1,
            "LexerInvalidIdentifier",
            "Invalid identifier {0}.",
            "Некорректный идентификатор {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerNonNormalizedIdentifier,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LexerNonNormalizedIdentifier",
            "Identifier is not in Unicode NFC.",
            "Идентификатор не нормализован в Unicode NFC.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerReservedIdentifier,
            Severity::Warning,
            StandardStatus::Core,
            1,
            "LexerReservedIdentifier",
            "Identifier {0} is reserved for the implementation.",
            "Идентификатор {0} зарезервирован реализацией.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerConfusableIdentifier,
            Severity::Warning,
            StandardStatus::Core,
            2,
            "LexerConfusableIdentifier",
            "Identifier {0} is visually confusable with {1}.",
            "Идентификатор {0} визуально похож на {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerBidirectionalControl,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "LexerBidirectionalControl",
            "Potentially misleading bidirectional Unicode control character.",
            "Потенциально опасный управляющий символ двунаправленного текста.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerUnterminatedComment,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LexerUnterminatedComment",
            "Unterminated block comment.",
            "Незавершённый блочный комментарий.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerUnterminatedString,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LexerUnterminatedString",
            "Unterminated string literal.",
            "Незавершённый строковый литерал.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerUnterminatedCharacter,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LexerUnterminatedCharacter",
            "Unterminated character literal.",
            "Незавершённый символьный литерал.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerEmptyCharacterLiteral,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LexerEmptyCharacterLiteral",
            "Empty character literal.",
            "Пустой символьный литерал.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerMulticharacterLiteral,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "LexerMulticharacterLiteral",
            "Multicharacter literal has implementation-defined semantics.",
            "Многосимвольный литерал имеет семантику, определяемую "
            "реализацией.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerInvalidEscape,
            Severity::Error,
            StandardStatus::Core,
            1,
            "LexerInvalidEscape",
            "Invalid escape sequence {0}.",
            "Некорректная escape-последовательность {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerEscapeOutOfRange,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LexerEscapeOutOfRange",
            "Escape value is outside the character type range.",
            "Значение escape-последовательности выходит за диапазон "
            "символьного типа.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerInvalidRawDelimiter,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LexerInvalidRawDelimiter",
            "Invalid raw string delimiter.",
            "Некорректный разделитель сырой строки.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerRawDelimiterTooLong,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LexerRawDelimiterTooLong",
            "Raw string delimiter exceeds 16 characters.",
            "Разделитель сырой строки превышает 16 символов.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerUnterminatedRawString,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LexerUnterminatedRawString",
            "Unterminated raw string literal.",
            "Незавершённый сырой строковый литерал.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerInvalidDigit,
            Severity::Error,
            StandardStatus::Core,
            2,
            "LexerInvalidDigit",
            "Digit {0} is invalid for base {1}.",
            "Цифра {0} недопустима для основания {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerInvalidDigitSeparator,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LexerInvalidDigitSeparator",
            "Digit separator must occur between digits.",
            "Разделитель цифр должен находиться между цифрами.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerMissingExponentDigits,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LexerMissingExponentDigits",
            "Exponent has no digits.",
            "В экспоненте отсутствуют цифры.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerMissingHexExponent,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LexerMissingHexExponent",
            "Hexadecimal floating literal requires a binary exponent.",
            "Шестнадцатеричный вещественный литерал требует двоичной "
            "экспоненты.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerInvalidIntegerSuffix,
            Severity::Error,
            StandardStatus::Core,
            1,
            "LexerInvalidIntegerSuffix",
            "Invalid integer suffix {0}.",
            "Некорректный целочисленный суффикс {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerInvalidFloatingSuffix,
            Severity::Error,
            StandardStatus::Core,
            1,
            "LexerInvalidFloatingSuffix",
            "Invalid floating-point suffix {0}.",
            "Некорректный вещественный суффикс {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerIntegerLiteralOverflow,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LexerIntegerLiteralOverflow",
            "Integer literal is not representable by any permitted type.",
            "Целочисленный литерал не представим ни одним допустимым типом.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerFloatingLiteralOverflow,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LexerFloatingLiteralOverflow",
            "Floating literal is outside the supported range.",
            "Вещественный литерал выходит за поддерживаемый диапазон.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerFloatingLiteralUnderflow,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "LexerFloatingLiteralUnderflow",
            "Floating literal rounds to zero.",
            "Вещественный литерал округляется до нуля.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerIncompatibleStringPrefixes,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LexerIncompatibleStringPrefixes",
            "Adjacent string literals have incompatible encoding prefixes.",
            "Соседние строковые литералы имеют несовместимые префиксы "
            "кодировки.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerUnencodableCharacter,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "LexerUnencodableCharacter",
            "Character cannot be represented in the literal encoding.",
            "Символ не представим в кодировке литерала.",
            "P1854R4"
        },
        DiagnosticDescriptor{
            ErrorCode::LexerInvalidLiteralOperatorSuffix,
            Severity::Error,
            StandardStatus::Core,
            1,
            "LexerInvalidLiteralOperatorSuffix",
            "Invalid user-defined literal suffix {0}.",
            "Некорректный суффикс пользовательского литерала {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerUnevaluatedStringEncoding,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "LexerUnevaluatedStringEncoding",
            "This unevaluated string requires an ordinary string literal.",
            "В этом невыполняемом строковом контексте требуется обычный "
            "строковый литерал.",
            "P2361R6"
        },
        DiagnosticDescriptor{
            ErrorCode::LexerUnevaluatedStringEscape,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "LexerUnevaluatedStringEscape",
            "Escape sequence is not permitted in an unevaluated string.",
            "Escape-последовательность недопустима в невыполняемой строке.",
            "P2361R6"
        },
        DiagnosticDescriptor{
            ErrorCode::LexerOctalPrefixRequiresCpp29,
            Severity::Error,
            StandardStatus::Cpp29Draft,
            0,
            "LexerOctalPrefixRequiresCpp29",
            "The 0o octal prefix requires the C++29 feature to be enabled.",
            "Префикс 0o требует включения возможности C++29.",
            "P0085R5"
        },
        DiagnosticDescriptor{
            ErrorCode::LexerMissingOctalDigits,
            Severity::Error,
            StandardStatus::Cpp29Draft,
            0,
            "LexerMissingOctalDigits",
            "An explicitly prefixed octal literal requires octal digits.",
            "Восьмеричный литерал с явным префиксом требует восьмеричных цифр.",
            "P0085R5"
        },
        DiagnosticDescriptor{
            ErrorCode::LexerInvalidOctalDigit,
            Severity::Error,
            StandardStatus::Core,
            1,
            "LexerInvalidOctalDigit",
            "Digit {0} is invalid in an octal literal.",
            "Цифра {0} недопустима в восьмеричном литерале.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LexerUnicodeIdentifierProfile,
            Severity::Error,
            StandardStatus::DefectReport,
            0,
            "LexerUnicodeIdentifierProfile",
            "Identifier violates the active Unicode identifier profile.",
            "Идентификатор нарушает действующий профиль идентификаторов "
            "Unicode.",
            "P3658R1"
        },
        DiagnosticDescriptor{
            ErrorCode::LexerNullCharacter,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "LexerNullCharacter",
            "Unexpected null character in source text.",
            "Неожиданный нулевой символ в исходном тексте.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserExpectedToken,
            Severity::Error,
            StandardStatus::Core,
            2,
            "ParserExpectedToken",
            "Expected {0}, found {1}.",
            "Ожидалось {0}, обнаружено {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserExpectedIdentifier,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserExpectedIdentifier",
            "Expected an identifier.",
            "Ожидался идентификатор.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserExpectedExpression,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserExpectedExpression",
            "Expected an expression.",
            "Ожидалось выражение.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserExpectedType,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserExpectedType",
            "Expected a type specifier.",
            "Ожидался спецификатор типа.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserExpectedDeclaration,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserExpectedDeclaration",
            "Expected a declaration.",
            "Ожидалось объявление.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserExpectedStatement,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserExpectedStatement",
            "Expected a statement.",
            "Ожидалась инструкция.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserExpectedSemicolon,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserExpectedSemicolon",
            "Expected a semicolon.",
            "Ожидалась точка с запятой.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserExpectedComma,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserExpectedComma",
            "Expected a comma.",
            "Ожидалась запятая.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserExpectedColon,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserExpectedColon",
            "Expected a colon.",
            "Ожидалось двоеточие.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserExpectedLeftParen,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserExpectedLeftParen",
            "Expected an opening parenthesis.",
            "Ожидалась открывающая круглая скобка.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserExpectedRightParen,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserExpectedRightParen",
            "Expected a closing parenthesis.",
            "Ожидалась закрывающая круглая скобка.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserExpectedLeftBrace,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserExpectedLeftBrace",
            "Expected an opening brace.",
            "Ожидалась открывающая фигурная скобка.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserExpectedRightBrace,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserExpectedRightBrace",
            "Expected a closing brace.",
            "Ожидалась закрывающая фигурная скобка.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserExpectedLeftBracket,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserExpectedLeftBracket",
            "Expected an opening square bracket.",
            "Ожидалась открывающая квадратная скобка.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserExpectedRightBracket,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserExpectedRightBracket",
            "Expected a closing square bracket.",
            "Ожидалась закрывающая квадратная скобка.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserExpectedTemplateClose,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserExpectedTemplateClose",
            "Expected the end of the template argument list.",
            "Ожидалось завершение списка аргументов шаблона.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserUnexpectedEndOfFile,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserUnexpectedEndOfFile",
            "Unexpected end of source file.",
            "Неожиданный конец исходного файла.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserUnmatchedDelimiter,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ParserUnmatchedDelimiter",
            "Unmatched delimiter {0}.",
            "Непарный разделитель {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserInvalidDeclarator,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserInvalidDeclarator",
            "Invalid declarator.",
            "Некорректный декларатор.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserInvalidQualifiedName,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserInvalidQualifiedName",
            "Malformed qualified name.",
            "Некорректное квалифицированное имя.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserInvalidParameterList,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserInvalidParameterList",
            "Malformed parameter list.",
            "Некорректный список параметров.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserInvalidInitializer,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserInvalidInitializer",
            "Malformed initializer.",
            "Некорректный инициализатор.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserInvalidRequiresClause,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserInvalidRequiresClause",
            "Malformed requires-clause.",
            "Некорректное requires-условие.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserInvalidAttributeSyntax,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserInvalidAttributeSyntax",
            "Malformed attribute specifier.",
            "Некорректный спецификатор атрибута.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserInvalidOperatorName,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserInvalidOperatorName",
            "Invalid operator-function-id.",
            "Некорректное имя функции-оператора.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserInvalidStructuredBinding,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserInvalidStructuredBinding",
            "Malformed structured binding declaration.",
            "Некорректное объявление структурированного связывания.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserInvalidPackExpansion,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserInvalidPackExpansion",
            "Malformed pack expansion.",
            "Некорректное раскрытие пакета.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserInvalidReflectionSyntax,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ParserInvalidReflectionSyntax",
            "Malformed reflection expression.",
            "Некорректное выражение рефлексии.",
            "P2996R13"
        },
        DiagnosticDescriptor{
            ErrorCode::ParserInvalidSpliceSyntax,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ParserInvalidSpliceSyntax",
            "Malformed splice expression or specifier.",
            "Некорректное splice-выражение или спецификатор.",
            "P2996R13"
        },
        DiagnosticDescriptor{
            ErrorCode::ParserInvalidContractSyntax,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ParserInvalidContractSyntax",
            "Malformed contract assertion.",
            "Некорректное утверждение контракта.",
            "P2900R14"
        },
        DiagnosticDescriptor{
            ErrorCode::ParserInvalidExpansionStatement,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ParserInvalidExpansionStatement",
            "Malformed expansion statement.",
            "Некорректная инструкция раскрытия.",
            "P1306R5"
        },
        DiagnosticDescriptor{
            ErrorCode::ParserAmbiguousParse,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ParserAmbiguousParse",
            "Parsed construct is ambiguous in this context.",
            "Синтаксическая конструкция неоднозначна в этом контексте.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserNestingLimit,
            Severity::Fatal,
            StandardStatus::Core,
            1,
            "ParserNestingLimit",
            "Syntactic nesting limit of {0} exceeded.",
            "Превышен предел синтаксической вложенности {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserRecoveryAbandoned,
            Severity::Note,
            StandardStatus::Core,
            0,
            "ParserRecoveryAbandoned",
            "Unable to recover from the preceding syntax error.",
            "Невозможно восстановиться после предыдущей синтаксической ошибки.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ParserOpeningDelimiterHere,
            Severity::Note,
            StandardStatus::Core,
            0,
            "ParserOpeningDelimiterHere",
            "Matching opening delimiter is here.",
            "Соответствующий открывающий разделитель находится здесь.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::NameLookupUndeclaredIdentifier,
            Severity::Error,
            StandardStatus::Core,
            1,
            "NameLookupUndeclaredIdentifier",
            "Use of undeclared identifier {0}.",
            "Использование необъявленного идентификатора {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::NameLookupUnknownType,
            Severity::Error,
            StandardStatus::Core,
            1,
            "NameLookupUnknownType",
            "Unknown type name {0}.",
            "Неизвестное имя типа {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::NameLookupUnknownNamespace,
            Severity::Error,
            StandardStatus::Core,
            1,
            "NameLookupUnknownNamespace",
            "Unknown namespace {0}.",
            "Неизвестное пространство имён {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::NameLookupUnknownMember,
            Severity::Error,
            StandardStatus::Core,
            2,
            "NameLookupUnknownMember",
            "Type {0} has no member named {1}.",
            "Тип {0} не содержит члена с именем {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::NameLookupAmbiguousName,
            Severity::Error,
            StandardStatus::Core,
            1,
            "NameLookupAmbiguousName",
            "Lookup of {0} is ambiguous.",
            "Поиск имени {0} неоднозначен.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::NameLookupAmbiguousMember,
            Severity::Error,
            StandardStatus::Core,
            2,
            "NameLookupAmbiguousMember",
            "Member {0} is ambiguous in type {1}.",
            "Член {0} неоднозначен в типе {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::NameLookupNotAType,
            Severity::Error,
            StandardStatus::Core,
            1,
            "NameLookupNotAType",
            "Name {0} does not designate a type.",
            "Имя {0} не обозначает тип.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::NameLookupNotATemplate,
            Severity::Error,
            StandardStatus::Core,
            1,
            "NameLookupNotATemplate",
            "Name {0} does not designate a template.",
            "Имя {0} не обозначает шаблон.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::NameLookupMissingTypename,
            Severity::Error,
            StandardStatus::Core,
            0,
            "NameLookupMissingTypename",
            "Dependent qualified type name requires typename.",
            "Зависимое квалифицированное имя типа требует typename.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::NameLookupMissingTemplateKeyword,
            Severity::Error,
            StandardStatus::Core,
            0,
            "NameLookupMissingTemplateKeyword",
            "Dependent template name requires the template disambiguator.",
            "Зависимое имя шаблона требует уточнения template.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::NameLookupInvalidUsingDeclaration,
            Severity::Error,
            StandardStatus::Core,
            0,
            "NameLookupInvalidUsingDeclaration",
            "Invalid using-declaration.",
            "Некорректное using-объявление.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::NameLookupInvalidUsingDirective,
            Severity::Error,
            StandardStatus::Core,
            0,
            "NameLookupInvalidUsingDirective",
            "Using-directive is not permitted in this scope.",
            "Using-директива недопустима в этой области видимости.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::NameLookupInvalidUsingEnum,
            Severity::Error,
            StandardStatus::Core,
            0,
            "NameLookupInvalidUsingEnum",
            "The using-enum declaration does not name a suitable enumeration.",
            "Using-enum не обозначает подходящее перечисление.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::NameLookupUsingConflict,
            Severity::Error,
            StandardStatus::Core,
            0,
            "NameLookupUsingConflict",
            "Using-declaration conflicts with an existing declaration.",
            "Using-объявление конфликтует с существующим объявлением.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::NameLookupInvalidNamespaceAlias,
            Severity::Error,
            StandardStatus::Core,
            0,
            "NameLookupInvalidNamespaceAlias",
            "Namespace alias does not name a namespace.",
            "Псевдоним пространства имён не обозначает пространство имён.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::NameLookupHiddenDeclaration,
            Severity::Warning,
            StandardStatus::Core,
            1,
            "NameLookupHiddenDeclaration",
            "Declaration {0} hides a previous declaration.",
            "Объявление {0} скрывает предыдущее объявление.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::NameLookupShadowedDeclaration,
            Severity::Warning,
            StandardStatus::Core,
            1,
            "NameLookupShadowedDeclaration",
            "Local declaration {0} shadows an outer declaration.",
            "Локальное объявление {0} затеняет внешнее объявление.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::NameLookupInaccessibleDeclaration,
            Severity::Error,
            StandardStatus::Core,
            1,
            "NameLookupInaccessibleDeclaration",
            "Declaration {0} is inaccessible in this context.",
            "Объявление {0} недоступно в этом контексте.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::NameLookupDependentLookupFailure,
            Severity::Error,
            StandardStatus::Core,
            1,
            "NameLookupDependentLookupFailure",
            "Dependent lookup failed for {0}.",
            "Зависимый поиск имени {0} завершился неудачей.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::NameLookupAdlFailure,
            Severity::Error,
            StandardStatus::Core,
            1,
            "NameLookupAdlFailure",
            "Argument-dependent lookup found no suitable declaration of {0}.",
            "Поиск по типам аргументов не нашёл подходящего объявления {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::NameLookupPreviousDeclaration,
            Severity::Note,
            StandardStatus::Core,
            0,
            "NameLookupPreviousDeclaration",
            "Previous declaration is here.",
            "Предыдущее объявление находится здесь.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::NameLookupDidYouMean,
            Severity::Help,
            StandardStatus::Core,
            1,
            "NameLookupDidYouMean",
            "Did you mean {0}?",
            "Возможно, имелось в виду {0}?",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationRedefinition,
            Severity::Error,
            StandardStatus::Core,
            1,
            "DeclarationRedefinition",
            "Redefinition of {0}.",
            "Повторное определение {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationConflictingDeclaration,
            Severity::Error,
            StandardStatus::Core,
            1,
            "DeclarationConflictingDeclaration",
            "Conflicting declaration of {0}.",
            "Конфликтующее объявление {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationDuplicateSpecifier,
            Severity::Error,
            StandardStatus::Core,
            1,
            "DeclarationDuplicateSpecifier",
            "Duplicate declaration specifier {0}.",
            "Повторяющийся спецификатор объявления {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationConflictingSpecifiers,
            Severity::Error,
            StandardStatus::Core,
            2,
            "DeclarationConflictingSpecifiers",
            "Declaration specifiers {0} and {1} are incompatible.",
            "Спецификаторы объявления {0} и {1} несовместимы.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationMissingTypeSpecifier,
            Severity::Error,
            StandardStatus::Core,
            0,
            "DeclarationMissingTypeSpecifier",
            "Declaration is missing a type specifier.",
            "В объявлении отсутствует спецификатор типа.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationInvalidStorageClass,
            Severity::Error,
            StandardStatus::Core,
            1,
            "DeclarationInvalidStorageClass",
            "Storage-class specifier {0} is not permitted here.",
            "Спецификатор класса хранения {0} здесь недопустим.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationInvalidThreadLocal,
            Severity::Error,
            StandardStatus::Core,
            0,
            "DeclarationInvalidThreadLocal",
            "thread_local is not permitted for this declaration.",
            "thread_local недопустим для этого объявления.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationInvalidInline,
            Severity::Error,
            StandardStatus::Core,
            0,
            "DeclarationInvalidInline",
            "inline is not permitted for this declaration.",
            "inline недопустим для этого объявления.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationInvalidConstexpr,
            Severity::Error,
            StandardStatus::Core,
            0,
            "DeclarationInvalidConstexpr",
            "constexpr is not permitted for this declaration.",
            "constexpr недопустим для этого объявления.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationInvalidConsteval,
            Severity::Error,
            StandardStatus::Core,
            0,
            "DeclarationInvalidConsteval",
            "consteval is not permitted for this declaration.",
            "consteval недопустим для этого объявления.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationInvalidConstinit,
            Severity::Error,
            StandardStatus::Core,
            0,
            "DeclarationInvalidConstinit",
            "constinit requires a variable with static or thread storage "
            "duration.",
            "constinit требует переменную со статическим или потоковым "
            "временем хранения.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationConstinitNotConstant,
            Severity::Error,
            StandardStatus::Core,
            0,
            "DeclarationConstinitNotConstant",
            "constinit variable does not have a constant initializer.",
            "Переменная constinit не имеет константного инициализатора.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationInvalidLinkage,
            Severity::Error,
            StandardStatus::Core,
            0,
            "DeclarationInvalidLinkage",
            "Conflicting or invalid language linkage.",
            "Конфликтующее или недопустимое языковое связывание.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationInvalidFriend,
            Severity::Error,
            StandardStatus::Core,
            0,
            "DeclarationInvalidFriend",
            "friend declaration is not permitted here.",
            "friend-объявление здесь недопустимо.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationInvalidVariadicFriend,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "DeclarationInvalidVariadicFriend",
            "Invalid variadic friend declaration or expansion.",
            "Некорректное вариативное friend-объявление или раскрытие.",
            "P2893R3"
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationInvalidPlaceholder,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "DeclarationInvalidPlaceholder",
            "Name-independent declaration is not allowed in this context.",
            "Независимое от имени объявление недопустимо в этом контексте.",
            "P2169R4"
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationPlaceholderReferenced,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "DeclarationPlaceholderReferenced",
            "Name-independent declaration cannot be uniquely referenced.",
            "Независимое от имени объявление нельзя однозначно адресовать.",
            "P2169R4"
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationInvalidAlignment,
            Severity::Error,
            StandardStatus::Core,
            1,
            "DeclarationInvalidAlignment",
            "Requested alignment {0} is invalid or unsupported.",
            "Запрошенное выравнивание {0} недопустимо или не поддерживается.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationWeakenedAlignment,
            Severity::Error,
            StandardStatus::Core,
            0,
            "DeclarationWeakenedAlignment",
            "Alignment specifier weakens the natural alignment.",
            "Спецификатор ослабляет естественное выравнивание.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationIncompleteDefinition,
            Severity::Error,
            StandardStatus::Core,
            1,
            "DeclarationIncompleteDefinition",
            "Definition of {0} is incomplete.",
            "Определение {0} неполно.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationInvalidStaticAssertCondition,
            Severity::Error,
            StandardStatus::Core,
            0,
            "DeclarationInvalidStaticAssertCondition",
            "static_assert condition is not a constant boolean expression.",
            "Условие static_assert не является константным булевым выражением.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationStaticAssertionFailed,
            Severity::Error,
            StandardStatus::Core,
            1,
            "DeclarationStaticAssertionFailed",
            "Static assertion failed: {0}.",
            "Статическое утверждение не выполнено: {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationStaticAssertionMessageType,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "DeclarationStaticAssertionMessageType",
            "static_assert message does not meet the required size/data "
            "interface.",
            "Сообщение static_assert не удовлетворяет требованиям интерфейса "
            "size/data.",
            "P2741R3"
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationStaticAssertionMessageConstant,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "DeclarationStaticAssertionMessageConstant",
            "static_assert message cannot be evaluated as required at compile "
            "time.",
            "Сообщение static_assert нельзя вычислить требуемым образом во "
            "время компиляции.",
            "P2741R3"
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationInvalidStructuredBindingCount,
            Severity::Error,
            StandardStatus::Core,
            2,
            "DeclarationInvalidStructuredBindingCount",
            "Structured binding has {0} names but requires {1}.",
            "Структурированное связывание содержит {0} имён, требуется {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationInvalidStructuredBindingType,
            Severity::Error,
            StandardStatus::Core,
            1,
            "DeclarationInvalidStructuredBindingType",
            "Type {0} cannot be decomposed in this context.",
            "Тип {0} нельзя декомпозировать в этом контексте.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationInvalidStructuredBindingPack,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "DeclarationInvalidStructuredBindingPack",
            "Structured binding pack cannot be formed from this initializer.",
            "Невозможно сформировать пакет структурированного связывания из "
            "этого инициализатора.",
            "P1061R10"
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationMultipleStructuredBindingPacks,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "DeclarationMultipleStructuredBindingPacks",
            "A structured binding declaration may introduce at most one pack.",
            "Структурированное связывание может объявлять не более одного "
            "пакета.",
            "P1061R10"
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationInvalidStructuredBindingCondition,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "DeclarationInvalidStructuredBindingCondition",
            "Structured binding condition cannot be contextually converted to "
            "bool.",
            "Условие структурированного связывания нельзя контекстно "
            "преобразовать в bool.",
            "P0963R3"
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationInvalidConstexprBinding,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "DeclarationInvalidConstexprBinding",
            "Structured binding cannot satisfy constant-expression "
            "requirements.",
            "Структурированное связывание не удовлетворяет требованиям "
            "константного выражения.",
            "P2686R5"
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationUnusedVariable,
            Severity::Warning,
            StandardStatus::Core,
            1,
            "DeclarationUnusedVariable",
            "Unused variable {0}.",
            "Неиспользуемая переменная {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::DeclarationUnusedParameter,
            Severity::Warning,
            StandardStatus::Core,
            1,
            "DeclarationUnusedParameter",
            "Unused parameter {0}.",
            "Неиспользуемый параметр {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemIncompleteType,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TypeSystemIncompleteType",
            "Operation requires complete type {0}.",
            "Операция требует полного типа {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemInvalidVoidType,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TypeSystemInvalidVoidType",
            "void is not a valid type in this context.",
            "Тип void недопустим в этом контексте.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemInvalidReferenceType,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TypeSystemInvalidReferenceType",
            "Cannot form reference type to {0}.",
            "Невозможно сформировать ссылочный тип на {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemInvalidPointerType,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TypeSystemInvalidPointerType",
            "Cannot form pointer type to {0}.",
            "Невозможно сформировать указательный тип на {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemInvalidArrayElement,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TypeSystemInvalidArrayElement",
            "Type {0} is not a valid array element type.",
            "Тип {0} недопустим как тип элемента массива.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemInvalidArrayBound,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TypeSystemInvalidArrayBound",
            "Array bound is not a valid constant expression.",
            "Граница массива не является допустимым константным выражением.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemNonPositiveArrayBound,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TypeSystemNonPositiveArrayBound",
            "Array bound must be positive in this context.",
            "Размер массива в этом контексте должен быть положительным.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemArrayTooLarge,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TypeSystemArrayTooLarge",
            "Array size exceeds implementation limits.",
            "Размер массива превышает ограничения реализации.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemInvalidFunctionType,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TypeSystemInvalidFunctionType",
            "Cannot form function type from the specified types.",
            "Невозможно сформировать функциональный тип из указанных типов.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemInvalidMemberPointer,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TypeSystemInvalidMemberPointer",
            "Invalid pointer-to-member type.",
            "Некорректный тип указателя на член.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemInvalidCvQualification,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TypeSystemInvalidCvQualification",
            "cv-qualification is invalid or ineffective in this context.",
            "cv-квалификация недопустима или неэффективна в этом контексте.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemInvalidRefQualifier,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TypeSystemInvalidRefQualifier",
            "Reference qualifier is not permitted here.",
            "Ссылочный квалификатор здесь недопустим.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemConflictingTypeSpecifiers,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TypeSystemConflictingTypeSpecifiers",
            "Conflicting type specifiers.",
            "Конфликтующие спецификаторы типа.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemUnsupportedType,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TypeSystemUnsupportedType",
            "Type {0} is unsupported for this target.",
            "Тип {0} не поддерживается целевой платформой.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemAutoDeductionFailed,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TypeSystemAutoDeductionFailed",
            "Unable to deduce placeholder type {0}.",
            "Не удалось вывести тип-заполнитель {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemInconsistentAutoDeduction,
            Severity::Error,
            StandardStatus::Core,
            2,
            "TypeSystemInconsistentAutoDeduction",
            "Placeholder deduces incompatible types {0} and {1}.",
            "Тип-заполнитель выводится как несовместимые типы {0} и {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemInvalidDecltype,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TypeSystemInvalidDecltype",
            "Invalid operand of decltype.",
            "Недопустимый операнд decltype.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemInvalidDecltypeAuto,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TypeSystemInvalidDecltypeAuto",
            "decltype(auto) cannot be used with these specifiers.",
            "decltype(auto) нельзя использовать с этими спецификаторами.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemInvalidBitFieldType,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TypeSystemInvalidBitFieldType",
            "Type {0} is not permitted for a bit-field.",
            "Тип {0} недопустим для битового поля.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemInvalidBitFieldWidth,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TypeSystemInvalidBitFieldWidth",
            "Invalid bit-field width.",
            "Недопустимая ширина битового поля.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemBitFieldWidthExceedsType,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "TypeSystemBitFieldWidthExceedsType",
            "Bit-field width exceeds the width of its declared type.",
            "Ширина битового поля превышает ширину объявленного типа.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemInvalidSizeof,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TypeSystemInvalidSizeof",
            "sizeof cannot be applied to {0}.",
            "sizeof неприменим к {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemInvalidAlignof,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TypeSystemInvalidAlignof",
            "alignof requires an appropriate complete object type.",
            "alignof требует подходящего полного объектного типа.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemTypeMismatch,
            Severity::Error,
            StandardStatus::Core,
            2,
            "TypeSystemTypeMismatch",
            "Expected type {0}, got {1}.",
            "Ожидался тип {0}, получен {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TypeSystemNonStructuralType,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TypeSystemNonStructuralType",
            "Type {0} is not a permitted structural type here.",
            "Тип {0} не является допустимым структурным типом в этом "
            "контексте.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConversionNoImplicitConversion,
            Severity::Error,
            StandardStatus::Core,
            2,
            "ConversionNoImplicitConversion",
            "No implicit conversion from {0} to {1}.",
            "Нет неявного преобразования из {0} в {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConversionNoExplicitConversion,
            Severity::Error,
            StandardStatus::Core,
            2,
            "ConversionNoExplicitConversion",
            "No valid explicit conversion from {0} to {1}.",
            "Нет допустимого явного преобразования из {0} в {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConversionNarrowingConversion,
            Severity::Error,
            StandardStatus::Core,
            2,
            "ConversionNarrowingConversion",
            "Narrowing conversion from {0} to {1}.",
            "Сужающее преобразование из {0} в {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConversionLossyConversion,
            Severity::Warning,
            StandardStatus::Core,
            2,
            "ConversionLossyConversion",
            "Conversion from {0} to {1} may lose information.",
            "Преобразование из {0} в {1} может привести к потере данных.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConversionSignConversion,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "ConversionSignConversion",
            "Conversion changes the signedness of the value.",
            "Преобразование изменяет знаковость значения.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConversionFloatToInteger,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "ConversionFloatToInteger",
            "Implicit floating-to-integer conversion may change the value.",
            "Неявное преобразование вещественного значения в целое может "
            "изменить значение.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConversionDiscardedQualifiers,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConversionDiscardedQualifiers",
            "Conversion discards required cv-qualifiers.",
            "Преобразование отбрасывает необходимые cv-квалификаторы.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConversionInvalidReferenceBinding,
            Severity::Error,
            StandardStatus::Core,
            2,
            "ConversionInvalidReferenceBinding",
            "Reference of type {0} cannot bind to expression of type {1}.",
            "Ссылка типа {0} не может быть связана с выражением типа {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConversionLvalueRequired,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConversionLvalueRequired",
            "Operation requires an lvalue.",
            "Операция требует lvalue.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConversionModifiableLvalueRequired,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConversionModifiableLvalueRequired",
            "Operation requires a modifiable lvalue.",
            "Операция требует модифицируемое lvalue.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConversionInvalidStaticCast,
            Severity::Error,
            StandardStatus::Core,
            2,
            "ConversionInvalidStaticCast",
            "Invalid static_cast from {0} to {1}.",
            "Недопустимый static_cast из {0} в {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConversionInvalidDynamicCast,
            Severity::Error,
            StandardStatus::Core,
            2,
            "ConversionInvalidDynamicCast",
            "Invalid dynamic_cast from {0} to {1}.",
            "Недопустимый dynamic_cast из {0} в {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConversionInvalidReinterpretCast,
            Severity::Error,
            StandardStatus::Core,
            2,
            "ConversionInvalidReinterpretCast",
            "Invalid reinterpret_cast from {0} to {1}.",
            "Недопустимый reinterpret_cast из {0} в {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConversionInvalidConstCast,
            Severity::Error,
            StandardStatus::Core,
            2,
            "ConversionInvalidConstCast",
            "Invalid const_cast from {0} to {1}.",
            "Недопустимый const_cast из {0} в {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConversionOldStyleCast,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "ConversionOldStyleCast",
            "Prefer a named cast to a C-style cast.",
            "Предпочтительнее именованное преобразование вместо C-style cast.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConversionAmbiguousConversion,
            Severity::Error,
            StandardStatus::Core,
            2,
            "ConversionAmbiguousConversion",
            "Conversion from {0} to {1} is ambiguous.",
            "Преобразование из {0} в {1} неоднозначно.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConversionDeletedConversion,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConversionDeletedConversion",
            "Selected conversion function is deleted.",
            "Выбранная функция преобразования удалена.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConversionInaccessibleConversion,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConversionInaccessibleConversion",
            "Selected conversion function is inaccessible.",
            "Выбранная функция преобразования недоступна.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConversionInvalidEnumArithmetic,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ConversionInvalidEnumArithmetic",
            "Arithmetic conversion between the specified enumeration and other "
            "type is ill-formed.",
            "Арифметическое преобразование между указанным перечислением и "
            "другим типом недопустимо.",
            "P2864R2"
        },
        DiagnosticDescriptor{
            ErrorCode::OverloadNoViableFunction,
            Severity::Error,
            StandardStatus::Core,
            1,
            "OverloadNoViableFunction",
            "No viable overload for {0}.",
            "Нет подходящей перегрузки для {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::OverloadAmbiguousCall,
            Severity::Error,
            StandardStatus::Core,
            1,
            "OverloadAmbiguousCall",
            "Call to {0} is ambiguous.",
            "Вызов {0} неоднозначен.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::OverloadNoMatchingOperator,
            Severity::Error,
            StandardStatus::Core,
            1,
            "OverloadNoMatchingOperator",
            "No matching overloaded operator {0}.",
            "Нет подходящей перегрузки оператора {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::OverloadTooFewArguments,
            Severity::Error,
            StandardStatus::Core,
            2,
            "OverloadTooFewArguments",
            "Too few arguments: expected at least {0}, got {1}.",
            "Недостаточно аргументов: ожидалось не менее {0}, получено {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::OverloadTooManyArguments,
            Severity::Error,
            StandardStatus::Core,
            2,
            "OverloadTooManyArguments",
            "Too many arguments: expected at most {0}, got {1}.",
            "Слишком много аргументов: ожидалось не более {0}, получено {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::OverloadInvalidArgument,
            Severity::Error,
            StandardStatus::Core,
            2,
            "OverloadInvalidArgument",
            "Argument {0} cannot be converted to parameter type {1}.",
            "Аргумент {0} нельзя преобразовать к типу параметра {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::OverloadCandidateNotViable,
            Severity::Note,
            StandardStatus::Core,
            2,
            "OverloadCandidateNotViable",
            "Candidate {0} is not viable: {1}.",
            "Кандидат {0} непригоден: {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::OverloadCandidateHere,
            Severity::Note,
            StandardStatus::Core,
            0,
            "OverloadCandidateHere",
            "Candidate declaration is here.",
            "Объявление кандидата находится здесь.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::OverloadCandidateConstraintFailure,
            Severity::Note,
            StandardStatus::Core,
            0,
            "OverloadCandidateConstraintFailure",
            "Candidate constraints are not satisfied.",
            "Ограничения кандидата не выполнены.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::OverloadCandidateDeductionFailure,
            Severity::Note,
            StandardStatus::Core,
            0,
            "OverloadCandidateDeductionFailure",
            "Candidate template argument deduction failed.",
            "Не удалось вывести аргументы шаблона кандидата.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::OverloadDeletedFunction,
            Severity::Error,
            StandardStatus::Core,
            1,
            "OverloadDeletedFunction",
            "Call to deleted function {0}.",
            "Вызов удалённой функции {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::OverloadDeletedFunctionReason,
            Severity::Note,
            StandardStatus::Cpp26,
            1,
            "OverloadDeletedFunctionReason",
            "Function was deleted with reason: {0}.",
            "Функция удалена по причине: {0}.",
            "P2573R2"
        },
        DiagnosticDescriptor{
            ErrorCode::OverloadInaccessibleFunction,
            Severity::Error,
            StandardStatus::Core,
            1,
            "OverloadInaccessibleFunction",
            "Selected function {0} is inaccessible.",
            "Выбранная функция {0} недоступна.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::OverloadAddressOfOverload,
            Severity::Error,
            StandardStatus::Core,
            1,
            "OverloadAddressOfOverload",
            "Cannot resolve overloaded function address for {0}.",
            "Невозможно разрешить адрес перегруженной функции {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::OverloadInvalidExplicitObjectArgument,
            Severity::Error,
            StandardStatus::Core,
            0,
            "OverloadInvalidExplicitObjectArgument",
            "Object argument does not satisfy the explicit object parameter.",
            "Аргумент объекта не соответствует явному объектному параметру.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InitializationMissingInitializer,
            Severity::Error,
            StandardStatus::Core,
            1,
            "InitializationMissingInitializer",
            "Declaration of {0} requires an initializer.",
            "Объявление {0} требует инициализатора.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InitializationTooManyInitializers,
            Severity::Error,
            StandardStatus::Core,
            1,
            "InitializationTooManyInitializers",
            "Too many initializers for {0}.",
            "Слишком много инициализаторов для {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InitializationNoMatchingConstructor,
            Severity::Error,
            StandardStatus::Core,
            1,
            "InitializationNoMatchingConstructor",
            "No matching constructor for {0}.",
            "Нет подходящего конструктора для {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InitializationInvalidDefaultInitialization,
            Severity::Error,
            StandardStatus::Core,
            1,
            "InitializationInvalidDefaultInitialization",
            "Type {0} cannot be default-initialized here.",
            "Тип {0} нельзя инициализировать по умолчанию в этом контексте.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InitializationInvalidValueInitialization,
            Severity::Error,
            StandardStatus::Core,
            1,
            "InitializationInvalidValueInitialization",
            "Type {0} cannot be value-initialized here.",
            "Тип {0} нельзя инициализировать значением в этом контексте.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InitializationInvalidListInitialization,
            Severity::Error,
            StandardStatus::Core,
            1,
            "InitializationInvalidListInitialization",
            "List-initialization of {0} is ill-formed.",
            "Инициализация списком типа {0} недопустима.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InitializationInvalidDesignator,
            Severity::Error,
            StandardStatus::Core,
            1,
            "InitializationInvalidDesignator",
            "Designator {0} does not identify an eligible aggregate member.",
            "Дизайнатор {0} не обозначает допустимый член агрегата.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InitializationDuplicateDesignator,
            Severity::Error,
            StandardStatus::Core,
            1,
            "InitializationDuplicateDesignator",
            "Member {0} is initialized more than once.",
            "Член {0} инициализирован более одного раза.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InitializationDesignatorOrder,
            Severity::Error,
            StandardStatus::Core,
            0,
            "InitializationDesignatorOrder",
            "Designators must follow the required declaration order.",
            "Дизайнаторы должны следовать требуемому порядку объявлений.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InitializationMixedDesignators,
            Severity::Error,
            StandardStatus::Core,
            0,
            "InitializationMixedDesignators",
            "Designated and non-designated initializers cannot be mixed here.",
            "В этом контексте нельзя смешивать обозначенные и необозначенные "
            "инициализаторы.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InitializationInvalidBaseDesignator,
            Severity::Error,
            StandardStatus::Cpp29Draft,
            0,
            "InitializationInvalidBaseDesignator",
            "Designator does not identify an eligible direct base class.",
            "Дизайнатор не обозначает допустимый прямой базовый класс.",
            "P2287R6"
        },
        DiagnosticDescriptor{
            ErrorCode::InitializationBaseDesignatorRequiresCpp29,
            Severity::Error,
            StandardStatus::Cpp29Draft,
            0,
            "InitializationBaseDesignatorRequiresCpp29",
            "Designated base initialization requires the C++29 feature.",
            "Обозначенная инициализация базового класса требует возможности "
            "C++29.",
            "P2287R6"
        },
        DiagnosticDescriptor{
            ErrorCode::InitializationUninitializedMember,
            Severity::Warning,
            StandardStatus::Core,
            1,
            "InitializationUninitializedMember",
            "Member {0} is not initialized.",
            "Член {0} не инициализирован.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InitializationReorderedInitializer,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "InitializationReorderedInitializer",
            "Initialization order differs from the written initializer order.",
            "Порядок инициализации отличается от записанного порядка "
            "инициализаторов.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InitializationReferenceWithoutInitializer,
            Severity::Error,
            StandardStatus::Core,
            0,
            "InitializationReferenceWithoutInitializer",
            "Reference declaration requires an initializer.",
            "Объявление ссылки требует инициализатора.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InitializationConstWithoutInitializer,
            Severity::Error,
            StandardStatus::Core,
            0,
            "InitializationConstWithoutInitializer",
            "Const object cannot be default-initialized in this context.",
            "Константный объект нельзя инициализировать по умолчанию в этом "
            "контексте.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InitializationSelfInitialization,
            Severity::Warning,
            StandardStatus::Core,
            1,
            "InitializationSelfInitialization",
            "Variable {0} is used in its own initializer.",
            "Переменная {0} используется в собственном инициализаторе.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InitializationUnionMultipleMembers,
            Severity::Error,
            StandardStatus::Core,
            0,
            "InitializationUnionMultipleMembers",
            "More than one union member is explicitly initialized.",
            "Явно инициализируется более одного члена объединения.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionInvalidOperand,
            Severity::Error,
            StandardStatus::Core,
            2,
            "ExpressionInvalidOperand",
            "Invalid operand of operator {0}: type {1}.",
            "Недопустимый операнд оператора {0}: тип {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionInvalidBinaryOperands,
            Severity::Error,
            StandardStatus::Core,
            3,
            "ExpressionInvalidBinaryOperands",
            "Operator {0} cannot be applied to {1} and {2}.",
            "Оператор {0} неприменим к {1} и {2}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionNotCallable,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ExpressionNotCallable",
            "Expression of type {0} is not callable.",
            "Выражение типа {0} нельзя вызвать.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionNotSubscriptable,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ExpressionNotSubscriptable",
            "Expression of type {0} cannot be subscripted.",
            "Выражение типа {0} не поддерживает индексирование.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionInvalidSubscript,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ExpressionInvalidSubscript",
            "Invalid subscript expression.",
            "Некорректное выражение индекса.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionInvalidDereference,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ExpressionInvalidDereference",
            "Cannot dereference expression of type {0}.",
            "Невозможно разыменовать выражение типа {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionInvalidAddressOf,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ExpressionInvalidAddressOf",
            "Cannot take the address of this expression.",
            "Невозможно получить адрес этого выражения.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionInvalidMemberAccess,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ExpressionInvalidMemberAccess",
            "Invalid member access on type {0}.",
            "Недопустимый доступ к члену типа {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionAssignmentToConst,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ExpressionAssignmentToConst",
            "Cannot assign to a const-qualified object.",
            "Невозможно присвоить значение const-квалифицированному объекту.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionAssignmentToArray,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ExpressionAssignmentToArray",
            "Array is not assignable.",
            "Массив не поддерживает присваивание.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionInvalidConditionalOperands,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ExpressionInvalidConditionalOperands",
            "Conditional operands have no permitted common result type.",
            "Операнды условного выражения не имеют допустимого общего "
            "результирующего типа.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionInvalidComparison,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ExpressionInvalidComparison",
            "Operands cannot be compared by {0}.",
            "Операнды нельзя сравнить оператором {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionArrayComparisonRemoved,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ExpressionArrayComparisonRemoved",
            "Direct comparison of arrays is ill-formed in C++26.",
            "Прямое сравнение массивов недопустимо в C++26.",
            "P2865R6"
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionInvalidPointerArithmetic,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ExpressionInvalidPointerArithmetic",
            "Pointer arithmetic is invalid for the operand types.",
            "Арифметика указателей недопустима для типов операндов.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionDivisionByZero,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "ExpressionDivisionByZero",
            "Division by zero may occur.",
            "Возможно деление на ноль.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionInvalidShiftCount,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "ExpressionInvalidShiftCount",
            "Shift count is outside the width of the promoted left operand.",
            "Величина сдвига выходит за ширину продвинутого левого операнда.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionIntegerOverflow,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "ExpressionIntegerOverflow",
            "Arithmetic operation may overflow.",
            "Арифметическая операция может вызвать переполнение.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionUnsequencedModification,
            Severity::Warning,
            StandardStatus::Core,
            1,
            "ExpressionUnsequencedModification",
            "Unsequenced modification or access to {0}.",
            "Неупорядоченное изменение или обращение к {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionDiscardedResult,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "ExpressionDiscardedResult",
            "Result of expression is discarded.",
            "Результат выражения отбрасывается.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionInvalidTypeid,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ExpressionInvalidTypeid",
            "Invalid operand of typeid.",
            "Недопустимый операнд typeid.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionInvalidNew,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ExpressionInvalidNew",
            "Invalid new-expression.",
            "Некорректное new-выражение.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionInvalidDelete,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ExpressionInvalidDelete",
            "Invalid delete-expression.",
            "Некорректное delete-выражение.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionInvalidFold,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ExpressionInvalidFold",
            "Invalid fold-expression.",
            "Некорректное fold-выражение.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionEmptyFold,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ExpressionEmptyFold",
            "Empty unary fold has no identity for operator {0}.",
            "Пустая унарная свёртка не имеет нейтрального элемента для "
            "оператора {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionInvalidPackIndex,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ExpressionInvalidPackIndex",
            "Pack index is not a valid integral constant expression.",
            "Индекс пакета не является допустимым целочисленным константным "
            "выражением.",
            "P2662R3"
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionPackIndexOutOfBounds,
            Severity::Error,
            StandardStatus::Cpp26,
            2,
            "ExpressionPackIndexOutOfBounds",
            "Pack index {0} is outside pack length {1}.",
            "Индекс пакета {0} выходит за длину пакета {1}.",
            "P2662R3"
        },
        DiagnosticDescriptor{
            ErrorCode::ExpressionPackIndexNotAPack,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ExpressionPackIndexNotAPack",
            "Pack indexing operand does not name an eligible pack.",
            "Операнд индексирования пакета не обозначает допустимый пакет.",
            "P2662R3"
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowNonBooleanCondition,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ControlFlowNonBooleanCondition",
            "Condition is not contextually convertible to bool.",
            "Условие нельзя контекстно преобразовать в bool.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowBreakOutsideLoopOrSwitch,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ControlFlowBreakOutsideLoopOrSwitch",
            "break is not within an enclosing loop or switch.",
            "break находится вне охватывающего цикла или switch.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowContinueOutsideLoop,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ControlFlowContinueOutsideLoop",
            "continue is not within an enclosing loop.",
            "continue находится вне охватывающего цикла.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowCaseOutsideSwitch,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ControlFlowCaseOutsideSwitch",
            "case label is not within a switch.",
            "Метка case находится вне switch.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowDefaultOutsideSwitch,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ControlFlowDefaultOutsideSwitch",
            "default label is not within a switch.",
            "Метка default находится вне switch.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowDuplicateCase,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ControlFlowDuplicateCase",
            "Duplicate case value {0}.",
            "Повторяющееся значение case {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowDuplicateDefault,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ControlFlowDuplicateDefault",
            "Multiple default labels in one switch.",
            "Несколько меток default в одном switch.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowInvalidCaseConstant,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ControlFlowInvalidCaseConstant",
            "Case value is not a permitted converted constant expression.",
            "Значение case не является допустимым преобразованным константным "
            "выражением.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowInvalidSwitchCondition,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ControlFlowInvalidSwitchCondition",
            "Switch condition has an invalid type.",
            "Условие switch имеет недопустимый тип.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowJumpOverInitialization,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ControlFlowJumpOverInitialization",
            "Jump enters a scope bypassing required initialization.",
            "Переход входит в область видимости в обход необходимой "
            "инициализации.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowJumpIntoProtectedScope,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ControlFlowJumpIntoProtectedScope",
            "Jump enters a protected statement or scope.",
            "Переход входит в защищённую инструкцию или область.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowUndefinedLabel,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ControlFlowUndefinedLabel",
            "Label {0} is not defined.",
            "Метка {0} не определена.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowDuplicateLabel,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ControlFlowDuplicateLabel",
            "Duplicate label {0}.",
            "Повторяющаяся метка {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowUnusedLabel,
            Severity::Warning,
            StandardStatus::Core,
            1,
            "ControlFlowUnusedLabel",
            "Unused label {0}.",
            "Неиспользуемая метка {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowMissingReturn,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "ControlFlowMissingReturn",
            "Control may reach the end of a value-returning function.",
            "Управление может достичь конца функции, возвращающей значение.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowReturnOutsideFunction,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ControlFlowReturnOutsideFunction",
            "return is not within a function body.",
            "return находится вне тела функции.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowReturnValueFromVoid,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ControlFlowReturnValueFromVoid",
            "Cannot return this value from a void function.",
            "Нельзя вернуть это значение из функции void.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowMissingReturnValue,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ControlFlowMissingReturnValue",
            "Return statement requires a value.",
            "Инструкция return требует значения.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowUnreachableCode,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "ControlFlowUnreachableCode",
            "Statement is unreachable.",
            "Инструкция недостижима.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowImplicitFallthrough,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "ControlFlowImplicitFallthrough",
            "Control falls through to another switch label.",
            "Управление неявно переходит к следующей метке switch.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowUnhandledEnumerator,
            Severity::Warning,
            StandardStatus::Core,
            1,
            "ControlFlowUnhandledEnumerator",
            "Switch does not handle enumerator {0}.",
            "Switch не обрабатывает элемент перечисления {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowInvalidRangeFor,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ControlFlowInvalidRangeFor",
            "Range-based for cannot obtain valid begin/end operations.",
            "Цикл range-for не может получить допустимые операции begin/end.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowInvalidIfConstexpr,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ControlFlowInvalidIfConstexpr",
            "if constexpr condition is not a valid constant expression.",
            "Условие if constexpr не является допустимым константным "
            "выражением.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowInvalidIfConsteval,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ControlFlowInvalidIfConsteval",
            "Malformed or misplaced if consteval statement.",
            "Некорректная или неуместная инструкция if consteval.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowNamedJumpRequiresCpp29,
            Severity::Error,
            StandardStatus::Cpp29Draft,
            0,
            "ControlFlowNamedJumpRequiresCpp29",
            "A labeled break or continue requires the C++29 feature.",
            "Именованный break или continue требует возможности C++29.",
            "P3568R4"
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowInvalidNamedBreakTarget,
            Severity::Error,
            StandardStatus::Cpp29Draft,
            1,
            "ControlFlowInvalidNamedBreakTarget",
            "Label {0} does not designate an eligible enclosing statement.",
            "Метка {0} не обозначает допустимую охватывающую инструкцию.",
            "P3568R4"
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowInvalidNamedContinueTarget,
            Severity::Error,
            StandardStatus::Cpp29Draft,
            1,
            "ControlFlowInvalidNamedContinueTarget",
            "Label {0} does not designate an eligible enclosing loop.",
            "Метка {0} не обозначает допустимый охватывающий цикл.",
            "P3568R4"
        },
        DiagnosticDescriptor{
            ErrorCode::ControlFlowTrivialInfiniteLoop,
            Severity::Note,
            StandardStatus::Cpp26,
            0,
            "ControlFlowTrivialInfiniteLoop",
            "Trivial infinite loop follows the active C++26 forward-progress "
            "rules.",
            "Тривиальный бесконечный цикл следует действующим правилам "
            "прогресса C++26.",
            "P2809R3"
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionConflictingReturnType,
            Severity::Error,
            StandardStatus::Core,
            1,
            "FunctionConflictingReturnType",
            "Conflicting return type for function {0}.",
            "Конфликтующий возвращаемый тип функции {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionInvalidReturnType,
            Severity::Error,
            StandardStatus::Core,
            1,
            "FunctionInvalidReturnType",
            "Invalid function return type {0}.",
            "Недопустимый возвращаемый тип функции {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionInvalidParameterType,
            Severity::Error,
            StandardStatus::Core,
            1,
            "FunctionInvalidParameterType",
            "Invalid parameter type {0}.",
            "Недопустимый тип параметра {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionDuplicateParameter,
            Severity::Error,
            StandardStatus::Core,
            1,
            "FunctionDuplicateParameter",
            "Duplicate parameter name {0}.",
            "Повторяющееся имя параметра {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionMissingDefaultArgument,
            Severity::Error,
            StandardStatus::Core,
            0,
            "FunctionMissingDefaultArgument",
            "Missing default argument after a defaulted parameter.",
            "Отсутствует аргумент по умолчанию после параметра с аргументом по "
            "умолчанию.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionRedefinedDefaultArgument,
            Severity::Error,
            StandardStatus::Core,
            0,
            "FunctionRedefinedDefaultArgument",
            "Default argument is specified more than once.",
            "Аргумент по умолчанию задан более одного раза.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionInvalidDefaultArgument,
            Severity::Error,
            StandardStatus::Core,
            0,
            "FunctionInvalidDefaultArgument",
            "Default argument is invalid in this context.",
            "Аргумент по умолчанию недопустим в этом контексте.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionInvalidExplicitObjectParameter,
            Severity::Error,
            StandardStatus::Core,
            0,
            "FunctionInvalidExplicitObjectParameter",
            "Invalid explicit object parameter.",
            "Недопустимый явный объектный параметр.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionInvalidExplicitObjectPosition,
            Severity::Error,
            StandardStatus::Core,
            0,
            "FunctionInvalidExplicitObjectPosition",
            "Explicit object parameter must appear in the required parameter "
            "position.",
            "Явный объектный параметр должен находиться в требуемой позиции.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionExplicitObjectWithCvRef,
            Severity::Error,
            StandardStatus::Core,
            0,
            "FunctionExplicitObjectWithCvRef",
            "Explicit-object member function cannot have these cv/ref "
            "qualifiers.",
            "Функция-член с явным объектным параметром не может иметь эти "
            "cv/ref-квалификаторы.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionInvalidDefaultedFunction,
            Severity::Error,
            StandardStatus::Core,
            0,
            "FunctionInvalidDefaultedFunction",
            "Function cannot be explicitly defaulted.",
            "Функция не может быть явно определена по умолчанию.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionInvalidDeletedFunction,
            Severity::Error,
            StandardStatus::Core,
            0,
            "FunctionInvalidDeletedFunction",
            "Deleted definition is invalid in this context.",
            "Удалённое определение недопустимо в этом контексте.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionInvalidDeleteReason,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "FunctionInvalidDeleteReason",
            "Deleted function reason does not meet string requirements.",
            "Причина удаления функции не удовлетворяет требованиям к строке.",
            "P2573R2"
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionInvalidDefaultedComparison,
            Severity::Error,
            StandardStatus::Core,
            0,
            "FunctionInvalidDefaultedComparison",
            "Defaulted comparison function does not meet signature "
            "requirements.",
            "Функция сравнения по умолчанию не удовлетворяет требованиям "
            "сигнатуры.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionInvalidDefaultedPostfix,
            Severity::Error,
            StandardStatus::Cpp29Draft,
            0,
            "FunctionInvalidDefaultedPostfix",
            "Postfix operator cannot be defaulted with this signature.",
            "Постфиксный оператор нельзя определить по умолчанию с этой "
            "сигнатурой.",
            "P3668R4"
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionInvalidDefaultedAssignment,
            Severity::Error,
            StandardStatus::Cpp29Draft,
            0,
            "FunctionInvalidDefaultedAssignment",
            "Defaulted assignment operator violates the active signature "
            "restrictions.",
            "Оператор присваивания по умолчанию нарушает действующие "
            "ограничения сигнатуры.",
            "P2953R5"
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionInvalidDefaultedDeducedReturn,
            Severity::Error,
            StandardStatus::Cpp29Draft,
            0,
            "FunctionInvalidDefaultedDeducedReturn",
            "Unable to deduce a permitted return type for the defaulted "
            "operator.",
            "Невозможно вывести допустимый возвращаемый тип оператора по "
            "умолчанию.",
            "P2952R5"
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionInvalidOperatorArity,
            Severity::Error,
            StandardStatus::Core,
            1,
            "FunctionInvalidOperatorArity",
            "Operator {0} has an invalid number of parameters.",
            "Оператор {0} имеет недопустимое число параметров.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionInvalidOperatorParameter,
            Severity::Error,
            StandardStatus::Core,
            1,
            "FunctionInvalidOperatorParameter",
            "Operator function {0} has an invalid parameter type.",
            "Функция-оператор {0} имеет недопустимый тип параметра.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionInvalidLiteralOperator,
            Severity::Error,
            StandardStatus::Core,
            0,
            "FunctionInvalidLiteralOperator",
            "Invalid literal operator signature.",
            "Некорректная сигнатура литерального оператора.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionInvalidMainSignature,
            Severity::Error,
            StandardStatus::Core,
            0,
            "FunctionInvalidMainSignature",
            "Entry point has an invalid signature.",
            "Точка входа имеет недопустимую сигнатуру.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionInvalidMainLinkage,
            Severity::Error,
            StandardStatus::Core,
            0,
            "FunctionInvalidMainLinkage",
            "Entry point has invalid module attachment or linkage.",
            "Точка входа имеет недопустимую модульную принадлежность или "
            "связывание.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionInvalidNoreturnReturn,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "FunctionInvalidNoreturnReturn",
            "A noreturn function may return to its caller.",
            "Функция noreturn может вернуть управление вызывающей стороне.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionInvalidNoexcept,
            Severity::Error,
            StandardStatus::Core,
            0,
            "FunctionInvalidNoexcept",
            "Invalid exception specification.",
            "Некорректная спецификация исключений.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionInconsistentNoexcept,
            Severity::Error,
            StandardStatus::Core,
            0,
            "FunctionInconsistentNoexcept",
            "Exception specification differs from a previous declaration.",
            "Спецификация исключений отличается от предыдущего объявления.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::FunctionDeprecatedVariadicComma,
            Severity::Warning,
            StandardStatus::Cpp26,
            0,
            "FunctionDeprecatedVariadicComma",
            "Comma-less C-style variadic declaration is deprecated.",
            "Вариативное C-style объявление без запятой устарело.",
            "P3176R1"
        },
        DiagnosticDescriptor{
            ErrorCode::ClassInvalidMemberDeclaration,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ClassInvalidMemberDeclaration",
            "Invalid class member declaration.",
            "Некорректное объявление члена класса.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ClassDuplicateMember,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ClassDuplicateMember",
            "Duplicate member declaration {0}.",
            "Повторное объявление члена {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ClassInvalidConstructor,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ClassInvalidConstructor",
            "Invalid constructor declaration.",
            "Некорректное объявление конструктора.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ClassInvalidDestructor,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ClassInvalidDestructor",
            "Invalid destructor declaration.",
            "Некорректное объявление деструктора.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ClassConstructorReturnType,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ClassConstructorReturnType",
            "Constructor cannot declare a return type.",
            "Конструктор не может объявлять возвращаемый тип.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ClassDestructorParameters,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ClassDestructorParameters",
            "Destructor cannot have ordinary parameters.",
            "Деструктор не может иметь обычные параметры.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ClassInvalidDelegatingConstructor,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ClassInvalidDelegatingConstructor",
            "Invalid delegating constructor initializer.",
            "Некорректный инициализатор делегирующего конструктора.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ClassDelegationCycle,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ClassDelegationCycle",
            "Delegating constructors form a cycle.",
            "Делегирующие конструкторы образуют цикл.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ClassInvalidMemberInitializer,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ClassInvalidMemberInitializer",
            "Initializer does not designate a valid base or member.",
            "Инициализатор не обозначает допустимую базу или член.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ClassInvalidThis,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ClassInvalidThis",
            "this is not permitted in this context.",
            "this недопустим в этом контексте.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ClassNonStaticMemberWithoutObject,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ClassNonStaticMemberWithoutObject",
            "Non-static member requires an object.",
            "Нестатический член требует объект.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ClassPrivateMember,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ClassPrivateMember",
            "Member {0} is private in this context.",
            "Член {0} является закрытым в этом контексте.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ClassProtectedMember,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ClassProtectedMember",
            "Member {0} is protected in this context.",
            "Член {0} является защищённым в этом контексте.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ClassAbstractClassInstantiation,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ClassAbstractClassInstantiation",
            "Cannot instantiate abstract class {0}.",
            "Невозможно создать экземпляр абстрактного класса {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ClassDeletedSpecialMember,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ClassDeletedSpecialMember",
            "Required special member function of {0} is deleted.",
            "Необходимая специальная функция-член типа {0} удалена.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ClassInvalidUnionMember,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ClassInvalidUnionMember",
            "Member is not permitted in a union.",
            "Член недопустим в объединении.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ClassInvalidUnionLifetime,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ClassInvalidUnionLifetime",
            "Union member lifetime cannot be started by this operation.",
            "Время жизни члена объединения нельзя начать этой операцией.",
            "P3074R7; P3726R2"
        },
        DiagnosticDescriptor{
            ErrorCode::ClassInvalidAnonymousUnion,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ClassInvalidAnonymousUnion",
            "Invalid declaration in an anonymous union.",
            "Некорректное объявление в анонимном объединении.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ClassInvalidMutableMember,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ClassInvalidMutableMember",
            "mutable is invalid for this member.",
            "mutable недопустим для этого члена.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ClassIncompleteMemberType,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ClassIncompleteMemberType",
            "Non-static data member has incomplete type {0}.",
            "Нестатический член данных имеет неполный тип {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ClassInvalidLocalClassMember,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ClassInvalidLocalClassMember",
            "Member is not allowed in this local class.",
            "Член недопустим в этом локальном классе.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ClassPureVirtualHere,
            Severity::Note,
            StandardStatus::Core,
            0,
            "ClassPureVirtualHere",
            "Unimplemented pure virtual function is declared here.",
            "Нереализованная чисто виртуальная функция объявлена здесь.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InheritanceInvalidBaseType,
            Severity::Error,
            StandardStatus::Core,
            1,
            "InheritanceInvalidBaseType",
            "Type {0} cannot be used as a base class.",
            "Тип {0} нельзя использовать в качестве базового класса.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InheritanceDuplicateBase,
            Severity::Error,
            StandardStatus::Core,
            1,
            "InheritanceDuplicateBase",
            "Duplicate direct base class {0}.",
            "Повторяющийся прямой базовый класс {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InheritanceIncompleteBase,
            Severity::Error,
            StandardStatus::Core,
            1,
            "InheritanceIncompleteBase",
            "Base class {0} is incomplete.",
            "Базовый класс {0} неполон.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InheritanceFinalBase,
            Severity::Error,
            StandardStatus::Core,
            1,
            "InheritanceFinalBase",
            "Cannot derive from final class {0}.",
            "Нельзя наследовать от final-класса {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InheritanceInheritanceCycle,
            Severity::Error,
            StandardStatus::Core,
            0,
            "InheritanceInheritanceCycle",
            "Inheritance hierarchy contains a cycle.",
            "Иерархия наследования содержит цикл.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InheritanceAmbiguousBase,
            Severity::Error,
            StandardStatus::Core,
            1,
            "InheritanceAmbiguousBase",
            "Base class {0} is ambiguous.",
            "Базовый класс {0} неоднозначен.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InheritanceInaccessibleBase,
            Severity::Error,
            StandardStatus::Core,
            1,
            "InheritanceInaccessibleBase",
            "Base class {0} is inaccessible.",
            "Базовый класс {0} недоступен.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InheritanceInvalidOverride,
            Severity::Error,
            StandardStatus::Core,
            0,
            "InheritanceInvalidOverride",
            "Function marked override does not override a base virtual "
            "function.",
            "Функция с override не переопределяет виртуальную функцию базы.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InheritanceOverridesFinal,
            Severity::Error,
            StandardStatus::Core,
            0,
            "InheritanceOverridesFinal",
            "Function overrides a final virtual function.",
            "Функция переопределяет final-виртуальную функцию.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InheritanceInvalidCovariantReturn,
            Severity::Error,
            StandardStatus::Core,
            0,
            "InheritanceInvalidCovariantReturn",
            "Overriding function has an invalid covariant return type.",
            "Переопределяющая функция имеет недопустимый ковариантный "
            "возвращаемый тип.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InheritanceInvalidVirtual,
            Severity::Error,
            StandardStatus::Core,
            0,
            "InheritanceInvalidVirtual",
            "virtual is not allowed on this function.",
            "virtual недопустим для этой функции.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InheritanceMultipleFinalOverriders,
            Severity::Error,
            StandardStatus::Core,
            0,
            "InheritanceMultipleFinalOverriders",
            "Virtual function has multiple final overriders.",
            "Виртуальная функция имеет несколько конечных переопределений.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InheritanceInvalidPureSpecifier,
            Severity::Error,
            StandardStatus::Core,
            0,
            "InheritanceInvalidPureSpecifier",
            "Pure-specifier is not valid on this declaration.",
            "Спецификатор чистой виртуальной функции недопустим для этого "
            "объявления.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InheritanceNonVirtualDestructor,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "InheritanceNonVirtualDestructor",
            "Polymorphic class has a non-virtual destructor.",
            "Полиморфный класс имеет невиртуальный деструктор.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InheritanceHiddenVirtual,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "InheritanceHiddenVirtual",
            "Declaration hides a base virtual overload.",
            "Объявление скрывает виртуальную перегрузку базового класса.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::EnumInvalidUnderlyingType,
            Severity::Error,
            StandardStatus::Core,
            0,
            "EnumInvalidUnderlyingType",
            "Enumeration underlying type must be a permitted integral type.",
            "Базовый тип перечисления должен быть допустимым целочисленным "
            "типом.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::EnumUnderlyingTypeMismatch,
            Severity::Error,
            StandardStatus::Core,
            0,
            "EnumUnderlyingTypeMismatch",
            "Enumeration underlying type differs from the previous "
            "declaration.",
            "Базовый тип перечисления отличается от предыдущего объявления.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::EnumInvalidEnumeratorValue,
            Severity::Error,
            StandardStatus::Core,
            0,
            "EnumInvalidEnumeratorValue",
            "Enumerator value is not a permitted constant expression.",
            "Значение элемента перечисления не является допустимым константным "
            "выражением.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::EnumEnumeratorOutOfRange,
            Severity::Error,
            StandardStatus::Core,
            0,
            "EnumEnumeratorOutOfRange",
            "Enumerator value is outside the underlying type range.",
            "Значение элемента перечисления выходит за диапазон базового типа.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::EnumDuplicateEnumerator,
            Severity::Error,
            StandardStatus::Core,
            1,
            "EnumDuplicateEnumerator",
            "Duplicate enumerator {0}.",
            "Повторяющийся элемент перечисления {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::EnumInvalidOpaqueEnum,
            Severity::Error,
            StandardStatus::Core,
            0,
            "EnumInvalidOpaqueEnum",
            "Invalid opaque enumeration declaration.",
            "Некорректное непрозрачное объявление перечисления.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::EnumEnumScopeMismatch,
            Severity::Error,
            StandardStatus::Core,
            0,
            "EnumEnumScopeMismatch",
            "Scopedness differs from the previous enumeration declaration.",
            "Вид области перечисления отличается от предыдущего объявления.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateInvalidTemplateDeclaration,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TemplateInvalidTemplateDeclaration",
            "Invalid template declaration.",
            "Некорректное объявление шаблона.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateInvalidTemplateParameter,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TemplateInvalidTemplateParameter",
            "Invalid template parameter declaration.",
            "Некорректное объявление параметра шаблона.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateDuplicateTemplateParameter,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TemplateDuplicateTemplateParameter",
            "Duplicate template parameter {0}.",
            "Повторяющийся параметр шаблона {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateInvalidTemplateArgument,
            Severity::Error,
            StandardStatus::Core,
            2,
            "TemplateInvalidTemplateArgument",
            "Template argument {0} is invalid for parameter {1}.",
            "Аргумент шаблона {0} недопустим для параметра {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateWrongArgumentKind,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TemplateWrongArgumentKind",
            "Template argument kind does not match its parameter kind.",
            "Вид аргумента шаблона не соответствует виду параметра.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateTemplateArityMismatch,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TemplateTemplateArityMismatch",
            "Template argument count does not match the parameter list.",
            "Количество аргументов шаблона не соответствует списку параметров.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateMissingTemplateArgument,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TemplateMissingTemplateArgument",
            "Missing template argument for {0}.",
            "Отсутствует аргумент шаблона для {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateDeductionFailed,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TemplateDeductionFailed",
            "Template argument deduction failed for {0}.",
            "Не удалось вывести аргументы шаблона для {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateConflictingDeduction,
            Severity::Error,
            StandardStatus::Core,
            3,
            "TemplateConflictingDeduction",
            "Conflicting deductions for parameter {0}: {1} and {2}.",
            "Конфликтующий вывод для параметра {0}: {1} и {2}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateSubstitutionFailure,
            Severity::Note,
            StandardStatus::Core,
            1,
            "TemplateSubstitutionFailure",
            "Substitution failed: {0}.",
            "Подстановка завершилась неудачей: {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateNonDeducedParameter,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TemplateNonDeducedParameter",
            "Template parameter {0} could not be deduced.",
            "Не удалось вывести параметр шаблона {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateInvalidSpecialization,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TemplateInvalidSpecialization",
            "Invalid template specialization.",
            "Некорректная специализация шаблона.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateSpecializationAfterInstantiation,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TemplateSpecializationAfterInstantiation",
            "Explicit specialization follows an instantiation that precludes "
            "it.",
            "Явная специализация следует после препятствующей ей инстанциации.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateAmbiguousPartialSpecialization,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TemplateAmbiguousPartialSpecialization",
            "Partial specialization selection is ambiguous.",
            "Выбор частичной специализации неоднозначен.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateInvalidPartialSpecialization,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TemplateInvalidPartialSpecialization",
            "Partial specialization is not more specialized or is otherwise "
            "invalid.",
            "Частичная специализация не является более специализированной или "
            "недопустима по другой причине.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateInvalidExplicitInstantiation,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TemplateInvalidExplicitInstantiation",
            "Invalid explicit instantiation.",
            "Некорректная явная инстанциация.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateUndefinedTemplate,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TemplateUndefinedTemplate",
            "Instantiation requires the definition of template {0}.",
            "Инстанциация требует определения шаблона {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateInstantiationDepthExceeded,
            Severity::Fatal,
            StandardStatus::Core,
            1,
            "TemplateInstantiationDepthExceeded",
            "Template instantiation depth limit of {0} exceeded.",
            "Превышен предел глубины инстанциации шаблонов {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateInstantiationCycle,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TemplateInstantiationCycle",
            "Recursive template instantiation cannot complete.",
            "Рекурсивная инстанциация шаблона не может завершиться.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateInstantiationHere,
            Severity::Note,
            StandardStatus::Core,
            1,
            "TemplateInstantiationHere",
            "In instantiation of {0}, requested here.",
            "Инстанциация {0} запрошена здесь.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateInvalidPackPosition,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TemplateInvalidPackPosition",
            "Parameter pack is not permitted in this position.",
            "Пакет параметров недопустим в этой позиции.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateUnexpandedPack,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TemplateUnexpandedPack",
            "Parameter pack {0} is not expanded.",
            "Пакет параметров {0} не раскрыт.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateNoPackInExpansion,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TemplateNoPackInExpansion",
            "Pack expansion contains no unexpanded parameter pack.",
            "Раскрытие пакета не содержит нераскрытого пакета параметров.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplatePackLengthMismatch,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TemplatePackLengthMismatch",
            "Simultaneously expanded packs have different lengths.",
            "Одновременно раскрываемые пакеты имеют разную длину.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateInvalidNonTypeArgument,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TemplateInvalidNonTypeArgument",
            "Template argument is not a permitted constant template argument.",
            "Аргумент шаблона не является допустимым константным аргументом.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateInvalidStructuralArgument,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TemplateInvalidStructuralArgument",
            "Constant template argument does not satisfy structural type or "
            "value requirements.",
            "Константный аргумент шаблона не удовлетворяет структурным "
            "требованиям типа или значения.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateInvalidTemplateTemplateArgument,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TemplateInvalidTemplateTemplateArgument",
            "Template template argument does not match its parameter.",
            "Шаблонный аргумент не соответствует шаблонному параметру.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateCtadFailed,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TemplateCtadFailed",
            "Class template argument deduction failed for {0}.",
            "Не удалось вывести аргументы шаблона класса {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateInvalidDeductionGuide,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TemplateInvalidDeductionGuide",
            "Invalid deduction guide declaration.",
            "Некорректное объявление deduction guide.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateAmbiguousDeductionGuide,
            Severity::Error,
            StandardStatus::Core,
            0,
            "TemplateAmbiguousDeductionGuide",
            "Deduction guide selection is ambiguous.",
            "Выбор deduction guide неоднозначен.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateInvalidConceptTemplateParameter,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "TemplateInvalidConceptTemplateParameter",
            "Concept template parameter or argument does not meet its required "
            "kind.",
            "Шаблонный параметр или аргумент концепта не соответствует "
            "требуемому виду.",
            "P2841R7"
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateInvalidVariableTemplateParameter,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "TemplateInvalidVariableTemplateParameter",
            "Variable template argument does not match the template parameter.",
            "Аргумент шаблона переменной не соответствует шаблонному "
            "параметру.",
            "P2841R7"
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateInvalidTemplatePackIndex,
            Severity::Error,
            StandardStatus::Cpp29Draft,
            0,
            "TemplateInvalidTemplatePackIndex",
            "Indexed template pack does not produce a permitted template.",
            "Индексированный пакет шаблонов не порождает допустимый шаблон.",
            "P3670R4"
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateTemplatePackIndexRequiresCpp29,
            Severity::Error,
            StandardStatus::Cpp29Draft,
            0,
            "TemplateTemplatePackIndexRequiresCpp29",
            "Indexing a template pack requires the C++29 feature.",
            "Индексирование пакета шаблонов требует возможности C++29.",
            "P3670R4"
        },
        DiagnosticDescriptor{
            ErrorCode::TemplateInvalidTemplateTemplateCtad,
            Severity::Error,
            StandardStatus::DefectReport,
            0,
            "TemplateInvalidTemplateTemplateCtad",
            "Deduction through a type template template parameter failed.",
            "Вывод через типовой шаблонный параметр завершился неудачей.",
            "P3865R3"
        },
        DiagnosticDescriptor{
            ErrorCode::ConstraintUnsatisfied,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ConstraintUnsatisfied",
            "Constraints are not satisfied for {0}.",
            "Ограничения для {0} не выполнены.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstraintInvalidConceptDeclaration,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstraintInvalidConceptDeclaration",
            "Invalid concept declaration.",
            "Некорректное объявление концепта.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstraintConceptRedefinition,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ConstraintConceptRedefinition",
            "Redefinition of concept {0}.",
            "Повторное определение концепта {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstraintInvalidConceptArgument,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstraintInvalidConceptArgument",
            "Invalid concept argument.",
            "Недопустимый аргумент концепта.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstraintInvalidConstraintExpression,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstraintInvalidConstraintExpression",
            "Constraint is not a permitted constant boolean expression.",
            "Ограничение не является допустимым константным булевым "
            "выражением.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstraintAtomicConstraintNotBool,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstraintAtomicConstraintNotBool",
            "Atomic constraint does not have type bool.",
            "Атомарное ограничение не имеет тип bool.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstraintConstraintNormalizationFailed,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstraintConstraintNormalizationFailed",
            "Constraint normalization failed.",
            "Нормализация ограничения завершилась неудачей.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstraintConstraintRecursion,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstraintConstraintRecursion",
            "Constraint satisfaction depends on itself.",
            "Выполнение ограничения зависит от самого себя.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstraintChangedSatisfaction,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstraintChangedSatisfaction",
            "Constraint satisfaction changed for identical atomic constraints "
            "and arguments.",
            "Результат выполнения ограничения изменился для одинаковых "
            "атомарных ограничений и аргументов.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstraintInvalidRequiresExpression,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstraintInvalidRequiresExpression",
            "Malformed or invalid requires-expression.",
            "Некорректное или недопустимое requires-выражение.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstraintInvalidSimpleRequirement,
            Severity::Note,
            StandardStatus::Core,
            1,
            "ConstraintInvalidSimpleRequirement",
            "Simple requirement is not satisfied: {0}.",
            "Простое требование не выполнено: {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstraintInvalidTypeRequirement,
            Severity::Note,
            StandardStatus::Core,
            1,
            "ConstraintInvalidTypeRequirement",
            "Required type is invalid: {0}.",
            "Требуемый тип недопустим: {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstraintInvalidCompoundRequirement,
            Severity::Note,
            StandardStatus::Core,
            1,
            "ConstraintInvalidCompoundRequirement",
            "Compound requirement is not satisfied: {0}.",
            "Составное требование не выполнено: {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstraintInvalidNestedRequirement,
            Severity::Note,
            StandardStatus::Core,
            1,
            "ConstraintInvalidNestedRequirement",
            "Nested requirement is not satisfied: {0}.",
            "Вложенное требование не выполнено: {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstraintRequirementMayThrow,
            Severity::Note,
            StandardStatus::Core,
            0,
            "ConstraintRequirementMayThrow",
            "Required expression is potentially throwing.",
            "Требуемое выражение потенциально выбрасывает исключение.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstraintRequirementReturnType,
            Severity::Note,
            StandardStatus::Core,
            0,
            "ConstraintRequirementReturnType",
            "Expression does not satisfy the required return-type constraint.",
            "Выражение не удовлетворяет ограничению возвращаемого типа.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstraintInvalidRequiresParameter,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstraintInvalidRequiresParameter",
            "Invalid local parameter of a requires-expression.",
            "Недопустимый локальный параметр requires-выражения.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstraintAmbiguousSubsumption,
            Severity::Note,
            StandardStatus::Core,
            0,
            "ConstraintAmbiguousSubsumption",
            "Neither constraint subsumes the other.",
            "Ни одно ограничение не поглощает другое.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstraintFoldSubsumptionFailure,
            Severity::Note,
            StandardStatus::Cpp26,
            0,
            "ConstraintFoldSubsumptionFailure",
            "Fold-expanded constraints do not satisfy the required subsumption "
            "relation.",
            "Раскрытые fold-ограничения не удовлетворяют требуемому отношению "
            "поглощения.",
            "P2963R3"
        },
        DiagnosticDescriptor{
            ErrorCode::ConstraintConditionalNoexceptRequirement,
            Severity::Note,
            StandardStatus::Cpp29Draft,
            0,
            "ConstraintConditionalNoexceptRequirement",
            "Conditional noexcept requirement is not well-formed or not "
            "satisfied.",
            "Условное noexcept-требование некорректно или не выполнено.",
            "P3822R2"
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationNotConstantExpression,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ConstantEvaluationNotConstantExpression",
            "Expression is not a constant expression: {0}.",
            "Выражение не является константным: {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationNonConstexprCall,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ConstantEvaluationNonConstexprCall",
            "Call to non-constexpr function {0} during constant evaluation.",
            "Вызов неконстантной функции {0} при константном вычислении.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationImmediateInvocationFailed,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstantEvaluationImmediateInvocationFailed",
            "Immediate invocation is not a constant expression.",
            "Немедленный вызов не является константным выражением.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationImmediateFunctionAddressEscape,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstantEvaluationImmediateFunctionAddressEscape",
            "Pointer to an immediate function escapes a permitted context.",
            "Указатель на немедленную функцию покидает допустимый контекст.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationIndeterminateRead,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstantEvaluationIndeterminateRead",
            "Constant evaluation reads an indeterminate value.",
            "Константное вычисление читает неопределённое значение.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationErroneousRead,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ConstantEvaluationErroneousRead",
            "Constant evaluation would perform erroneous behavior.",
            "Константное вычисление привело бы к erroneous behavior.",
            "P2795R5; P3684R1"
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationVolatileRead,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstantEvaluationVolatileRead",
            "Constant evaluation reads a volatile glvalue.",
            "Константное вычисление читает volatile glvalue.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationLifetimeViolation,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstantEvaluationLifetimeViolation",
            "Constant evaluation accesses an object outside its permitted "
            "lifetime.",
            "Константное вычисление обращается к объекту вне допустимого "
            "времени жизни.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationInactiveUnionMember,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstantEvaluationInactiveUnionMember",
            "Constant evaluation accesses an inactive union member.",
            "Константное вычисление обращается к неактивному члену "
            "объединения.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationInvalidMutation,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstantEvaluationInvalidMutation",
            "Constant evaluation modifies an object not permitted to be "
            "modified.",
            "Константное вычисление изменяет объект, изменение которого "
            "недопустимо.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationUndefinedBehavior,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ConstantEvaluationUndefinedBehavior",
            "Constant evaluation would have undefined behavior: {0}.",
            "Константное вычисление привело бы к неопределённому поведению: "
            "{0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationDivisionByZero,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstantEvaluationDivisionByZero",
            "Division by zero in a constant expression.",
            "Деление на ноль в константном выражении.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationOverflow,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstantEvaluationOverflow",
            "Overflow in a constant expression.",
            "Переполнение в константном выражении.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationOutOfBounds,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstantEvaluationOutOfBounds",
            "Out-of-bounds access during constant evaluation.",
            "Выход за границы при константном вычислении.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationInvalidPointer,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstantEvaluationInvalidPointer",
            "Invalid pointer operation in a constant expression.",
            "Недопустимая операция с указателем в константном выражении.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationInvalidCast,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstantEvaluationInvalidCast",
            "Cast is not permitted in constant evaluation.",
            "Преобразование недопустимо при константном вычислении.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationVoidPointerCast,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ConstantEvaluationVoidPointerCast",
            "Conversion from void pointer fails constant-evaluation type "
            "requirements.",
            "Преобразование из указателя void не удовлетворяет требованиям "
            "константного вычисления.",
            "P2738R1"
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationAllocationEscapes,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstantEvaluationAllocationEscapes",
            "Allocation is not released or otherwise permitted by "
            "constant-expression rules.",
            "Выделенная память не освобождена или нарушает правила константных "
            "выражений.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationInvalidPlacementNew,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ConstantEvaluationInvalidPlacementNew",
            "Placement new does not meet constant-evaluation requirements.",
            "Placement new не удовлетворяет требованиям константного "
            "вычисления.",
            "P2747R2"
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationInvalidVirtualCall,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConstantEvaluationInvalidVirtualCall",
            "Virtual dispatch cannot be resolved in this constant evaluation.",
            "Виртуальный вызов нельзя разрешить при этом константном "
            "вычислении.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationInvalidVirtualBase,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ConstantEvaluationInvalidVirtualBase",
            "Virtual base access or construction fails constant-evaluation "
            "requirements.",
            "Доступ к виртуальной базе или её создание нарушает требования "
            "константного вычисления.",
            "P3533R2"
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationUncaughtException,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ConstantEvaluationUncaughtException",
            "Exception escapes constant evaluation.",
            "Исключение покидает константное вычисление.",
            "P3068R6"
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationExceptionObjectEscapes,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ConstantEvaluationExceptionObjectEscapes",
            "Exception object cannot escape this constant evaluation.",
            "Объект исключения не может покинуть это константное вычисление.",
            "P3068R6"
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationConstevalOnlyEscape,
            Severity::Error,
            StandardStatus::DefectReport,
            0,
            "ConstantEvaluationConstevalOnlyEscape",
            "Consteval-only value is used outside a permitted immediate "
            "context.",
            "Значение consteval-only используется вне допустимого немедленного "
            "контекста.",
            "P4101R1"
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationStepLimit,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ConstantEvaluationStepLimit",
            "Constant evaluation step limit of {0} exceeded.",
            "Превышен предел шагов константного вычисления {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationCallDepthLimit,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ConstantEvaluationCallDepthLimit",
            "Constant evaluation call depth limit of {0} exceeded.",
            "Превышен предел глубины вызовов константного вычисления {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationMemoryLimit,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ConstantEvaluationMemoryLimit",
            "Constant evaluation memory limit of {0} bytes exceeded.",
            "Превышен предел памяти константного вычисления {0} байт.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConstantEvaluationEvaluationFrame,
            Severity::Note,
            StandardStatus::Core,
            1,
            "ConstantEvaluationEvaluationFrame",
            "In constant evaluation of {0}.",
            "При константном вычислении {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LambdaInvalidCapture,
            Severity::Error,
            StandardStatus::Core,
            1,
            "LambdaInvalidCapture",
            "Invalid lambda capture {0}.",
            "Недопустимый захват лямбда-выражения {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LambdaDuplicateCapture,
            Severity::Error,
            StandardStatus::Core,
            1,
            "LambdaDuplicateCapture",
            "Lambda captures {0} more than once.",
            "Лямбда-выражение захватывает {0} более одного раза.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LambdaCaptureNotAllowed,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LambdaCaptureNotAllowed",
            "Lambda capture is not permitted in this context.",
            "Захват лямбда-выражения недопустим в этом контексте.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LambdaMissingCapture,
            Severity::Error,
            StandardStatus::Core,
            1,
            "LambdaMissingCapture",
            "Variable {0} is not captured by this lambda.",
            "Переменная {0} не захвачена этим лямбда-выражением.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LambdaInvalidThisCapture,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LambdaInvalidThisCapture",
            "this capture is invalid in this context.",
            "Захват this недопустим в этом контексте.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LambdaDeprecatedImplicitThisCapture,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "LambdaDeprecatedImplicitThisCapture",
            "Implicit capture of this via a by-copy default is deprecated.",
            "Неявный захват this через захват по копии по умолчанию устарел.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LambdaInvalidInitCapture,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LambdaInvalidInitCapture",
            "Invalid lambda init-capture.",
            "Некорректный init-capture лямбда-выражения.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LambdaInvalidCapturePack,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LambdaInvalidCapturePack",
            "Invalid lambda capture pack expansion.",
            "Некорректное раскрытие пакета захватов лямбда-выражения.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LambdaInvalidStaticLambdaCapture,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LambdaInvalidStaticLambdaCapture",
            "Static lambda cannot have captures.",
            "Статическое лямбда-выражение не может иметь захваты.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LambdaInvalidLambdaSpecifier,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LambdaInvalidLambdaSpecifier",
            "Lambda specifier combination is invalid.",
            "Недопустимая комбинация спецификаторов лямбда-выражения.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LambdaInvalidLambdaConversion,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LambdaInvalidLambdaConversion",
            "Lambda cannot be converted to the requested function pointer "
            "type.",
            "Лямбда-выражение нельзя преобразовать в требуемый указательный "
            "тип функции.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LambdaDanglingCapture,
            Severity::Warning,
            StandardStatus::Core,
            1,
            "LambdaDanglingCapture",
            "Lambda may outlive the object captured by reference: {0}.",
            "Лямбда-выражение может пережить объект, захваченный по ссылке: "
            "{0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LambdaCaptureInitializationOrder,
            Severity::Warning,
            StandardStatus::DefectReport,
            0,
            "LambdaCaptureInitializationOrder",
            "Capture initializer depends on an object not yet initialized in "
            "the active capture order.",
            "Инициализатор захвата зависит от объекта, ещё не "
            "инициализированного в действующем порядке захватов.",
            "P3847R1"
        },
        DiagnosticDescriptor{
            ErrorCode::CoroutineInvalidContext,
            Severity::Error,
            StandardStatus::Core,
            1,
            "CoroutineInvalidContext",
            "Coroutine keyword {0} is not permitted in this context.",
            "Ключевое слово корутины {0} недопустимо в этом контексте.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::CoroutineInvalidFunction,
            Severity::Error,
            StandardStatus::Core,
            0,
            "CoroutineInvalidFunction",
            "This function cannot be a coroutine.",
            "Эта функция не может быть корутиной.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::CoroutineInvalidPromiseType,
            Severity::Error,
            StandardStatus::Core,
            0,
            "CoroutineInvalidPromiseType",
            "Unable to determine a valid coroutine promise type.",
            "Не удалось определить допустимый тип promise корутины.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::CoroutineIncompletePromiseType,
            Severity::Error,
            StandardStatus::Core,
            0,
            "CoroutineIncompletePromiseType",
            "Coroutine promise type is incomplete.",
            "Тип promise корутины неполон.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::CoroutineMissingPromiseMember,
            Severity::Error,
            StandardStatus::Core,
            1,
            "CoroutineMissingPromiseMember",
            "Coroutine promise type has no suitable member {0}.",
            "Тип promise корутины не имеет подходящего члена {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::CoroutineInvalidPromiseMember,
            Severity::Error,
            StandardStatus::Core,
            1,
            "CoroutineInvalidPromiseMember",
            "Coroutine promise member {0} does not satisfy the required "
            "signature.",
            "Член promise корутины {0} не удовлетворяет требованиям сигнатуры.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::CoroutineInvalidAwaiter,
            Severity::Error,
            StandardStatus::Core,
            0,
            "CoroutineInvalidAwaiter",
            "Expression does not provide a valid awaiter.",
            "Выражение не предоставляет допустимый awaiter.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::CoroutineInvalidAwaitReady,
            Severity::Error,
            StandardStatus::Core,
            0,
            "CoroutineInvalidAwaitReady",
            "await_ready result is not contextually convertible to bool.",
            "Результат await_ready нельзя контекстно преобразовать в bool.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::CoroutineInvalidAwaitSuspend,
            Severity::Error,
            StandardStatus::Core,
            0,
            "CoroutineInvalidAwaitSuspend",
            "await_suspend has an invalid parameter or return type.",
            "await_suspend имеет недопустимый тип параметра или результата.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::CoroutineInvalidAwaitResume,
            Severity::Error,
            StandardStatus::Core,
            0,
            "CoroutineInvalidAwaitResume",
            "await_resume cannot be invoked as required.",
            "await_resume нельзя вызвать требуемым образом.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::CoroutineInvalidAwaitTransform,
            Severity::Error,
            StandardStatus::Core,
            0,
            "CoroutineInvalidAwaitTransform",
            "await_transform does not yield a valid awaitable.",
            "await_transform не порождает допустимый awaitable.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::CoroutineInvalidYield,
            Severity::Error,
            StandardStatus::Core,
            0,
            "CoroutineInvalidYield",
            "co_yield cannot be resolved through the promise type.",
            "co_yield нельзя разрешить через тип promise.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::CoroutineInvalidCoReturn,
            Severity::Error,
            StandardStatus::Core,
            0,
            "CoroutineInvalidCoReturn",
            "co_return cannot be resolved through the promise type.",
            "co_return нельзя разрешить через тип promise.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::CoroutineOrdinaryReturn,
            Severity::Error,
            StandardStatus::Core,
            0,
            "CoroutineOrdinaryReturn",
            "Ordinary return statement is not permitted in a coroutine.",
            "Обычная инструкция return недопустима в корутине.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::CoroutinePromiseReturnConflictLegacy,
            Severity::Error,
            StandardStatus::Core,
            0,
            "CoroutinePromiseReturnConflictLegacy",
            "Promise declares both return_void and return_value under legacy "
            "rules.",
            "Promise объявляет return_void и return_value при действии прежних "
            "правил.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::CoroutinePromiseReturnSelection,
            Severity::Error,
            StandardStatus::DefectReport,
            0,
            "CoroutinePromiseReturnSelection",
            "No suitable promise return function for this co_return.",
            "Нет подходящей функции возврата promise для этого co_return.",
            "P3950R1"
        },
        DiagnosticDescriptor{
            ErrorCode::CoroutineInvalidAllocationFunction,
            Severity::Error,
            StandardStatus::Core,
            0,
            "CoroutineInvalidAllocationFunction",
            "Coroutine frame allocation function is invalid.",
            "Функция выделения памяти кадра корутины недопустима.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::CoroutineInvalidFinalSuspend,
            Severity::Error,
            StandardStatus::Core,
            0,
            "CoroutineInvalidFinalSuspend",
            "Final suspend expression violates coroutine requirements.",
            "Выражение финальной приостановки нарушает требования корутин.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::CoroutineAwaitInHandler,
            Severity::Error,
            StandardStatus::Core,
            0,
            "CoroutineAwaitInHandler",
            "co_await or co_yield is not permitted in an exception handler.",
            "co_await или co_yield недопустимы в обработчике исключения.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::CoroutineDanglingCoroutineReference,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "CoroutineDanglingCoroutineReference",
            "Coroutine may retain a reference beyond the referenced object's "
            "lifetime.",
            "Корутина может удерживать ссылку после завершения времени жизни "
            "объекта.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleInvalidModuleName,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ModuleInvalidModuleName",
            "Invalid module name {0}.",
            "Некорректное имя модуля {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleDuplicateModuleDeclaration,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ModuleDuplicateModuleDeclaration",
            "Multiple module declarations in one translation unit.",
            "Несколько объявлений модуля в одной единице трансляции.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleMisplacedModuleDeclaration,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ModuleMisplacedModuleDeclaration",
            "Module declaration is not in its required position.",
            "Объявление модуля находится вне требуемой позиции.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleInvalidPartitionName,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ModuleInvalidPartitionName",
            "Invalid module partition name {0}.",
            "Некорректное имя раздела модуля {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleModuleNotFound,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ModuleModuleNotFound",
            "Module {0} could not be resolved.",
            "Не удалось разрешить модуль {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModulePartitionNotFound,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ModulePartitionNotFound",
            "Module partition {0} could not be resolved.",
            "Не удалось разрешить раздел модуля {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleImportCycle,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ModuleImportCycle",
            "Module import cycle detected: {0}.",
            "Обнаружен цикл импорта модулей: {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleSelfImport,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ModuleSelfImport",
            "Module unit imports itself.",
            "Модульная единица импортирует саму себя.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleMisplacedImport,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ModuleMisplacedImport",
            "Import declaration is not in a permitted location.",
            "Объявление импорта находится в недопустимой позиции.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleInvalidPartitionImport,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ModuleInvalidPartitionImport",
            "Partition import is not permitted outside its owning module.",
            "Импорт раздела недопустим вне владеющего модуля.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleInvalidExport,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ModuleInvalidExport",
            "Export declaration is not permitted in this module unit or scope.",
            "Экспорт недопустим в этой модульной единице или области.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleExportInternalLinkage,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ModuleExportInternalLinkage",
            "Declaration with internal linkage cannot be exported.",
            "Объявление с внутренним связыванием нельзя экспортировать.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleExportUnreachableEntity,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ModuleExportUnreachableEntity",
            "Exported declaration exposes an entity that violates reachability "
            "rules.",
            "Экспортируемое объявление раскрывает сущность, нарушающую правила "
            "достижимости.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleInvalidReexport,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ModuleInvalidReexport",
            "Re-export is not permitted for this import.",
            "Реэкспорт недопустим для этого импорта.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleMissingPrimaryInterface,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ModuleMissingPrimaryInterface",
            "Primary interface unit of module {0} is missing.",
            "Отсутствует первичный интерфейс модуля {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleDuplicatePrimaryInterface,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ModuleDuplicatePrimaryInterface",
            "Multiple primary interface units define module {0}.",
            "Несколько первичных интерфейсов определяют модуль {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleDuplicatePartition,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ModuleDuplicatePartition",
            "Duplicate interface or implementation of partition {0}.",
            "Повторный интерфейс или реализация раздела {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleInvalidPrivateFragment,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ModuleInvalidPrivateFragment",
            "Private module fragment violates placement or unit restrictions.",
            "Приватный фрагмент модуля нарушает ограничения позиции или "
            "единицы.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleWrongModuleAttachment,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ModuleWrongModuleAttachment",
            "Redeclaration is attached to a different named module.",
            "Повторное объявление принадлежит другому именованному модулю.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleOdrViolation,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ModuleOdrViolation",
            "Conflicting definitions of entity {0} across module units.",
            "Конфликтующие определения сущности {0} между модульными "
            "единицами.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleUnreachableDefinition,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ModuleUnreachableDefinition",
            "Required definition of {0} is not reachable.",
            "Необходимое определение {0} недостижимо.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleArtifactNotFound,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ModuleArtifactNotFound",
            "Compiled module artifact {0} is missing.",
            "Отсутствует скомпилированный артефакт модуля {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleArtifactIncompatible,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ModuleArtifactIncompatible",
            "Compiled module artifact {0} is incompatible with this compiler "
            "configuration.",
            "Скомпилированный артефакт модуля {0} несовместим с конфигурацией "
            "компилятора.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleArtifactCorrupt,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ModuleArtifactCorrupt",
            "Compiled module artifact {0} is corrupt.",
            "Скомпилированный артефакт модуля {0} повреждён.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleArtifactStale,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ModuleArtifactStale",
            "Compiled module artifact {0} is stale and must be rebuilt.",
            "Скомпилированный артефакт модуля {0} устарел и должен быть "
            "пересобран.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleHeaderUnitUnsupported,
            Severity::Error,
            StandardStatus::LightExtension,
            0,
            "ModuleHeaderUnitUnsupported",
            "This Light dialect accepts named module imports, not header "
            "units.",
            "Этот диалект Light принимает импорт именованных модулей, а не "
            "header units.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleStandardModuleUnavailable,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ModuleStandardModuleUnavailable",
            "Standard library module {0} is unavailable.",
            "Модуль стандартной библиотеки {0} недоступен.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ModuleImportHere,
            Severity::Note,
            StandardStatus::Core,
            0,
            "ModuleImportHere",
            "Module was imported here.",
            "Модуль импортирован здесь.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionInvalidOperand,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ReflectionInvalidOperand",
            "Reflection operand does not designate a reflectable entity.",
            "Операнд рефлексии не обозначает сущность, доступную для "
            "рефлексии.",
            "P2996R13"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionInvalidReflectionValue,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ReflectionInvalidReflectionValue",
            "Value is not a valid reflection for this operation.",
            "Значение не является допустимой рефлексией для этой операции.",
            "P2996R13"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionInvalidSpliceOperand,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ReflectionInvalidSpliceOperand",
            "Splice operand is not a permitted constant reflection expression.",
            "Операнд splice не является допустимым константным выражением "
            "рефлексии.",
            "P2996R13"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionSpliceKindMismatch,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ReflectionSpliceKindMismatch",
            "Reflected entity kind cannot be spliced in this context.",
            "Вид отражённой сущности нельзя подставить в этом контексте.",
            "P2996R13"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionInaccessibleEntity,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ReflectionInaccessibleEntity",
            "Reflection operation violates the applicable access context.",
            "Операция рефлексии нарушает действующий контекст доступа.",
            "P2996R13"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionUnreachableEntity,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ReflectionUnreachableEntity",
            "Reflection requires an entity or definition that is not "
            "reachable.",
            "Рефлексия требует недостижимую сущность или определение.",
            "P2996R13"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionIncompleteType,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ReflectionIncompleteType",
            "Reflection query requires a complete type.",
            "Запрос рефлексии требует полный тип.",
            "P2996R13"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionInvalidMemberQuery,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ReflectionInvalidMemberQuery",
            "Member reflection query is not valid for this entity.",
            "Запрос рефлексии членов недопустим для этой сущности.",
            "P2996R13"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionInvalidBaseQuery,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ReflectionInvalidBaseQuery",
            "Base reflection query is not valid for this entity.",
            "Запрос рефлексии баз недопустим для этой сущности.",
            "P2996R13"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionInvalidEnumeratorQuery,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ReflectionInvalidEnumeratorQuery",
            "Enumerator query requires an appropriate enumeration reflection.",
            "Запрос элементов требует подходящую рефлексию перечисления.",
            "P2996R13"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionInvalidTemplateQuery,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ReflectionInvalidTemplateQuery",
            "Template query requires a suitable reflected template or "
            "specialization.",
            "Запрос шаблона требует подходящую рефлексию шаблона или "
            "специализации.",
            "P2996R13"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionInvalidParameterQuery,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ReflectionInvalidParameterQuery",
            "Parameter query requires a suitable reflected function or "
            "parameter.",
            "Запрос параметра требует подходящую рефлексию функции или "
            "параметра.",
            "P3096R12"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionInvalidIdentifierQuery,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ReflectionInvalidIdentifierQuery",
            "Reflected entity has no identifier usable by this query.",
            "Отражённая сущность не имеет идентификатора, пригодного для "
            "запроса.",
            "P2996R13"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionInvalidSubstitution,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ReflectionInvalidSubstitution",
            "Reflection substitution failed for the supplied arguments.",
            "Подстановка рефлексии не удалась для переданных аргументов.",
            "P2996R13"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionInvalidAggregateDefinition,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ReflectionInvalidAggregateDefinition",
            "Generated aggregate definition violates reflection injection "
            "requirements.",
            "Сгенерированное определение агрегата нарушает требования инъекции "
            "рефлексии.",
            "P2996R13"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionInvalidDataMemberSpec,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ReflectionInvalidDataMemberSpec",
            "Invalid reflected data-member specification.",
            "Недопустимая спецификация отражённого члена данных.",
            "P2996R13"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionAlreadyDefinedAggregate,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ReflectionAlreadyDefinedAggregate",
            "Aggregate has already been defined.",
            "Агрегат уже определён.",
            "P2996R13"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionInvalidAnnotation,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ReflectionInvalidAnnotation",
            "Annotation does not satisfy the applicable constant-expression or "
            "type requirements.",
            "Аннотация не удовлетворяет действующим требованиям константных "
            "выражений или типов.",
            "P3394R4"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionInvalidAnnotationQuery,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ReflectionInvalidAnnotationQuery",
            "Annotation query is invalid for the reflected entity.",
            "Запрос аннотаций недопустим для отражённой сущности.",
            "P3394R4"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionInvalidBaseSplice,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ReflectionInvalidBaseSplice",
            "Spliced base specifier does not designate a valid base.",
            "Splice-спецификатор базы не обозначает допустимую базу.",
            "P3293R3"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionInvalidExtract,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ReflectionInvalidExtract",
            "Cannot extract the requested value from this reflection.",
            "Нельзя извлечь запрошенное значение из этой рефлексии.",
            "P2996R13"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionInvalidDefineStatic,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ReflectionInvalidDefineStatic",
            "Static object generation does not satisfy lifetime or structural "
            "requirements.",
            "Генерация статического объекта нарушает требования времени жизни "
            "или структуры.",
            "P3491R3"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionReflectionException,
            Severity::Error,
            StandardStatus::Cpp26,
            1,
            "ReflectionReflectionException",
            "Reflection operation failed during constant evaluation: {0}.",
            "Операция рефлексии завершилась неудачей при константном "
            "вычислении: {0}.",
            "P2996R13"
        },
        DiagnosticDescriptor{
            ErrorCode::ReflectionReflectionContext,
            Severity::Note,
            StandardStatus::Cpp26,
            1,
            "ReflectionReflectionContext",
            "While evaluating reflection operation {0}.",
            "При вычислении операции рефлексии {0}.",
            "P2996R13"
        },
        DiagnosticDescriptor{
            ErrorCode::ContractInvalidPrecondition,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ContractInvalidPrecondition",
            "Precondition is not permitted on this declaration.",
            "Предусловие недопустимо для этого объявления.",
            "P2900R14"
        },
        DiagnosticDescriptor{
            ErrorCode::ContractInvalidPostcondition,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ContractInvalidPostcondition",
            "Postcondition is not permitted on this declaration.",
            "Постусловие недопустимо для этого объявления.",
            "P2900R14"
        },
        DiagnosticDescriptor{
            ErrorCode::ContractInvalidAssertion,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ContractInvalidAssertion",
            "Contract assertion is not permitted in this context.",
            "Утверждение контракта недопустимо в этом контексте.",
            "P2900R14"
        },
        DiagnosticDescriptor{
            ErrorCode::ContractInvalidPredicate,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ContractInvalidPredicate",
            "Contract predicate is not contextually convertible to bool.",
            "Предикат контракта нельзя контекстно преобразовать в bool.",
            "P2900R14"
        },
        DiagnosticDescriptor{
            ErrorCode::ContractInvalidResultBinding,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ContractInvalidResultBinding",
            "Invalid postcondition result binding for this return type.",
            "Недопустимое связывание результата постусловия для этого "
            "возвращаемого типа.",
            "P2900R14"
        },
        DiagnosticDescriptor{
            ErrorCode::ContractResultNameConflict,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ContractResultNameConflict",
            "Postcondition result name conflicts with another declaration.",
            "Имя результата постусловия конфликтует с другим объявлением.",
            "P2900R14"
        },
        DiagnosticDescriptor{
            ErrorCode::ContractContractMismatch,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ContractContractMismatch",
            "Contract assertions are incompatible with an applicable "
            "redeclaration.",
            "Утверждения контракта несовместимы с применимым повторным "
            "объявлением.",
            "P2900R14"
        },
        DiagnosticDescriptor{
            ErrorCode::ContractInvalidContractLabel,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ContractInvalidContractLabel",
            "Contract assertion uses an unsupported or invalid label.",
            "Утверждение контракта использует недопустимую или "
            "неподдерживаемую метку.",
            "P2900R14; P4451R2"
        },
        DiagnosticDescriptor{
            ErrorCode::ContractConstifiedMutation,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ContractConstifiedMutation",
            "Contract expression attempts to modify a constified entity.",
            "Выражение контракта пытается изменить констифицированную "
            "сущность.",
            "P2900R14; P3598R0"
        },
        DiagnosticDescriptor{
            ErrorCode::ContractInvalidSplice,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ContractInvalidSplice",
            "Spliced expression does not satisfy contract constification "
            "rules.",
            "Splice-выражение не удовлетворяет правилам констификации "
            "контракта.",
            "P3598R0"
        },
        DiagnosticDescriptor{
            ErrorCode::ContractConstantViolation,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ContractConstantViolation",
            "Contract assertion is violated during constant evaluation.",
            "Утверждение контракта нарушено при константном вычислении.",
            "P2900R14"
        },
        DiagnosticDescriptor{
            ErrorCode::ContractPossibleViolation,
            Severity::Warning,
            StandardStatus::Cpp26,
            1,
            "ContractPossibleViolation",
            "Analysis found a possible contract violation: {0}.",
            "Анализ обнаружил возможное нарушение контракта: {0}.",
            "P2900R14"
        },
        DiagnosticDescriptor{
            ErrorCode::ContractSideEffect,
            Severity::Warning,
            StandardStatus::Cpp26,
            0,
            "ContractSideEffect",
            "Contract predicate has a potentially unintended side effect.",
            "Предикат контракта имеет потенциально нежелательный побочный "
            "эффект.",
            "P2900R14"
        },
        DiagnosticDescriptor{
            ErrorCode::ContractVirtualRequiresCpp29,
            Severity::Error,
            StandardStatus::Cpp29Draft,
            0,
            "ContractVirtualRequiresCpp29",
            "Contracts on this virtual function require the C++29 feature.",
            "Контракты этой виртуальной функции требуют возможности C++29.",
            "P3097R3"
        },
        DiagnosticDescriptor{
            ErrorCode::ContractInvalidVirtualContract,
            Severity::Error,
            StandardStatus::Cpp29Draft,
            0,
            "ContractInvalidVirtualContract",
            "Virtual function contract violates override or dispatch "
            "requirements.",
            "Контракт виртуальной функции нарушает требования переопределения "
            "или диспетчеризации.",
            "P3097R3"
        },
        DiagnosticDescriptor{
            ErrorCode::ContractViolationHandlerSignature,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ContractViolationHandlerSignature",
            "Contract violation handler has an incompatible signature.",
            "Обработчик нарушения контракта имеет несовместимую сигнатуру.",
            "P2900R14"
        },
        DiagnosticDescriptor{
            ErrorCode::ContractContractDeclaredHere,
            Severity::Note,
            StandardStatus::Core,
            0,
            "ContractContractDeclaredHere",
            "Relevant contract assertion is declared here.",
            "Соответствующее утверждение контракта объявлено здесь.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LifetimeReturnReferenceToTemporary,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "LifetimeReturnReferenceToTemporary",
            "Returned reference binds to a temporary in a prohibited return "
            "context.",
            "Возвращаемая ссылка связывается с временным объектом в "
            "запрещённом контексте возврата.",
            "P2748R5"
        },
        DiagnosticDescriptor{
            ErrorCode::LifetimeReturnAddressOfLocal,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "LifetimeReturnAddressOfLocal",
            "Returned pointer may refer to a local object.",
            "Возвращаемый указатель может ссылаться на локальный объект.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LifetimeReturnReferenceToLocal,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "LifetimeReturnReferenceToLocal",
            "Returned reference may refer to a local object.",
            "Возвращаемая ссылка может ссылаться на локальный объект.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LifetimeDanglingReference,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "LifetimeDanglingReference",
            "Reference may outlive the referenced object.",
            "Ссылка может пережить объект, на который она ссылается.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LifetimeDanglingPointer,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "LifetimeDanglingPointer",
            "Pointer may outlive the pointed-to object.",
            "Указатель может пережить объект, на который он указывает.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LifetimeDanglingView,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "LifetimeDanglingView",
            "View may outlive its backing storage.",
            "Представление может пережить свою исходную память.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LifetimeUseAfterLifetime,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "LifetimeUseAfterLifetime",
            "Object may be accessed after its lifetime ends.",
            "Возможен доступ к объекту после окончания времени жизни.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LifetimeUseBeforeLifetime,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "LifetimeUseBeforeLifetime",
            "Object may be accessed before its lifetime begins.",
            "Возможен доступ к объекту до начала времени жизни.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LifetimeUseAfterMove,
            Severity::Warning,
            StandardStatus::Core,
            1,
            "LifetimeUseAfterMove",
            "Object {0} may be used after being moved from.",
            "Объект {0} может использоваться после перемещения.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LifetimeUseAfterFree,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "LifetimeUseAfterFree",
            "Pointer may be dereferenced after storage is released.",
            "Указатель может разыменовываться после освобождения памяти.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LifetimeInvalidLifetimeStart,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LifetimeInvalidLifetimeStart",
            "Operation cannot start the requested object lifetime.",
            "Операция не может начать требуемое время жизни объекта.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LifetimeInvalidLifetimeEnd,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LifetimeInvalidLifetimeEnd",
            "Operation cannot end this object lifetime as requested.",
            "Операция не может завершить время жизни объекта указанным "
            "образом.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LifetimeInactiveUnionMember,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "LifetimeInactiveUnionMember",
            "Access may refer to an inactive union member.",
            "Доступ может относиться к неактивному члену объединения.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LifetimeInvalidLifetimeCast,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "LifetimeInvalidLifetimeCast",
            "Pointer or reference conversion may violate object lifetime "
            "rules.",
            "Преобразование указателя или ссылки может нарушить правила "
            "времени жизни.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LifetimeInvalidPointerProvenance,
            Severity::Warning,
            StandardStatus::DefectReport,
            0,
            "LifetimeInvalidPointerProvenance",
            "Pointer operation may violate the active provenance rules.",
            "Операция с указателем может нарушить действующие правила "
            "происхождения указателей.",
            "P2434R5"
        },
        DiagnosticDescriptor{
            ErrorCode::LifetimeInvalidPointerLoadStore,
            Severity::Warning,
            StandardStatus::DefectReport,
            0,
            "LifetimeInvalidPointerLoadStore",
            "Load or store may violate the active invalid-pointer rules.",
            "Чтение или запись может нарушить действующие правила недопустимых "
            "указателей.",
            "P3347R6"
        },
        DiagnosticDescriptor{
            ErrorCode::LifetimeLifetimeEndedHere,
            Severity::Note,
            StandardStatus::Core,
            0,
            "LifetimeLifetimeEndedHere",
            "Relevant object lifetime ends here.",
            "Время жизни соответствующего объекта заканчивается здесь.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::MemoryDeleteIncompleteType,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "MemoryDeleteIncompleteType",
            "Deleting an object through this incomplete class type is "
            "ill-formed.",
            "Удаление объекта через этот неполный тип класса недопустимо.",
            "P3144R2"
        },
        DiagnosticDescriptor{
            ErrorCode::MemoryInvalidAllocationSignature,
            Severity::Error,
            StandardStatus::Core,
            0,
            "MemoryInvalidAllocationSignature",
            "Allocation function has an invalid signature.",
            "Функция выделения памяти имеет недопустимую сигнатуру.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::MemoryInvalidDeallocationSignature,
            Severity::Error,
            StandardStatus::Core,
            0,
            "MemoryInvalidDeallocationSignature",
            "Deallocation function has an invalid signature.",
            "Функция освобождения памяти имеет недопустимую сигнатуру.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::MemoryThrowingDeallocation,
            Severity::Error,
            StandardStatus::Cpp29Draft,
            0,
            "MemoryThrowingDeallocation",
            "Deallocation function has a forbidden throwing exception "
            "specification.",
            "Функция освобождения памяти имеет запрещённую выбрасывающую "
            "спецификацию исключений.",
            "P3424R2"
        },
        DiagnosticDescriptor{
            ErrorCode::MemoryAmbiguousAllocation,
            Severity::Error,
            StandardStatus::Core,
            0,
            "MemoryAmbiguousAllocation",
            "Allocation function lookup is ambiguous.",
            "Поиск функции выделения памяти неоднозначен.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::MemoryAmbiguousDeallocation,
            Severity::Error,
            StandardStatus::Core,
            0,
            "MemoryAmbiguousDeallocation",
            "Deallocation function lookup is ambiguous.",
            "Поиск функции освобождения памяти неоднозначен.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::MemoryMissingAllocation,
            Severity::Error,
            StandardStatus::Core,
            0,
            "MemoryMissingAllocation",
            "No suitable allocation function was found.",
            "Подходящая функция выделения памяти не найдена.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::MemoryMissingDeallocation,
            Severity::Error,
            StandardStatus::Core,
            0,
            "MemoryMissingDeallocation",
            "No suitable deallocation function was found.",
            "Подходящая функция освобождения памяти не найдена.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::MemoryInvalidArrayNewBound,
            Severity::Error,
            StandardStatus::Core,
            0,
            "MemoryInvalidArrayNewBound",
            "Invalid array bound in new-expression.",
            "Недопустимый размер массива в new-выражении.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::MemoryMismatchedNewDelete,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "MemoryMismatchedNewDelete",
            "Allocation and deallocation forms do not match.",
            "Формы выделения и освобождения памяти не совпадают.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::MemoryMismatchedAllocator,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "MemoryMismatchedAllocator",
            "Storage may be released using an incompatible allocator.",
            "Память может освобождаться несовместимым аллокатором.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::MemoryDoubleFree,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "MemoryDoubleFree",
            "Storage may be released more than once.",
            "Память может освобождаться более одного раза.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::MemoryMemoryLeak,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "MemoryMemoryLeak",
            "Allocated storage may become unreachable without being released.",
            "Выделенная память может стать недостижимой без освобождения.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::MemoryNullDereference,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "MemoryNullDereference",
            "Pointer may be null when dereferenced.",
            "Указатель может быть нулевым при разыменовании.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::MemoryOutOfBounds,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "MemoryOutOfBounds",
            "Memory access may be outside the allocated object.",
            "Доступ к памяти может выходить за границы выделенного объекта.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::MemoryMisalignedAccess,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "MemoryMisalignedAccess",
            "Memory access may violate alignment requirements.",
            "Доступ к памяти может нарушать требования выравнивания.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::MemoryInvalidAliasing,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "MemoryInvalidAliasing",
            "Access may violate type accessibility or aliasing rules.",
            "Доступ может нарушать правила допустимости типов или aliasing.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::MemoryInvalidObjectRepresentation,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "MemoryInvalidObjectRepresentation",
            "Object representation may be invalid for the destination type.",
            "Представление объекта может быть недопустимо для целевого типа.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::MemoryIndeterminateRead,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "MemoryIndeterminateRead",
            "Read may observe an indeterminate value.",
            "Чтение может получить неопределённое значение.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::MemoryErroneousRead,
            Severity::Warning,
            StandardStatus::Cpp26,
            0,
            "MemoryErroneousRead",
            "Read may cause erroneous behavior under C++26 rules.",
            "Чтение может вызвать erroneous behavior по правилам C++26.",
            "P2795R5; P3684R1"
        },
        DiagnosticDescriptor{
            ErrorCode::MemoryInvalidIndeterminateAttribute,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "MemoryInvalidIndeterminateAttribute",
            "indeterminate attribute is not applicable to this declaration.",
            "Атрибут indeterminate неприменим к этому объявлению.",
            "P2795R5"
        },
        DiagnosticDescriptor{
            ErrorCode::ConcurrencyDataRace,
            Severity::Warning,
            StandardStatus::Core,
            1,
            "ConcurrencyDataRace",
            "Potential data race on {0}.",
            "Возможная гонка данных на {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConcurrencyInvalidMemoryOrder,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ConcurrencyInvalidMemoryOrder",
            "Memory order {0} is not permitted for this atomic operation.",
            "Порядок памяти {0} недопустим для этой атомарной операции.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConcurrencyInvalidFailureMemoryOrder,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConcurrencyInvalidFailureMemoryOrder",
            "Compare-exchange failure memory order is invalid.",
            "Недопустимый порядок памяти при неудаче compare-exchange.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConcurrencyAtomicTypeRequirement,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ConcurrencyAtomicTypeRequirement",
            "Type {0} does not satisfy atomic type requirements.",
            "Тип {0} не удовлетворяет требованиям атомарного типа.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConcurrencyAtomicAlignment,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "ConcurrencyAtomicAlignment",
            "Atomic access may violate required alignment.",
            "Атомарный доступ может нарушать требования выравнивания.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConcurrencyAtomicLifetimeAccess,
            Severity::Warning,
            StandardStatus::DefectReport,
            0,
            "ConcurrencyAtomicLifetimeAccess",
            "Atomic or volatile access violates applicable lifetime/provenance "
            "rules.",
            "Атомарный или volatile-доступ нарушает применимые правила времени "
            "жизни или происхождения.",
            "P2414R12"
        },
        DiagnosticDescriptor{
            ErrorCode::ConcurrencyLockOrderCycle,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "ConcurrencyLockOrderCycle",
            "Potential lock-order cycle detected.",
            "Обнаружен возможный цикл порядка захвата блокировок.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConcurrencyDoubleLock,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "ConcurrencyDoubleLock",
            "Mutex may be locked twice by the same execution agent.",
            "Мьютекс может быть захвачен дважды одним агентом выполнения.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConcurrencyUnlockWithoutLock,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "ConcurrencyUnlockWithoutLock",
            "Mutex may be unlocked without ownership.",
            "Мьютекс может быть освобождён без владения.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConcurrencyBlockingInCriticalSection,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "ConcurrencyBlockingInCriticalSection",
            "Potentially blocking operation while holding a lock.",
            "Потенциально блокирующая операция при удержании блокировки.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConcurrencyUnjoinedThread,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "ConcurrencyUnjoinedThread",
            "Thread may be destroyed while still joinable.",
            "Поток может быть уничтожен, оставаясь joinable.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConcurrencyDanglingThreadCapture,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "ConcurrencyDanglingThreadCapture",
            "Asynchronous task may access an expired captured object.",
            "Асинхронная задача может обращаться к объекту с истёкшим временем "
            "жизни.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConcurrencyUnsupportedAtomicWidth,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ConcurrencyUnsupportedAtomicWidth",
            "Target does not support the requested atomic operation width.",
            "Целевая платформа не поддерживает запрошенную ширину атомарной "
            "операции.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ConcurrencyInvalidObservableCheckpoint,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ConcurrencyInvalidObservableCheckpoint",
            "Operation does not meet active observable-checkpoint "
            "requirements.",
            "Операция не удовлетворяет действующим требованиям наблюдаемой "
            "контрольной точки.",
            "P1494R5; P3641R0"
        },
        DiagnosticDescriptor{
            ErrorCode::AttributeUnknownAttribute,
            Severity::Warning,
            StandardStatus::Core,
            1,
            "AttributeUnknownAttribute",
            "Unknown attribute {0} is ignored where permitted.",
            "Неизвестный атрибут {0} игнорируется, где это допустимо.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::AttributeInvalidTarget,
            Severity::Error,
            StandardStatus::Core,
            1,
            "AttributeInvalidTarget",
            "Attribute {0} cannot be applied to this declaration or statement.",
            "Атрибут {0} неприменим к этому объявлению или инструкции.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::AttributeInvalidArgumentCount,
            Severity::Error,
            StandardStatus::Core,
            1,
            "AttributeInvalidArgumentCount",
            "Attribute {0} has an invalid argument count.",
            "Атрибут {0} имеет недопустимое число аргументов.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::AttributeInvalidArgument,
            Severity::Error,
            StandardStatus::Core,
            1,
            "AttributeInvalidArgument",
            "Invalid argument to attribute {0}.",
            "Недопустимый аргумент атрибута {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::AttributeConflictingAttributes,
            Severity::Error,
            StandardStatus::Core,
            2,
            "AttributeConflictingAttributes",
            "Attributes {0} and {1} conflict.",
            "Атрибуты {0} и {1} конфликтуют.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::AttributeDuplicateAttribute,
            Severity::Error,
            StandardStatus::Core,
            1,
            "AttributeDuplicateAttribute",
            "Attribute {0} is repeated where repetition is prohibited.",
            "Атрибут {0} повторяется в контексте, запрещающем повторение.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::AttributeDeprecatedEntity,
            Severity::Warning,
            StandardStatus::Core,
            2,
            "AttributeDeprecatedEntity",
            "Use of deprecated entity {0}: {1}.",
            "Использование устаревшей сущности {0}: {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::AttributeNodiscardResult,
            Severity::Warning,
            StandardStatus::Core,
            1,
            "AttributeNodiscardResult",
            "Discarding result marked nodiscard: {0}.",
            "Отбрасывается результат с атрибутом nodiscard: {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::AttributeInvalidFallthrough,
            Severity::Error,
            StandardStatus::Core,
            0,
            "AttributeInvalidFallthrough",
            "fallthrough attribute is not followed by an eligible switch "
            "label.",
            "За атрибутом fallthrough не следует допустимая метка switch.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::AttributeInvalidNoUniqueAddress,
            Severity::Error,
            StandardStatus::Core,
            0,
            "AttributeInvalidNoUniqueAddress",
            "no_unique_address cannot be applied to this entity.",
            "no_unique_address неприменим к этой сущности.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::AttributeInvalidAssume,
            Severity::Error,
            StandardStatus::Core,
            0,
            "AttributeInvalidAssume",
            "assume attribute argument is invalid.",
            "Аргумент атрибута assume недопустим.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::AttributeAssumptionContradicted,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "AttributeAssumptionContradicted",
            "Analysis indicates that an assume predicate may be false.",
            "Анализ показывает, что предикат assume может быть ложным.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::AttributeInvalidStructuredBindingAttribute,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "AttributeInvalidStructuredBindingAttribute",
            "Attribute is not permitted on this structured binding or its "
            "binding name.",
            "Атрибут недопустим на этом структурированном связывании или "
            "имени.",
            "P0609R3"
        },
        DiagnosticDescriptor{
            ErrorCode::ExceptionInvalidThrow,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ExceptionInvalidThrow",
            "Invalid throw-expression operand.",
            "Недопустимый операнд throw-выражения.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExceptionInvalidCatchType,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ExceptionInvalidCatchType",
            "Invalid exception handler type {0}.",
            "Недопустимый тип обработчика исключения {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExceptionCatchAllNotLast,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ExceptionCatchAllNotLast",
            "Catch-all handler must be last.",
            "Обработчик catch-all должен быть последним.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExceptionShadowedHandler,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "ExceptionShadowedHandler",
            "Exception handler may be shadowed by an earlier handler.",
            "Обработчик исключения может быть скрыт предыдущим обработчиком.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExceptionRethrowOutsideHandler,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "ExceptionRethrowOutsideHandler",
            "Rethrow may execute without an active exception.",
            "Повторный выброс может выполняться без активного исключения.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExceptionThrowInNoexcept,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "ExceptionThrowInNoexcept",
            "Exception may escape a non-throwing function and cause "
            "termination.",
            "Исключение может покинуть noexcept-функцию и вызвать завершение.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExceptionExceptionSpecMismatch,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ExceptionExceptionSpecMismatch",
            "Exception specifications are incompatible.",
            "Спецификации исключений несовместимы.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExceptionOverrideExceptionSpec,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ExceptionOverrideExceptionSpec",
            "Overriding function has a looser exception specification.",
            "Переопределяющая функция имеет более слабую спецификацию "
            "исключений.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExceptionExceptionsDisabled,
            Severity::Error,
            StandardStatus::Core,
            0,
            "ExceptionExceptionsDisabled",
            "Exception handling is disabled in the active compilation "
            "configuration.",
            "Обработка исключений отключена в действующей конфигурации "
            "компиляции.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExpansionInvalidRange,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ExpansionInvalidRange",
            "Expansion statement range does not meet the required expansion "
            "category.",
            "Диапазон инструкции раскрытия не соответствует требуемой "
            "категории.",
            "P1306R5"
        },
        DiagnosticDescriptor{
            ErrorCode::ExpansionNonConstantRange,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ExpansionNonConstantRange",
            "Expansion range or its required size is not constant-evaluable.",
            "Диапазон раскрытия или его требуемый размер не вычисляется "
            "константно.",
            "P1306R5"
        },
        DiagnosticDescriptor{
            ErrorCode::ExpansionInvalidElement,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ExpansionInvalidElement",
            "Expansion element cannot initialize the iteration declaration.",
            "Элемент раскрытия не может инициализировать объявление итерации.",
            "P1306R5"
        },
        DiagnosticDescriptor{
            ErrorCode::ExpansionInvalidControlTransfer,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "ExpansionInvalidControlTransfer",
            "Control transfer is not permitted across this expansion boundary.",
            "Передача управления недопустима через эту границу раскрытия.",
            "P1306R5"
        },
        DiagnosticDescriptor{
            ErrorCode::ExpansionExpansionLimit,
            Severity::Error,
            StandardStatus::Cpp26,
            1,
            "ExpansionExpansionLimit",
            "Expansion statement iteration limit of {0} exceeded.",
            "Превышен предел итераций инструкции раскрытия {0}.",
            "P1306R5"
        },
        DiagnosticDescriptor{
            ErrorCode::ExpansionExpansionFrame,
            Severity::Note,
            StandardStatus::Cpp26,
            1,
            "ExpansionExpansionFrame",
            "While expanding iteration {0}.",
            "При раскрытии итерации {0}.",
            "P1306R5"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryUnavailableFacility,
            Severity::Error,
            StandardStatus::Core,
            1,
            "StandardLibraryUnavailableFacility",
            "Standard library facility {0} is not available in this "
            "configuration.",
            "Средство стандартной библиотеки {0} недоступно в этой "
            "конфигурации.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidFormatString,
            Severity::Error,
            StandardStatus::Core,
            1,
            "StandardLibraryInvalidFormatString",
            "Format string is invalid: {0}.",
            "Некорректная строка форматирования: {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryFormatArgumentMismatch,
            Severity::Error,
            StandardStatus::Core,
            1,
            "StandardLibraryFormatArgumentMismatch",
            "Format argument {0} does not satisfy the selected format "
            "specifier.",
            "Аргумент форматирования {0} не соответствует выбранному "
            "спецификатору.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryFormatArgumentOutOfRange,
            Severity::Error,
            StandardStatus::Core,
            1,
            "StandardLibraryFormatArgumentOutOfRange",
            "Format argument index {0} is out of range.",
            "Индекс аргумента форматирования {0} выходит за диапазон.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidFormatWidth,
            Severity::Error,
            StandardStatus::Core,
            0,
            "StandardLibraryInvalidFormatWidth",
            "Format width or precision argument is invalid.",
            "Недопустимый аргумент ширины или точности форматирования.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryConstexprFormatFailure,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryConstexprFormatFailure",
            "Formatting operation is not valid during constant evaluation.",
            "Операция форматирования недопустима при константном вычислении.",
            "P3391R2"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidRange,
            Severity::Error,
            StandardStatus::Core,
            0,
            "StandardLibraryInvalidRange",
            "Range does not satisfy the required range concept.",
            "Диапазон не удовлетворяет требуемому концепту range.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidIterator,
            Severity::Error,
            StandardStatus::Core,
            0,
            "StandardLibraryInvalidIterator",
            "Iterator does not satisfy the required iterator concept.",
            "Итератор не удовлетворяет требуемому концепту итератора.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidSentinel,
            Severity::Error,
            StandardStatus::Core,
            0,
            "StandardLibraryInvalidSentinel",
            "Sentinel is incompatible with the iterator type.",
            "Sentinel несовместим с типом итератора.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidAllocator,
            Severity::Error,
            StandardStatus::Core,
            0,
            "StandardLibraryInvalidAllocator",
            "Allocator does not meet the requirements for the value type.",
            "Аллокатор не удовлетворяет требованиям для типа значения.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidComparator,
            Severity::Error,
            StandardStatus::Core,
            0,
            "StandardLibraryInvalidComparator",
            "Comparator does not satisfy the required callable or ordering "
            "constraints.",
            "Компаратор не удовлетворяет требуемым ограничениям вызова или "
            "упорядочивания.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidSpanExtent,
            Severity::Error,
            StandardStatus::Core,
            0,
            "StandardLibraryInvalidSpanExtent",
            "Span extent does not match its source extent.",
            "Размер span не соответствует размеру источника.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidMdspanExtents,
            Severity::Error,
            StandardStatus::Core,
            0,
            "StandardLibraryInvalidMdspanExtents",
            "mdspan extents or layout mapping are invalid.",
            "Размерности mdspan или отображение layout недопустимы.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidLinalgShape,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidLinalgShape",
            "Linear algebra operands have incompatible extents or mapping.",
            "Операнды линейной алгебры имеют несовместимые размерности или "
            "отображения.",
            "P1673R13"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidSimdAbi,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidSimdAbi",
            "SIMD element type or ABI is unsupported.",
            "Тип элемента SIMD или ABI не поддерживается.",
            "P1928R15"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidSimdMask,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidSimdMask",
            "SIMD mask or lane configuration is incompatible.",
            "Маска SIMD или конфигурация полос несовместимы.",
            "P1928R15"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidSender,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidSender",
            "Type does not satisfy the required sender concept.",
            "Тип не удовлетворяет требуемому концепту sender.",
            "P2300R10"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidReceiver,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidReceiver",
            "Type does not satisfy the required receiver concept.",
            "Тип не удовлетворяет требуемому концепту receiver.",
            "P2300R10"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidScheduler,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidScheduler",
            "Type does not satisfy the required scheduler concept.",
            "Тип не удовлетворяет требуемому концепту scheduler.",
            "P2300R10"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidCompletionSignatures,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidCompletionSignatures",
            "Sender completion signatures are invalid or incompatible with the "
            "receiver.",
            "Сигнатуры завершения sender недопустимы или несовместимы с "
            "receiver.",
            "P2300R10"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidConnect,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidConnect",
            "Sender and receiver cannot be connected in the supplied "
            "environment.",
            "Sender и receiver нельзя соединить в указанном окружении.",
            "P2300R10"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidOperationState,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidOperationState",
            "Connected operation state does not satisfy start requirements.",
            "Состояние связанной операции не удовлетворяет требованиям start.",
            "P2300R10"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidExecutionEnvironment,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidExecutionEnvironment",
            "Execution environment does not satisfy required queries.",
            "Окружение выполнения не удовлетворяет необходимым запросам.",
            "P2300R10"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidSenderAdaptor,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidSenderAdaptor",
            "Sender adaptor cannot be applied to the supplied sender or "
            "arguments.",
            "Адаптер sender неприменим к переданному sender или аргументам.",
            "P2300R10"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidAsyncScope,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidAsyncScope",
            "Asynchronous scope use violates token or association "
            "requirements.",
            "Использование асинхронной области нарушает требования токена или "
            "ассоциации.",
            "P3149R11"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidSenderAllocator,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidSenderAllocator",
            "Sender/receiver allocation configuration is invalid.",
            "Конфигурация выделения памяти sender/receiver недопустима.",
            "P4453R1"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidHazardPointer,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidHazardPointer",
            "Hazard pointer operation violates type or ownership requirements.",
            "Операция hazard pointer нарушает требования типа или владения.",
            "P2530R3"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidRcu,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidRcu",
            "RCU operation violates domain or retirement requirements.",
            "Операция RCU нарушает требования домена или вывода объекта из "
            "обращения.",
            "P2545R4"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidInplaceVectorCapacity,
            Severity::Warning,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidInplaceVectorCapacity",
            "inplace_vector operation exceeds a known fixed capacity.",
            "Операция inplace_vector превышает известную фиксированную "
            "ёмкость.",
            "P0843R14"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidHiveAllocator,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidHiveAllocator",
            "hive element or allocator does not meet required constraints.",
            "Элемент hive или аллокатор не удовлетворяет ограничениям.",
            "P0447R28"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidFunctionRef,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidFunctionRef",
            "function_ref cannot bind to the supplied callable.",
            "function_ref не может связаться с переданным вызываемым объектом.",
            "P0792R14"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryDanglingFunctionRef,
            Severity::Warning,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryDanglingFunctionRef",
            "function_ref may outlive its bound callable.",
            "function_ref может пережить связанный вызываемый объект.",
            "P0792R14"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidCopyableFunction,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidCopyableFunction",
            "Callable does not satisfy copyable_function requirements.",
            "Вызываемый объект не удовлетворяет требованиям copyable_function.",
            "P2548R6"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidIndirectType,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidIndirectType",
            "indirect value type or allocator is invalid.",
            "Тип значения indirect или аллокатор недопустим.",
            "P3019R14"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidPolymorphicType,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidPolymorphicType",
            "polymorphic dynamic type or allocator is invalid.",
            "Динамический тип polymorphic или аллокатор недопустим.",
            "P3019R14"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidSaturationType,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidSaturationType",
            "Saturation arithmetic operand type is not supported.",
            "Тип операнда арифметики насыщения не поддерживается.",
            "P0543R3"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidCheckedIntegerType,
            Severity::Error,
            StandardStatus::Core,
            0,
            "StandardLibraryInvalidCheckedIntegerType",
            "Checked integer arithmetic requires an eligible integer type.",
            "Проверяемая целочисленная арифметика требует допустимого целого "
            "типа.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidTextEncoding,
            Severity::Error,
            StandardStatus::Cpp26,
            0,
            "StandardLibraryInvalidTextEncoding",
            "Unsupported or incompatible text encoding configuration.",
            "Неподдерживаемая или несовместимая конфигурация кодировки текста.",
            "P1885R12"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidPointerTag,
            Severity::Error,
            StandardStatus::Cpp29Draft,
            0,
            "StandardLibraryInvalidPointerTag",
            "Pointer tag or tag representation does not satisfy facility "
            "requirements.",
            "Тег указателя или его представление не удовлетворяет требованиям "
            "средства.",
            "P3125R6"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidThreadAttributes,
            Severity::Error,
            StandardStatus::Cpp29Draft,
            0,
            "StandardLibraryInvalidThreadAttributes",
            "Thread attribute request is unsupported or invalid for the "
            "target.",
            "Запрос атрибутов потока не поддерживается или недопустим для "
            "цели.",
            "P2019R9"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidBitPermutation,
            Severity::Error,
            StandardStatus::Cpp29Draft,
            0,
            "StandardLibraryInvalidBitPermutation",
            "Bit permutation arguments do not satisfy type or width "
            "requirements.",
            "Аргументы перестановки битов не удовлетворяют требованиям типов "
            "или ширины.",
            "P3104R6; P3772R2"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidHazardPointerBatch,
            Severity::Error,
            StandardStatus::Cpp29Draft,
            0,
            "StandardLibraryInvalidHazardPointerBatch",
            "Hazard pointer batch operation violates its constraints.",
            "Пакетная операция hazard pointer нарушает свои ограничения.",
            "P3428R4"
        },
        DiagnosticDescriptor{
            ErrorCode::StandardLibraryInvalidMdspanCopy,
            Severity::Error,
            StandardStatus::Cpp29Draft,
            0,
            "StandardLibraryInvalidMdspanCopy",
            "mdspan copy or fill operands do not satisfy shape or mapping "
            "requirements.",
            "Операнды копирования или заполнения mdspan не удовлетворяют "
            "требованиям формы или отображения.",
            "P3242R4"
        },
        DiagnosticDescriptor{
            ErrorCode::PatternMatchingFeatureDisabled,
            Severity::Error,
            StandardStatus::Proposal,
            0,
            "PatternMatchingFeatureDisabled",
            "Pattern matching is an experimental feature and is not enabled.",
            "Сопоставление с образцом является экспериментальной возможностью "
            "и не включено.",
            "P2688R6"
        },
        DiagnosticDescriptor{
            ErrorCode::PatternMatchingInvalidPattern,
            Severity::Error,
            StandardStatus::Proposal,
            0,
            "PatternMatchingInvalidPattern",
            "Pattern is not valid for the matched subject.",
            "Образец недопустим для сопоставляемого объекта.",
            "P2688R6"
        },
        DiagnosticDescriptor{
            ErrorCode::PatternMatchingInvalidBinding,
            Severity::Error,
            StandardStatus::Proposal,
            0,
            "PatternMatchingInvalidBinding",
            "Pattern binding violates the selected proposal's binding rules.",
            "Связывание образца нарушает правила выбранного предложения.",
            "P2688R6"
        },
        DiagnosticDescriptor{
            ErrorCode::PatternMatchingDuplicateBinding,
            Severity::Error,
            StandardStatus::Proposal,
            1,
            "PatternMatchingDuplicateBinding",
            "Pattern introduces conflicting bindings for {0}.",
            "Образец вводит конфликтующие связывания для {0}.",
            "P2688R6"
        },
        DiagnosticDescriptor{
            ErrorCode::PatternMatchingInvalidGuard,
            Severity::Error,
            StandardStatus::Proposal,
            0,
            "PatternMatchingInvalidGuard",
            "Pattern guard is not valid for the selected proposal revision.",
            "Условие образца недопустимо для выбранной редакции предложения.",
            "P2688R6"
        },
        DiagnosticDescriptor{
            ErrorCode::PatternMatchingDecompositionMismatch,
            Severity::Error,
            StandardStatus::Proposal,
            0,
            "PatternMatchingDecompositionMismatch",
            "Pattern decomposition does not match the subject's structure.",
            "Декомпозиция образца не соответствует структуре объекта.",
            "P2688R6"
        },
        DiagnosticDescriptor{
            ErrorCode::PatternMatchingAlternativeBindingMismatch,
            Severity::Error,
            StandardStatus::Proposal,
            0,
            "PatternMatchingAlternativeBindingMismatch",
            "Alternative patterns have incompatible bindings.",
            "Альтернативные образцы имеют несовместимые связывания.",
            "P2688R6"
        },
        DiagnosticDescriptor{
            ErrorCode::PatternMatchingUnreachableArm,
            Severity::Warning,
            StandardStatus::Proposal,
            0,
            "PatternMatchingUnreachableArm",
            "Match arm may be unreachable because of preceding arms.",
            "Ветка match может быть недостижима из-за предыдущих веток.",
            "P2688R6"
        },
        DiagnosticDescriptor{
            ErrorCode::PatternMatchingNonExhaustive,
            Severity::Warning,
            StandardStatus::Proposal,
            0,
            "PatternMatchingNonExhaustive",
            "Match expression is not proven exhaustive.",
            "Не доказана полнота выражения match.",
            "P2688R6"
        },
        DiagnosticDescriptor{
            ErrorCode::PatternMatchingInvalidArmResult,
            Severity::Error,
            StandardStatus::Proposal,
            0,
            "PatternMatchingInvalidArmResult",
            "Match arm does not produce a compatible result.",
            "Ветка match не порождает совместимый результат.",
            "P2688R6"
        },
        DiagnosticDescriptor{
            ErrorCode::ExperimentalFeatureNotEnabled,
            Severity::Error,
            StandardStatus::Core,
            1,
            "ExperimentalFeatureNotEnabled",
            "Experimental feature {0} is not enabled.",
            "Экспериментальная возможность {0} не включена.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExperimentalProposalRevisionMismatch,
            Severity::Error,
            StandardStatus::Core,
            3,
            "ExperimentalProposalRevisionMismatch",
            "Feature {0} requires proposal revision {1}, active revision is "
            "{2}.",
            "Возможность {0} требует редакцию предложения {1}, активна "
            "редакция {2}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::ExperimentalInvalidControlFlowOperator,
            Severity::Error,
            StandardStatus::Proposal,
            0,
            "ExperimentalInvalidControlFlowOperator",
            "Operand does not satisfy the selected control-flow operator "
            "proposal.",
            "Операнд не удовлетворяет выбранному предложению оператора "
            "управления потоком.",
            "P2561R3"
        },
        DiagnosticDescriptor{
            ErrorCode::ExperimentalInvalidControlFlowPropagation,
            Severity::Error,
            StandardStatus::Proposal,
            0,
            "ExperimentalInvalidControlFlowPropagation",
            "Control-flow propagation is invalid for this enclosing function.",
            "Распространение управления недопустимо для этой охватывающей "
            "функции.",
            "P2561R3"
        },
        DiagnosticDescriptor{
            ErrorCode::ExperimentalInvalidInterpolation,
            Severity::Error,
            StandardStatus::Proposal,
            0,
            "ExperimentalInvalidInterpolation",
            "String interpolation construct is not well-formed under the "
            "selected revision.",
            "Конструкция интерполяции строки некорректна в выбранной редакции.",
            "P3951R2"
        },
        DiagnosticDescriptor{
            ErrorCode::ExperimentalInvalidInterpolationField,
            Severity::Error,
            StandardStatus::Proposal,
            0,
            "ExperimentalInvalidInterpolationField",
            "Interpolation field is invalid or cannot be represented.",
            "Поле интерполяции недопустимо или непредставимо.",
            "P3951R2"
        },
        DiagnosticDescriptor{
            ErrorCode::ExperimentalInvalidPartialMutableCapture,
            Severity::Error,
            StandardStatus::Proposal,
            0,
            "ExperimentalInvalidPartialMutableCapture",
            "Partially mutable capture violates the selected proposal's "
            "constraints.",
            "Частично изменяемый захват нарушает ограничения выбранного "
            "предложения.",
            "P2034R9"
        },
        DiagnosticDescriptor{
            ErrorCode::ExperimentalInvalidTypeAwareAllocation,
            Severity::Error,
            StandardStatus::Proposal,
            0,
            "ExperimentalInvalidTypeAwareAllocation",
            "Type-aware allocation or deallocation signature is invalid.",
            "Сигнатура выделения или освобождения памяти с учётом типа "
            "недопустима.",
            "P2719R8"
        },
        DiagnosticDescriptor{
            ErrorCode::ExperimentalInvalidCaseRange,
            Severity::Error,
            StandardStatus::Proposal,
            0,
            "ExperimentalInvalidCaseRange",
            "Case range is invalid or has incompatible endpoints.",
            "Диапазон case недопустим или имеет несовместимые границы.",
            "P4040R2"
        },
        DiagnosticDescriptor{
            ErrorCode::ExperimentalOverlappingCaseRange,
            Severity::Error,
            StandardStatus::Proposal,
            0,
            "ExperimentalOverlappingCaseRange",
            "Case range overlaps another case value or range.",
            "Диапазон case пересекается с другим значением или диапазоном "
            "case.",
            "P4040R2"
        },
        DiagnosticDescriptor{
            ErrorCode::ExperimentalInvalidInfixOperator,
            Severity::Error,
            StandardStatus::Proposal,
            0,
            "ExperimentalInvalidInfixOperator",
            "Infix operator construct violates the selected experimental "
            "grammar.",
            "Конструкция инфиксного оператора нарушает выбранную "
            "экспериментальную грамматику.",
            "P4307R0"
        },
        DiagnosticDescriptor{
            ErrorCode::ExperimentalInvalidKeywordEscape,
            Severity::Error,
            StandardStatus::Proposal,
            0,
            "ExperimentalInvalidKeywordEscape",
            "Keyword escape is invalid under the selected experimental "
            "grammar.",
            "Экранирование ключевого слова недопустимо в выбранной "
            "экспериментальной грамматике.",
            "P4307R0"
        },
        DiagnosticDescriptor{
            ErrorCode::ExperimentalInvalidConcurrentQueue,
            Severity::Error,
            StandardStatus::Proposal,
            0,
            "ExperimentalInvalidConcurrentQueue",
            "Concurrent queue operation violates the selected proposal "
            "requirements.",
            "Операция конкурентной очереди нарушает требования выбранного "
            "предложения.",
            "P0260R21"
        },
        DiagnosticDescriptor{
            ErrorCode::ExperimentalInvalidUnicodeTranscoding,
            Severity::Error,
            StandardStatus::Proposal,
            0,
            "ExperimentalInvalidUnicodeTranscoding",
            "UTF transcoding operation violates the selected proposal "
            "requirements.",
            "Операция перекодирования UTF нарушает требования выбранного "
            "предложения.",
            "P2728R15"
        },
        DiagnosticDescriptor{
            ErrorCode::ExperimentalInvalidHazardReclamation,
            Severity::Error,
            StandardStatus::Proposal,
            0,
            "ExperimentalInvalidHazardReclamation",
            "Synchronous hazard reclamation violates the selected proposal "
            "requirements.",
            "Синхронное освобождение hazard-объектов нарушает требования "
            "выбранного предложения.",
            "P3427R9"
        },
        DiagnosticDescriptor{
            ErrorCode::BackendInvalidIr,
            Severity::Fatal,
            StandardStatus::Core,
            1,
            "BackendInvalidIr",
            "IR validation failed: {0}.",
            "Проверка IR завершилась неудачей: {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BackendInvalidInstruction,
            Severity::Fatal,
            StandardStatus::Core,
            1,
            "BackendInvalidInstruction",
            "IR instruction {0} has invalid operands or types.",
            "Инструкция IR {0} имеет недопустимые операнды или типы.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BackendInvalidPhi,
            Severity::Fatal,
            StandardStatus::Core,
            0,
            "BackendInvalidPhi",
            "Phi node is inconsistent with predecessor edges.",
            "Phi-узел не согласован с рёбрами предшественников.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BackendInvalidControlFlowGraph,
            Severity::Fatal,
            StandardStatus::Core,
            0,
            "BackendInvalidControlFlowGraph",
            "IR control-flow graph is malformed.",
            "Граф потока управления IR некорректен.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BackendDominanceViolation,
            Severity::Fatal,
            StandardStatus::Core,
            0,
            "BackendDominanceViolation",
            "SSA value does not dominate its use.",
            "Значение SSA не доминирует над своим использованием.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BackendInvalidCallingConvention,
            Severity::Error,
            StandardStatus::Core,
            0,
            "BackendInvalidCallingConvention",
            "Calling convention is incompatible with this function or target.",
            "Соглашение о вызовах несовместимо с функцией или целью.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BackendUnsupportedLowering,
            Severity::Error,
            StandardStatus::Core,
            1,
            "BackendUnsupportedLowering",
            "Backend cannot lower construct {0} for the selected target.",
            "Backend не может понизить конструкцию {0} для выбранной цели.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BackendRegisterAllocationFailed,
            Severity::Fatal,
            StandardStatus::Core,
            1,
            "BackendRegisterAllocationFailed",
            "Register allocation failed for function {0}.",
            "Распределение регистров завершилось неудачей для функции {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BackendInstructionSelectionFailed,
            Severity::Fatal,
            StandardStatus::Core,
            1,
            "BackendInstructionSelectionFailed",
            "Instruction selection failed for operation {0}.",
            "Выбор инструкции завершился неудачей для операции {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BackendRelocationOverflow,
            Severity::Error,
            StandardStatus::Core,
            0,
            "BackendRelocationOverflow",
            "Relocation value does not fit the target encoding.",
            "Значение релокации не помещается в целевую кодировку.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BackendInvalidInlineAssembly,
            Severity::Error,
            StandardStatus::Core,
            0,
            "BackendInvalidInlineAssembly",
            "Inline assembly violates the selected target constraints.",
            "Встроенный ассемблер нарушает ограничения целевой платформы.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BackendInvalidAssemblyOperand,
            Severity::Error,
            StandardStatus::Core,
            1,
            "BackendInvalidAssemblyOperand",
            "Invalid inline assembly operand or constraint {0}.",
            "Недопустимый операнд или ограничение встроенного ассемблера {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BackendOptimizationBailout,
            Severity::Remark,
            StandardStatus::Core,
            2,
            "BackendOptimizationBailout",
            "Optimization {0} was not applied: {1}.",
            "Оптимизация {0} не применена: {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BackendOptimizationApplied,
            Severity::Remark,
            StandardStatus::Core,
            2,
            "BackendOptimizationApplied",
            "Optimization {0} applied: {1}.",
            "Оптимизация {0} применена: {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BackendEmissionFailed,
            Severity::Fatal,
            StandardStatus::Core,
            1,
            "BackendEmissionFailed",
            "Object or binary emission failed: {0}.",
            "Генерация объектного или двоичного файла завершилась неудачей: "
            "{0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LinkerUndefinedSymbol,
            Severity::Error,
            StandardStatus::Core,
            1,
            "LinkerUndefinedSymbol",
            "Undefined symbol {0}.",
            "Неопределённый символ {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LinkerDuplicateSymbol,
            Severity::Error,
            StandardStatus::Core,
            1,
            "LinkerDuplicateSymbol",
            "Multiple definitions of symbol {0}.",
            "Несколько определений символа {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LinkerMissingEntryPoint,
            Severity::Error,
            StandardStatus::Core,
            1,
            "LinkerMissingEntryPoint",
            "Required entry point {0} is missing.",
            "Отсутствует необходимая точка входа {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LinkerInvalidObjectFile,
            Severity::Error,
            StandardStatus::Core,
            1,
            "LinkerInvalidObjectFile",
            "Invalid or unsupported object file {0}.",
            "Некорректный или неподдерживаемый объектный файл {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LinkerIncompatibleObjectFile,
            Severity::Error,
            StandardStatus::Core,
            1,
            "LinkerIncompatibleObjectFile",
            "Object file {0} is incompatible with the link target.",
            "Объектный файл {0} несовместим с целью компоновки.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LinkerUnsupportedRelocation,
            Severity::Error,
            StandardStatus::Core,
            1,
            "LinkerUnsupportedRelocation",
            "Unsupported relocation kind {0}.",
            "Неподдерживаемый вид релокации {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LinkerUnresolvedRelocation,
            Severity::Error,
            StandardStatus::Core,
            1,
            "LinkerUnresolvedRelocation",
            "Unable to resolve relocation for {0}.",
            "Не удалось разрешить релокацию для {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LinkerMissingLibrary,
            Severity::Error,
            StandardStatus::Core,
            1,
            "LinkerMissingLibrary",
            "Required library {0} could not be resolved.",
            "Не удалось разрешить необходимую библиотеку {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LinkerIncompatibleLto,
            Severity::Error,
            StandardStatus::Core,
            0,
            "LinkerIncompatibleLto",
            "LTO artifacts have incompatible formats or configurations.",
            "Артефакты LTO имеют несовместимые форматы или конфигурации.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::LinkerLinkFailed,
            Severity::Fatal,
            StandardStatus::Core,
            1,
            "LinkerLinkFailed",
            "Link operation failed: {0}.",
            "Компоновка завершилась неудачей: {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TargetUnknownArchitecture,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TargetUnknownArchitecture",
            "Unknown target architecture {0}.",
            "Неизвестная целевая архитектура {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TargetUnknownTarget,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TargetUnknownTarget",
            "Unknown target configuration {0}.",
            "Неизвестная целевая конфигурация {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TargetUnsupportedFeature,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TargetUnsupportedFeature",
            "Target does not support feature {0}.",
            "Целевая платформа не поддерживает возможность {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TargetInvalidCpu,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TargetInvalidCpu",
            "CPU model {0} is invalid or unsupported.",
            "Модель CPU {0} недопустима или не поддерживается.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TargetInvalidAbi,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TargetInvalidAbi",
            "Target ABI {0} is invalid or unsupported.",
            "Целевой ABI {0} недопустим или не поддерживается.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TargetUnsupportedAlignment,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TargetUnsupportedAlignment",
            "Target cannot represent requested alignment {0}.",
            "Целевая платформа не может представить выравнивание {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TargetUnsupportedAddressSpace,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TargetUnsupportedAddressSpace",
            "Address space {0} is unsupported.",
            "Адресное пространство {0} не поддерживается.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TargetUnsupportedFloatingType,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TargetUnsupportedFloatingType",
            "Floating-point type {0} is not supported by this target.",
            "Вещественный тип {0} не поддерживается этой целью.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::TargetUnsupportedFreestandingFacility,
            Severity::Error,
            StandardStatus::Core,
            1,
            "TargetUnsupportedFreestandingFacility",
            "Facility {0} is unavailable in the configured freestanding "
            "runtime.",
            "Средство {0} недоступно в настроенном freestanding runtime.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::AbiLayoutMismatch,
            Severity::Error,
            StandardStatus::Core,
            0,
            "AbiLayoutMismatch",
            "Type layout differs from the required ABI layout.",
            "Размещение типа отличается от требуемого ABI.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::AbiCallingConventionMismatch,
            Severity::Error,
            StandardStatus::Core,
            0,
            "AbiCallingConventionMismatch",
            "Function calling conventions are incompatible.",
            "Соглашения о вызовах функций несовместимы.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::AbiManglingFailed,
            Severity::Error,
            StandardStatus::Core,
            1,
            "AbiManglingFailed",
            "Unable to encode symbol name {0} for the target ABI.",
            "Не удалось закодировать имя символа {0} для целевого ABI.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::AbiAbiTagMismatch,
            Severity::Error,
            StandardStatus::Core,
            0,
            "AbiAbiTagMismatch",
            "Entity has incompatible ABI tags or versions.",
            "Сущность имеет несовместимые теги или версии ABI.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::AbiInvalidObjectLayout,
            Severity::Error,
            StandardStatus::Core,
            0,
            "AbiInvalidObjectLayout",
            "Object layout cannot satisfy target ABI constraints.",
            "Размещение объекта не удовлетворяет ограничениям ABI цели.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::AbiCInteropType,
            Severity::Error,
            StandardStatus::Core,
            1,
            "AbiCInteropType",
            "Type {0} is not representable in the selected C interoperability "
            "boundary.",
            "Тип {0} непредставим на выбранной границе взаимодействия с C.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StaticAnalysisUninitializedVariable,
            Severity::Warning,
            StandardStatus::Core,
            1,
            "StaticAnalysisUninitializedVariable",
            "Variable {0} may be used before initialization.",
            "Переменная {0} может использоваться до инициализации.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StaticAnalysisDeadStore,
            Severity::Warning,
            StandardStatus::Core,
            1,
            "StaticAnalysisDeadStore",
            "Value stored to {0} is never read.",
            "Значение, записанное в {0}, никогда не читается.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StaticAnalysisUnusedFunction,
            Severity::Warning,
            StandardStatus::Core,
            1,
            "StaticAnalysisUnusedFunction",
            "Function {0} is not used.",
            "Функция {0} не используется.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StaticAnalysisUnusedType,
            Severity::Warning,
            StandardStatus::Core,
            1,
            "StaticAnalysisUnusedType",
            "Type {0} is not used.",
            "Тип {0} не используется.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StaticAnalysisAlwaysTrue,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "StaticAnalysisAlwaysTrue",
            "Condition is provably true.",
            "Условие доказуемо истинно.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StaticAnalysisAlwaysFalse,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "StaticAnalysisAlwaysFalse",
            "Condition is provably false.",
            "Условие доказуемо ложно.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StaticAnalysisSelfAssignment,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "StaticAnalysisSelfAssignment",
            "Object is assigned to itself.",
            "Объект присваивается самому себе.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StaticAnalysisPessimizingMove,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "StaticAnalysisPessimizingMove",
            "Explicit move may prevent copy elision.",
            "Явное перемещение может препятствовать устранению копирования.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StaticAnalysisRedundantMove,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "StaticAnalysisRedundantMove",
            "Explicit move is redundant here.",
            "Явное перемещение здесь избыточно.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StaticAnalysisUnusedResult,
            Severity::Warning,
            StandardStatus::Core,
            1,
            "StaticAnalysisUnusedResult",
            "Return value of {0} is ignored.",
            "Возвращаемое значение {0} игнорируется.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StaticAnalysisSuspiciousComparison,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "StaticAnalysisSuspiciousComparison",
            "Comparison may not express the intended condition.",
            "Сравнение может не выражать предполагаемое условие.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StaticAnalysisSuspiciousAssignment,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "StaticAnalysisSuspiciousAssignment",
            "Assignment in condition may be unintended.",
            "Присваивание в условии может быть непреднамеренным.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StaticAnalysisInfiniteRecursion,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "StaticAnalysisInfiniteRecursion",
            "Function may recurse without reaching an exit path.",
            "Функция может рекурсивно вызываться без достижения выхода.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StaticAnalysisUnsafeDowncast,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "StaticAnalysisUnsafeDowncast",
            "Downcast may not match the object's dynamic type.",
            "Нисходящее преобразование может не соответствовать динамическому "
            "типу объекта.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StaticAnalysisTaintedIndex,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "StaticAnalysisTaintedIndex",
            "Unvalidated external value may be used as an index.",
            "Непроверенное внешнее значение может использоваться как индекс.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StaticAnalysisTaintedAllocationSize,
            Severity::Warning,
            StandardStatus::Core,
            0,
            "StaticAnalysisTaintedAllocationSize",
            "Unvalidated external value may control allocation size.",
            "Непроверенное внешнее значение может управлять размером "
            "выделения.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::StaticAnalysisAnalysisLimit,
            Severity::Remark,
            StandardStatus::Core,
            0,
            "StaticAnalysisAnalysisLimit",
            "Analysis stopped at its configured resource limit.",
            "Анализ остановлен при достижении настроенного предела ресурсов.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BuildSourceNotFound,
            Severity::Fatal,
            StandardStatus::Core,
            1,
            "BuildSourceNotFound",
            "Source file {0} was not found.",
            "Исходный файл {0} не найден.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BuildSourceReadFailed,
            Severity::Fatal,
            StandardStatus::Core,
            2,
            "BuildSourceReadFailed",
            "Unable to read source file {0}: {1}.",
            "Не удалось прочитать исходный файл {0}: {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BuildOutputWriteFailed,
            Severity::Fatal,
            StandardStatus::Core,
            2,
            "BuildOutputWriteFailed",
            "Unable to write output file {0}: {1}.",
            "Не удалось записать выходной файл {0}: {1}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BuildInvalidConfiguration,
            Severity::Error,
            StandardStatus::Core,
            1,
            "BuildInvalidConfiguration",
            "Invalid compilation configuration: {0}.",
            "Недопустимая конфигурация компиляции: {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BuildUnknownOption,
            Severity::Error,
            StandardStatus::Core,
            1,
            "BuildUnknownOption",
            "Unknown compiler option {0}.",
            "Неизвестный параметр компилятора {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BuildConflictingOptions,
            Severity::Error,
            StandardStatus::Core,
            2,
            "BuildConflictingOptions",
            "Compiler options {0} and {1} conflict.",
            "Параметры компилятора {0} и {1} конфликтуют.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BuildUnsupportedStandard,
            Severity::Error,
            StandardStatus::Core,
            1,
            "BuildUnsupportedStandard",
            "Language revision {0} is unsupported.",
            "Редакция языка {0} не поддерживается.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BuildFeatureUnavailable,
            Severity::Error,
            StandardStatus::Core,
            1,
            "BuildFeatureUnavailable",
            "Language feature {0} is unavailable under the selected profile.",
            "Языковая возможность {0} недоступна в выбранном профиле.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BuildDependencyFailed,
            Severity::Error,
            StandardStatus::Core,
            1,
            "BuildDependencyFailed",
            "Compilation dependency {0} failed.",
            "Зависимость компиляции {0} завершилась неудачей.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BuildCompilationCancelled,
            Severity::Remark,
            StandardStatus::Core,
            0,
            "BuildCompilationCancelled",
            "Compilation was cancelled.",
            "Компиляция отменена.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BuildCacheCorrupt,
            Severity::Warning,
            StandardStatus::Core,
            1,
            "BuildCacheCorrupt",
            "Compilation cache entry {0} is corrupt.",
            "Запись кэша компиляции {0} повреждена.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::BuildCacheVersionMismatch,
            Severity::Remark,
            StandardStatus::Core,
            1,
            "BuildCacheVersionMismatch",
            "Compilation cache entry {0} uses an incompatible version.",
            "Запись кэша компиляции {0} имеет несовместимую версию.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InternalInvariantViolation,
            Severity::Fatal,
            StandardStatus::Core,
            1,
            "InternalInvariantViolation",
            "Internal compiler invariant violated: {0}.",
            "Нарушен внутренний инвариант компилятора: {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InternalUnhandledNode,
            Severity::Fatal,
            StandardStatus::Core,
            1,
            "InternalUnhandledNode",
            "Compiler encountered an unhandled AST or IR node {0}.",
            "Компилятор обнаружил необработанный узел AST или IR {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InternalResourceExhausted,
            Severity::Fatal,
            StandardStatus::Core,
            1,
            "InternalResourceExhausted",
            "Compiler resource exhausted: {0}.",
            "Исчерпан ресурс компилятора: {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InternalOutOfMemory,
            Severity::Fatal,
            StandardStatus::Core,
            0,
            "InternalOutOfMemory",
            "Compiler ran out of memory.",
            "Компилятору не хватило памяти.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InternalUnexpectedException,
            Severity::Fatal,
            StandardStatus::Core,
            1,
            "InternalUnexpectedException",
            "Unexpected internal exception: {0}.",
            "Неожиданное внутреннее исключение: {0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InternalNotImplemented,
            Severity::Error,
            StandardStatus::Core,
            1,
            "InternalNotImplemented",
            "Compiler support for {0} is not implemented.",
            "Поддержка {0} компилятором не реализована.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InternalTooManyErrors,
            Severity::Fatal,
            StandardStatus::Core,
            1,
            "InternalTooManyErrors",
            "Further errors are suppressed after reaching the configured limit "
            "of {0}.",
            "Дальнейшие ошибки подавлены после достижения настроенного предела "
            "{0}.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InternalDiagnosticFormatFailure,
            Severity::Fatal,
            StandardStatus::Core,
            0,
            "InternalDiagnosticFormatFailure",
            "Diagnostic arguments do not match its message schema.",
            "Аргументы диагностики не соответствуют схеме сообщения.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InternalDiagnosticDeliveryFailure,
            Severity::Fatal,
            StandardStatus::Core,
            0,
            "InternalDiagnosticDeliveryFailure",
            "Diagnostic transport could not accept or deliver a request.",
            "Транспорт диагностики не смог принять или доставить запрос.",
            ""
        },
        DiagnosticDescriptor{
            ErrorCode::InternalRelatedLocation,
            Severity::Note,
            StandardStatus::Core,
            1,
            "InternalRelatedLocation",
            "Related source location: {0}.",
            "Связанная позиция исходного кода: {0}.",
            ""
        },
    };

    inline constexpr std::size_t kDiagnosticCount = kErrorMessages.size();

    [[nodiscard]] constexpr DiagnosticDescriptor const* FindDescriptor(
        ErrorCode code
    ) noexcept
    {
        std::size_t first = 0, last = kErrorMessages.size();
        auto const  key = static_cast<std::uint32_t>(code);
        while (first < last)
        {
            auto const mid = first + (last - first) / 2;
            if (static_cast<std::uint32_t>(kErrorMessages[mid].code) < key)
            {
                first = mid + 1;
            }
            else
            {
                last = mid;
            }
        }
        if (first == kErrorMessages.size()
            || kErrorMessages[first].code != code)
        {
            return nullptr;
        }
        return &kErrorMessages[first];
    }

    [[nodiscard]] constexpr std::string_view GetMessage(
        ErrorCode code,
        Language  lang
    ) noexcept
    {
        if (auto const* d = FindDescriptor(code))
        {
            return d->message(lang);
        }
        return lang == Language::Russian ? "Неизвестная диагностика."
                                         : "Unknown diagnostic.";
    }

    // Placeholders are exactly {0}..{9}; braces are reserved in catalogue text.
    // A bit mask validates the complete argument set at compile time.
    [[nodiscard]] constexpr unsigned PlaceholderMask(
        std::string_view text
    ) noexcept
    {
        unsigned mask = 0;
        for (std::size_t i = 0; i < text.size(); ++i)
        {
            if (text[i] == '}')
            {
                return 0xFFFFu;
            }
            if (text[i] != '{')
            {
                continue;
            }
            if (i + 2 >= text.size() || text[i + 1] < '0' || text[i + 1] > '9'
                || text[i + 2] != '}')
            {
                return 0xFFFFu;
            }
            mask |= 1u << (text[i + 1] - '0');
            i += 2;
        }
        return mask;
    }

    [[nodiscard]] consteval bool ValidateCatalog(
        std::size_t first = 0,
        std::size_t last  = kErrorMessages.size()
    ) noexcept
    {
        if (first > last || last > kErrorMessages.size())
        {
            return false;
        }
        std::uint32_t previous =
            first ? static_cast<std::uint32_t>(kErrorMessages[first - 1].code)
                  : 0;
        for (std::size_t index = first; index < last; ++index)
        {
            auto const& d  = kErrorMessages[index];
            auto const  id = static_cast<std::uint32_t>(d.code);
            if (id <= previous || (id & 0xFFFFu) == 0
                || ClassName(d.error_class()) == "Unknown"
                || !IsValidSeverity(d.default_severity) || d.argument_count > 10
                || d.symbolic_name.empty() || d.english.empty()
                || d.russian.empty())
            {
                return false;
            }
            auto const expected = (1u << d.argument_count) - 1u;
            if (PlaceholderMask(d.english) != expected
                || PlaceholderMask(d.russian) != expected)
            {
                return false;
            }
            if ((d.status == StandardStatus::Cpp29Draft
                 || d.status == StandardStatus::Proposal
                 || d.status == StandardStatus::DefectReport)
                && d.paper.empty())
            {
                return false;
            }
            previous = id;
        }
        return true;
    }

    static_assert(ValidateCatalog(0, 16), "Invalid Light diagnostic catalogue");
    static_assert(
        ValidateCatalog(16, 32),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(32, 48),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(48, 64),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(64, 80),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(80, 96),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(96, 112),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(112, 128),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(128, 144),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(144, 160),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(160, 176),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(176, 192),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(192, 208),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(208, 224),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(224, 240),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(240, 256),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(256, 272),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(272, 288),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(288, 304),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(304, 320),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(320, 336),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(336, 352),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(352, 368),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(368, 384),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(384, 400),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(400, 416),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(416, 432),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(432, 448),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(448, 464),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(464, 480),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(480, 496),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(496, 512),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(512, 528),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(528, 544),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(544, 560),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(560, 576),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(576, 592),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(592, 608),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(608, 624),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(624, 640),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(640, 656),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(656, 672),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(672, 688),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(688, 704),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(704, 720),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(720, 736),
        "Invalid Light diagnostic catalogue"
    );
    static_assert(
        ValidateCatalog(736, 743),
        "Invalid Light diagnostic catalogue"
    );

    struct DiagnosticEngineMessageProps
    {
        Language   lang_id = Language::English;
        ErrorClass e_cls   = ErrorClass::Unknown;
        ErrorCode  e_code  = ErrorCode::Unknown;
        Severity   m_sev   = Severity::Error;

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps Make(
            ErrorCode code,
            Language  lang     = Language::English,
            bool      as_error = false
        ) noexcept
        {
            auto const* d        = FindDescriptor(code);
            auto        severity = d ? d->default_severity : Severity::Error;
            if (as_error && severity == Severity::Warning)
            {
                severity = Severity::Error;
            }
            return {lang, ClassOf(code), code, severity};
        }

        // The bool promotes warnings only; notes remain notes and fatal errors
        // remain fatal. A mandatory language error cannot be downgraded.
        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerUnexpectedToken(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerUnexpectedToken, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerInvalidNumberLiteral(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerInvalidNumberLiteral, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerInvalidCharacter(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerInvalidCharacter, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerInvalidUtf8(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerInvalidUtf8, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerInvalidUniversalCharacter(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::LexerInvalidUniversalCharacter,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerUnknownUnicodeName(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerUnknownUnicodeName, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerInvalidIdentifier(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerInvalidIdentifier, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerNonNormalizedIdentifier(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::LexerNonNormalizedIdentifier,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerReservedIdentifier(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerReservedIdentifier, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerConfusableIdentifier(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerConfusableIdentifier, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerBidirectionalControl(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerBidirectionalControl, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerUnterminatedComment(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerUnterminatedComment, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerUnterminatedString(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerUnterminatedString, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerUnterminatedCharacter(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerUnterminatedCharacter, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerEmptyCharacterLiteral(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerEmptyCharacterLiteral, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerMulticharacterLiteral(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerMulticharacterLiteral, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerInvalidEscape(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerInvalidEscape, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerEscapeOutOfRange(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerEscapeOutOfRange, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerInvalidRawDelimiter(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerInvalidRawDelimiter, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerRawDelimiterTooLong(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerRawDelimiterTooLong, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerUnterminatedRawString(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerUnterminatedRawString, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerInvalidDigit(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerInvalidDigit, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerInvalidDigitSeparator(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerInvalidDigitSeparator, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerMissingExponentDigits(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerMissingExponentDigits, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerMissingHexExponent(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerMissingHexExponent, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerInvalidIntegerSuffix(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerInvalidIntegerSuffix, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerInvalidFloatingSuffix(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerInvalidFloatingSuffix, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerIntegerLiteralOverflow(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerIntegerLiteralOverflow, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerFloatingLiteralOverflow(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::LexerFloatingLiteralOverflow,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerFloatingLiteralUnderflow(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::LexerFloatingLiteralUnderflow,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerIncompatibleStringPrefixes(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::LexerIncompatibleStringPrefixes,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerUnencodableCharacter(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerUnencodableCharacter, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerInvalidLiteralOperatorSuffix(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::LexerInvalidLiteralOperatorSuffix,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerUnevaluatedStringEncoding(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::LexerUnevaluatedStringEncoding,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerUnevaluatedStringEscape(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::LexerUnevaluatedStringEscape,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerOctalPrefixRequiresCpp29(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::LexerOctalPrefixRequiresCpp29,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerMissingOctalDigits(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerMissingOctalDigits, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerInvalidOctalDigit(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerInvalidOctalDigit, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerUnicodeIdentifierProfile(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::LexerUnicodeIdentifierProfile,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LexerNullCharacter(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LexerNullCharacter, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserExpectedToken(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserExpectedToken, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserExpectedIdentifier(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserExpectedIdentifier, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserExpectedExpression(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserExpectedExpression, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserExpectedType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserExpectedType, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserExpectedDeclaration(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserExpectedDeclaration, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserExpectedStatement(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserExpectedStatement, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserExpectedSemicolon(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserExpectedSemicolon, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserExpectedComma(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserExpectedComma, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserExpectedColon(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserExpectedColon, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserExpectedLeftParen(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserExpectedLeftParen, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserExpectedRightParen(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserExpectedRightParen, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserExpectedLeftBrace(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserExpectedLeftBrace, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserExpectedRightBrace(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserExpectedRightBrace, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserExpectedLeftBracket(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserExpectedLeftBracket, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserExpectedRightBracket(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserExpectedRightBracket, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserExpectedTemplateClose(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserExpectedTemplateClose, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserUnexpectedEndOfFile(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserUnexpectedEndOfFile, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserUnmatchedDelimiter(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserUnmatchedDelimiter, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserInvalidDeclarator(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserInvalidDeclarator, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserInvalidQualifiedName(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserInvalidQualifiedName, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserInvalidParameterList(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserInvalidParameterList, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserInvalidInitializer(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserInvalidInitializer, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserInvalidRequiresClause(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserInvalidRequiresClause, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserInvalidAttributeSyntax(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ParserInvalidAttributeSyntax,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserInvalidOperatorName(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserInvalidOperatorName, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserInvalidStructuredBinding(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ParserInvalidStructuredBinding,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserInvalidPackExpansion(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserInvalidPackExpansion, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserInvalidReflectionSyntax(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ParserInvalidReflectionSyntax,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserInvalidSpliceSyntax(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserInvalidSpliceSyntax, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserInvalidContractSyntax(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserInvalidContractSyntax, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserInvalidExpansionStatement(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ParserInvalidExpansionStatement,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserAmbiguousParse(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserAmbiguousParse, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserNestingLimit(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserNestingLimit, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserRecoveryAbandoned(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserRecoveryAbandoned, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ParserOpeningDelimiterHere(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ParserOpeningDelimiterHere, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        NameLookupUndeclaredIdentifier(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::NameLookupUndeclaredIdentifier,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        NameLookupUnknownType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::NameLookupUnknownType, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        NameLookupUnknownNamespace(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::NameLookupUnknownNamespace, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        NameLookupUnknownMember(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::NameLookupUnknownMember, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        NameLookupAmbiguousName(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::NameLookupAmbiguousName, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        NameLookupAmbiguousMember(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::NameLookupAmbiguousMember, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        NameLookupNotAType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::NameLookupNotAType, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        NameLookupNotATemplate(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::NameLookupNotATemplate, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        NameLookupMissingTypename(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::NameLookupMissingTypename, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        NameLookupMissingTemplateKeyword(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::NameLookupMissingTemplateKeyword,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        NameLookupInvalidUsingDeclaration(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::NameLookupInvalidUsingDeclaration,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        NameLookupInvalidUsingDirective(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::NameLookupInvalidUsingDirective,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        NameLookupInvalidUsingEnum(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::NameLookupInvalidUsingEnum, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        NameLookupUsingConflict(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::NameLookupUsingConflict, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        NameLookupInvalidNamespaceAlias(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::NameLookupInvalidNamespaceAlias,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        NameLookupHiddenDeclaration(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::NameLookupHiddenDeclaration, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        NameLookupShadowedDeclaration(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::NameLookupShadowedDeclaration,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        NameLookupInaccessibleDeclaration(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::NameLookupInaccessibleDeclaration,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        NameLookupDependentLookupFailure(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::NameLookupDependentLookupFailure,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        NameLookupAdlFailure(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::NameLookupAdlFailure, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        NameLookupPreviousDeclaration(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::NameLookupPreviousDeclaration,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        NameLookupDidYouMean(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::NameLookupDidYouMean, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationRedefinition(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::DeclarationRedefinition, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationConflictingDeclaration(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::DeclarationConflictingDeclaration,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationDuplicateSpecifier(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::DeclarationDuplicateSpecifier,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationConflictingSpecifiers(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::DeclarationConflictingSpecifiers,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationMissingTypeSpecifier(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::DeclarationMissingTypeSpecifier,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationInvalidStorageClass(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::DeclarationInvalidStorageClass,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationInvalidThreadLocal(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::DeclarationInvalidThreadLocal,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationInvalidInline(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::DeclarationInvalidInline, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationInvalidConstexpr(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::DeclarationInvalidConstexpr, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationInvalidConsteval(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::DeclarationInvalidConsteval, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationInvalidConstinit(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::DeclarationInvalidConstinit, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationConstinitNotConstant(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::DeclarationConstinitNotConstant,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationInvalidLinkage(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::DeclarationInvalidLinkage, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationInvalidFriend(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::DeclarationInvalidFriend, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationInvalidVariadicFriend(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::DeclarationInvalidVariadicFriend,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationInvalidPlaceholder(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::DeclarationInvalidPlaceholder,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationPlaceholderReferenced(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::DeclarationPlaceholderReferenced,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationInvalidAlignment(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::DeclarationInvalidAlignment, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationWeakenedAlignment(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::DeclarationWeakenedAlignment,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationIncompleteDefinition(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::DeclarationIncompleteDefinition,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationInvalidStaticAssertCondition(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::DeclarationInvalidStaticAssertCondition,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationStaticAssertionFailed(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::DeclarationStaticAssertionFailed,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationStaticAssertionMessageType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::DeclarationStaticAssertionMessageType,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationStaticAssertionMessageConstant(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::DeclarationStaticAssertionMessageConstant,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationInvalidStructuredBindingCount(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::DeclarationInvalidStructuredBindingCount,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationInvalidStructuredBindingType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::DeclarationInvalidStructuredBindingType,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationInvalidStructuredBindingPack(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::DeclarationInvalidStructuredBindingPack,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationMultipleStructuredBindingPacks(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::DeclarationMultipleStructuredBindingPacks,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationInvalidStructuredBindingCondition(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::DeclarationInvalidStructuredBindingCondition,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationInvalidConstexprBinding(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::DeclarationInvalidConstexprBinding,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationUnusedVariable(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::DeclarationUnusedVariable, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        DeclarationUnusedParameter(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::DeclarationUnusedParameter, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemIncompleteType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TypeSystemIncompleteType, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemInvalidVoidType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TypeSystemInvalidVoidType, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemInvalidReferenceType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TypeSystemInvalidReferenceType,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemInvalidPointerType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TypeSystemInvalidPointerType,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemInvalidArrayElement(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TypeSystemInvalidArrayElement,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemInvalidArrayBound(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TypeSystemInvalidArrayBound, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemNonPositiveArrayBound(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TypeSystemNonPositiveArrayBound,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemArrayTooLarge(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TypeSystemArrayTooLarge, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemInvalidFunctionType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TypeSystemInvalidFunctionType,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemInvalidMemberPointer(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TypeSystemInvalidMemberPointer,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemInvalidCvQualification(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TypeSystemInvalidCvQualification,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemInvalidRefQualifier(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TypeSystemInvalidRefQualifier,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemConflictingTypeSpecifiers(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TypeSystemConflictingTypeSpecifiers,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemUnsupportedType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TypeSystemUnsupportedType, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemAutoDeductionFailed(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TypeSystemAutoDeductionFailed,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemInconsistentAutoDeduction(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TypeSystemInconsistentAutoDeduction,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemInvalidDecltype(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TypeSystemInvalidDecltype, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemInvalidDecltypeAuto(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TypeSystemInvalidDecltypeAuto,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemInvalidBitFieldType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TypeSystemInvalidBitFieldType,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemInvalidBitFieldWidth(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TypeSystemInvalidBitFieldWidth,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemBitFieldWidthExceedsType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TypeSystemBitFieldWidthExceedsType,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemInvalidSizeof(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TypeSystemInvalidSizeof, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemInvalidAlignof(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TypeSystemInvalidAlignof, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemTypeMismatch(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TypeSystemTypeMismatch, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TypeSystemNonStructuralType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TypeSystemNonStructuralType, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConversionNoImplicitConversion(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConversionNoImplicitConversion,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConversionNoExplicitConversion(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConversionNoExplicitConversion,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConversionNarrowingConversion(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConversionNarrowingConversion,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConversionLossyConversion(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ConversionLossyConversion, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConversionSignConversion(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ConversionSignConversion, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConversionFloatToInteger(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ConversionFloatToInteger, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConversionDiscardedQualifiers(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConversionDiscardedQualifiers,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConversionInvalidReferenceBinding(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConversionInvalidReferenceBinding,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConversionLvalueRequired(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ConversionLvalueRequired, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConversionModifiableLvalueRequired(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConversionModifiableLvalueRequired,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConversionInvalidStaticCast(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ConversionInvalidStaticCast, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConversionInvalidDynamicCast(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConversionInvalidDynamicCast,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConversionInvalidReinterpretCast(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConversionInvalidReinterpretCast,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConversionInvalidConstCast(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ConversionInvalidConstCast, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConversionOldStyleCast(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ConversionOldStyleCast, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConversionAmbiguousConversion(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConversionAmbiguousConversion,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConversionDeletedConversion(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ConversionDeletedConversion, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConversionInaccessibleConversion(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConversionInaccessibleConversion,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConversionInvalidEnumArithmetic(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConversionInvalidEnumArithmetic,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        OverloadNoViableFunction(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::OverloadNoViableFunction, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        OverloadAmbiguousCall(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::OverloadAmbiguousCall, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        OverloadNoMatchingOperator(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::OverloadNoMatchingOperator, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        OverloadTooFewArguments(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::OverloadTooFewArguments, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        OverloadTooManyArguments(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::OverloadTooManyArguments, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        OverloadInvalidArgument(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::OverloadInvalidArgument, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        OverloadCandidateNotViable(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::OverloadCandidateNotViable, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        OverloadCandidateHere(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::OverloadCandidateHere, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        OverloadCandidateConstraintFailure(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::OverloadCandidateConstraintFailure,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        OverloadCandidateDeductionFailure(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::OverloadCandidateDeductionFailure,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        OverloadDeletedFunction(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::OverloadDeletedFunction, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        OverloadDeletedFunctionReason(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::OverloadDeletedFunctionReason,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        OverloadInaccessibleFunction(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::OverloadInaccessibleFunction,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        OverloadAddressOfOverload(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::OverloadAddressOfOverload, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        OverloadInvalidExplicitObjectArgument(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::OverloadInvalidExplicitObjectArgument,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InitializationMissingInitializer(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InitializationMissingInitializer,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InitializationTooManyInitializers(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InitializationTooManyInitializers,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InitializationNoMatchingConstructor(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InitializationNoMatchingConstructor,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InitializationInvalidDefaultInitialization(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InitializationInvalidDefaultInitialization,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InitializationInvalidValueInitialization(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InitializationInvalidValueInitialization,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InitializationInvalidListInitialization(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InitializationInvalidListInitialization,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InitializationInvalidDesignator(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InitializationInvalidDesignator,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InitializationDuplicateDesignator(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InitializationDuplicateDesignator,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InitializationDesignatorOrder(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InitializationDesignatorOrder,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InitializationMixedDesignators(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InitializationMixedDesignators,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InitializationInvalidBaseDesignator(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InitializationInvalidBaseDesignator,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InitializationBaseDesignatorRequiresCpp29(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InitializationBaseDesignatorRequiresCpp29,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InitializationUninitializedMember(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InitializationUninitializedMember,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InitializationReorderedInitializer(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InitializationReorderedInitializer,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InitializationReferenceWithoutInitializer(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InitializationReferenceWithoutInitializer,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InitializationConstWithoutInitializer(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InitializationConstWithoutInitializer,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InitializationSelfInitialization(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InitializationSelfInitialization,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InitializationUnionMultipleMembers(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InitializationUnionMultipleMembers,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionInvalidOperand(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpressionInvalidOperand, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionInvalidBinaryOperands(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExpressionInvalidBinaryOperands,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionNotCallable(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpressionNotCallable, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionNotSubscriptable(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpressionNotSubscriptable, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionInvalidSubscript(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpressionInvalidSubscript, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionInvalidDereference(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExpressionInvalidDereference,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionInvalidAddressOf(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpressionInvalidAddressOf, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionInvalidMemberAccess(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExpressionInvalidMemberAccess,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionAssignmentToConst(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpressionAssignmentToConst, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionAssignmentToArray(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpressionAssignmentToArray, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionInvalidConditionalOperands(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExpressionInvalidConditionalOperands,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionInvalidComparison(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpressionInvalidComparison, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionArrayComparisonRemoved(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExpressionArrayComparisonRemoved,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionInvalidPointerArithmetic(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExpressionInvalidPointerArithmetic,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionDivisionByZero(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpressionDivisionByZero, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionInvalidShiftCount(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpressionInvalidShiftCount, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionIntegerOverflow(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpressionIntegerOverflow, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionUnsequencedModification(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExpressionUnsequencedModification,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionDiscardedResult(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpressionDiscardedResult, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionInvalidTypeid(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpressionInvalidTypeid, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionInvalidNew(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpressionInvalidNew, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionInvalidDelete(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpressionInvalidDelete, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionInvalidFold(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpressionInvalidFold, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionEmptyFold(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpressionEmptyFold, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionInvalidPackIndex(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpressionInvalidPackIndex, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionPackIndexOutOfBounds(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExpressionPackIndexOutOfBounds,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpressionPackIndexNotAPack(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpressionPackIndexNotAPack, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowNonBooleanCondition(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ControlFlowNonBooleanCondition,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowBreakOutsideLoopOrSwitch(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ControlFlowBreakOutsideLoopOrSwitch,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowContinueOutsideLoop(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ControlFlowContinueOutsideLoop,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowCaseOutsideSwitch(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ControlFlowCaseOutsideSwitch,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowDefaultOutsideSwitch(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ControlFlowDefaultOutsideSwitch,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowDuplicateCase(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ControlFlowDuplicateCase, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowDuplicateDefault(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ControlFlowDuplicateDefault, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowInvalidCaseConstant(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ControlFlowInvalidCaseConstant,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowInvalidSwitchCondition(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ControlFlowInvalidSwitchCondition,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowJumpOverInitialization(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ControlFlowJumpOverInitialization,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowJumpIntoProtectedScope(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ControlFlowJumpIntoProtectedScope,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowUndefinedLabel(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ControlFlowUndefinedLabel, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowDuplicateLabel(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ControlFlowDuplicateLabel, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowUnusedLabel(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ControlFlowUnusedLabel, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowMissingReturn(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ControlFlowMissingReturn, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowReturnOutsideFunction(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ControlFlowReturnOutsideFunction,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowReturnValueFromVoid(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ControlFlowReturnValueFromVoid,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowMissingReturnValue(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ControlFlowMissingReturnValue,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowUnreachableCode(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ControlFlowUnreachableCode, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowImplicitFallthrough(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ControlFlowImplicitFallthrough,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowUnhandledEnumerator(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ControlFlowUnhandledEnumerator,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowInvalidRangeFor(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ControlFlowInvalidRangeFor, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowInvalidIfConstexpr(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ControlFlowInvalidIfConstexpr,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowInvalidIfConsteval(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ControlFlowInvalidIfConsteval,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowNamedJumpRequiresCpp29(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ControlFlowNamedJumpRequiresCpp29,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowInvalidNamedBreakTarget(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ControlFlowInvalidNamedBreakTarget,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowInvalidNamedContinueTarget(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ControlFlowInvalidNamedContinueTarget,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ControlFlowTrivialInfiniteLoop(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ControlFlowTrivialInfiniteLoop,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionConflictingReturnType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::FunctionConflictingReturnType,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionInvalidReturnType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::FunctionInvalidReturnType, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionInvalidParameterType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::FunctionInvalidParameterType,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionDuplicateParameter(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::FunctionDuplicateParameter, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionMissingDefaultArgument(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::FunctionMissingDefaultArgument,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionRedefinedDefaultArgument(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::FunctionRedefinedDefaultArgument,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionInvalidDefaultArgument(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::FunctionInvalidDefaultArgument,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionInvalidExplicitObjectParameter(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::FunctionInvalidExplicitObjectParameter,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionInvalidExplicitObjectPosition(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::FunctionInvalidExplicitObjectPosition,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionExplicitObjectWithCvRef(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::FunctionExplicitObjectWithCvRef,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionInvalidDefaultedFunction(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::FunctionInvalidDefaultedFunction,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionInvalidDeletedFunction(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::FunctionInvalidDeletedFunction,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionInvalidDeleteReason(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::FunctionInvalidDeleteReason, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionInvalidDefaultedComparison(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::FunctionInvalidDefaultedComparison,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionInvalidDefaultedPostfix(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::FunctionInvalidDefaultedPostfix,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionInvalidDefaultedAssignment(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::FunctionInvalidDefaultedAssignment,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionInvalidDefaultedDeducedReturn(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::FunctionInvalidDefaultedDeducedReturn,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionInvalidOperatorArity(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::FunctionInvalidOperatorArity,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionInvalidOperatorParameter(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::FunctionInvalidOperatorParameter,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionInvalidLiteralOperator(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::FunctionInvalidLiteralOperator,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionInvalidMainSignature(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::FunctionInvalidMainSignature,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionInvalidMainLinkage(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::FunctionInvalidMainLinkage, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionInvalidNoreturnReturn(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::FunctionInvalidNoreturnReturn,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionInvalidNoexcept(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::FunctionInvalidNoexcept, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionInconsistentNoexcept(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::FunctionInconsistentNoexcept,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        FunctionDeprecatedVariadicComma(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::FunctionDeprecatedVariadicComma,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ClassInvalidMemberDeclaration(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ClassInvalidMemberDeclaration,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ClassDuplicateMember(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ClassDuplicateMember, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ClassInvalidConstructor(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ClassInvalidConstructor, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ClassInvalidDestructor(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ClassInvalidDestructor, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ClassConstructorReturnType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ClassConstructorReturnType, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ClassDestructorParameters(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ClassDestructorParameters, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ClassInvalidDelegatingConstructor(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ClassInvalidDelegatingConstructor,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ClassDelegationCycle(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ClassDelegationCycle, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ClassInvalidMemberInitializer(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ClassInvalidMemberInitializer,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ClassInvalidThis(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ClassInvalidThis, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ClassNonStaticMemberWithoutObject(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ClassNonStaticMemberWithoutObject,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ClassPrivateMember(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ClassPrivateMember, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ClassProtectedMember(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ClassProtectedMember, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ClassAbstractClassInstantiation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ClassAbstractClassInstantiation,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ClassDeletedSpecialMember(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ClassDeletedSpecialMember, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ClassInvalidUnionMember(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ClassInvalidUnionMember, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ClassInvalidUnionLifetime(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ClassInvalidUnionLifetime, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ClassInvalidAnonymousUnion(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ClassInvalidAnonymousUnion, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ClassInvalidMutableMember(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ClassInvalidMutableMember, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ClassIncompleteMemberType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ClassIncompleteMemberType, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ClassInvalidLocalClassMember(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ClassInvalidLocalClassMember,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ClassPureVirtualHere(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ClassPureVirtualHere, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InheritanceInvalidBaseType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::InheritanceInvalidBaseType, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InheritanceDuplicateBase(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::InheritanceDuplicateBase, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InheritanceIncompleteBase(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::InheritanceIncompleteBase, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InheritanceFinalBase(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::InheritanceFinalBase, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InheritanceInheritanceCycle(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::InheritanceInheritanceCycle, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InheritanceAmbiguousBase(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::InheritanceAmbiguousBase, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InheritanceInaccessibleBase(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::InheritanceInaccessibleBase, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InheritanceInvalidOverride(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::InheritanceInvalidOverride, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InheritanceOverridesFinal(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::InheritanceOverridesFinal, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InheritanceInvalidCovariantReturn(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InheritanceInvalidCovariantReturn,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InheritanceInvalidVirtual(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::InheritanceInvalidVirtual, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InheritanceMultipleFinalOverriders(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InheritanceMultipleFinalOverriders,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InheritanceInvalidPureSpecifier(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InheritanceInvalidPureSpecifier,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InheritanceNonVirtualDestructor(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InheritanceNonVirtualDestructor,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InheritanceHiddenVirtual(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::InheritanceHiddenVirtual, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        EnumInvalidUnderlyingType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::EnumInvalidUnderlyingType, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        EnumUnderlyingTypeMismatch(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::EnumUnderlyingTypeMismatch, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        EnumInvalidEnumeratorValue(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::EnumInvalidEnumeratorValue, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        EnumEnumeratorOutOfRange(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::EnumEnumeratorOutOfRange, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        EnumDuplicateEnumerator(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::EnumDuplicateEnumerator, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        EnumInvalidOpaqueEnum(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::EnumInvalidOpaqueEnum, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        EnumEnumScopeMismatch(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::EnumEnumScopeMismatch, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateInvalidTemplateDeclaration(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateInvalidTemplateDeclaration,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateInvalidTemplateParameter(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateInvalidTemplateParameter,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateDuplicateTemplateParameter(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateDuplicateTemplateParameter,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateInvalidTemplateArgument(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateInvalidTemplateArgument,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateWrongArgumentKind(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TemplateWrongArgumentKind, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateTemplateArityMismatch(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateTemplateArityMismatch,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateMissingTemplateArgument(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateMissingTemplateArgument,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateDeductionFailed(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TemplateDeductionFailed, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateConflictingDeduction(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateConflictingDeduction,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateSubstitutionFailure(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TemplateSubstitutionFailure, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateNonDeducedParameter(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TemplateNonDeducedParameter, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateInvalidSpecialization(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateInvalidSpecialization,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateSpecializationAfterInstantiation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateSpecializationAfterInstantiation,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateAmbiguousPartialSpecialization(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateAmbiguousPartialSpecialization,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateInvalidPartialSpecialization(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateInvalidPartialSpecialization,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateInvalidExplicitInstantiation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateInvalidExplicitInstantiation,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateUndefinedTemplate(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TemplateUndefinedTemplate, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateInstantiationDepthExceeded(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateInstantiationDepthExceeded,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateInstantiationCycle(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TemplateInstantiationCycle, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateInstantiationHere(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TemplateInstantiationHere, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateInvalidPackPosition(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TemplateInvalidPackPosition, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateUnexpandedPack(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TemplateUnexpandedPack, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateNoPackInExpansion(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TemplateNoPackInExpansion, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplatePackLengthMismatch(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TemplatePackLengthMismatch, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateInvalidNonTypeArgument(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateInvalidNonTypeArgument,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateInvalidStructuralArgument(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateInvalidStructuralArgument,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateInvalidTemplateTemplateArgument(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateInvalidTemplateTemplateArgument,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateCtadFailed(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TemplateCtadFailed, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateInvalidDeductionGuide(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateInvalidDeductionGuide,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateAmbiguousDeductionGuide(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateAmbiguousDeductionGuide,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateInvalidConceptTemplateParameter(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateInvalidConceptTemplateParameter,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateInvalidVariableTemplateParameter(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateInvalidVariableTemplateParameter,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateInvalidTemplatePackIndex(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateInvalidTemplatePackIndex,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateTemplatePackIndexRequiresCpp29(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateTemplatePackIndexRequiresCpp29,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TemplateInvalidTemplateTemplateCtad(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TemplateInvalidTemplateTemplateCtad,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstraintUnsatisfied(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ConstraintUnsatisfied, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstraintInvalidConceptDeclaration(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstraintInvalidConceptDeclaration,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstraintConceptRedefinition(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstraintConceptRedefinition,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstraintInvalidConceptArgument(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstraintInvalidConceptArgument,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstraintInvalidConstraintExpression(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstraintInvalidConstraintExpression,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstraintAtomicConstraintNotBool(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstraintAtomicConstraintNotBool,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstraintConstraintNormalizationFailed(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstraintConstraintNormalizationFailed,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstraintConstraintRecursion(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstraintConstraintRecursion,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstraintChangedSatisfaction(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstraintChangedSatisfaction,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstraintInvalidRequiresExpression(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstraintInvalidRequiresExpression,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstraintInvalidSimpleRequirement(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstraintInvalidSimpleRequirement,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstraintInvalidTypeRequirement(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstraintInvalidTypeRequirement,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstraintInvalidCompoundRequirement(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstraintInvalidCompoundRequirement,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstraintInvalidNestedRequirement(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstraintInvalidNestedRequirement,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstraintRequirementMayThrow(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstraintRequirementMayThrow,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstraintRequirementReturnType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstraintRequirementReturnType,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstraintInvalidRequiresParameter(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstraintInvalidRequiresParameter,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstraintAmbiguousSubsumption(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstraintAmbiguousSubsumption,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstraintFoldSubsumptionFailure(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstraintFoldSubsumptionFailure,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstraintConditionalNoexceptRequirement(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstraintConditionalNoexceptRequirement,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationNotConstantExpression(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationNotConstantExpression,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationNonConstexprCall(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationNonConstexprCall,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationImmediateInvocationFailed(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationImmediateInvocationFailed,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationImmediateFunctionAddressEscape(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationImmediateFunctionAddressEscape,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationIndeterminateRead(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationIndeterminateRead,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationErroneousRead(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationErroneousRead,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationVolatileRead(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationVolatileRead,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationLifetimeViolation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationLifetimeViolation,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationInactiveUnionMember(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationInactiveUnionMember,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationInvalidMutation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationInvalidMutation,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationUndefinedBehavior(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationUndefinedBehavior,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationDivisionByZero(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationDivisionByZero,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationOverflow(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ConstantEvaluationOverflow, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationOutOfBounds(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationOutOfBounds,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationInvalidPointer(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationInvalidPointer,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationInvalidCast(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationInvalidCast,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationVoidPointerCast(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationVoidPointerCast,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationAllocationEscapes(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationAllocationEscapes,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationInvalidPlacementNew(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationInvalidPlacementNew,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationInvalidVirtualCall(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationInvalidVirtualCall,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationInvalidVirtualBase(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationInvalidVirtualBase,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationUncaughtException(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationUncaughtException,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationExceptionObjectEscapes(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationExceptionObjectEscapes,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationConstevalOnlyEscape(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationConstevalOnlyEscape,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationStepLimit(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ConstantEvaluationStepLimit, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationCallDepthLimit(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationCallDepthLimit,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationMemoryLimit(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationMemoryLimit,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConstantEvaluationEvaluationFrame(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConstantEvaluationEvaluationFrame,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LambdaInvalidCapture(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LambdaInvalidCapture, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LambdaDuplicateCapture(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LambdaDuplicateCapture, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LambdaCaptureNotAllowed(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LambdaCaptureNotAllowed, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LambdaMissingCapture(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LambdaMissingCapture, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LambdaInvalidThisCapture(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LambdaInvalidThisCapture, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LambdaDeprecatedImplicitThisCapture(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::LambdaDeprecatedImplicitThisCapture,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LambdaInvalidInitCapture(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LambdaInvalidInitCapture, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LambdaInvalidCapturePack(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LambdaInvalidCapturePack, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LambdaInvalidStaticLambdaCapture(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::LambdaInvalidStaticLambdaCapture,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LambdaInvalidLambdaSpecifier(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::LambdaInvalidLambdaSpecifier,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LambdaInvalidLambdaConversion(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::LambdaInvalidLambdaConversion,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LambdaDanglingCapture(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LambdaDanglingCapture, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LambdaCaptureInitializationOrder(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::LambdaCaptureInitializationOrder,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        CoroutineInvalidContext(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::CoroutineInvalidContext, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        CoroutineInvalidFunction(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::CoroutineInvalidFunction, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        CoroutineInvalidPromiseType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::CoroutineInvalidPromiseType, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        CoroutineIncompletePromiseType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::CoroutineIncompletePromiseType,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        CoroutineMissingPromiseMember(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::CoroutineMissingPromiseMember,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        CoroutineInvalidPromiseMember(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::CoroutineInvalidPromiseMember,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        CoroutineInvalidAwaiter(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::CoroutineInvalidAwaiter, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        CoroutineInvalidAwaitReady(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::CoroutineInvalidAwaitReady, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        CoroutineInvalidAwaitSuspend(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::CoroutineInvalidAwaitSuspend,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        CoroutineInvalidAwaitResume(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::CoroutineInvalidAwaitResume, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        CoroutineInvalidAwaitTransform(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::CoroutineInvalidAwaitTransform,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        CoroutineInvalidYield(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::CoroutineInvalidYield, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        CoroutineInvalidCoReturn(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::CoroutineInvalidCoReturn, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        CoroutineOrdinaryReturn(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::CoroutineOrdinaryReturn, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        CoroutinePromiseReturnConflictLegacy(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::CoroutinePromiseReturnConflictLegacy,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        CoroutinePromiseReturnSelection(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::CoroutinePromiseReturnSelection,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        CoroutineInvalidAllocationFunction(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::CoroutineInvalidAllocationFunction,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        CoroutineInvalidFinalSuspend(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::CoroutineInvalidFinalSuspend,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        CoroutineAwaitInHandler(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::CoroutineAwaitInHandler, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        CoroutineDanglingCoroutineReference(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::CoroutineDanglingCoroutineReference,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleInvalidModuleName(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ModuleInvalidModuleName, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleDuplicateModuleDeclaration(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ModuleDuplicateModuleDeclaration,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleMisplacedModuleDeclaration(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ModuleMisplacedModuleDeclaration,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleInvalidPartitionName(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ModuleInvalidPartitionName, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleModuleNotFound(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ModuleModuleNotFound, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModulePartitionNotFound(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ModulePartitionNotFound, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleImportCycle(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ModuleImportCycle, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleSelfImport(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ModuleSelfImport, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleMisplacedImport(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ModuleMisplacedImport, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleInvalidPartitionImport(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ModuleInvalidPartitionImport,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleInvalidExport(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ModuleInvalidExport, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleExportInternalLinkage(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ModuleExportInternalLinkage, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleExportUnreachableEntity(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ModuleExportUnreachableEntity,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleInvalidReexport(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ModuleInvalidReexport, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleMissingPrimaryInterface(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ModuleMissingPrimaryInterface,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleDuplicatePrimaryInterface(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ModuleDuplicatePrimaryInterface,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleDuplicatePartition(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ModuleDuplicatePartition, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleInvalidPrivateFragment(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ModuleInvalidPrivateFragment,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleWrongModuleAttachment(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ModuleWrongModuleAttachment, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleOdrViolation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ModuleOdrViolation, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleUnreachableDefinition(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ModuleUnreachableDefinition, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleArtifactNotFound(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ModuleArtifactNotFound, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleArtifactIncompatible(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ModuleArtifactIncompatible, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleArtifactCorrupt(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ModuleArtifactCorrupt, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleArtifactStale(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ModuleArtifactStale, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleHeaderUnitUnsupported(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ModuleHeaderUnitUnsupported, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleStandardModuleUnavailable(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ModuleStandardModuleUnavailable,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ModuleImportHere(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ModuleImportHere, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionInvalidOperand(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ReflectionInvalidOperand, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionInvalidReflectionValue(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ReflectionInvalidReflectionValue,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionInvalidSpliceOperand(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ReflectionInvalidSpliceOperand,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionSpliceKindMismatch(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ReflectionSpliceKindMismatch,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionInaccessibleEntity(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ReflectionInaccessibleEntity,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionUnreachableEntity(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ReflectionUnreachableEntity, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionIncompleteType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ReflectionIncompleteType, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionInvalidMemberQuery(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ReflectionInvalidMemberQuery,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionInvalidBaseQuery(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ReflectionInvalidBaseQuery, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionInvalidEnumeratorQuery(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ReflectionInvalidEnumeratorQuery,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionInvalidTemplateQuery(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ReflectionInvalidTemplateQuery,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionInvalidParameterQuery(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ReflectionInvalidParameterQuery,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionInvalidIdentifierQuery(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ReflectionInvalidIdentifierQuery,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionInvalidSubstitution(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ReflectionInvalidSubstitution,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionInvalidAggregateDefinition(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ReflectionInvalidAggregateDefinition,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionInvalidDataMemberSpec(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ReflectionInvalidDataMemberSpec,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionAlreadyDefinedAggregate(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ReflectionAlreadyDefinedAggregate,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionInvalidAnnotation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ReflectionInvalidAnnotation, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionInvalidAnnotationQuery(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ReflectionInvalidAnnotationQuery,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionInvalidBaseSplice(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ReflectionInvalidBaseSplice, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionInvalidExtract(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ReflectionInvalidExtract, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionInvalidDefineStatic(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ReflectionInvalidDefineStatic,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionReflectionException(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ReflectionReflectionException,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ReflectionReflectionContext(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ReflectionReflectionContext, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ContractInvalidPrecondition(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ContractInvalidPrecondition, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ContractInvalidPostcondition(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ContractInvalidPostcondition,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ContractInvalidAssertion(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ContractInvalidAssertion, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ContractInvalidPredicate(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ContractInvalidPredicate, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ContractInvalidResultBinding(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ContractInvalidResultBinding,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ContractResultNameConflict(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ContractResultNameConflict, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ContractContractMismatch(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ContractContractMismatch, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ContractInvalidContractLabel(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ContractInvalidContractLabel,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ContractConstifiedMutation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ContractConstifiedMutation, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ContractInvalidSplice(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ContractInvalidSplice, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ContractConstantViolation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ContractConstantViolation, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ContractPossibleViolation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ContractPossibleViolation, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ContractSideEffect(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ContractSideEffect, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ContractVirtualRequiresCpp29(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ContractVirtualRequiresCpp29,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ContractInvalidVirtualContract(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ContractInvalidVirtualContract,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ContractViolationHandlerSignature(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ContractViolationHandlerSignature,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ContractContractDeclaredHere(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ContractContractDeclaredHere,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LifetimeReturnReferenceToTemporary(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::LifetimeReturnReferenceToTemporary,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LifetimeReturnAddressOfLocal(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::LifetimeReturnAddressOfLocal,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LifetimeReturnReferenceToLocal(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::LifetimeReturnReferenceToLocal,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LifetimeDanglingReference(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LifetimeDanglingReference, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LifetimeDanglingPointer(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LifetimeDanglingPointer, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LifetimeDanglingView(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LifetimeDanglingView, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LifetimeUseAfterLifetime(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LifetimeUseAfterLifetime, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LifetimeUseBeforeLifetime(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LifetimeUseBeforeLifetime, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LifetimeUseAfterMove(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LifetimeUseAfterMove, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LifetimeUseAfterFree(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LifetimeUseAfterFree, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LifetimeInvalidLifetimeStart(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::LifetimeInvalidLifetimeStart,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LifetimeInvalidLifetimeEnd(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LifetimeInvalidLifetimeEnd, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LifetimeInactiveUnionMember(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LifetimeInactiveUnionMember, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LifetimeInvalidLifetimeCast(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LifetimeInvalidLifetimeCast, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LifetimeInvalidPointerProvenance(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::LifetimeInvalidPointerProvenance,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LifetimeInvalidPointerLoadStore(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::LifetimeInvalidPointerLoadStore,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LifetimeLifetimeEndedHere(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LifetimeLifetimeEndedHere, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        MemoryDeleteIncompleteType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::MemoryDeleteIncompleteType, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        MemoryInvalidAllocationSignature(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::MemoryInvalidAllocationSignature,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        MemoryInvalidDeallocationSignature(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::MemoryInvalidDeallocationSignature,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        MemoryThrowingDeallocation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::MemoryThrowingDeallocation, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        MemoryAmbiguousAllocation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::MemoryAmbiguousAllocation, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        MemoryAmbiguousDeallocation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::MemoryAmbiguousDeallocation, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        MemoryMissingAllocation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::MemoryMissingAllocation, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        MemoryMissingDeallocation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::MemoryMissingDeallocation, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        MemoryInvalidArrayNewBound(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::MemoryInvalidArrayNewBound, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        MemoryMismatchedNewDelete(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::MemoryMismatchedNewDelete, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        MemoryMismatchedAllocator(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::MemoryMismatchedAllocator, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        MemoryDoubleFree(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::MemoryDoubleFree, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        MemoryMemoryLeak(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::MemoryMemoryLeak, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        MemoryNullDereference(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::MemoryNullDereference, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        MemoryOutOfBounds(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::MemoryOutOfBounds, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        MemoryMisalignedAccess(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::MemoryMisalignedAccess, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        MemoryInvalidAliasing(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::MemoryInvalidAliasing, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        MemoryInvalidObjectRepresentation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::MemoryInvalidObjectRepresentation,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        MemoryIndeterminateRead(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::MemoryIndeterminateRead, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        MemoryErroneousRead(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::MemoryErroneousRead, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        MemoryInvalidIndeterminateAttribute(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::MemoryInvalidIndeterminateAttribute,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConcurrencyDataRace(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ConcurrencyDataRace, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConcurrencyInvalidMemoryOrder(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConcurrencyInvalidMemoryOrder,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConcurrencyInvalidFailureMemoryOrder(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConcurrencyInvalidFailureMemoryOrder,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConcurrencyAtomicTypeRequirement(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConcurrencyAtomicTypeRequirement,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConcurrencyAtomicAlignment(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ConcurrencyAtomicAlignment, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConcurrencyAtomicLifetimeAccess(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConcurrencyAtomicLifetimeAccess,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConcurrencyLockOrderCycle(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ConcurrencyLockOrderCycle, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConcurrencyDoubleLock(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ConcurrencyDoubleLock, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConcurrencyUnlockWithoutLock(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConcurrencyUnlockWithoutLock,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConcurrencyBlockingInCriticalSection(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConcurrencyBlockingInCriticalSection,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConcurrencyUnjoinedThread(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ConcurrencyUnjoinedThread, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConcurrencyDanglingThreadCapture(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConcurrencyDanglingThreadCapture,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConcurrencyUnsupportedAtomicWidth(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConcurrencyUnsupportedAtomicWidth,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ConcurrencyInvalidObservableCheckpoint(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ConcurrencyInvalidObservableCheckpoint,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        AttributeUnknownAttribute(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::AttributeUnknownAttribute, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        AttributeInvalidTarget(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::AttributeInvalidTarget, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        AttributeInvalidArgumentCount(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::AttributeInvalidArgumentCount,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        AttributeInvalidArgument(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::AttributeInvalidArgument, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        AttributeConflictingAttributes(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::AttributeConflictingAttributes,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        AttributeDuplicateAttribute(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::AttributeDuplicateAttribute, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        AttributeDeprecatedEntity(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::AttributeDeprecatedEntity, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        AttributeNodiscardResult(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::AttributeNodiscardResult, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        AttributeInvalidFallthrough(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::AttributeInvalidFallthrough, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        AttributeInvalidNoUniqueAddress(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::AttributeInvalidNoUniqueAddress,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        AttributeInvalidAssume(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::AttributeInvalidAssume, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        AttributeAssumptionContradicted(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::AttributeAssumptionContradicted,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        AttributeInvalidStructuredBindingAttribute(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::AttributeInvalidStructuredBindingAttribute,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExceptionInvalidThrow(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExceptionInvalidThrow, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExceptionInvalidCatchType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExceptionInvalidCatchType, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExceptionCatchAllNotLast(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExceptionCatchAllNotLast, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExceptionShadowedHandler(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExceptionShadowedHandler, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExceptionRethrowOutsideHandler(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExceptionRethrowOutsideHandler,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExceptionThrowInNoexcept(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExceptionThrowInNoexcept, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExceptionExceptionSpecMismatch(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExceptionExceptionSpecMismatch,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExceptionOverrideExceptionSpec(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExceptionOverrideExceptionSpec,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExceptionExceptionsDisabled(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExceptionExceptionsDisabled, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpansionInvalidRange(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpansionInvalidRange, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpansionNonConstantRange(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpansionNonConstantRange, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpansionInvalidElement(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpansionInvalidElement, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpansionInvalidControlTransfer(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExpansionInvalidControlTransfer,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpansionExpansionLimit(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpansionExpansionLimit, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExpansionExpansionFrame(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::ExpansionExpansionFrame, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryUnavailableFacility(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryUnavailableFacility,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidFormatString(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidFormatString,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryFormatArgumentMismatch(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryFormatArgumentMismatch,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryFormatArgumentOutOfRange(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryFormatArgumentOutOfRange,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidFormatWidth(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidFormatWidth,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryConstexprFormatFailure(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryConstexprFormatFailure,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidRange(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::StandardLibraryInvalidRange, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidIterator(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidIterator,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidSentinel(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidSentinel,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidAllocator(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidAllocator,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidComparator(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidComparator,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidSpanExtent(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidSpanExtent,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidMdspanExtents(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidMdspanExtents,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidLinalgShape(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidLinalgShape,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidSimdAbi(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidSimdAbi,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidSimdMask(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidSimdMask,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidSender(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidSender,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidReceiver(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidReceiver,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidScheduler(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidScheduler,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidCompletionSignatures(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidCompletionSignatures,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidConnect(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidConnect,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidOperationState(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidOperationState,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidExecutionEnvironment(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidExecutionEnvironment,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidSenderAdaptor(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidSenderAdaptor,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidAsyncScope(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidAsyncScope,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidSenderAllocator(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidSenderAllocator,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidHazardPointer(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidHazardPointer,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidRcu(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::StandardLibraryInvalidRcu, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidInplaceVectorCapacity(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidInplaceVectorCapacity,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidHiveAllocator(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidHiveAllocator,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidFunctionRef(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidFunctionRef,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryDanglingFunctionRef(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryDanglingFunctionRef,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidCopyableFunction(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidCopyableFunction,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidIndirectType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidIndirectType,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidPolymorphicType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidPolymorphicType,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidSaturationType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidSaturationType,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidCheckedIntegerType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidCheckedIntegerType,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidTextEncoding(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidTextEncoding,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidPointerTag(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidPointerTag,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidThreadAttributes(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidThreadAttributes,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidBitPermutation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidBitPermutation,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidHazardPointerBatch(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidHazardPointerBatch,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StandardLibraryInvalidMdspanCopy(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StandardLibraryInvalidMdspanCopy,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        PatternMatchingFeatureDisabled(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::PatternMatchingFeatureDisabled,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        PatternMatchingInvalidPattern(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::PatternMatchingInvalidPattern,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        PatternMatchingInvalidBinding(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::PatternMatchingInvalidBinding,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        PatternMatchingDuplicateBinding(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::PatternMatchingDuplicateBinding,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        PatternMatchingInvalidGuard(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::PatternMatchingInvalidGuard, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        PatternMatchingDecompositionMismatch(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::PatternMatchingDecompositionMismatch,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        PatternMatchingAlternativeBindingMismatch(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::PatternMatchingAlternativeBindingMismatch,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        PatternMatchingUnreachableArm(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::PatternMatchingUnreachableArm,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        PatternMatchingNonExhaustive(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::PatternMatchingNonExhaustive,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        PatternMatchingInvalidArmResult(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::PatternMatchingInvalidArmResult,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExperimentalFeatureNotEnabled(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExperimentalFeatureNotEnabled,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExperimentalProposalRevisionMismatch(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExperimentalProposalRevisionMismatch,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExperimentalInvalidControlFlowOperator(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExperimentalInvalidControlFlowOperator,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExperimentalInvalidControlFlowPropagation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExperimentalInvalidControlFlowPropagation,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExperimentalInvalidInterpolation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExperimentalInvalidInterpolation,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExperimentalInvalidInterpolationField(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExperimentalInvalidInterpolationField,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExperimentalInvalidPartialMutableCapture(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExperimentalInvalidPartialMutableCapture,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExperimentalInvalidTypeAwareAllocation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExperimentalInvalidTypeAwareAllocation,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExperimentalInvalidCaseRange(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExperimentalInvalidCaseRange,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExperimentalOverlappingCaseRange(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExperimentalOverlappingCaseRange,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExperimentalInvalidInfixOperator(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExperimentalInvalidInfixOperator,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExperimentalInvalidKeywordEscape(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExperimentalInvalidKeywordEscape,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExperimentalInvalidConcurrentQueue(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExperimentalInvalidConcurrentQueue,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExperimentalInvalidUnicodeTranscoding(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExperimentalInvalidUnicodeTranscoding,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        ExperimentalInvalidHazardReclamation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::ExperimentalInvalidHazardReclamation,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BackendInvalidIr(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::BackendInvalidIr, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BackendInvalidInstruction(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::BackendInvalidInstruction, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BackendInvalidPhi(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::BackendInvalidPhi, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BackendInvalidControlFlowGraph(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::BackendInvalidControlFlowGraph,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BackendDominanceViolation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::BackendDominanceViolation, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BackendInvalidCallingConvention(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::BackendInvalidCallingConvention,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BackendUnsupportedLowering(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::BackendUnsupportedLowering, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BackendRegisterAllocationFailed(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::BackendRegisterAllocationFailed,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BackendInstructionSelectionFailed(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::BackendInstructionSelectionFailed,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BackendRelocationOverflow(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::BackendRelocationOverflow, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BackendInvalidInlineAssembly(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::BackendInvalidInlineAssembly,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BackendInvalidAssemblyOperand(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::BackendInvalidAssemblyOperand,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BackendOptimizationBailout(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::BackendOptimizationBailout, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BackendOptimizationApplied(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::BackendOptimizationApplied, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BackendEmissionFailed(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::BackendEmissionFailed, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LinkerUndefinedSymbol(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LinkerUndefinedSymbol, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LinkerDuplicateSymbol(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LinkerDuplicateSymbol, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LinkerMissingEntryPoint(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LinkerMissingEntryPoint, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LinkerInvalidObjectFile(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LinkerInvalidObjectFile, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LinkerIncompatibleObjectFile(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::LinkerIncompatibleObjectFile,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LinkerUnsupportedRelocation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LinkerUnsupportedRelocation, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LinkerUnresolvedRelocation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LinkerUnresolvedRelocation, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LinkerMissingLibrary(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LinkerMissingLibrary, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LinkerIncompatibleLto(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LinkerIncompatibleLto, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        LinkerLinkFailed(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::LinkerLinkFailed, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TargetUnknownArchitecture(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TargetUnknownArchitecture, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TargetUnknownTarget(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TargetUnknownTarget, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TargetUnsupportedFeature(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TargetUnsupportedFeature, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TargetInvalidCpu(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TargetInvalidCpu, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TargetInvalidAbi(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TargetInvalidAbi, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TargetUnsupportedAlignment(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::TargetUnsupportedAlignment, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TargetUnsupportedAddressSpace(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TargetUnsupportedAddressSpace,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TargetUnsupportedFloatingType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TargetUnsupportedFloatingType,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        TargetUnsupportedFreestandingFacility(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::TargetUnsupportedFreestandingFacility,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        AbiLayoutMismatch(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::AbiLayoutMismatch, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        AbiCallingConventionMismatch(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::AbiCallingConventionMismatch,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        AbiManglingFailed(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::AbiManglingFailed, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        AbiAbiTagMismatch(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::AbiAbiTagMismatch, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        AbiInvalidObjectLayout(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::AbiInvalidObjectLayout, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        AbiCInteropType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::AbiCInteropType, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StaticAnalysisUninitializedVariable(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StaticAnalysisUninitializedVariable,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StaticAnalysisDeadStore(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::StaticAnalysisDeadStore, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StaticAnalysisUnusedFunction(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StaticAnalysisUnusedFunction,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StaticAnalysisUnusedType(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::StaticAnalysisUnusedType, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StaticAnalysisAlwaysTrue(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::StaticAnalysisAlwaysTrue, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StaticAnalysisAlwaysFalse(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::StaticAnalysisAlwaysFalse, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StaticAnalysisSelfAssignment(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StaticAnalysisSelfAssignment,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StaticAnalysisPessimizingMove(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StaticAnalysisPessimizingMove,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StaticAnalysisRedundantMove(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::StaticAnalysisRedundantMove, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StaticAnalysisUnusedResult(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::StaticAnalysisUnusedResult, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StaticAnalysisSuspiciousComparison(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StaticAnalysisSuspiciousComparison,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StaticAnalysisSuspiciousAssignment(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StaticAnalysisSuspiciousAssignment,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StaticAnalysisInfiniteRecursion(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StaticAnalysisInfiniteRecursion,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StaticAnalysisUnsafeDowncast(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StaticAnalysisUnsafeDowncast,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StaticAnalysisTaintedIndex(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::StaticAnalysisTaintedIndex, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StaticAnalysisTaintedAllocationSize(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::StaticAnalysisTaintedAllocationSize,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        StaticAnalysisAnalysisLimit(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::StaticAnalysisAnalysisLimit, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BuildSourceNotFound(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::BuildSourceNotFound, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BuildSourceReadFailed(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::BuildSourceReadFailed, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BuildOutputWriteFailed(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::BuildOutputWriteFailed, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BuildInvalidConfiguration(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::BuildInvalidConfiguration, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BuildUnknownOption(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::BuildUnknownOption, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BuildConflictingOptions(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::BuildConflictingOptions, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BuildUnsupportedStandard(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::BuildUnsupportedStandard, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BuildFeatureUnavailable(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::BuildFeatureUnavailable, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BuildDependencyFailed(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::BuildDependencyFailed, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BuildCompilationCancelled(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::BuildCompilationCancelled, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BuildCacheCorrupt(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::BuildCacheCorrupt, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        BuildCacheVersionMismatch(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::BuildCacheVersionMismatch, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InternalInvariantViolation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::InternalInvariantViolation, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InternalUnhandledNode(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::InternalUnhandledNode, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InternalResourceExhausted(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::InternalResourceExhausted, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InternalOutOfMemory(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::InternalOutOfMemory, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InternalUnexpectedException(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::InternalUnexpectedException, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InternalNotImplemented(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::InternalNotImplemented, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InternalTooManyErrors(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::InternalTooManyErrors, lang, as_error);
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InternalDiagnosticFormatFailure(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InternalDiagnosticFormatFailure,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InternalDiagnosticDeliveryFailure(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(
                ErrorCode::InternalDiagnosticDeliveryFailure,
                lang,
                as_error
            );
        }

        [[nodiscard]] static constexpr DiagnosticEngineMessageProps
        InternalRelatedLocation(
            Language lang     = Language::English,
            bool     as_error = false
        ) noexcept
        {
            return Make(ErrorCode::InternalRelatedLocation, lang, as_error);
        }
    };

    // Version/proposal gate for feature-specific descriptor families, not a
    // filter for reporting errors. For example, a "requires C++29" diagnostic
    // must still be emitted in C++26 mode. Never suppress diagnostics with this
    // helper. The frontend must consult its own implementation capability
    // table.
    struct DiagnosticFeatureProfile
    {
        DiagnosticLanguageRevision revision = DiagnosticLanguageRevision::Cpp26;
        bool                       apply_defect_reports = true;
        std::vector<std::string>   enabled_proposals;

        [[nodiscard]] bool Allows(DiagnosticDescriptor const& d) const noexcept
        {
            auto const version = static_cast<unsigned>(revision);
            switch (d.status)
            {
                case StandardStatus::Core:
                case StandardStatus::LightExtension:
                    return true;
                case StandardStatus::Cpp26:
                    return version >= 2026;
                case StandardStatus::Cpp29Draft:
                    return version >= 2029;
                case StandardStatus::DefectReport:
                    return apply_defect_reports;
                case StandardStatus::Proposal:
                    return std::ranges::any_of(
                        enabled_proposals,
                        [&](std::string const& id)
                        {
                            return id == d.paper;
                        }
                    );
            }
            return false;
        }
    };

    // A SourceRange is half-open [begin,end), measured in UTF-8 bytes, with
    // zero-based offsets. The frontend supplies one-based line/column numbers
    // when known (0 = unknown); columns are deliberately not LSP UTF-16 units.
    // document_version identifies an immutable source snapshot, if available.
    inline constexpr std::uint64_t kUnknownPosition =
        std::numeric_limits<std::uint64_t>::max();

    struct DiagnosticSourceRange
    {
        std::string   filename;
        std::uint64_t begin            = kUnknownPosition;
        std::uint64_t end              = kUnknownPosition;
        std::uint32_t line             = 0;
        std::uint32_t column           = 0;
        std::uint32_t end_line         = 0;
        std::uint32_t end_column       = 0;
        std::uint64_t document_version = 0;

        [[nodiscard]] constexpr bool HasOffsets() const noexcept
        {
            return begin != kUnknownPosition && end != kUnknownPosition;
        }

        [[nodiscard]] constexpr bool Valid() const noexcept
        {
            if ((begin == kUnknownPosition) != (end == kUnknownPosition))
            {
                return false;
            }
            if (HasOffsets() && begin > end)
            {
                return false;
            }
            if ((line == 0 && column != 0)
                || (end_line == 0 && end_column != 0))
            {
                return false;
            }
            if (line && end_line
                && (end_line < line
                    || (end_line == line && column && end_column
                        && end_column < column)))
            {
                return false;
            }
            return true;
        }
    };

    enum class DiagnosticFixApplicability : std::uint8_t
    {
        MachineApplicable,
        MaybeIncorrect,
        HasPlaceholders,
        Unspecified
    };

    enum class DiagnosticTag : std::uint8_t
    {
        Unnecessary,
        Deprecated,
        Security,
        Performance
    };

    struct DiagnosticFixIt
    {
        DiagnosticSourceRange      range;
        std::string                replacement;
        DiagnosticFixApplicability applicability =
            DiagnosticFixApplicability::Unspecified;
    };

    // Alternatives are separate groups. Edits within one group must be atomic,
    // target consistent source snapshots, and not overlap. The IDE must check
    // document versions and revalidate the edits against the actual source.
    struct DiagnosticFixGroup
    {
        std::string                  title;
        std::vector<DiagnosticFixIt> edits;
    };

    struct DiagnosticRelatedLocation
    {
        DiagnosticSourceRange    range;
        std::string              message;
        ErrorCode                code = ErrorCode::Unknown;
        std::vector<std::string> arguments;
    };

    enum class DiagnosticTraceKind : std::uint8_t
    {
        TemplateInstantiation,
        ConstraintEvaluation,
        ConstantEvaluation,
        ModuleImport,
        Reflection,
        CoroutineLowering,
        Expansion,
        Inlining,
        Other
    };

    struct DiagnosticTraceFrame
    {
        DiagnosticTraceKind   kind = DiagnosticTraceKind::Other;
        DiagnosticSourceRange range;
        std::string           description;
    };

    struct DiagnosticsEngineRequest
    {
        DiagnosticEngineMessageProps msg{};
        std::uint64_t                position = kUnknownPosition;
        // Own all text because the worker can outlive the caller's source
        // buffer.
        std::string                            context;
        std::string                            filename;
        std::string                            suggestion;
        std::string                            note;
        std::vector<std::string>               arguments;
        DiagnosticSourceRange                  primary_range;
        std::vector<DiagnosticRelatedLocation> related;
        std::vector<DiagnosticFixGroup>        fixes;
        std::vector<DiagnosticTraceFrame>      trace;
        std::vector<DiagnosticTag>             tags;
        std::uint64_t                          compilation_id      = 0;
        std::uint64_t                          translation_unit_id = 0;
        std::uint64_t                          parent_sequence =
            0;  // Optional correlation assigned by a producer.
        std::uint64_t producer_id = 0;
        // Producer-provided correlation ID; sequence is assigned by the broker.
        std::uint64_t correlation_id = 0;
    };

    [[nodiscard]] inline std::optional<std::string> FormatDiagnosticMessage(
        ErrorCode                    code,
        Language                     lang,
        std::span<std::string const> args
    )
    {
        auto const* d = FindDescriptor(code);
        if (!d || args.size() != d->argument_count)
        {
            return std::nullopt;
        }
        auto        pattern = d->message(lang);
        std::string result;
        result.reserve(pattern.size());
        for (std::size_t i = 0; i < pattern.size(); ++i)
        {
            if (pattern[i] == '{')
            {
                auto const index =
                    static_cast<std::size_t>(pattern[i + 1] - '0');
                result.append(args[index]);
                i += 2;
            }
            else
            {
                result.push_back(pattern[i]);
            }
        }
        return result;
    }

    [[nodiscard]] inline std::string StableDiagnosticId(ErrorCode code)
    {
        constexpr std::string_view hex    = "0123456789ABCDEF";
        auto                       value  = static_cast<std::uint32_t>(code);
        std::string                result = "LGT-00000000";
        for (std::size_t i = 0; i < 8; ++i)
        {
            result[11 - i] = hex[value & 0xFu];
            value >>= 4;
        }
        return result;
    }

    [[nodiscard]] inline bool ValidFixGroup(DiagnosticFixGroup const& group)
    {
        if (group.edits.empty())
        {
            return false;
        }
        for (std::size_t i = 0; i < group.edits.size(); ++i)
        {
            auto const& a = group.edits[i].range;
            if (!a.Valid() || !a.HasOffsets() || a.filename.empty())
            {
                return false;
            }
            if (static_cast<unsigned>(group.edits[i].applicability)
                > static_cast<unsigned>(
                    DiagnosticFixApplicability::Unspecified
                ))
            {
                return false;
            }
            for (std::size_t j = 0; j < i; ++j)
            {
                auto const& b = group.edits[j].range;
                if (a.filename != b.filename)
                {
                    continue;
                }
                if (a.document_version != b.document_version)
                {
                    return false;
                }
                // Reject overlapping ranges and ambiguous insertions at the
                // same point or inside/on the edge of a replacement.
                if (a.begin == a.end || b.begin == b.end)
                {
                    if (a.begin <= b.end && b.begin <= a.end)
                    {
                        return false;
                    }
                }
                else if (a.begin < b.end && b.begin < a.end)
                {
                    return false;
                }
            }
        }
        return true;
    }

    [[nodiscard]] inline bool ValidateRequest(
        DiagnosticsEngineRequest const& req
    )
    {
        auto const* d = FindDescriptor(req.msg.e_code);
        if (!d || req.msg.e_cls != d->error_class()
            || !IsValidSeverity(req.msg.m_sev)
            || static_cast<unsigned>(req.msg.lang_id)
                   > static_cast<unsigned>(Language::Russian)
            || req.arguments.size() != d->argument_count
            || !req.primary_range.Valid())
        {
            return false;
        }
        // Do not allow severity spoofing or downgrading mandatory diagnostics.
        if (req.msg.m_sev != d->default_severity
            && !(
                d->default_severity == Severity::Warning
                && req.msg.m_sev == Severity::Error
            ))
        {
            return false;
        }
        if (!req.filename.empty() && !req.primary_range.filename.empty()
            && req.filename != req.primary_range.filename)
        {
            return false;
        }
        if (req.position != kUnknownPosition && req.primary_range.HasOffsets()
            && req.position != req.primary_range.begin)
        {
            return false;
        }
        for (auto const& item : req.related)
        {
            if (!item.range.Valid())
            {
                return false;
            }
            if (item.code != ErrorCode::Unknown)
            {
                auto const* other = FindDescriptor(item.code);
                if (!other || other->argument_count != item.arguments.size())
                {
                    return false;
                }
            }
            else if (!item.arguments.empty())
            {
                return false;
            }
        }
        for (auto const& item : req.trace)
        {
            if (!item.range.Valid()
                || static_cast<unsigned>(item.kind)
                       > static_cast<unsigned>(DiagnosticTraceKind::Other))
            {
                return false;
            }
        }
        for (auto tag : req.tags)
        {
            if (static_cast<unsigned>(tag)
                > static_cast<unsigned>(DiagnosticTag::Performance))
            {
                return false;
            }
        }
        for (auto const& group : req.fixes)
        {
            if (!ValidFixGroup(group))
            {
                return false;
            }
        }
        return true;
    }

    enum class DiagnosticWarningAction : std::uint8_t
    {
        Default,
        Ignore,
        Warn,
        Error
    };

    struct DiagnosticPolicy
    {
        bool warnings_enabled   = true;
        bool warnings_as_errors = false;
        bool remarks_enabled    = true;
        bool notes_enabled      = true;
        bool help_enabled       = true;
        // Per-code rules override per-class rules. Only ordinary warnings are
        // controllable by these maps; mandatory errors cannot be suppressed.
        std::unordered_map<ErrorCode, DiagnosticWarningAction>  warning_codes;
        std::unordered_map<ErrorClass, DiagnosticWarningAction> warning_classes;

        [[nodiscard]] std::optional<Severity> Resolve(
            DiagnosticEngineMessageProps const& msg
        ) const
        {
            auto const* d = FindDescriptor(msg.e_code);
            if (!d)
            {
                return std::nullopt;
            }
            if (IsError(msg.m_sev))
            {
                return msg.m_sev;
            }
            if (msg.m_sev == Severity::Remark && !remarks_enabled)
            {
                return std::nullopt;
            }
            if (msg.m_sev == Severity::Note && !notes_enabled)
            {
                return std::nullopt;
            }
            if (msg.m_sev == Severity::Help && !help_enabled)
            {
                return std::nullopt;
            }
            if (msg.m_sev != Severity::Warning)
            {
                return msg.m_sev;
            }
            auto action = DiagnosticWarningAction::Default;
            if (auto i = warning_codes.find(msg.e_code);
                i != warning_codes.end())
            {
                action = i->second;
            }
            if (action == DiagnosticWarningAction::Default)
            {
                if (auto i = warning_classes.find(msg.e_cls);
                    i != warning_classes.end())
                {
                    action = i->second;
                }
            }
            switch (action)
            {
                case DiagnosticWarningAction::Ignore:
                    return std::nullopt;
                case DiagnosticWarningAction::Warn:
                    return Severity::Warning;
                case DiagnosticWarningAction::Error:
                    return Severity::Error;
                default:
                    break;
            }
            if (!warnings_enabled)
            {
                return std::nullopt;
            }
            return warnings_as_errors ? Severity::Error : Severity::Warning;
        }
    };

    struct DiagnosticEvent
    {
        std::uint64_t                         sequence = 0;
        Severity                              severity = Severity::Error;
        DiagnosticsEngineRequest              request;
        std::string                           stable_id;
        std::string                           message;
        std::chrono::system_clock::time_point timestamp;

        // LSP numeric severity, not an LSP position encoding.
        [[nodiscard]] constexpr unsigned LspSeverity() const noexcept
        {
            if (IsError(severity))
            {
                return 1;
            }
            if (severity == Severity::Warning)
            {
                return 2;
            }
            if (severity == Severity::Help)
            {
                return 4;
            }
            return 3;
        }
    };

    // Structured sinks can implement LSP, SARIF, JSON-RPC, IPC, etc. The event
    // is borrowed for the duration of the callback; copy if retaining it.
    using DiagnosticSink = std::function<bool(DiagnosticEvent const&)>;

    // Text escaping protects logs against source text containing terminal
    // controls, embedded newlines, and bidi controls. It is not JSON escaping.
    [[nodiscard]] inline std::string EscapeDiagnosticText(std::string_view text)
    {
        constexpr std::string_view hex = "0123456789ABCDEF";
        std::string                result;
        for (std::size_t i = 0; i < text.size(); ++i)
        {
            auto c = static_cast<unsigned char>(text[i]);
            if (c == '\n')
            {
                result += "\\n";
            }
            else if (c == '\r')
            {
                result += "\\r";
            }
            else if (c == '\t')
            {
                result += "\\t";
            }
            else if (c < 32 || c == 127)
            {
                result += "\\x";
                result += hex[c >> 4];
                result += hex[c & 15];
            }
            else if (
                i + 1 < text.size() && c == 0xC2
                && static_cast<unsigned char>(text[i + 1]) >= 0x80
                && static_cast<unsigned char>(text[i + 1]) <= 0x9F
            )
            {
                auto const control = static_cast<unsigned char>(text[++i]);
                result += "\\u00";
                result += hex[control >> 4];
                result += hex[control & 15];
            }
            else if (
                i + 1 < text.size() && c == 0xD8
                && static_cast<unsigned char>(text[i + 1]) == 0x9C
            )
            {
                result += "<bidi-control>";
                ++i;
            }
            else if (
                i + 2 < text.size() && c == 0xE2
                && ((static_cast<unsigned char>(text[i + 1]) == 0x80
                     && ((static_cast<unsigned char>(text[i + 2]) >= 0xAA
                          && static_cast<unsigned char>(text[i + 2]) <= 0xAE)
                         || static_cast<unsigned char>(text[i + 2]) == 0x8E
                         || static_cast<unsigned char>(text[i + 2]) == 0x8F))
                    || (static_cast<unsigned char>(text[i + 1]) == 0x81
                        && (static_cast<unsigned char>(text[i + 2]) >= 0xA6
                            && static_cast<unsigned char>(text[i + 2])
                                   <= 0xA9)))
            )
            {
                result += "<bidi-control>";
                i += 2;
            }
            else
            {
                result.push_back(static_cast<char>(c));
            }
        }
        return result;
    }

    [[nodiscard]] inline std::string RenderDiagnosticText(
        DiagnosticEvent const& event
    )
    {
        auto const&        r    = event.request;
        auto               lang = r.msg.lang_id;
        std::ostringstream out;
        auto const         location = [&](DiagnosticSourceRange const& range)
        {
            if (!range.filename.empty())
            {
                out << EscapeDiagnosticText(range.filename);
            }
            if (range.line)
            {
                out << ':' << range.line;
                if (range.column)
                {
                    out << ':' << range.column;
                }
            }
            else if (range.HasOffsets())
            {
                out << ':' << range.begin;
            }
        };
        if (!r.primary_range.filename.empty() || r.primary_range.HasOffsets()
            || r.primary_range.line)
        {
            location(r.primary_range);
            out << ": ";
        }
        out << SeverityName(event.severity, lang) << '[' << event.stable_id
            << "]: " << EscapeDiagnosticText(event.message) << '\n';
        if (!r.context.empty())
        {
            out << "  " << EscapeDiagnosticText(r.context) << '\n';
        }
        if (!r.note.empty())
        {
            out << "  " << SeverityName(Severity::Note, lang) << ": "
                << EscapeDiagnosticText(r.note) << '\n';
        }
        if (!r.suggestion.empty())
        {
            out << "  " << SeverityName(Severity::Help, lang) << ": "
                << EscapeDiagnosticText(r.suggestion) << '\n';
        }
        for (auto const& related : r.related)
        {
            out << "  " << SeverityName(Severity::Note, lang) << ": ";
            location(related.range);
            out << ": ";
            auto formatted =
                FormatDiagnosticMessage(related.code, lang, related.arguments);
            out << EscapeDiagnosticText(
                formatted ? *formatted : related.message
            ) << '\n';
        }
        for (auto const& frame : r.trace)
        {
            out << "  " << SeverityName(Severity::Note, lang) << ": ";
            location(frame.range);
            out << ": " << EscapeDiagnosticText(frame.description) << '\n';
        }
        for (auto const& fix : r.fixes)
        {
            out << "  " << SeverityName(Severity::Help, lang) << ": "
                << EscapeDiagnosticText(fix.title) << '\n';
            for (auto const& edit : fix.edits)
            {
                out << "    ";
                location(edit.range);
                out << " [" << edit.range.begin << ',' << edit.range.end
                    << ") -> \"" << EscapeDiagnosticText(edit.replacement)
                    << "\"\n";
            }
        }
        return std::move(out).str();
    }

    [[nodiscard]] inline DiagnosticSink MakeTextDiagnosticSink(
        std::ostream& stream
    )
    {
        // The stream must outlive the broker. osyncstream makes complete events
        // atomic relative to other osyncstream writers to the same streambuf.
        return [&stream](DiagnosticEvent const& event)
        {
            std::osyncstream out(stream);
            out << RenderDiagnosticText(event);
            out.emit();
            return out.good();
        };
    }

    struct DiagnosticBrokerOptions
    {
        // Queue count excludes the currently dispatched event. Zero is invalid.
        // The byte estimate is a payload budget, not an exact allocator bound.
        std::size_t                 queue_capacity      = 4096;
        std::size_t                 max_request_bytes   = 1024 * 1024;
        std::size_t                 max_queue_bytes     = 32 * 1024 * 1024;
        std::size_t                 max_related         = 256;
        std::size_t                 max_trace           = 256;
        std::size_t                 max_fix_groups      = 64;
        std::size_t                 max_edits_per_group = 128;
        std::size_t                 max_tags            = 16;
        DiagnosticPolicy            policy;
        std::vector<DiagnosticSink> sinks;
    };

    struct DiagnosticBrokerStatistics
    {
        std::uint64_t accepted      = 0;
        std::uint64_t emitted       = 0;
        std::uint64_t suppressed    = 0;
        std::uint64_t rejected      = 0;
        std::uint64_t failed        = 0;
        std::uint64_t warnings      = 0;
        std::uint64_t errors        = 0;
        std::uint64_t fatals        = 0;
        std::size_t   pending       = 0;
        std::size_t   pending_bytes = 0;
        bool          accepting     = false;
    };

    class DiagnosticMessageBroker final
    {
        struct Work
        {
            std::optional<DiagnosticsEngineRequest> request;
            std::promise<bool>                      completion;
            std::size_t                             bytes    = 0;
            std::uint64_t                           sequence = 0;
            // A work item without request is a FIFO flush barrier.
        };

        struct State
        {
            explicit State(DiagnosticBrokerOptions opts)
                : options(std::move(opts))
            {}

            DiagnosticBrokerOptions const options;
            std::mutex                    mutex;
            std::condition_variable       cv;
            std::deque<Work>              queue;
            std::size_t                   queued_bytes  = 0;
            std::uint64_t                 next_sequence = 1;
            std::thread::id               worker_id;
            bool                          accepting             = true;
            bool                          had_transport_failure = false;
            std::atomic<std::uint64_t> accepted{0}, emitted{0}, suppressed{0};
            std::atomic<std::uint64_t> rejected{0}, failed{0};
            std::atomic<std::uint64_t> warnings{0}, errors{0}, fatals{0};
        };

        std::shared_ptr<State> state_;
        std::thread            worker_;

        static std::future<bool> Ready(bool value)
        {
            std::promise<bool> p;
            auto               f = p.get_future();
            p.set_value(value);
            return f;
        }

        // Checked sum; counts metadata as well as string payload to prevent an
        // adversarial request with many tiny fields from bypassing the budget.
        static std::optional<std::size_t> RequestBytes(
            DiagnosticsEngineRequest const& r,
            DiagnosticBrokerOptions const&  o
        )
        {
            if (r.related.size() > o.max_related || r.trace.size() > o.max_trace
                || r.fixes.size() > o.max_fix_groups
                || r.tags.size() > o.max_tags || r.arguments.size() > 10)
            {
                return std::nullopt;
            }
            std::size_t size = 0;
            auto        add  = [&](std::size_t n)
            {
                if (n > o.max_request_bytes - size)
                {
                    return false;
                }
                size += n;
                return true;
            };
            auto str = [&](std::string const& s)
            {
                return add(s.size());
            };
            auto strings = [&](std::vector<std::string> const& ss)
            {
                if (ss.size() > 10)
                {
                    return false;
                }
                for (auto const& s : ss)
                {
                    if (!add(sizeof(s)) || !str(s))
                    {
                        return false;
                    }
                }
                return true;
            };
            if (!add(sizeof(r)) || !str(r.context) || !str(r.filename)
                || !str(r.note) || !str(r.suggestion)
                || !str(r.primary_range.filename) || !strings(r.arguments))
            {
                return std::nullopt;
            }
            for (auto const& a : r.related)
            {
                if (!add(sizeof(a)) || !str(a.range.filename) || !str(a.message)
                    || !strings(a.arguments))
                {
                    return std::nullopt;
                }
            }
            for (auto const& a : r.trace)
            {
                if (!add(sizeof(a)) || !str(a.range.filename)
                    || !str(a.description))
                {
                    return std::nullopt;
                }
            }
            for (auto const& group : r.fixes)
            {
                if (!add(sizeof(group)) || !str(group.title)
                    || group.edits.size() > o.max_edits_per_group)
                {
                    return std::nullopt;
                }
                for (auto const& a : group.edits)
                {
                    if (!add(sizeof(a)) || !str(a.range.filename)
                        || !str(a.replacement))
                    {
                        return std::nullopt;
                    }
                }
            }
            for (auto tag : r.tags)
            {
                if (!add(sizeof(tag)))
                {
                    return std::nullopt;
                }
            }
            return size;
        }

        static void Normalize(DiagnosticsEngineRequest& req)
        {
            auto& range = req.primary_range;
            if (range.filename.empty())
            {
                range.filename = req.filename;
            }
            if (req.filename.empty())
            {
                req.filename = range.filename;
            }
            if (!range.HasOffsets() && req.position != kUnknownPosition)
            {
                range.begin = range.end = req.position;
            }
            if (range.HasOffsets())
            {
                req.position = range.begin;
            }
        }

        static bool Dispatch(State& state, Work& work)
        {
            auto& req      = *work.request;
            auto  severity = state.options.policy.Resolve(req.msg);
            if (!severity)
            {
                state.suppressed.fetch_add(1, std::memory_order_relaxed);
                return true;
            }
            auto message = FormatDiagnosticMessage(
                req.msg.e_code,
                req.msg.lang_id,
                req.arguments
            );
            if (!message)
            {
                return false;
            }
            auto const      code = req.msg.e_code;
            DiagnosticEvent event{
                work.sequence,
                *severity,
                std::move(req),
                StableDiagnosticId(code),
                std::move(*message),
                std::chrono::system_clock::now()
            };
            // Counts are logical emissions, even if an external sink fails.
            state.emitted.fetch_add(1, std::memory_order_relaxed);
            if (*severity == Severity::Warning)
            {
                state.warnings.fetch_add(1, std::memory_order_relaxed);
            }
            if (IsError(*severity))
            {
                state.errors.fetch_add(1, std::memory_order_relaxed);
            }
            if (*severity == Severity::Fatal)
            {
                state.fatals.fetch_add(1, std::memory_order_relaxed);
            }
            bool success = true;
            for (auto const& sink : state.options.sinks)
            {
                try
                {
                    if (!sink || !sink(event))
                    {
                        success = false;
                    }
                }
                catch (...)
                {
                    success = false;
                }
            }
            return success;
        }

        static void Run(std::shared_ptr<State> state) noexcept
        {
            {
                std::lock_guard lock(state->mutex);
                state->worker_id = std::this_thread::get_id();
            }
            for (;;)
            {
                std::optional<Work> work;
                {
                    std::unique_lock lock(state->mutex);
                    state->cv.wait(
                        lock,
                        [&]
                        {
                            return !state->accepting || !state->queue.empty();
                        }
                    );
                    if (state->queue.empty())
                    {
                        break;
                    }
                    work.emplace(std::move(state->queue.front()));
                    state->queue.pop_front();
                    state->queued_bytes -= work->bytes;
                }
                bool ok = false;
                if (work->request)
                {
                    try
                    {
                        ok = Dispatch(*state, *work);
                    }
                    catch (...)
                    {
                        ok = false;
                    }
                    if (!ok)
                    {
                        state->failed.fetch_add(1, std::memory_order_relaxed);
                        state->had_transport_failure = true;
                    }
                }
                else
                {
                    // Sticky failure: a successful barrier means every earlier
                    // accepted event was handled; rejected admissions are
                    // separate.
                    ok = !state->had_transport_failure;
                }
                try
                {
                    work->completion.set_value(ok);
                }
                catch (...)
                {}
            }
            {
                std::lock_guard lock(state->mutex);
                state->worker_id = {};
            }
        }

        static DiagnosticBrokerOptions CheckedOptions(DiagnosticBrokerOptions o)
        {
            if (!o.queue_capacity || !o.max_request_bytes || !o.max_queue_bytes)
            {
                throw std::invalid_argument(
                    "Light diagnostic queue limits must be positive"
                );
            }
            if (o.sinks.empty())
            {
                o.sinks.push_back(MakeTextDiagnosticSink(std::cerr));
            }
            for (auto const& sink : o.sinks)
            {
                if (!sink)
                {
                    throw std::invalid_argument(
                        "Light diagnostic sink is empty"
                    );
                }
            }
            return o;
        }

        explicit DiagnosticMessageBroker(DiagnosticBrokerOptions options)
            : state_(
                  std::make_shared<State>(CheckedOptions(std::move(options)))
              )
            , worker_(
                  [state = state_]
                  {
                      Run(std::move(state));
                  }
              )
        {}

        [[nodiscard]] std::future<bool> Reject() const
        {
            state_->rejected.fetch_add(1, std::memory_order_relaxed);
            return Ready(false);
        }

        [[nodiscard]] std::future<bool> Enqueue(
            std::optional<DiagnosticsEngineRequest> request,
            std::size_t                             bytes
        ) const
        {
            Work work;
            work.request = std::move(request);
            work.bytes   = bytes;
            auto f       = work.completion.get_future();
            {
                std::lock_guard lock(state_->mutex);
                // Reentrant submission from a sink is rejected to prevent a
                // sink waiting for its own FIFO queue. No callback under lock.
                if (!state_->accepting
                    || state_->worker_id == std::this_thread::get_id()
                    || state_->queue.size() >= state_->options.queue_capacity
                    || bytes > state_->options.max_queue_bytes
                                   - state_->queued_bytes
                    || (work.request
                        && state_->next_sequence
                               == std::numeric_limits<std::uint64_t>::max()))
                {
                    if (work.request)
                    {
                        state_->rejected.fetch_add(
                            1,
                            std::memory_order_relaxed
                        );
                    }
                    work.completion.set_value(false);
                    return f;
                }
                bool const is_event = work.request.has_value();
                if (is_event)
                {
                    work.sequence = state_->next_sequence;
                }
                state_->queue.push_back(std::move(work));
                state_->queued_bytes += bytes;
                if (is_event)
                {
                    ++state_->next_sequence;
                    state_->accepted.fetch_add(1, std::memory_order_relaxed);
                }
            }
            state_->cv.notify_one();
            return f;
        }

      public:

        DiagnosticMessageBroker(DiagnosticMessageBroker const&) = delete;
        DiagnosticMessageBroker& operator=(DiagnosticMessageBroker const&) =
            delete;
        DiagnosticMessageBroker(DiagnosticMessageBroker&&)            = delete;
        DiagnosticMessageBroker& operator=(DiagnosticMessageBroker&&) = delete;

        ~DiagnosticMessageBroker() noexcept
        {
            Close();
            if (worker_.joinable())
            {
                // The worker owns State independently; destroying an instance
                // from within a sink must not self-join or free its active
                // state.
                if (worker_.get_id() == std::this_thread::get_id())
                {
                    worker_.detach();
                }
                else
                {
                    worker_.join();
                }
            }
        }

        // Prefer one explicitly owned instance per compilation session;
        // Instance is convenient for tools with a process-wide diagnostic
        // stream.
        [[nodiscard]] static std::unique_ptr<DiagnosticMessageBroker> Create(
            DiagnosticBrokerOptions options = {}
        )
        {
            return std::unique_ptr<DiagnosticMessageBroker>(
                new DiagnosticMessageBroker(std::move(options))
            );
        }

        [[nodiscard]] static DiagnosticMessageBroker& Instance()
        {
            static DiagnosticMessageBroker broker(DiagnosticBrokerOptions{});
            return broker;
        }

        // Multi-producer, single-consumer FIFO admission. Queue synchronization
        // is mutex-based (not lock-free); sinks are serialized on one worker.
        // True = emitted to all sinks or intentionally suppressed by policy.
        // False = invalid request, queue full, closed, reentrant, or sink
        // failure. Allocation/system errors during submission may throw. No
        // accepted event is dropped silently. A false return must be handled by
        // callers.
        [[nodiscard]] std::future<bool> Delivery(
            DiagnosticsEngineRequest&& req
        ) const
        {
            // Bound inputs before the quadratic fix-overlap validation.
            auto const before = RequestBytes(req, state_->options);
            if (!before || !ValidateRequest(req))
            {
                return Reject();
            }
            Normalize(req);
            auto const bytes = RequestBytes(req, state_->options);
            if (!bytes)
            {
                return Reject();
            }
            return Enqueue(
                std::optional<DiagnosticsEngineRequest>{std::move(req)},
                *bytes
            );
        }

        // Barrier: reports whether all events admitted before it were handled
        // successfully. May be rejected when the queue is full or closed.
        [[nodiscard]] std::future<bool> Flush() const
        {
            return Enqueue(std::nullopt, 0);
        }

        // Close admission, wake the consumer, drain accepted items. Does not
        // block on user-provided sinks. Destructor waits for the drain; do not
        // provide a sink that can block forever. Caller must stop all producers
        // before destroying the broker, just like any other shared C++ object.
        void Close() const noexcept
        {
            {
                std::lock_guard lock(state_->mutex);
                state_->accepting = false;
            }
            state_->cv.notify_all();
        }

        // Relaxed counters are observational, not a transactional snapshot.
        [[nodiscard]] DiagnosticBrokerStatistics Statistics() const
        {
            DiagnosticBrokerStatistics result;
            result.accepted = state_->accepted.load(std::memory_order_relaxed);
            result.emitted  = state_->emitted.load(std::memory_order_relaxed);
            result.suppressed =
                state_->suppressed.load(std::memory_order_relaxed);
            result.rejected = state_->rejected.load(std::memory_order_relaxed);
            result.failed   = state_->failed.load(std::memory_order_relaxed);
            result.warnings = state_->warnings.load(std::memory_order_relaxed);
            result.errors   = state_->errors.load(std::memory_order_relaxed);
            result.fatals   = state_->fatals.load(std::memory_order_relaxed);
            {
                std::lock_guard lock(state_->mutex);
                result.pending       = state_->queue.size();
                result.pending_bytes = state_->queued_bytes;
                result.accepting     = state_->accepting;
            }
            return result;
        }
    };

}  // namespace light::diagnostics
