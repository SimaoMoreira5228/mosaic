import MosaicCore.BorrowExamples
import MosaicCore.Proofs.Safety

namespace MosaicCore.EnumExamples

open Examples
open BorrowExamples

def matchOption : Func :=
  func [] [(0, .int 7), (1, .int 0), (2, .variant Ty.int Ty.unit false (.copy (v 0)))]
    (.matchEnum 2 3 (.assign (v 1) (.copy (v 3))) 4 .skip)
    (.copy (v 1))

def matchRight : Func :=
  func [] [(0, .int 9), (1, .int 0), (2, .variant Ty.int Ty.int true (.copy (v 0)))]
    (.matchEnum 2 3 (.assign (v 1) (.int 1)) 4 (.assign (v 1) (.copy (v 4))))
    (.copy (v 1))

def ownedEnum : Func :=
  func [] [(0, .alloc (.int 7)), (1, .variant (Ty.box Ty.int) Ty.int false (.move (v 0)))]
    .skip (.int 0)

def ownedMatch : Func :=
  func [] [(0, .alloc (.int 7)), (1, .variant (Ty.box Ty.int) Ty.int false (.move (v 0))),
    (2, .int 0)]
    (.matchEnum 1 3 .skip 4 .skip)
    (.copy (v 2))

theorem matchOption_fragment : BorrowFree matchOption := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem matchRight_fragment : BorrowFree matchRight := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem ownedEnum_fragment : BorrowFree ownedEnum := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem matchOption_checked : checkFunc [] matchOption = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem matchRight_checked : checkFunc [] matchRight = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem ownedEnum_checked : checkFunc [] ownedEnum = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem ownedMatch_fragment : BorrowFree ownedMatch := by
  refine ⟨by decide +kernel, by decide +kernel, by decide +kernel, by decide +kernel⟩

theorem ownedMatch_checked : checkFunc [] ownedMatch = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem matchOption_safe :
    ∀ fuel, match run [] fuel matchOption.start.config with
      | .stuck _ => False
      | _ => True :=
  safety [] matchOption matchOption_fragment matchOption_checked

theorem matchOption_clean (fuel : Nat) : execute [] matchOption fuel = .clean ∨
    execute [] matchOption fuel = .outOfFuel :=
  execute_ok [] matchOption matchOption_fragment matchOption_checked fuel

theorem ownedEnum_clean (fuel : Nat) : execute [] ownedEnum fuel = .clean ∨
    execute [] ownedEnum fuel = .outOfFuel :=
  execute_ok [] ownedEnum ownedEnum_fragment ownedEnum_checked fuel

theorem ownedMatch_safe :
    ∀ fuel, match run [] fuel ownedMatch.start.config with
      | .stuck _ => False
      | _ => True :=
  safety [] ownedMatch ownedMatch_fragment ownedMatch_checked

theorem ownedMatch_clean (fuel : Nat) : execute [] ownedMatch fuel = .clean ∨
    execute [] ownedMatch fuel = .outOfFuel :=
  execute_ok [] ownedMatch ownedMatch_fragment ownedMatch_checked fuel

theorem ownedMatch_no_leaks (fuel : Nat) (d : Config)
    (hd : run [] fuel ownedMatch.start.config = .finished d) :
    ∃ v t n, d.result = some v ∧ Owns d.mem t v n ∧
      ∀ a, (d.mem a).isSome = true ↔ n a = 1 :=
  no_leaks [] ownedMatch ownedMatch_fragment ownedMatch_checked fuel d hd

#guard verdictOk (execute [] ownedMatch)

end MosaicCore.EnumExamples
