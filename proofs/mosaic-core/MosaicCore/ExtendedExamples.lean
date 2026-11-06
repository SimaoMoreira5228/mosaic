import MosaicCore.BorrowExamples
import MosaicCore.Proofs.TryFunc
import MosaicCore.Proofs.WhileRun
import MosaicCore.Proofs.NestedWhile
import MosaicCore.Proofs.ScalarDefer

namespace MosaicCore.ExtendedExamples

open Examples
open BorrowExamples

def tryOk : Func :=
  func [] [(0, .int 5), (1, .int 0), (2, .variant Ty.int Ty.int false (.copy (v 0)))]
    (.tryEnum 2 3 (.assign (v 1) (.copy (v 3))))
    (.copy (v 1))

def tryErrDrops : Func :=
  func [] [(0, .int 5), (1, .alloc (.int 1)),
    (2, .variant Ty.int Ty.int true (.copy (v 0)))]
    (.tryEnum 2 3 .skip)
    (.int 0)

def deferInt : Func :=
  func [] [(0, .int 5)]
    (.deferIn (.assign (v 0) (.int 9)) (.assign (v 0) (.int 7)))
    (.copy (v 0))

def errDeferInt : Func :=
  func [] [(0, .int 5)]
    (.errDeferIn (.assign (v 0) (.int 9)) (.assign (v 0) (.int 7)))
    (.copy (v 0))

def deferTryErrDrops : Func :=
  func [] [(0, .int 5), (1, .alloc (.int 1)),
    (2, .variant Ty.int Ty.int true (.copy (v 0))), (3, .int 0)]
    (.deferIn (.assign (v 0) (.int 9))
      (.seq (.tryEnum 2 4 .skip)
        (.assign (v 2) (.variant Ty.int Ty.int false (.copy (v 0))))))
    (.int 0)

def tryLinear : Func :=
  func [] [(0, .openResource), (1, .int 0),
    (2, .variant Ty.int Ty.int true (.int 1))]
    (.seq (.consume (v 0)) (.tryEnum 2 9 .skip))
    (.int 0)

def tryLinearDrop : Func :=
  func [] [(0, .openResource), (1, .int 0),
    (2, .variant Ty.int Ty.int true (.int 1))]
    (.tryEnum 2 9 (.consume (v 0)))
    (.int 0)

def nestedWhileDefer : Func :=
  func [] [(0, .int 1), (1, .int 1), (2, .int 0), (3, .int 0)]
    (.whileLoop (v 0)
      (.whileLoop (v 1)
        (.errDeferIn (.assign (v 3) (.int 5))
          (.deferIn (.assign (v 2) (.int 9))
            (.seq (.assign (v 0) (.int 0)) (.assign (v 1) (.int 0)))))))
    (.copy (v 2))

def tryErrDropsLinearEnum : Func :=
  func [] [(0, .openResource),
    (1, .variant Ty.lin Ty.int false (.move (v 0))),
    (2, .variant Ty.int Ty.int true (.int 1)), (3, .int 0)]
    (.tryEnum 2 9 (.matchEnum 1 4 (.consume (v 4)) 5 .skip))
    (.int 0)

def matchLinearConsume : Func :=
  func [] [(0, .openResource),
    (1, .variant Ty.lin Ty.int false (.move (v 0))), (2, .int 0)]
    (.matchEnum 1 3 (.consume (v 3)) 4 .skip)
    (.copy (v 2))

def scalarDeferOk : Func :=
  func [] [(0, .int 5), (1, .borrow .shared (v 0)), (2, .int 0)]
    (.deferIn (.assign (v 2) (.int 9)) (.assign (v 0) (.int 7)))
    (.copy (v 2))

def scalarErrDeferShape : Func :=
  func [] [(0, .int 5), (1, .borrow .exclusive (v 0)), (2, .int 0)]
    (.seq
      (.errDeferIn (.assign (v 2) (.int 8)) (.assign (v 0) (.int 6)))
      (.deferIn (.assign (v 2) (.int 9)) (.assign (v 0) (.int 7))))
    (.copy (v 2))

def deferWhile : Func :=
  func [] [(0, .int 1), (1, .int 0)]
    (.whileLoop (v 0)
      (.deferIn (.assign (v 1) (.int 7))
        (.assign (v 0) (.int 0))))
    (.copy (v 1))

def nestedDeferWhile : Func :=
  func [] [(0, .int 1), (1, .int 0), (2, .int 0)]
    (.whileLoop (v 0)
      (.deferIn (.assign (v 2) (.int 9))
        (.deferIn (.assign (v 1) (.int 7))
          (.assign (v 0) (.int 0)))))
    (.copy (v 2))

def tryWhile : Func :=
  func [] [(0, .int 1), (1, .int 0),
    (2, .variant Ty.int Ty.int false (.int 1))]
    (.whileLoop (v 0)
      (.seq
        (.seq (.tryEnum 2 9 .skip)
          (.assign (v 2) (.variant Ty.int Ty.int false (.int 1))))
        (.assign (v 0) (.int 0))))
    (.copy (v 1))

def tryWhileErr : Func :=
  func [] [(0, .int 1), (1, .int 0),
    (2, .variant Ty.int Ty.int true (.int 1))]
    (.whileLoop (v 0)
      (.seq
        (.seq (.tryEnum 2 9 .skip)
          (.assign (v 2) (.variant Ty.int Ty.int true (.int 1))))
        (.assign (v 0) (.int 0))))
    (.copy (v 1))

def whileInt : Func :=
  func [] [(0, .int 1), (1, .int 0)]
    (.whileLoop (v 0) (.assign (v 0) (.int 0)))
    (.copy (v 0))

theorem tryOk_checked : checkFunc [] tryOk = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem tryErrDrops_checked : checkFunc [] tryErrDrops = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem deferInt_checked : checkFunc [] deferInt = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem errDeferInt_checked : checkFunc [] errDeferInt = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem deferTryErrDrops_checked : checkFunc [] deferTryErrDrops = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem tryLinear_checked : checkFunc [] tryLinear = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem tryLinearDrop_checked : checkFunc [] tryLinearDrop = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem nestedWhileDefer_checked : checkFunc [] nestedWhileDefer = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem tryErrDropsLinearEnum_checked : checkFunc [] tryErrDropsLinearEnum = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem matchLinearConsume_checked : checkFunc [] matchLinearConsume = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem scalarDeferOk_checked : checkFunc [] scalarDeferOk = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem scalarErrDeferShape_checked : checkFunc [] scalarErrDeferShape = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem deferWhile_checked : checkFunc [] deferWhile = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem nestedDeferWhile_checked : checkFunc [] nestedDeferWhile = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem tryWhile_checked : checkFunc [] tryWhile = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem tryWhileErr_checked : checkFunc [] tryWhileErr = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem whileInt_checked : checkFunc [] whileInt = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem tryOk_fragment : TryFunc [] tryOk := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem tryErrDrops_fragment : TryFunc [] tryErrDrops := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem tryOk_safe :
    ∀ fuel, match run [] fuel tryOk.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_try [] tryOk tryOk_fragment tryOk_checked

theorem tryErrDrops_safe :
    ∀ fuel, match run [] fuel tryErrDrops.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_try [] tryErrDrops tryErrDrops_fragment tryErrDrops_checked

theorem tryErrDrops_no_leaks (fuel : Nat) (d : Config)
    (hd : run [] fuel tryErrDrops.start.config = .finished d) :
    ∃ v t n, d.result = some v ∧ Owns d.mem t v n ∧
      ∀ a, (d.mem a).isSome = true ↔ n a = 1 :=
  no_leaks_try [] tryErrDrops tryErrDrops_fragment tryErrDrops_checked fuel d hd

theorem deferInt_fragment : TryFunc [] deferInt := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem errDeferInt_fragment : TryFunc [] errDeferInt := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem deferTryErrDrops_fragment : TryFunc [] deferTryErrDrops := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem deferInt_safe :
    ∀ fuel, match run [] fuel deferInt.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_try [] deferInt deferInt_fragment deferInt_checked

theorem errDeferInt_safe :
    ∀ fuel, match run [] fuel errDeferInt.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_try [] errDeferInt errDeferInt_fragment errDeferInt_checked

theorem deferTryErrDrops_safe :
    ∀ fuel, match run [] fuel deferTryErrDrops.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_try [] deferTryErrDrops deferTryErrDrops_fragment deferTryErrDrops_checked

theorem deferTryErrDrops_no_leaks (fuel : Nat) (d : Config)
    (hd : run [] fuel deferTryErrDrops.start.config = .finished d) :
    ∃ v t n, d.result = some v ∧ Owns d.mem t v n ∧
      ∀ a, (d.mem a).isSome = true ↔ n a = 1 :=
  no_leaks_try [] deferTryErrDrops deferTryErrDrops_fragment deferTryErrDrops_checked fuel d hd

#guard verdictOk (execute [] tryOk)
#guard verdictOk (execute [] deferTryErrDrops)
#guard verdictOk (execute [] tryErrDrops)
#guard verdictOk (execute [] deferInt)
#guard verdictOk (execute [] errDeferInt)
theorem whileInt_fragment : WhileFunc [] whileInt := by
  refine ⟨by decide +kernel, ?_, ⟨0, .assign (v 0) (.int 0), rfl, by decide +kernel⟩,
    by decide +kernel⟩
  intro p hp
  simp [whileInt, func] at hp
  rcases hp with rfl | rfl <;> decide +kernel

theorem whileInt_safe :
    ∀ fuel, match run [] fuel whileInt.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_while [] whileInt whileInt_fragment whileInt_checked

theorem whileInt_no_leaks (fuel : Nat) (d : Config)
    (hd : run [] fuel whileInt.start.config = .finished d) :
    ∃ v t n, d.result = some v ∧ Owns d.mem t v n ∧
      ∀ a, (d.mem a).isSome = true ↔ n a = 1 :=
  no_leaks_while [] whileInt whileInt_fragment whileInt_checked fuel d hd

theorem tryLinear_fragment : TryFunc [] tryLinear := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem tryLinear_safe :
    ∀ fuel, match run [] fuel tryLinear.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_try [] tryLinear tryLinear_fragment tryLinear_checked

theorem tryLinear_no_leaks (fuel : Nat) (d : Config)
    (hd : run [] fuel tryLinear.start.config = .finished d) :
    ∃ v t n, d.result = some v ∧ Owns d.mem t v n ∧
      ∀ a, (d.mem a).isSome = true ↔ n a = 1 :=
  no_leaks_try [] tryLinear tryLinear_fragment tryLinear_checked fuel d hd

#guard verdictOk (execute [] tryLinear)
theorem tryLinearDrop_fragment : TryFunc [] tryLinearDrop := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem tryLinearDrop_safe :
    ∀ fuel, match run [] fuel tryLinearDrop.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_try [] tryLinearDrop tryLinearDrop_fragment tryLinearDrop_checked

theorem tryLinearDrop_no_leaks (fuel : Nat) (d : Config)
    (hd : run [] fuel tryLinearDrop.start.config = .finished d) :
    ∃ v t n, d.result = some v ∧ Owns d.mem t v n ∧
      ∀ a, (d.mem a).isSome = true ↔ n a = 1 :=
  no_leaks_try [] tryLinearDrop tryLinearDrop_fragment tryLinearDrop_checked fuel d hd

#guard verdictOk (execute [] tryLinearDrop)
theorem nestedWhileDefer_fragment : NestedWhileFunc [] nestedWhileDefer := by
  refine ⟨by decide +kernel, by decide +kernel,
    ⟨0, .whileLoop (v 1)
      (.errDeferIn (.assign (v 3) (.int 5))
        (.deferIn (.assign (v 2) (.int 9))
          (.seq (.assign (v 0) (.int 0)) (.assign (v 1) (.int 0))))), rfl,
      LoopShape.loop (LoopShape.plain (by decide +kernel))⟩,
    by decide +kernel⟩

theorem nestedWhileDefer_safe :
    ∀ fuel, match run [] fuel nestedWhileDefer.start.config with
      | .stuck _ => False
      | _ => True :=
  nested_safety_while [] nestedWhileDefer nestedWhileDefer_fragment nestedWhileDefer_checked

theorem nestedWhileDefer_no_leaks (fuel : Nat) (d : Config)
    (hd : run [] fuel nestedWhileDefer.start.config = .finished d) :
    ∃ v t n, d.result = some v ∧ Owns d.mem t v n ∧
      ∀ a, (d.mem a).isSome = true ↔ n a = 1 :=
  nested_no_leaks_while [] nestedWhileDefer nestedWhileDefer_fragment nestedWhileDefer_checked fuel d hd

#guard verdictOk (execute [] nestedWhileDefer)
theorem tryErrDropsLinearEnum_fragment : TryFunc [] tryErrDropsLinearEnum := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem tryErrDropsLinearEnum_safe :
    ∀ fuel, match run [] fuel tryErrDropsLinearEnum.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_try [] tryErrDropsLinearEnum tryErrDropsLinearEnum_fragment
    tryErrDropsLinearEnum_checked

theorem tryErrDropsLinearEnum_no_leaks (fuel : Nat) (d : Config)
    (hd : run [] fuel tryErrDropsLinearEnum.start.config = .finished d) :
    ∃ v t n, d.result = some v ∧ Owns d.mem t v n ∧
      ∀ a, (d.mem a).isSome = true ↔ n a = 1 :=
  no_leaks_try [] tryErrDropsLinearEnum tryErrDropsLinearEnum_fragment
    tryErrDropsLinearEnum_checked fuel d hd

theorem matchLinearConsume_fragment : BorrowFree matchLinearConsume := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem matchLinearConsume_safe :
    ∀ fuel, match run [] fuel matchLinearConsume.start.config with
      | .stuck _ => False
      | _ => True :=
  safety [] matchLinearConsume matchLinearConsume_fragment matchLinearConsume_checked

theorem matchLinearConsume_no_leaks (fuel : Nat) (d : Config)
    (hd : run [] fuel matchLinearConsume.start.config = .finished d) :
    ∃ v t n, d.result = some v ∧ Owns d.mem t v n ∧
      ∀ a, (d.mem a).isSome = true ↔ n a = 1 :=
  no_leaks [] matchLinearConsume matchLinearConsume_fragment matchLinearConsume_checked fuel d hd

#guard verdictOk (execute [] tryErrDropsLinearEnum)
#guard verdictOk (execute [] matchLinearConsume)
theorem scalarDeferOk_fragment : ScalarDeferFunc scalarDeferOk := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem scalarErrDeferShape_fragment : ScalarDeferFunc scalarErrDeferShape := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem scalarDeferOk_safe :
    ∀ fuel, match run [] fuel scalarDeferOk.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_scalar_defer [] scalarDeferOk scalarDeferOk_fragment scalarDeferOk_checked

theorem scalarDeferOk_no_leaks (fuel : Nat) (d : Config)
    (hd : run [] fuel scalarDeferOk.start.config = .finished d) :
    (∀ b, d.mem b = none) ∧ ∃ k, d.result = some (Val.int k) :=
  no_leaks_scalar_defer [] scalarDeferOk scalarDeferOk_fragment scalarDeferOk_checked fuel d hd

theorem scalarDeferOk_execute (fuel : Nat) :
    execute [] scalarDeferOk fuel = .clean ∨ execute [] scalarDeferOk fuel = .outOfFuel :=
  execute_ok_scalar_defer [] scalarDeferOk scalarDeferOk_fragment scalarDeferOk_checked fuel

theorem scalarErrDeferShape_safe :
    ∀ fuel, match run [] fuel scalarErrDeferShape.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_scalar_defer [] scalarErrDeferShape scalarErrDeferShape_fragment
    scalarErrDeferShape_checked

theorem scalarErrDeferShape_no_leaks (fuel : Nat) (d : Config)
    (hd : run [] fuel scalarErrDeferShape.start.config = .finished d) :
    (∀ b, d.mem b = none) ∧ ∃ k, d.result = some (Val.int k) :=
  no_leaks_scalar_defer [] scalarErrDeferShape scalarErrDeferShape_fragment
    scalarErrDeferShape_checked fuel d hd

theorem scalarErrDeferShape_execute (fuel : Nat) :
    execute [] scalarErrDeferShape fuel = .clean ∨ execute [] scalarErrDeferShape fuel = .outOfFuel :=
  execute_ok_scalar_defer [] scalarErrDeferShape scalarErrDeferShape_fragment
    scalarErrDeferShape_checked fuel

#guard verdictOk (execute [] scalarDeferOk)
#guard verdictOk (execute [] scalarErrDeferShape)
theorem deferWhile_fragment : WhileFunc [] deferWhile := by
  refine ⟨by decide +kernel, by decide +kernel,
    ⟨0, .deferIn (.assign (v 1) (.int 7)) (.assign (v 0) (.int 0)), rfl, by decide +kernel⟩,
    by decide +kernel⟩

theorem nestedDeferWhile_fragment : WhileFunc [] nestedDeferWhile := by
  refine ⟨by decide +kernel, by decide +kernel,
    ⟨0, .deferIn (.assign (v 2) (.int 9))
      (.deferIn (.assign (v 1) (.int 7)) (.assign (v 0) (.int 0))), rfl,
      by decide +kernel⟩, by decide +kernel⟩

theorem tryWhile_fragment : WhileFunc [] tryWhile := by
  refine ⟨by decide +kernel, by decide +kernel,
    ⟨0, .seq
      (.seq (.tryEnum 2 9 .skip)
        (.assign (v 2) (.variant Ty.int Ty.int false (.int 1))))
      (.assign (v 0) (.int 0)), rfl, by decide +kernel⟩,
    by decide +kernel⟩

theorem tryWhileErr_fragment : WhileFunc [] tryWhileErr := by
  refine ⟨by decide +kernel, by decide +kernel,
    ⟨0, .seq
      (.seq (.tryEnum 2 9 .skip)
        (.assign (v 2) (.variant Ty.int Ty.int true (.int 1))))
      (.assign (v 0) (.int 0)), rfl, by decide +kernel⟩, by decide +kernel⟩

theorem deferWhile_safe :
    ∀ fuel, match run [] fuel deferWhile.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_while [] deferWhile deferWhile_fragment deferWhile_checked

theorem nestedDeferWhile_safe :
    ∀ fuel, match run [] fuel nestedDeferWhile.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_while [] nestedDeferWhile nestedDeferWhile_fragment nestedDeferWhile_checked

theorem tryWhile_safe :
    ∀ fuel, match run [] fuel tryWhile.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_while [] tryWhile tryWhile_fragment tryWhile_checked

theorem tryWhileErr_safe :
    ∀ fuel, match run [] fuel tryWhileErr.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_while [] tryWhileErr tryWhileErr_fragment tryWhileErr_checked

theorem nestedDeferWhile_no_leaks (fuel : Nat) (d : Config)
    (hd : run [] fuel nestedDeferWhile.start.config = .finished d) :
    ∃ v t n, d.result = some v ∧ Owns d.mem t v n ∧
      ∀ a, (d.mem a).isSome = true ↔ n a = 1 :=
  no_leaks_while [] nestedDeferWhile nestedDeferWhile_fragment nestedDeferWhile_checked fuel d hd

theorem tryWhileErr_no_leaks (fuel : Nat) (d : Config)
    (hd : run [] fuel tryWhileErr.start.config = .finished d) :
    ∃ v t n, d.result = some v ∧ Owns d.mem t v n ∧
      ∀ a, (d.mem a).isSome = true ↔ n a = 1 :=
  no_leaks_while [] tryWhileErr tryWhileErr_fragment tryWhileErr_checked fuel d hd

#guard verdictOk (execute [] deferWhile)
#guard verdictOk (execute [] nestedDeferWhile)
#guard verdictOk (execute [] tryWhile)
#guard verdictOk (execute [] tryWhileErr)
#guard verdictOk (execute [] whileInt)

end MosaicCore.ExtendedExamples
