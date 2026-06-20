#include <gtest/gtest.h>

#include <array>
#include <vector>

#include "types/core/table.hpp"
#include "types/lower/finalize.hpp"
#include "types/lower/infer.hpp"
#include "types/lower/subst.hpp"

namespace mosaic::sema {

namespace {

constexpr TypeRef i32 = TypeTable::primitive(TypeKind::I32);
constexpr TypeRef u8 = TypeTable::primitive(TypeKind::U8);
constexpr TypeRef f64 = TypeTable::primitive(TypeKind::F64);
constexpr TypeRef error = TypeTable::primitive(TypeKind::Error);

}

TEST(TypeTable, PrimitivesHaveFixedIds) {
    const TypeTable table;

    EXPECT_EQ(table.kind(i32), TypeKind::I32);
    EXPECT_EQ(table.kind(error), TypeKind::Error);
    EXPECT_NE(TypeTable::primitive(TypeKind::CInt), i32);
}

TEST(TypeTable, ReferencesAreHashConsed) {
    TypeTable table;

    EXPECT_EQ(table.ref(i32, false), table.ref(i32, false));
    EXPECT_NE(table.ref(i32, false), table.ref(i32, true));
    EXPECT_NE(table.ref(i32, false), table.ref(u8, false));
    EXPECT_EQ(table.raw(i32), table.raw(i32));
    EXPECT_NE(table.slice(i32, false), table.slice(i32, true));
}

TEST(TypeTable, ArraysCompareByLength) {
    TypeTable table;

    EXPECT_EQ(table.array(i32, 4), table.array(i32, 4));
    EXPECT_NE(table.array(i32, 4), table.array(i32, 5));
    EXPECT_EQ(table.array_length(table.array(i32, 0x1'0000'0002ULL)), 0x1'0000'0002ULL);
}

TEST(TypeTable, AggregatesCompareByContents) {
    TypeTable table;
    const std::array first = {i32, u8};
    const std::array second = {i32, u8};
    const std::array other = {u8, i32};

    EXPECT_EQ(table.adt(DefId{3}, first), table.adt(DefId{3}, second));
    EXPECT_NE(table.adt(DefId{3}, first), table.adt(DefId{3}, other));
    EXPECT_NE(table.adt(DefId{3}, first), table.adt(DefId{4}, first));
    EXPECT_EQ(table.fn(first, f64), table.fn(second, f64));
    EXPECT_NE(table.fn(first, f64), table.fn(first, i32));
}

TEST(TypeTable, ManyTypesSurviveGrowth) {
    TypeTable table;
    std::vector<TypeRef> made;
    made.reserve(5000);

    for (std::uint32_t i = 0; i < 5000; ++i) {
        made.push_back(table.array(i32, i));
    }
    for (std::uint32_t i = 0; i < 5000; ++i) {
        EXPECT_EQ(table.array(i32, i), made[i]);
    }
}

TEST(TypeTable, OverlayReusesBaseAndKeepsLocalsLocal) {
    TypeTable base;
    const TypeRef shared = base.ref(i32, false);
    const std::size_t before = base.size();
    TypeTable overlay = TypeTable::overlay(base);

    EXPECT_EQ(overlay.ref(i32, false), shared);
    EXPECT_EQ(base.size(), before);

    const TypeRef local = overlay.ref(u8, true);
    EXPECT_TRUE(overlay.is_local(local));
    EXPECT_EQ(overlay.kind(local), TypeKind::RefMut);
    EXPECT_EQ(overlay.ref(u8, true), local);
    EXPECT_EQ(base.size(), before);
}

TEST(TypeTable, OverlayAggregatesReadBaseArguments) {
    TypeTable base;
    const std::array args = {i32, u8};
    const TypeRef shared = base.adt(DefId{1}, args);
    TypeTable overlay = TypeTable::overlay(base);

    EXPECT_EQ(overlay.adt(DefId{1}, args), shared);

    const std::array local_args = {shared, u8};
    const TypeRef nested = overlay.adt(DefId{2}, local_args);
    ASSERT_EQ(overlay.args(nested).size(), 2U);
    EXPECT_EQ(overlay.args(nested)[0], shared);
}

TEST(Inference, IntegerVariableBindsOnlyToIntegers) {
    TypeTable table;
    Inference inference(table);

    const TypeRef var = inference.fresh(VarKind::Int);
    EXPECT_FALSE(inference.unify(var, f64));
    EXPECT_TRUE(inference.unify(var, u8));
    EXPECT_EQ(inference.resolve(var), u8);
}

TEST(Inference, FloatVariableBindsOnlyToFloats) {
    TypeTable table;
    Inference inference(table);

    const TypeRef var = inference.fresh(VarKind::Float);
    EXPECT_FALSE(inference.unify(var, i32));
    EXPECT_TRUE(inference.unify(var, f64));
}

TEST(Inference, IntegerAndFloatVariablesDoNotMerge) {
    TypeTable table;
    Inference inference(table);

    EXPECT_FALSE(inference.unify(inference.fresh(VarKind::Int), inference.fresh(VarKind::Float)));
}

TEST(Inference, VariablesMergeAndShareBinding) {
    TypeTable table;
    Inference inference(table);

    const TypeRef first = inference.fresh(VarKind::General);
    const TypeRef second = inference.fresh(VarKind::Int);
    EXPECT_TRUE(inference.unify(first, second));
    EXPECT_TRUE(inference.unify(second, i32));
    EXPECT_EQ(inference.resolve(first), i32);
    EXPECT_FALSE(inference.unify(first, f64));
}

TEST(Inference, OccursCheckRejectsInfiniteTypes) {
    TypeTable table;
    Inference inference(table);

    const TypeRef var = inference.fresh(VarKind::General);
    EXPECT_FALSE(inference.unify(var, table.ref(var, false)));
}

TEST(Inference, UnifiesStructurally) {
    TypeTable table;
    Inference inference(table);

    const TypeRef var = inference.fresh(VarKind::General);
    EXPECT_TRUE(inference.unify(table.slice(var, false), table.slice(u8, false)));
    EXPECT_EQ(inference.resolve(var), u8);
    EXPECT_FALSE(inference.unify(table.ref(i32, false), table.ref(i32, true)));
    EXPECT_FALSE(inference.unify(table.array(i32, 3), table.array(i32, 4)));
}

TEST(Inference, ErrorTypeUnifiesWithEverything) {
    TypeTable table;
    Inference inference(table);

    EXPECT_TRUE(inference.unify(error, i32));
    EXPECT_TRUE(inference.unify(table.ref(i32, false), error));
}

TEST(Inference, DeepChainsDoNotRecurseForever) {
    TypeTable table;
    Inference inference(table);

    TypeRef left = i32;
    TypeRef right = u8;
    for (int i = 0; i < 10'000; ++i) {
        left = table.ref(left, false);
        right = table.ref(right, false);
    }

    EXPECT_TRUE(inference.unify(left, right));
}

TEST(Finalizer, DefaultsLiteralVariablesAndMovesTypesToTheBase) {
    TypeTable base;
    TypeTable local = TypeTable::overlay(base);
    Inference inference(local);

    const TypeRef integer = inference.fresh(VarKind::Int);
    const TypeRef real = inference.fresh(VarKind::Float);
    const TypeRef unknown = inference.fresh(VarKind::General);

    Finalizer finalizer(base, local, inference);
    EXPECT_EQ(finalizer.finalize(integer), i32);
    EXPECT_EQ(finalizer.finalize(real), f64);
    EXPECT_EQ(finalizer.finalize(unknown), error);

    const TypeRef wrapped = local.ref(inference.fresh(VarKind::Int), true);
    const TypeRef done = finalizer.finalize(wrapped);
    EXPECT_EQ(base.kind(done), TypeKind::RefMut);
    EXPECT_EQ(base.inner(done), i32);
}

TEST(Finalizer, FollowsBindings) {
    TypeTable base;
    TypeTable local = TypeTable::overlay(base);
    Inference inference(local);

    const TypeRef var = inference.fresh(VarKind::General);
    const std::array args = {var};
    const TypeRef adt = local.adt(DefId{9}, args);
    ASSERT_TRUE(inference.unify(var, u8));

    Finalizer finalizer(base, local, inference);
    const TypeRef done = finalizer.finalize(adt);

    EXPECT_EQ(base.kind(done), TypeKind::Adt);
    ASSERT_EQ(base.args(done).size(), 1U);
    EXPECT_EQ(base.args(done)[0], u8);
}

TEST(Substitution, ReplacesMatchingParametersOnly) {
    TypeTable table;
    const TypeRef first = table.param(0, 4);
    const TypeRef other_unit = table.param(1, 4);
    const TypeRef outside = table.param(0, 9);

    const std::array replacement = {i32};
    Substitution subst(table);
    subst.add(0, 4, replacement);

    EXPECT_EQ(subst.apply(first), i32);
    EXPECT_EQ(subst.apply(other_unit), other_unit);
    EXPECT_EQ(subst.apply(outside), outside);
    EXPECT_EQ(subst.apply(table.ref(first, true)), table.ref(i32, true));
}

TEST(Substitution, ReplacesSelfInsideAggregates) {
    TypeTable table;
    const TypeRef self = table.self_param(DefId{2});
    const std::array params = {self, i32};
    const TypeRef signature = table.fn(params, self);

    Substitution subst(table);
    subst.bind_self(u8);

    const std::array expected_params = {u8, i32};
    EXPECT_EQ(subst.apply(signature), table.fn(expected_params, u8));
}

}
