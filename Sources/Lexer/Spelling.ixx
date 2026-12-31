/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Lexer.Types;

export namespace luna::lex
{
    constexpr char words[] = "!!=%%=%>&&&&=()**=++++=,----=->->*..*...//=::::>:];<<%<:<<<<=<=<=>====>>>=>>>>=?[[:]^^=^^__asm__asm__`alignasalignofandand_eqasmautobitandbitorboolbreakcasecatchcharchar16_tchar32_tchar8_tclassco_awaitco_returnco_yieldcomplconceptconstconst_castconstevalconstexprconstinitcontinuecontract_assertdecltypedefaultdeletedodoubledynamic_castelseenumexplicitexportexternfalsefinalfloatforfriendgotoifimportinlineintlongmatchmodulemutablenamespacenewnoexceptnotnot_eqnullptroperatororor_eqoverridepostpreprivateprotectedpublicregisterreinterpret_castrequiresreturnshortsignedsizeofstaticstatic_assertstatic_caststructswitchtemplatethisthread_localthrowtruetrytypedeftypeidtypenameunionunsignedusingvirtualvoidvolatilewchar_twhilexorxor_eq{||=||}~";
    constexpr unsigned words_offset[] = {
        0, 1, 3, 4, 6, 8, 9, 11, 13, 14, 15, 16,
        18, 19, 21, 23, 24, 25, 27, 29, 31, 34, 35, 37,
        40, 41, 43, 44, 46, 48, 50, 51, 52, 54, 56, 58,
        61, 63, 66, 67, 69, 71, 72, 74, 76, 79, 80, 81,
        83, 84, 85, 87, 89, 94, 101, 102, 109, 116, 119, 125,
        128, 132, 138, 143, 147, 152, 156, 161, 165, 173, 181, 188,
        193, 201, 210, 218, 223, 230, 235, 245, 254, 263, 272, 280,
        295, 303, 310, 316, 318, 324, 336, 340, 344, 352, 358, 364,
        369, 374, 379, 382, 388, 392, 394, 400, 406, 409, 413, 418,
        424, 431, 440, 443, 451, 454, 460, 467, 475, 477, 482, 490,
        494, 497, 504, 513, 519, 527, 543, 551, 557, 562, 568, 574,
        580, 593, 604, 610, 616, 624, 628, 640, 645, 649, 652, 659,
        665, 673, 678, 686, 691, 698, 702, 710, 717, 722, 725, 731,
        732, 733, 735, 737, 738, 739,
    };

    constexpr unsigned kinds[] = {
        1154, 1185, 1092, 1221, 1025, 1120, 1152, 1222, 1028, 1029, 1090, 1219,
        1088, 1093, 1217, 1033, 1089, 1094, 1218, 1248, 1250, 1034, 1249, 1035,
        1091, 1220, 1031, 1032, 1027, 1282, 1030, 1186, 1024, 1026, 1124, 1225,
        1188, 1190, 1216, 1184, 32769, 1187, 1189, 1125, 1226, 1036, 1026, 1281,
        1027, 1122, 1224, 1280, 514, 514, 32771, 512, 513, 1152, 1222, 514,
        515, 1120, 1121, 516, 517, 518, 519, 520, 522, 523, 521, 524,
        533, 534, 535, 1123, 525, 526, 527, 528, 529, 530, 532, 531,
        536, 537, 538, 539, 540, 541, 542, 543, 544, 545, 546, 547,
        768, 548, 549, 550, 551, 552, 770, 553, 554, 555, 32768, 771,
        556, 557, 558, 559, 1154, 1185, 560, 561, 1153, 1223, 769, 773,
        772, 562, 563, 564, 565, 566, 567, 568, 569, 570, 571, 572,
        573, 574, 575, 576, 577, 578, 579, 580, 581, 582, 583, 584,
        585, 586, 587, 588, 589, 590, 591, 592, 593, 1122, 1224, 1024,
        1121, 1223, 1153, 1025, 1123,
    };

    constexpr unsigned ids[] = {
        0, 1, 2, 3, 4, 5, 16, 256, 257, 258, 259, 288,
        289, 320, 321, 322, 323, 324, 352, 353, 354, 355, 356, 357,
        358, 359, 360, 361, 384, 385, 386, 387, 512, 513, 514, 515,
        516, 517, 518, 519, 520, 521, 522, 523, 524, 525, 526, 527,
        528, 529, 530, 531, 532, 533, 534, 535, 536, 537, 538, 539,
        540, 541, 542, 543, 544, 545, 546, 547, 548, 549, 550, 551,
        552, 553, 554, 555, 556, 557, 558, 559, 560, 561, 562, 563,
        564, 565, 566, 567, 568, 569, 570, 571, 572, 573, 574, 575,
        576, 577, 578, 579, 580, 581, 582, 583, 584, 585, 586, 587,
        588, 589, 590, 591, 592, 593, 768, 769, 770, 771, 772, 773,
        1024, 1025, 1026, 1027, 1028, 1029, 1030, 1031, 1032, 1033, 1034, 1035,
        1036, 1088, 1089, 1090, 1091, 1092, 1093, 1094, 1120, 1121, 1122, 1123,
        1124, 1125, 1152, 1153, 1154, 1184, 1185, 1186, 1187, 1188, 1189, 1190,
        1216, 1217, 1218, 1219, 1220, 1221, 1222, 1223, 1224, 1225, 1226, 1248,
        1249, 1250, 1280, 1281, 1282, 1536, 32768, 32769, 32770, 32771, 32800, 32801,
        32802, 32803, 32804, 32805,
    };

    constexpr char names[] = "InvalidEndOfFileWhitespaceNewLineLineCommentBlockCommentIdentifierIntegerLiteralDecimalIntegerLiteralBinaryIntegerLiteralOctalIntegerLiteralHexadecimalFloatingLiteralDecimalFloatingLiteralHexadecimalCharacterLiteralCharacterLiteralUtf8CharacterLiteralUtf16CharacterLiteralUtf32CharacterLiteralWideStringLiteralStringLiteralUtf8StringLiteralUtf16StringLiteralUtf32StringLiteralWideRawStringLiteralRawStringLiteralUtf8RawStringLiteralUtf16RawStringLiteralUtf32RawStringLiteralWideUserDefinedIntegerLiteralUserDefinedFloatingLiteralUserDefinedCharacterLiteralUserDefinedStringLiteralKwAlignasKwAlignofKwAsmKwAutoKwBoolKwBreakKwCaseKwCatchKwCharKwChar8TKwChar16TKwChar32TKwClassKwConceptKwConstKwConstCastKwConstevalKwConstexprKwConstinitKwContractAssertKwContinueKwCoAwaitKwCoReturnKwCoYieldKwDecltypeKwDefaultKwDeleteKwDoKwDoubleKwDynamicCastKwElseKwEnumKwExplicitKwExportKwExternKwFalseKwFloatKwForKwFriendKwGotoKwIfKwInlineKwIntKwLongKwMutableKwNamespaceKwNewKwNoexceptKwNullptrKwOperatorKwPrivateKwProtectedKwPublicKwRegisterKwReinterpretCastKwRequiresKwReturnKwShortKwSignedKwSizeofKwStaticKwStaticAssertKwStaticCastKwStructKwSwitchKwTemplateKwThisKwThreadLocalKwThrowKwTrueKwTryKwTypedefKwTypeidKwTypenameKwUnionKwUnsignedKwUsingKwVirtualKwVoidKwVolatileKwWcharTKwWhileContextualFinalContextualOverrideContextualImportContextualModuleContextualPreContextualPostLeftBraceRightBraceLeftBracketRightBracketLeftParenRightParenSemicolonColonScopeResolutionCommaDotEllipsisQuestionPlusMinusStarSlashPercentIncrementDecrementBitwiseAndBitwiseOrBitwiseXorBitwiseNotShiftLeftShiftRightLogicalAndLogicalOrLogicalNotEqualNotEqualLessGreaterLessEqualGreaterEqualSpaceshipAssignPlusAssignMinusAssignStarAssignSlashAssignPercentAssignBitwiseAndAssignBitwiseOrAssignBitwiseXorAssignShiftLeftAssignShiftRightAssignArrowDotStarArrowStarReflectSpliceBeginSpliceEndIntegerLiteralOctalExplicitExperimentalContextualMatchExperimentalFatArrowExperimentalUnicodeOperatorExperimentalBacktickExperimentalTemplateStringBeginExperimentalTemplateStringEndExperimentalTemplateStringInterpolationBeginExperimentalTemplateStringInterpolationEndExperimentalTemplateStringExpressionBeginExperimentalTemplateStringExpressionEnd";
    constexpr unsigned names_offset[] = {
        0, 7, 16, 26, 33, 44, 56, 66, 87, 107, 126, 151,
        173, 199, 215, 235, 256, 277, 297, 310, 327, 345, 363, 380,
        396, 416, 437, 458, 478, 503, 529, 556, 580, 589, 598, 603,
        609, 615, 622, 628, 635, 641, 649, 658, 667, 674, 683, 690,
        701, 712, 723, 734, 750, 760, 769, 779, 788, 798, 807, 815,
        819, 827, 840, 846, 852, 862, 870, 878, 885, 892, 897, 905,
        911, 915, 923, 928, 934, 943, 954, 959, 969, 978, 988, 997,
        1008, 1016, 1026, 1043, 1053, 1061, 1068, 1076, 1084, 1092, 1106, 1118,
        1126, 1134, 1144, 1150, 1163, 1170, 1176, 1181, 1190, 1198, 1208, 1215,
        1225, 1232, 1241, 1247, 1257, 1265, 1272, 1287, 1305, 1321, 1337, 1350,
        1364, 1373, 1383, 1394, 1406, 1415, 1425, 1434, 1439, 1454, 1459, 1462,
        1470, 1478, 1482, 1487, 1491, 1496, 1503, 1512, 1521, 1531, 1540, 1550,
        1560, 1569, 1579, 1589, 1598, 1608, 1613, 1621, 1625, 1632, 1641, 1653,
        1662, 1668, 1678, 1689, 1699, 1710, 1723, 1739, 1754, 1770, 1785, 1801,
        1806, 1813, 1822, 1829, 1840, 1849, 1876, 1903, 1923, 1950, 1970, 2001,
        2030, 2074, 2116, 2157, 2196,
    };

    constexpr char canonical[] = "alignasalignofasmautoboolbreakcasecatchcharchar8_tchar16_tchar32_tclassconceptconstconst_castconstevalconstexprconstinitcontract_assertcontinueco_awaitco_returnco_yielddecltypedefaultdeletedodoubledynamic_castelseenumexplicitexportexternfalsefloatforfriendgotoifinlineintlongmutablenamespacenewnoexceptnullptroperatorprivateprotectedpublicregisterreinterpret_castrequiresreturnshortsignedsizeofstaticstatic_assertstatic_caststructswitchtemplatethisthread_localthrowtruetrytypedeftypeidtypenameunionunsignedusingvirtualvoidvolatilewchar_twhilefinaloverrideimportmoduleprepost{}[]();:::,....?+-*/%++--&|^~<<>>&&||!==!=<><=>=<=>=+=-=*=/=%=&=|=^=<<=>>=->.*->*^^[::]match=>`";
    constexpr unsigned canonical_offset[] = {
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 7, 14, 17,
        21, 25, 30, 34, 39, 43, 50, 58, 66, 71, 78, 83,
        93, 102, 111, 120, 135, 143, 151, 160, 168, 176, 183, 189,
        191, 197, 209, 213, 217, 225, 231, 237, 242, 247, 250, 256,
        260, 262, 268, 271, 275, 282, 291, 294, 302, 309, 317, 324,
        333, 339, 347, 363, 371, 377, 382, 388, 394, 400, 413, 424,
        430, 436, 444, 448, 460, 465, 469, 472, 479, 485, 493, 498,
        506, 511, 518, 522, 530, 537, 542, 547, 555, 561, 567, 570,
        574, 575, 576, 577, 578, 579, 580, 581, 582, 584, 585, 586,
        589, 590, 591, 592, 593, 594, 595, 597, 599, 600, 601, 602,
        603, 605, 607, 609, 611, 612, 614, 616, 617, 618, 620, 622,
        625, 626, 628, 630, 632, 634, 636, 638, 640, 642, 645, 648,
        650, 652, 655, 657, 659, 661, 661, 666, 668, 668, 669, 669,
        669, 669, 669, 669, 669,
    };

}
