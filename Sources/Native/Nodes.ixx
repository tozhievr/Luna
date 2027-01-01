/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Packs;

export namespace luna::native
{
    constexpr Id ImmediateNode = 1024;
    constexpr Id VariableNode = 1025;
    constexpr Id StringNode = 1026;
    constexpr Id AddressNode = 1027;
    constexpr Id IndirectNode = 1028;
    constexpr Id MemberNode = 1029;
    constexpr Id ConvertNode = 1030;
    constexpr Id NegateNode = 1031;
    constexpr Id NotNode = 1032;
    constexpr Id InvertNode = 1033;
    constexpr Id PrefixNode = 1034;
    constexpr Id PostfixNode = 1035;
    constexpr Id CallNode = 1036;
    constexpr Id ListNode = 1037;
    constexpr Id TemporaryNode = 1038;
    constexpr Id TrapNode = 1039;
    constexpr Id SequenceNode = 1040;
    constexpr Id ReinterpretNode = 1041;
    constexpr Id FunctionNode = 1042;
    constexpr Id PauseNode = 1043;
    constexpr Id DestroyNode = 1044;
    constexpr Id PlacementNode = 1045;
    constexpr Id ResumeNode = 1046;
    constexpr Id DoneNode = 1047;
    constexpr Id DeleteFrameNode = 1048;
    constexpr Id CopyNode = 1049;
    constexpr Id FillNode = 1050;
    constexpr Id AllocationNode = 1051;
    constexpr Id DeallocationNode = 1052;
    constexpr Id AwaitNode = 1053;
    constexpr Id NoopNode = 1054;
    constexpr Id MoveBytesNode = 1055;
    constexpr Id AdjustNode = 1056;
    constexpr Id DesignatedNode = 1057;
    constexpr Id SquareRootNode = 1058;
    constexpr Id ClockNode = 1059;
    constexpr Id FrameNode = 1060;
    constexpr Id CompareArrayNode = 1061;
    constexpr Id CpuIdEaxNode = 1062;
    constexpr Id CpuIdEcxNode = 1063;
    constexpr Id ReadPkruNode = 1064;
    constexpr Id WritePkruNode = 1065;
    constexpr Id LoadGsNode = 1066;
    constexpr Id HostCallNode = 1067;
    constexpr Id DynamicCastNode = 1068;
    constexpr Id BoundMethodNode = 1069;
    constexpr Id StaticObjectNode = 1070;
    constexpr Id CpuIdEbxNode = 1071;
    constexpr Id XgetbvNode = 1072;
    constexpr Id BitCastNode = 1073;
    constexpr Id FmaNode = 1074;
    constexpr Id RoundNode = 1075;
    constexpr Id RoundingNode = 1076;
    constexpr Id FindByteNode = 1077;
    constexpr Id CompareBytesNode = 1078;

    auto ObjectQualifiers(Workspace& w, Id value) noexcept -> Id;

    auto PointedQualifiers(Workspace& w, Id value) noexcept -> Id
    {
        const auto& node = w.Tree[value];
        if (w.Shapes[node.TypeId].Kind == ArrayType)
        {
            if (node.Op == StringNode) return 1;
            return ObjectQualifiers(w, value) | w.Shapes[w.Shapes[node.TypeId].Base].Cv;
        }
        if (w.Shapes[node.TypeId].Kind != PointerType) return 0;
        Id cv = w.Shapes[w.Shapes[node.TypeId].Base].Cv;
        if (node.Op == VariableNode) cv |= w.Names[node.Left].PointedCv;
        if (node.Op == MemberNode) cv |= w.Names[node.Right].PointedCv;
        if (node.Op == AddressNode) cv |= ObjectQualifiers(w, node.Left);
        if (node.Op == '+' || node.Op == '-')
        {
            Id pointer = w.Shapes[w.Tree[node.Left].TypeId].Kind == PointerType ||
                w.Shapes[w.Tree[node.Left].TypeId].Kind == ArrayType ? node.Left : node.Right;
            if (w.Shapes[w.Tree[pointer].TypeId].Kind == ArrayType)
                cv |= ObjectQualifiers(w, pointer);
            else cv |= PointedQualifiers(w, pointer);
        }
        if (node.Op == IndirectNode && w.Tree[node.Left].Op == '+')
        {
            const auto& array = w.Tree[w.Tree[node.Left].Left];
            if (w.Shapes[array.TypeId].Kind == ArrayType)
            {
                if (array.Op == VariableNode) cv |= w.Names[array.Left].PointedCv;
                if (array.Op == MemberNode) cv |= w.Names[array.Right].PointedCv;
            }
        }
        return cv;
    }

    // Adding cv at a deeper level is safe only if every intervening
    // pointer is const. Otherwise *target could store a const object
    // through an unqualified pointer in the original object.
    auto PointerQualification(Workspace& w, Id type, Id cv, Id value) noexcept -> bool
    {
        Id source = Decay(w, w.Tree[value].TypeId);
        Id original = PointedQualifiers(w, value);
        bool writable = false;
        while (w.Shapes[type].Kind == PointerType && w.Shapes[source].Kind == PointerType)
        {
            type = w.Shapes[type].Base;
            source = w.Shapes[source].Base;
            cv |= w.Shapes[type].Cv;
            original |= w.Shapes[source].Cv;
            if ((original & ~cv) || (writable && original != cv)) return false;
            if (!(cv & 1)) writable = true;
            original = 0;
            cv = 0;
        }
        return true;
    }

    auto ObjectQualifiers(Workspace& w, Id value) noexcept -> Id
    {
        const auto& node = w.Tree[value];
        Id cv = w.Shapes[Plain(w, node.TypeId)].Cv;
        if (node.Op == StringNode) cv |= 1;
        if (node.Op == VariableNode)
        {
            const auto& object = w.Names[node.Left];
            cv |= object.ObjectCv;
            if (w.Predicate && object.Kind == Local && w.Shapes[object.TypeId].Kind != ReferenceType)
                cv |= 1;
        }
        if (node.Op == IndirectNode) cv |= PointedQualifiers(w, node.Left);
        if (node.Op == MemberNode)
        {
            const auto& field = w.Names[node.Right];
            cv |= field.ObjectCv;
            if (!(field.Flags & MutableMember) && w.Shapes[field.TypeId].Kind != ReferenceType)
                cv |= PointedQualifiers(w, node.Left);
        }
        return cv;
    }
}
