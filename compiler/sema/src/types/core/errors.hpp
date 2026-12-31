#pragma once

#include <string_view>

namespace mosaic::sema {

namespace type_error {

inline constexpr std::string_view mismatch = "E-TYPE-MISMATCH";
inline constexpr std::string_view literal_range = "E-TYPE-LITERAL-RANGE";
inline constexpr std::string_view unknown_field = "E-TYPE-UNKNOWN-FIELD";
inline constexpr std::string_view unknown_method = "E-TYPE-UNKNOWN-METHOD";
inline constexpr std::string_view missing_field = "E-TYPE-MISSING-FIELD";
inline constexpr std::string_view duplicate_field = "E-TYPE-DUPLICATE-FIELD";
inline constexpr std::string_view arity = "E-TYPE-ARITY";
inline constexpr std::string_view generic_arity = "E-TYPE-GENERIC-ARITY";
inline constexpr std::string_view mutability = "E-TYPE-MUTABILITY";
inline constexpr std::string_view assign_target = "E-TYPE-ASSIGN-TARGET";
inline constexpr std::string_view nonexhaustive = "E-TYPE-NONEXHAUSTIVE";
inline constexpr std::string_view try_error = "E-TYPE-TRY-ERROR";
inline constexpr std::string_view unsafe = "E-TYPE-UNSAFE";
inline constexpr std::string_view interface_missing = "E-TYPE-INTERFACE-MISSING";
inline constexpr std::string_view interface_mismatch = "E-TYPE-INTERFACE-MISMATCH";
inline constexpr std::string_view bound = "E-TYPE-BOUND";
inline constexpr std::string_view index_range = "E-TYPE-INDEX-RANGE";
inline constexpr std::string_view index = "E-TYPE-INDEX";
inline constexpr std::string_view binary_op = "E-TYPE-BINARY-OP";
inline constexpr std::string_view unary_op = "E-TYPE-UNARY-OP";
inline constexpr std::string_view cast = "E-TYPE-CAST";
inline constexpr std::string_view format = "E-FFI-FORMAT";
inline constexpr std::string_view not_callable = "E-TYPE-NOT-CALLABLE";
inline constexpr std::string_view infer = "E-TYPE-INFER";
inline constexpr std::string_view block_param = "E-TYPE-BLOCK-PARAM";
inline constexpr std::string_view jump = "E-TYPE-JUMP";
inline constexpr std::string_view not_iterable = "E-TYPE-NOT-ITERABLE";
inline constexpr std::string_view pattern = "E-TYPE-PATTERN";
inline constexpr std::string_view array_length = "E-TYPE-ARRAY-LENGTH";
inline constexpr std::string_view default_arg = "E-TYPE-DEFAULT";
inline constexpr std::string_view format_string = "E-FMT-FORMAT";
inline constexpr std::string_view static_call = "E-TYPE-STATIC-CALL";
inline constexpr std::string_view private_member = "E-TYPE-PRIVATE";
inline constexpr std::string_view depth = "E-TYPE-DEPTH";
inline constexpr std::string_view copy = "E-TYPE-COPY";
inline constexpr std::string_view export_abi = "E-TYPE-EXPORT";
inline constexpr std::string_view repr = "E-TYPE-REPR";
inline constexpr std::string_view attribute = "E-TYPE-ATTR";
inline constexpr std::string_view checkfree = "E-CHECKFREE";
inline constexpr std::string_view bitfield = "E-BITFIELD";
inline constexpr std::string_view state = "E-STATE";
inline constexpr std::string_view linear = "E-TYPE-LINEAR";
inline constexpr std::string_view not_detached = "E-TYPE-NOT-DETACHED";
inline constexpr std::string_view ambiguous_borrow = "E-TYPE-AMBIGUOUS-BORROW";
inline constexpr std::string_view arena = "E-TYPE-ARENA";
inline constexpr std::string_view unused_result = "W-TYPE-UNUSED-RESULT";
inline constexpr std::string_view unused_value = "W-TYPE-MUST-USE";
inline constexpr std::string_view deprecated = "W-TYPE-DEPRECATED";
inline constexpr std::string_view unreachable_arm = "W-TYPE-UNREACHABLE-ARM";

}

}
