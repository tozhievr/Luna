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

    auto PointedQualifiers(Workspace& w, Id value) noexcept -> Id
    {
        const auto& node = w.Tree[value];
        if (w.Shapes[node.TypeId].Kind != PointerType) return 0;
        Id cv = w.Shapes[w.Shapes[node.TypeId].Base].Cv;
        if (node.Op == VariableNode) cv |= w.Names[node.Left].PointedCv;
        if (node.Op == AddressNode && w.Tree[node.Left].Op == VariableNode)
            cv |= w.Names[w.Tree[node.Left].Left].ObjectCv;
        return cv;
    }

    auto ObjectQualifiers(Workspace& w, Id value) noexcept -> Id
    {
        const auto& node = w.Tree[value];
        Id cv = w.Shapes[Plain(w, node.TypeId)].Cv;
        if (node.Op == VariableNode) cv |= w.Names[node.Left].ObjectCv;
        if (node.Op == IndirectNode) cv |= PointedQualifiers(w, node.Left);
        if (node.Op == MemberNode)
        {
            const auto& field = w.Names[node.Right];
            cv |= field.ObjectCv;
            if (!(field.Flags & MutableMember)) cv |= PointedQualifiers(w, node.Left);
        }
        return cv;
    }
}
