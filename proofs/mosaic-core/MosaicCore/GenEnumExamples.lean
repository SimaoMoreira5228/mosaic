import MosaicCore.Proofs.GenEnum
import MosaicCore.BorrowExamples

namespace MosaicCore.GenEnumExamples

open MosaicCore
open MosaicCore.BorrowExamples

def threeVariants : List GTy :=
  [.base Ty.int, .base Ty.lin, .base Ty.int]

def linearThree : GFunc :=
  { params := [],
    locals := [(0, GExpr.openResource),
      (1, GExpr.variant threeVariants 1 (GExpr.move (.var 0)))],
    body := GStmt.matchEnum 1 threeVariants
      [(4, Stmt.skip), (5, Stmt.consume (.var 5)), (6, Stmt.skip)],
    result := GExpr.int 0 }

theorem linearThree_checked : checkGFunc [] 20 linearThree = .ok () :=
  checkFunc_of_accepts (by decide +kernel)

theorem linearThree_valid : linearThree.valid = true := by
  decide +kernel

theorem linearThree_noBorrow : linearThree.noBorrow = true := by
  decide +kernel

theorem linearThree_tryFragment : linearThree.tryFragment [] = true := by
  decide +kernel

theorem linearThree_safe :
    ∀ fuel, match run [] fuel (linearThree.lower 20).start.config with
      | .stuck _ => False
      | _ => True :=
  gSafety [] 20 linearThree linearThree_noBorrow linearThree_checked

theorem linearThree_safe_try :
    ∀ fuel, match run [] fuel (linearThree.lower 20).start.config with
      | .stuck _ => False
      | _ => True :=
  gSafety_try [] 20 linearThree linearThree_tryFragment linearThree_checked

theorem linearThree_no_leaks (fuel : Nat) (d : Config)
    (hd : run [] fuel (linearThree.lower 20).start.config = .finished d) :
    ∃ v t n, d.result = some v ∧ Owns d.mem t v n ∧
      ∀ a, (d.mem a).isSome = true ↔ n a = 1 :=
  gNoLeaks [] 20 linearThree linearThree_noBorrow linearThree_checked fuel d hd

theorem linearThree_no_leaks_try (fuel : Nat) (d : Config)
    (hd : run [] fuel (linearThree.lower 20).start.config = .finished d) :
    ∃ v t n, d.result = some v ∧ Owns d.mem t v n ∧
      ∀ a, (d.mem a).isSome = true ↔ n a = 1 :=
  gNoLeaks_try [] 20 linearThree linearThree_tryFragment linearThree_checked fuel d hd

#guard verdictOk (execute [] (linearThree.lower 20))

end MosaicCore.GenEnumExamples
